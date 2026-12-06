#define _POSIX_C_SOURCE 200809L
#include "bc/ai_extraction.h"
#include <curl/curl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AI_RESPONSE_MAX (2u * 1024u * 1024u)
static BcStatus fail(BcError *e, BcStatus s, const char *code) {
    return bc_error(e, s, code, "", "AI extraction did not produce a verified candidate.");
}
const char *bc_ai_provider_name(BcAiProvider p) {
    return p == BC_AI_OLLAMA ? "ollama" : p == BC_AI_OPENAI ? "openai" :
           p == BC_AI_ANTHROPIC ? "anthropic" : "unsupported";
}
const char *bc_ai_local_endpoint(const char *model) {
    const char *port=getenv("BC_AI_LOCAL_PORT");
    if(port && *port) {
        if(!strcmp(port,"11434")) return "http://127.0.0.1:11434/api/chat";
        if(!strcmp(port,"18499")) return "http://127.0.0.1:18499/api/chat";
        return NULL;
    }
    return model && (!strcmp(model,"carbon-minicpm-ocr:latest") ||
                     !strcmp(model,"carbon-qwen38-27b:latest")) ?
        "http://127.0.0.1:18499/api/chat" : "http://127.0.0.1:11434/api/chat";
}
bool bc_ai_model_identifier(const char *s) {
    if (!s || !*s || strlen(s) > 200) return false;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || strchr("-_.:/", (int)*p))) return false;
    return true;
}
static bool str(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k, const char *s) {
    return yyjson_mut_obj_add_strcpy(d, v, k, s);
}
static yyjson_mut_val *object(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k) {
    yyjson_mut_val *x = yyjson_mut_obj(d);
    return x && yyjson_mut_obj_add_val(d, v, k, x) ? x : NULL;
}
static yyjson_mut_val *array(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k) {
    yyjson_mut_val *x = yyjson_mut_arr(d);
    return x && yyjson_mut_obj_add_val(d, v, k, x) ? x : NULL;
}
static yyjson_mut_val *item(yyjson_mut_doc *d, yyjson_mut_val *a) {
    yyjson_mut_val *x = yyjson_mut_obj(d);
    return x && yyjson_mut_arr_append(a, x) ? x : NULL;
}
static bool valid_image(const char *s) {
    if (!s) return true;
    size_t n = strlen(s);
    if (n < 12 || n > 12u * 1024u * 1024u || n % 4 || strncmp(s, "iVBORw0KGgo", 11)) return false;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '+' || c == '/' || (c == '=' && i >= n - 2))) return false;
    }
    return true;
}
BcStatus bc_ai_build_request(const BcAiRequest *r, yyjson_mut_doc **out, BcError *e) {
    if (out) *out = NULL;
    if (!out || !r || !bc_ai_model_identifier(r->model) || !r->text || !*r->text ||
        strlen(r->text) > 1024u * 1024u || !r->system || strlen(r->system) > 16384 ||
        (r->provider < BC_AI_OLLAMA || r->provider > BC_AI_ANTHROPIC) || !valid_image(r->png_base64) ||
        r->max_output_tokens < 1 || r->max_output_tokens > 8192 ||
        r->context_tokens < 1024 || r->context_tokens > 32768 ||
        r->timeout_ms < 1 || r->timeout_ms > 600000)
        return fail(e, BC_INVALID_INPUT, "AI_REQUEST_INVALID");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    bool ok = root && str(d, root, "model", r->model);
    if (d) yyjson_mut_doc_set_root(d, root);
    if (ok && r->provider == BC_AI_OLLAMA) {
        yyjson_mut_val *messages = array(d, root, "messages"), *options = object(d, root, "options");
        yyjson_mut_val *system = messages && *r->system ? item(d, messages) : NULL;
        yyjson_mut_val *user = messages ? item(d, messages) : NULL;
        ok = options && user && (!*r->system || (system && str(d, system, "role", "system") &&
             str(d, system, "content", r->system))) && str(d, user, "role", "user") &&
             str(d, user, "content", r->text) && yyjson_mut_obj_add_bool(d, root, "stream", false) &&
             yyjson_mut_obj_add_bool(d, root, "think", false) &&
             /* Image workloads retain large vision/KV caches between tables.
              * Release only their local model after each response. */
             (r->png_base64 ? yyjson_mut_obj_add_uint(d, root, "keep_alive", 0) :
                              str(d, root, "keep_alive", "5m")) &&
             yyjson_mut_obj_add_uint(d, options, "temperature", 0) &&
             yyjson_mut_obj_add_uint(d, options, "num_ctx", r->context_tokens) &&
             yyjson_mut_obj_add_uint(d, options, "num_predict", r->max_output_tokens);
        if (ok && r->output_schema)
            ok = yyjson_mut_obj_add_val(d, root, "format", yyjson_val_mut_copy(d, r->output_schema));
        if (ok && r->png_base64) {
            yyjson_mut_val *images = array(d, user, "images");
            ok = images && yyjson_mut_arr_add_strcpy(d, images, r->png_base64);
        }
    } else if (ok && r->provider == BC_AI_OPENAI) {
        yyjson_mut_val *input = array(d, root, "input"), *user = input ? item(d, input) : NULL;
        yyjson_mut_val *content = user ? array(d, user, "content") : NULL;
        yyjson_mut_val *text = content ? item(d, content) : NULL;
        yyjson_mut_val *tools = array(d, root, "tools");
        ok = user && text && tools && str(d, root, "instructions", r->system) &&
             yyjson_mut_obj_add_bool(d, root, "store", false) &&
             yyjson_mut_obj_add_uint(d, root, "max_output_tokens", r->max_output_tokens) &&
             str(d, user, "role", "user") && str(d, text, "type", "input_text") && str(d, text, "text", r->text);
        if (ok && r->png_base64) {
            const char *prefix = "data:image/png;base64,";
            size_t n = strlen(prefix) + strlen(r->png_base64) + 1;
            char *url = malloc(n);
            yyjson_mut_val *image = item(d, content);
            if (url) (void)snprintf(url, n, "%s%s", prefix, r->png_base64);
            ok = url && image && str(d, image, "type", "input_image") && str(d, image, "image_url", url);
            free(url);
        }
        if (ok && r->output_schema) {
            yyjson_mut_val *text_config = object(d, root, "text");
            yyjson_mut_val *format = text_config ? object(d, text_config, "format") : NULL;
            ok = format && str(d, format, "type", "json_schema") && str(d, format, "name", "epd_candidate") &&
                 yyjson_mut_obj_add_bool(d, format, "strict", true) &&
                 yyjson_mut_obj_add_val(d, format, "schema", yyjson_val_mut_copy(d, r->output_schema));
        }
    } else if (ok) {
        yyjson_mut_val *messages = array(d, root, "messages"), *user = messages ? item(d, messages) : NULL;
        yyjson_mut_val *content = user ? array(d, user, "content") : NULL;
        yyjson_mut_val *text = content ? item(d, content) : NULL;
        ok = text && str(d, root, "system", r->system) &&
             yyjson_mut_obj_add_uint(d, root, "max_tokens", r->max_output_tokens) &&
             str(d, user, "role", "user") && str(d, text, "type", "text") && str(d, text, "text", r->text);
        if (ok && r->png_base64) {
            yyjson_mut_val *image = item(d, content), *source = image ? object(d, image, "source") : NULL;
            ok = source && str(d, image, "type", "image") && str(d, source, "type", "base64") &&
                 str(d, source, "media_type", "image/png") && str(d, source, "data", r->png_base64);
        }
        if (ok && r->output_schema) {
            yyjson_mut_val *config = object(d, root, "output_config");
            yyjson_mut_val *format = config ? object(d, config, "format") : NULL;
            ok = format && str(d, format, "type", "json_schema") &&
                 yyjson_mut_obj_add_val(d, format, "schema", yyjson_val_mut_copy(d, r->output_schema));
        }
    }
    if (!ok) { yyjson_mut_doc_free(d); return fail(e, BC_OUT_OF_MEMORY, "AI_REQUEST_MEMORY"); }
    *out = d;
    return BC_OK;
}
static const char *text_member(yyjson_val *v, const char *key) {
    yyjson_val *x = yyjson_obj_get(v, key);
    return yyjson_is_str(x) && !memchr(yyjson_get_str(x), 0, yyjson_get_len(x)) ? yyjson_get_str(x) : NULL;
}
BcStatus bc_ai_local_model_proof(const char *model, yyjson_val *tags, char digest[65], BcError *e) {
    if(!bc_ai_model_identifier(model) || !digest || !yyjson_is_arr(yyjson_obj_get(tags,"models")))
        return fail(e,BC_INVALID_INPUT,"AI_LOCAL_MODEL_METADATA_INVALID");
    digest[0]=0;
    size_t i,n;yyjson_val *entry;unsigned matches=0;
    char latest[208];(void)snprintf(latest,sizeof(latest),"%s:latest",model);
    yyjson_arr_foreach(yyjson_obj_get(tags,"models"),i,n,entry) {
        const char *name=text_member(entry,"name");
        if(!name || (strcmp(name,model) && strcmp(name,latest))) continue;
        matches++;
        yyjson_val *host=yyjson_obj_get(entry,"remote_host"),*remote=yyjson_obj_get(entry,"remote_model");
        const char *hash=text_member(entry,"digest");
        if((host && !yyjson_is_null(host) && (!yyjson_is_str(host) || yyjson_get_len(host))) ||
           (remote && !yyjson_is_null(remote) && (!yyjson_is_str(remote) || yyjson_get_len(remote))) ||
           !yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(entry,"details"),"format"),"gguf") ||
           !hash || strlen(hash)!=64 || strspn(hash,"0123456789abcdef")!=64)
            return fail(e,BC_CAPABILITY_UNAVAILABLE,"AI_LOCAL_MODEL_NOT_INSTALLED_OR_REMOTE");
        (void)snprintf(digest,65,"%s",hash);
    }
    return matches==1?BC_OK:fail(e,BC_CAPABILITY_UNAVAILABLE,"AI_LOCAL_MODEL_NOT_INSTALLED_OR_REMOTE");
}
BcStatus bc_ai_parse_response(const BcAiRequest *r, const char *bytes, size_t n, BcJson *out, BcError *e) {
    if (out) *out = (BcJson){0};
    if (!r || !out || !bytes || !n || n > AI_RESPONSE_MAX) return fail(e, BC_INVALID_INPUT, "AI_RESPONSE_INVALID");
    /* Provider metadata may contain floating-point timing values. Only selected
     * typed metadata and text cross back into the application's strict JSON. */
    yyjson_doc *wire = yyjson_read(bytes, n, YYJSON_READ_NOFLAG);
    yyjson_val *v = wire ? yyjson_doc_get_root(wire) : NULL;
    const char *model = text_member(v, "model"), *id = text_member(v, "id"), *result = NULL;
    yyjson_val *usage = yyjson_obj_get(v, "usage"), *in = NULL, *output = NULL;
    bool complete = false;
    if (r->provider == BC_AI_OLLAMA) {
        complete = yyjson_is_true(yyjson_obj_get(v, "done")) &&
                   !yyjson_equals_str(yyjson_obj_get(v, "done_reason"), "length");
        result = text_member(yyjson_obj_get(v, "message"), "content");
        in = yyjson_obj_get(v, "prompt_eval_count"); output = yyjson_obj_get(v, "eval_count");
    } else if (r->provider == BC_AI_OPENAI) {
        complete = yyjson_equals_str(yyjson_obj_get(v, "status"), "completed");
        size_t i, count; yyjson_val *entry;
        yyjson_arr_foreach(yyjson_obj_get(v, "output"), i, count, entry) {
            if (!yyjson_equals_str(yyjson_obj_get(entry, "type"), "message")) continue;
            size_t j, total; yyjson_val *part;
            yyjson_arr_foreach(yyjson_obj_get(entry, "content"), j, total, part) {
                if (yyjson_equals_str(yyjson_obj_get(part, "type"), "refusal")) complete = false;
                if (yyjson_equals_str(yyjson_obj_get(part, "type"), "output_text")) {
                    if (result) complete = false;
                    result = text_member(part, "text");
                }
            }
        }
        in = yyjson_obj_get(usage, "input_tokens"); output = yyjson_obj_get(usage, "output_tokens");
    } else if (r->provider == BC_AI_ANTHROPIC) {
        complete = yyjson_equals_str(yyjson_obj_get(v, "stop_reason"), "end_turn") &&
                   !yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(v,"stop_details"),"type"),"refusal");
        size_t i, count; yyjson_val *part;
        yyjson_arr_foreach(yyjson_obj_get(v, "content"), i, count, part) {
            if (yyjson_equals_str(yyjson_obj_get(part, "type"), "text")) {
                if (result) complete = false;
                result = text_member(part, "text");
            } else if (!yyjson_equals_str(yyjson_obj_get(part, "type"), "thinking")) complete = false;
        }
        in = yyjson_obj_get(usage, "input_tokens"); output = yyjson_obj_get(usage, "output_tokens");
    }
    if (!complete || !result || !*result || !model || !bc_ai_model_identifier(model)) {
        yyjson_doc_free(wire); return fail(e, BC_INVALID_INPUT, "AI_RESPONSE_INCOMPLETE_OR_REFUSED");
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL;
    if (d) yyjson_mut_doc_set_root(d, root);
    bool ok = root && str(d, root, "provider", bc_ai_provider_name(r->provider)) &&
              str(d, root, "requested_model", r->model) && str(d, root, "actual_model", model) &&
              str(d, root, "text", result) && yyjson_mut_obj_add_bool(d, root, "candidate_only", true) &&
              (id ? str(d, root, "provider_response_id", id) : yyjson_mut_obj_add_null(d, root, "provider_response_id")) &&
              (yyjson_is_uint(in) ? yyjson_mut_obj_add_uint(d, root, "input_tokens", yyjson_get_uint(in)) :
                                  yyjson_mut_obj_add_null(d, root, "input_tokens")) &&
              (yyjson_is_uint(output) ? yyjson_mut_obj_add_uint(d, root, "output_tokens", yyjson_get_uint(output)) :
                                      yyjson_mut_obj_add_null(d, root, "output_tokens"));
    size_t length = 0;
    char *encoded = ok ? yyjson_mut_write(d, 0, &length) : NULL;
    BcStatus st = encoded ? bc_json_parse(&bc_system_allocator, encoded, length, NULL, out, e) :
                           fail(e, BC_OUT_OF_MEMORY, "AI_RESPONSE_MEMORY");
    free(encoded); yyjson_mut_doc_free(d); yyjson_doc_free(wire);
    return st;
}
typedef struct { char *data; size_t length; } Buffer;
static size_t receive(void *data, size_t size, size_t count, void *context) {
    Buffer *b = context;
    if (size && count > SIZE_MAX / size) return 0;
    size_t n = size * count;
    if (n > AI_RESPONSE_MAX - b->length) return 0;
    char *next = realloc(b->data, b->length + n + 1);
    if (!next) return 0;
    b->data = next; memcpy(b->data + b->length, data, n); b->length += n; b->data[b->length] = 0;
    return n;
}
static pthread_once_t curl_once = PTHREAD_ONCE_INIT;
static void initialize_curl(void) { (void)curl_global_init(CURL_GLOBAL_DEFAULT); }
static yyjson_doc *local_metadata(const char *url) {
    (void)pthread_once(&curl_once,initialize_curl);
    CURL *curl=curl_easy_init();Buffer reply={0};long http=0;CURLcode result=CURLE_FAILED_INIT;
    if(curl) {
        (void)curl_easy_setopt(curl,CURLOPT_URL,url);
        (void)curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"http");
        (void)curl_easy_setopt(curl,CURLOPT_PROXY,"");
        (void)curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
        (void)curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
        (void)curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,400L);
        (void)curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,900L);
        (void)curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);
        (void)curl_easy_setopt(curl,CURLOPT_WRITEDATA,&reply);
        result=curl_easy_perform(curl);
        (void)curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http);
    }
    yyjson_doc *doc=result==CURLE_OK && http==200?yyjson_read(reply.data,reply.length,0):NULL;
    free(reply.data);if(curl)curl_easy_cleanup(curl);return doc;
}
bool bc_ai_local_available(const char *model) {
    const char *endpoint=bc_ai_local_endpoint(model);
    if(!endpoint) return false;
    yyjson_doc *doc=local_metadata(!strcmp(endpoint,"http://127.0.0.1:11434/api/chat")?
        "http://127.0.0.1:11434/api/tags":"http://127.0.0.1:18499/api/tags");
    BcError error={0};char digest[65];
    bool ok=doc && bc_ai_local_model_proof(model,yyjson_doc_get_root(doc),digest,&error)==BC_OK;
    yyjson_doc_free(doc);return ok;
}
bool bc_ai_layout_available(void) {
    yyjson_doc *doc=local_metadata("http://127.0.0.1:18498/health");
    yyjson_val *v=doc?yyjson_doc_get_root(doc):NULL;
    bool ok=v && yyjson_equals_str(yyjson_obj_get(v,"model"),"PP-DocLayoutV3") &&
        yyjson_equals_str(yyjson_obj_get(v,"model_sha256"),"70bd316b0582769ec968829fd1feb1a6a58b7c941b938327e551b6b12b45c137") &&
        yyjson_is_true(yyjson_obj_get(v,"local_only"));
    yyjson_doc_free(doc);return ok;
}
BcStatus bc_ai_detect_tables(const char *image,unsigned timeout_ms,BcJson *out,BcError *e) {
    if(out) *out=(BcJson){0};
    if(!out || !image || !valid_image(image) || timeout_ms<1 || timeout_ms>120000)
        return fail(e,BC_INVALID_INPUT,"AI_LAYOUT_REQUEST_INVALID");
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL;
    if(d) yyjson_mut_doc_set_root(d,root);
    size_t length=0;
    char *body=root && str(d,root,"png_base64",image)?yyjson_mut_write(d,0,&length):NULL;
    if(!body) { yyjson_mut_doc_free(d);return fail(e,BC_OUT_OF_MEMORY,"AI_REQUEST_MEMORY"); }
    (void)pthread_once(&curl_once,initialize_curl);
    CURL *curl=curl_easy_init();Buffer reply={0};long http=0;CURLcode result=CURLE_FAILED_INIT;
    struct curl_slist *headers=curl_slist_append(NULL,"Content-Type: application/json");
    if(curl && headers) {
        (void)curl_easy_setopt(curl,CURLOPT_URL,"http://127.0.0.1:18498/detect");
        (void)curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"http");
        (void)curl_easy_setopt(curl,CURLOPT_PROXY,"");
        (void)curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
        (void)curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
        (void)curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,2000L);
        (void)curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,(long)timeout_ms);
        (void)curl_easy_setopt(curl,CURLOPT_POST,1L);
        (void)curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
        (void)curl_easy_setopt(curl,CURLOPT_POSTFIELDS,body);
        (void)curl_easy_setopt(curl,CURLOPT_POSTFIELDSIZE_LARGE,(curl_off_t)length);
        (void)curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);
        (void)curl_easy_setopt(curl,CURLOPT_WRITEDATA,&reply);
        result=curl_easy_perform(curl);
        (void)curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http);
    }
    yyjson_doc *wire=result==CURLE_OK && http==200?yyjson_read(reply.data,reply.length,0):NULL;
    yyjson_val *value=wire?yyjson_doc_get_root(wire):NULL;
    const char *digest=value?text_member(value,"model_sha256"):NULL;
    bool valid=value && yyjson_equals_str(yyjson_obj_get(value,"model"),"PP-DocLayoutV3") && digest &&
        !strcmp(digest,"70bd316b0582769ec968829fd1feb1a6a58b7c941b938327e551b6b12b45c137") &&
        yyjson_is_arr(yyjson_obj_get(value,"tables")) && yyjson_arr_size(yyjson_obj_get(value,"tables"))<=32;
    BcStatus st=BC_OK;
    yyjson_mut_doc *wrapped=valid?yyjson_mut_doc_new(NULL):NULL;
    yyjson_mut_val *v=wrapped?yyjson_mut_obj(wrapped):NULL;
    if(wrapped) yyjson_mut_doc_set_root(wrapped,v);
    bool ok=v && str(wrapped,v,"provider","local_layout") &&
        str(wrapped,v,"requested_model","PP-DocLayoutV3") && str(wrapped,v,"actual_model","PP-DocLayoutV3") &&
        str(wrapped,v,"text",reply.data) && str(wrapped,v,"preflight_local_model_digest",digest) &&
        yyjson_mut_obj_add_bool(wrapped,v,"candidate_only",true);
    size_t encoded_length=0;char *encoded=ok?yyjson_mut_write(wrapped,0,&encoded_length):NULL;
    if(!valid) st=fail(e,BC_CAPABILITY_UNAVAILABLE,"AI_LOCAL_LAYOUT_UNAVAILABLE_OR_INVALID");
    else if(!encoded) st=fail(e,BC_OUT_OF_MEMORY,"AI_RESPONSE_MEMORY");
    else st=bc_json_parse(&bc_system_allocator,encoded,encoded_length,NULL,out,e);
    free(encoded);yyjson_mut_doc_free(wrapped);yyjson_doc_free(wire);
    curl_slist_free_all(headers);if(curl)curl_easy_cleanup(curl);
    free(body);free(reply.data);yyjson_mut_doc_free(d);return st;
}
static BcStatus inspect_local_model(const BcAiTransport *t,const BcAiRequest *r,char digest[65],BcError *e) {
    const char *url=!strcmp(t->endpoint,"http://127.0.0.1:11434/api/chat")?
        "http://127.0.0.1:11434/api/tags":"http://127.0.0.1:18499/api/tags";
    CURL *curl=curl_easy_init();Buffer reply={0};long http=0;CURLcode result=CURLE_FAILED_INIT;
    if(curl) {
        (void)curl_easy_setopt(curl,CURLOPT_URL,url);
        (void)curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"http");
        (void)curl_easy_setopt(curl,CURLOPT_PROXY,"");
        (void)curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
        (void)curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
        (void)curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,5000L);
        (void)curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);
        (void)curl_easy_setopt(curl,CURLOPT_WRITEDATA,&reply);
        result=curl_easy_perform(curl);
        (void)curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http);
    }
    yyjson_doc *doc=result==CURLE_OK && http==200?yyjson_read(reply.data,reply.length,0):NULL;
    BcStatus st=doc?bc_ai_local_model_proof(r->model,yyjson_doc_get_root(doc),digest,e):
        fail(e,BC_CAPABILITY_UNAVAILABLE,"AI_LOCAL_MODEL_METADATA_UNAVAILABLE");
    yyjson_doc_free(doc);free(reply.data);if(curl)curl_easy_cleanup(curl);return st;
}
BcStatus bc_ai_infer(const BcAiTransport *t, const BcAiRequest *r, BcJson *out, BcError *e) {
    if (out) *out = (BcJson){0};
    if (!t || !r || !out || t->provider != r->provider || !t->endpoint)
        return fail(e, BC_INVALID_INPUT, "AI_TRANSPORT_INVALID");
    bool local = r->provider == BC_AI_OLLAMA;
    if ((local && strcmp(t->endpoint, "http://127.0.0.1:11434/api/chat") &&
                  strcmp(t->endpoint, "http://127.0.0.1:18499/api/chat")) ||
        (r->provider == BC_AI_OPENAI && strcmp(t->endpoint, "https://api.openai.com/v1/responses")) ||
        (r->provider == BC_AI_ANTHROPIC && strcmp(t->endpoint, "https://api.anthropic.com/v1/messages")))
        return fail(e, BC_INVALID_INPUT, "AI_ENDPOINT_NOT_ALLOWED");
    if(local && r->timeout_ms<=5000)
        return fail(e,BC_CAPABILITY_UNAVAILABLE,"AI_LOCAL_TIME_BUDGET_TOO_SMALL");
    if (!local && (!t->cloud_enabled || !t->exact_source_permission))
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "AI_CLOUD_PROCESSING_DISABLED");
    if (!local && (!t->api_key || !*t->api_key || strlen(t->api_key) > 4096 || strpbrk(t->api_key, "\r\n")))
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "AI_API_KEY_UNAVAILABLE");
    yyjson_mut_doc *d = NULL;
    BcStatus st = bc_ai_build_request(r, &d, e);
    size_t length = 0;
    char *body = st == BC_OK ? yyjson_mut_write(d, 0, &length) : NULL;
    if (st == BC_OK && !body) st = fail(e, BC_OUT_OF_MEMORY, "AI_REQUEST_MEMORY");
    if (st != BC_OK) { yyjson_mut_doc_free(d); return st; }
    (void)pthread_once(&curl_once, initialize_curl);
    char local_digest[65]={0};
    if(local) st=inspect_local_model(t,r,local_digest,e);
    if(st!=BC_OK) { free(body);yyjson_mut_doc_free(d);return st; }
    CURL *curl = curl_easy_init();
    struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
    struct curl_slist *connect_to = NULL;
    if(!local && t->private_cloud_relay)
        connect_to=curl_slist_append(NULL,r->provider==BC_AI_OPENAI?
            "api.openai.com:443:127.0.0.1:14443":"api.anthropic.com:443:127.0.0.1:15443");
    char credential[4160] = {0};
    if (!local) {
        (void)snprintf(credential, sizeof(credential), "Authorization: Bearer %s", t->api_key);
        headers = curl_slist_append(headers, credential);
        if (r->provider == BC_AI_ANTHROPIC) headers = curl_slist_append(headers, "anthropic-version: 2026-10-21");
    }
    Buffer response = {0};
    CURLcode result = CURLE_FAILED_INIT; long http = 0;
    if (curl && headers && (!t->private_cloud_relay || local || connect_to)) {
        (void)curl_easy_setopt(curl, CURLOPT_URL, t->endpoint);
        if(connect_to) (void)curl_easy_setopt(curl,CURLOPT_CONNECT_TO,connect_to);
        (void)curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, local ? "http" : "https");
        (void)curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
        (void)curl_easy_setopt(curl, CURLOPT_PROXY, "");
        (void)curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        (void)curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
        (void)curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, (long)(local?r->timeout_ms-5000u:r->timeout_ms));
        (void)curl_easy_setopt(curl, CURLOPT_POST, 1L);
        (void)curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        (void)curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
        (void)curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)length);
        (void)curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
        (void)curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        result = curl_easy_perform(curl);
        (void)curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http);
    }
    /* Never return provider error text: it may echo input or credentials. A
     * failed external transfer may already be billable and is never retried. */
    if (result != CURLE_OK) st = fail(e, BC_CAPABILITY_UNAVAILABLE, local ? "AI_LOCAL_TRANSPORT_FAILED" : "AI_EXTERNAL_OUTCOME_UNKNOWN");
    else if (http != 200) st = fail(e, BC_CAPABILITY_UNAVAILABLE, http == 401 || http == 403 ? "AI_PROVIDER_AUTH_FAILED" : "AI_PROVIDER_REQUEST_FAILED");
    else st = bc_ai_parse_response(r, response.data, response.length, out, e);
    if(st==BC_OK && local) {
        yyjson_mut_doc *annotated=yyjson_doc_mut_copy(out->doc,NULL);
        yyjson_mut_val *root=annotated?yyjson_mut_doc_get_root(annotated):NULL;
        bool ok=root && str(annotated,root,"preflight_local_model_digest",local_digest);
        size_t encoded_length=0;char *encoded=ok?yyjson_mut_write(annotated,0,&encoded_length):NULL;
        bc_json_free(out);
        st=encoded?bc_json_parse(&bc_system_allocator,encoded,encoded_length,NULL,out,e):
            fail(e,BC_OUT_OF_MEMORY,"AI_RESPONSE_MEMORY");
        free(encoded);yyjson_mut_doc_free(annotated);
    }
    memset(credential, 0, sizeof(credential));
    curl_slist_free_all(connect_to);curl_slist_free_all(headers); if (curl) curl_easy_cleanup(curl);
    free(body); free(response.data); yyjson_mut_doc_free(d);
    return st;
}
