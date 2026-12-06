#include "web_source.h"
#include <libxml/HTMLparser.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define WEB_TEXT_MAX (2u * 1024u * 1024u)
#define WEB_CHUNK_MAX 32768u
typedef struct {
    BcAllocator *allocator;
    char *text;
    size_t used, capacity, depth, skipped_at, nodes;
    BcStatus status;
    BcError *error;
    htmlParserCtxtPtr context;
    bool recovered;
} WebText;
static BcStatus problem(WebText *s, BcStatus status, const char *code) {
    if (s->status == BC_OK)
        s->status = bi_error(s->error, status, code);
    if (s->context)
        xmlStopParser((xmlParserCtxtPtr)s->context);
    return s->status;
}
static void append(WebText *s, const char *text, size_t length) {
    if (s->status != BC_OK || s->skipped_at)
        return;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        bool space = c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f';
        if (space && (!s->used || s->text[s->used - 1] == ' '))
            continue;
        if (s->used >= WEB_TEXT_MAX) {
            (void)problem(s, BC_RESOURCE_LIMIT, "WEB_STATIC_TEXT_LIMIT");
            return;
        }
        if (s->used + 1 >= s->capacity) {
            size_t capacity = s->capacity ? s->capacity * 2 : 4096;
            if (capacity > WEB_TEXT_MAX + 1)
                capacity = WEB_TEXT_MAX + 1;
            char *next = bc_resize(s->allocator, s->text, s->capacity, capacity);
            if (!next) {
                (void)problem(s, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
                return;
            }
            s->text = next;
            s->capacity = capacity;
        }
        s->text[s->used++] = space ? ' ' : (char)c;
        s->text[s->used] = 0;
    }
}
static bool block(const xmlChar *name) {
    const char *names[] = {"address", "article", "aside",    "blockquote", "br",     "dd",     "div",
                           "dl",      "dt",      "fieldset", "figcaption", "figure", "footer", "form",
                           "h1",      "h2",      "h3",       "h4",         "h5",     "h6",     "header",
                           "hr",      "li",      "main",     "nav",        "ol",     "p",      "pre",
                           "section", "table",   "td",       "th",         "tr",     "ul"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (!xmlStrcasecmp(name, (const xmlChar *)names[i]))
            return true;
    return false;
}
static void start(void *context, const xmlChar *name, const xmlChar **attributes) {
    (void)attributes;
    WebText *s = context;
    if (s->status != BC_OK)
        return;
    if (++s->nodes > 200000 || ++s->depth > 256) {
        (void)problem(s, BC_RESOURCE_LIMIT, "WEB_STATIC_STRUCTURE_LIMIT");
        return;
    }
    const char *excluded[] = {"head",   "script", "style", "template", "noscript",
                              "iframe", "object", "embed", "svg",      "math"};
    for (size_t i = 0; !s->skipped_at && i < sizeof(excluded) / sizeof(excluded[0]); ++i)
        if (!xmlStrcasecmp(name, (const xmlChar *)excluded[i]))
            s->skipped_at = s->depth;
    if (block(name))
        append(s, " ", 1);
}
static void end(void *context, const xmlChar *name) {
    WebText *s = context;
    if (s->skipped_at == s->depth)
        s->skipped_at = 0;
    if (s->depth)
        --s->depth;
    if (block(name))
        append(s, " ", 1);
}
static void characters(void *context, const xmlChar *text, int length) {
    WebText *s = context;
    if (length > 0)
        append(s, (const char *)text, (size_t)length);
}
static void recover(void *context, const char *format, ...) {
    (void)format;
    ((WebText *)context)->recovered = true;
}
static bool utf8(BcStringView bytes) {
    for (size_t i = 0; i < bytes.len;) {
        unsigned char first = (unsigned char)bytes.data[i++];
        if (first < 128) {
            if (!first || (first < 32 && first != '\r' && first != '\n' && first != '\t' && first != '\f'))
                return false;
            continue;
        }
        unsigned remaining = first >= 0xc2 && first <= 0xdf   ? 1u
                             : first >= 0xe0 && first <= 0xef ? 2u
                             : first >= 0xf0 && first <= 0xf4 ? 3u
                                                              : 0;
        if (!remaining || bytes.len - i < remaining)
            return false;
        unsigned char second = (unsigned char)bytes.data[i];
        if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
            (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90))
            return false;
        for (unsigned n = 0; n < remaining; ++n)
            if (((unsigned char)bytes.data[i++] & 0xc0) != 0x80)
                return false;
    }
    return true;
}
static bool supported_charset(const char *type) {
    const char *p = type;
    while (*p) {
        if (!strncasecmp(p, "charset", 7)) {
            p += 7;
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p++ != '=')
                return false;
            while (*p == ' ' || *p == '\t' || *p == '\"' || *p == '\'')
                ++p;
            const char *begin = p;
            while (*p && *p != ';' && *p != ' ' && *p != '\t' && *p != '\"' && *p != '\'')
                ++p;
            size_t n = (size_t)(p - begin);
            return (n == 5 && !strncasecmp(begin, "utf-8", n)) ||
                   (n == 8 && !strncasecmp(begin, "us-ascii", n));
        }
        ++p;
    }
    return true;
}
static BcStatus evidence(BcAllocator *a, BcSchemaRegistry *schemas, const char *workspace,
                         const BcBaseImportMetadata *m, const BcBaseImportSource *source,
                         yyjson_val *retrieval, yyjson_mut_doc *target, yyjson_mut_val *array,
                         const char *text, size_t length, size_t ordinal, BcError *e) {
    char key[128], id[37];
    (void)snprintf(key, sizeof(key), "%s:static-web-text-v1:%zu", source->artifact_id, ordinal);
    BcStatus st = bi_uuid(m->import_id, key, id, e);
    yyjson_mut_doc *d = bi_doc(a);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *locator = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && locator && bi_string(d, v, "id", id) && bi_string(d, v, "workspace_id", workspace) &&
              bi_string(d, v, "created_at", m->created_at) && bi_string(d, v, "created_by", m->created_by) &&
              bi_string(d, v, "source_document_id", source->artifact_id) &&
              bi_string(d, v, "source_content_hash", source->artifact.sha256) &&
              yyjson_mut_obj_add_strncpy(d, v, "source_text", text, length) &&
              bi_string(d, v, "supported_claim",
                        "Static web text extraction v1; unreviewed UTF-8 source quotation. Whitespace is "
                        "normalized; no browser CSS, JavaScript or linked resources were evaluated. No "
                        "quantitative factor or product claim is accepted.") &&
              bi_string(d, locator, "kind", "web_excerpt") &&
              bi_string(d, locator, "url", bi_text(retrieval, "final_url")) &&
              bi_string(d, locator, "retrieved_at", bi_text(retrieval, "retrieved_at")) &&
              yyjson_mut_obj_add_val(d, v, "locator", locator);
    BcJson record = {0};
    if (st == BC_OK)
        st = ok ? bi_seal(a, d, v, "content_hash", "record", &record, e)
                : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "base", "Evidence", yyjson_doc_get_root(record.doc), e);
    if (st == BC_OK &&
        !yyjson_mut_arr_append(array, yyjson_val_mut_copy(target, yyjson_doc_get_root(record.doc))))
        st = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    bc_json_free(&record);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bi_web_parse(BcAllocator *a, BcSchemaRegistry *schemas, const char *workspace,
                      const BcBaseImportMetadata *m, const BcBaseImportSource *source, BcStringView bytes,
                      yyjson_val *retrieval, yyjson_mut_doc *d, yyjson_mut_val *ev, yyjson_mut_val *issues,
                      BcError *e) {
    if (!retrieval)
        return bi_issue(d, issues, "WEB_RETRIEVAL_PROVENANCE_REQUIRED", "blocking", "/files",
                        "Original bytes are retained, but no immutable URL/time retrieval receipt exists for "
                        "this source.",
                        "Use a public URL import, or create exact manual source Evidence.", e);
    BcStatus st = bc_schema_validate(schemas, "source_rt", "Metadata", retrieval, e);
    if (st == BC_OK && strcmp(bi_text(retrieval, "sha256"), source->artifact.sha256))
        st = bi_error(e, BC_STORAGE_FAILURE, "WEB_RETRIEVAL_SOURCE_MISMATCH");
    if (st != BC_OK)
        return st;
    bool plain = !strcasecmp(source->media_type, "text/plain");
    if (!plain && strcasecmp(source->media_type, "text/html") &&
        strcasecmp(source->media_type, "application/xhtml+xml"))
        return bi_issue(d, issues, "WEB_MEDIA_TYPE_UNSUPPORTED", "blocking", "/files",
                        "Static web extraction accepts only HTML, XHTML or plain text. The complete original "
                        "remains available.",
                        "Choose the matching PDF, openEPD or ILCD import for another source type.", e);
    if (!utf8(bytes) || !supported_charset(bi_text(retrieval, "content_type")))
        return bi_issue(d, issues, "WEB_CHARSET_UNSUPPORTED", "blocking", "/files",
                        "The source is not supported strict UTF-8/ASCII; original bytes are preserved "
                        "without guessed decoding.",
                        "Use a UTF-8 source or author exact Evidence against the original document.", e);
    WebText extracted = {.allocator = a, .error = e};
    if (plain)
        append(&extracted, bytes.data, bytes.len);
    else {
        htmlSAXHandler sax = {0};
        sax.startElement = start;
        sax.endElement = end;
        sax.characters = characters;
        sax.cdataBlock = characters;
        sax.warning = recover;
        sax.error = recover;
        sax.fatalError = recover;
        extracted.context = htmlCreatePushParserCtxt(&sax, &extracted, NULL, 0, NULL, XML_CHAR_ENCODING_UTF8);
        if (!extracted.context)
            extracted.status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        else {
            (void)htmlCtxtUseOptions(extracted.context, HTML_PARSE_NONET | HTML_PARSE_NOERROR |
                                                            HTML_PARSE_NOWARNING | HTML_PARSE_NODEFDTD |
                                                            HTML_PARSE_COMPACT);
            int code = htmlParseChunk(extracted.context, bytes.data, (int)bytes.len, 1);
            extracted.recovered = extracted.recovered || code != 0;
            htmlFreeParserCtxt(extracted.context);
            extracted.context = NULL;
        }
    }
    st = extracted.status;
    while (extracted.used && extracted.text[extracted.used - 1] == ' ')
        --extracted.used;
    if (st == BC_OK && !extracted.used)
        st = bi_issue(
            d, issues, "WEB_STATIC_TEXT_EMPTY", "blocking", "/files",
            "No static text was extracted. JavaScript and linked resources were not executed or fetched.",
            "Use an original technical document or author source Evidence manually.", e);
    size_t ordinal = 0;
    for (size_t offset = 0; st == BC_OK && offset < extracted.used;) {
        size_t end_offset = extracted.used - offset > WEB_CHUNK_MAX ? offset + WEB_CHUNK_MAX : extracted.used;
        while (end_offset < extracted.used && ((unsigned char)extracted.text[end_offset] & 0xc0) == 0x80)
            --end_offset;
        st = evidence(a, schemas, workspace, m, source, retrieval, d, ev, extracted.text + offset,
                      end_offset - offset, ordinal++, e);
        offset = end_offset;
    }
    if (st == BC_OK && ordinal)
        st = bi_issue(d, issues,
                      extracted.recovered ? "WEB_RECOVERED_STATIC_TEXT" : "WEB_STATIC_TEXT_REVIEW_REQUIRED",
                      "warning", "/files",
                      "Original static text quotations and URL/time/SHA provenance were retained. No "
                      "product, declaration, numerical factor, programme status or source redistribution "
                      "permission was inferred.",
                      "Review each exact source quotation, then explicitly author and separately review "
                      "catalog candidates before numerical use.",
                      e);
    bc_free(a, extracted.text);
    return st;
}
