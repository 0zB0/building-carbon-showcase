#define _POSIX_C_SOURCE 200809L
#include "bc/ai_extraction.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *member(yyjson_val *v, const char *name, const char *fallback) {
    yyjson_val *x = yyjson_obj_get(v, name);
    return yyjson_is_str(x) && !memchr(yyjson_get_str(x), 0, yyjson_get_len(x)) ? yyjson_get_str(x) : fallback;
}
static unsigned number(yyjson_val *v, const char *name, unsigned fallback) {
    yyjson_val *x = yyjson_obj_get(v, name);
    if(!x) return fallback;
    BcStringView raw=bc_json_number(x);
    if(!raw.data || !raw.len || raw.len>6) return 0;
    unsigned value=0;
    for(size_t i=0;i<raw.len;i++) {
        if(raw.data[i]<'0' || raw.data[i]>'9') return 0;
        value=value*10u+(unsigned)(raw.data[i]-'0');
    }
    return value<=600000u?value:0;
}
int main(int argc, char **argv) {
    if (argc != 2 || (strcmp(argv[1], "infer") && strcmp(argv[1], "build") && strcmp(argv[1], "parse") && strcmp(argv[1], "local-proof") && strcmp(argv[1],"layout") && strcmp(argv[1],"settings"))) {
        fputs("Usage: carbon-ai-extract infer|build|parse|local-proof|layout|settings < bounded-request.json\n", stderr); return 2;
    }
    size_t maximum = 16u * 1024u * 1024u;
    char *bytes = malloc(maximum + 1);
    if (!bytes) return 2;
    size_t length = fread(bytes, 1, maximum + 1, stdin);
    BcJson input = {0}, output = {0}; BcError error = {0};
    BcJsonLimits limits = bc_json_limits(); limits.max_string_bytes = maximum;
    BcStatus st = length > maximum ? BC_RESOURCE_LIMIT :
                  bc_json_parse(&bc_system_allocator, bytes, length, &limits, &input, &error);
    free(bytes);
    yyjson_val *root = input.doc ? yyjson_doc_get_root(input.doc) : NULL;
    const char *provider = member(root, "provider", "ollama");
    BcAiProvider p = !strcmp(provider, "ollama") ? BC_AI_OLLAMA :
                     !strcmp(provider, "openai") ? BC_AI_OPENAI :
                     !strcmp(provider, "anthropic") ? BC_AI_ANTHROPIC : (BcAiProvider)99;
    BcAiRequest request = {.provider=p, .model=member(root,"model",""),
        .system=member(root,"system",""), .text=member(root,"text",""),
        .png_base64=member(root,"png_base64",NULL), .output_schema=yyjson_obj_get(root,"schema"),
        .max_output_tokens=number(root,"max_output_tokens",2048),
        .context_tokens=number(root,"context_tokens",16384),
        .timeout_ms=number(root,"timeout_ms",120000)};
    if (yyjson_is_null(request.output_schema)) request.output_schema = NULL;
    yyjson_mut_doc *wire = NULL;
    if(st==BC_OK && !strcmp(argv[1],"settings")) {
        BcAiSettings settings;bc_ai_settings(member(root,"directory","/run/access"),&settings);
        wire=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=wire?yyjson_mut_obj(wire):NULL;
        if(wire) yyjson_mut_doc_set_root(wire,v);
        bool ok=v && yyjson_mut_obj_add_bool(wire,v,"cloud_enabled",settings.cloud_enabled) &&
            yyjson_mut_obj_add_bool(wire,v,"ocr_enabled",settings.ocr_enabled) &&
            yyjson_mut_obj_add_bool(wire,v,"private_cloud_relay",settings.private_cloud_relay);
        const char *names[]={"local","openai","anthropic","ocr","matching"};
        for(size_t j=0;ok && j<5;j++) ok=yyjson_mut_obj_add_strcpy(wire,v,names[j],settings.models[j]);
        ok=ok && yyjson_mut_obj_add_bool(wire,v,"openai_key_configured",settings.key_configured[1]) &&
            yyjson_mut_obj_add_bool(wire,v,"anthropic_key_configured",settings.key_configured[2]);
        if(!ok) st=BC_OUT_OF_MEMORY;
    } else if(st==BC_OK && !strcmp(argv[1],"layout")) {
        st=p==BC_AI_OLLAMA?bc_ai_detect_tables(request.png_base64,request.timeout_ms,&output,&error):
            bc_error(&error,BC_INVALID_INPUT,"AI_LAYOUT_LOCAL_ONLY","","Layout is local only.");
    } else if(st==BC_OK && !strcmp(argv[1],"local-proof")) {
        char digest[65];st=bc_ai_local_model_proof(request.model,yyjson_obj_get(root,"response"),digest,&error);
        if(st==BC_OK) { wire=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=wire?yyjson_mut_obj(wire):NULL;
            if(wire)yyjson_mut_doc_set_root(wire,v);
            if(!v || !yyjson_mut_obj_add_strcpy(wire,v,"digest",digest))st=BC_OUT_OF_MEMORY; }
    } else if (st == BC_OK && !strcmp(argv[1], "build")) st = bc_ai_build_request(&request, &wire, &error);
    else if (st == BC_OK && !strcmp(argv[1], "parse")) {
        size_t n = 0; char *response = yyjson_val_write(yyjson_obj_get(root,"response"),0,&n);
        st = bc_ai_parse_response(&request,response,n,&output,&error); free(response);
    } else if (st == BC_OK) {
        const char *endpoint = p == BC_AI_OLLAMA ? bc_ai_local_endpoint(request.model) :
                               p == BC_AI_OPENAI ? "https://api.openai.com/v1/responses" :
                               "https://api.anthropic.com/v1/messages";
        const char *enabled = getenv("BC_AI_ALLOW_CLOUD");
        BcAiTransport transport = {.provider=p, .endpoint=endpoint,
            .api_key=p==BC_AI_OPENAI?getenv("OPENAI_API_KEY"):p==BC_AI_ANTHROPIC?getenv("ANTHROPIC_API_KEY"):NULL,
            .cloud_enabled=enabled && !strcmp(enabled,"1"),
            .exact_source_permission=yyjson_is_true(yyjson_obj_get(root,"exact_source_permission"))};
        st = bc_ai_infer(&transport,&request,&output,&error);
    }
    if (st == BC_OK) {
        size_t n = 0; char *result = wire ? yyjson_mut_write(wire,0,&n) : yyjson_write(output.doc,0,&n);
        if (result) { (void)fwrite(result,1,n,stdout); fputc('\n',stdout); free(result); }
        else st = BC_OUT_OF_MEMORY;
    }
    if (st != BC_OK) fprintf(stderr,"%s\n",error.code[0]?error.code:"AI_REQUEST_FAILED");
    yyjson_mut_doc_free(wire); bc_json_free(&input); bc_json_free(&output);
    return st == BC_OK ? 0 : 1;
}
