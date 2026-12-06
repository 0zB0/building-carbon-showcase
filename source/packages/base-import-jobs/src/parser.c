#include "bc/document_parser.h"
#include "bc/epd_context.h"
#include "ifc_candidates.h"
#include "internal.h"
#include "web_source.h"
#include <libxml/xmlreader.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    const char *workspace;
    const BcBaseImportMetadata *metadata;
    const BcBaseImportSource *source;
    yyjson_mut_doc *doc;
    yyjson_mut_val *evidence;
    size_t count;
} Parser;
static BcStatus evidence(Parser *p, const char *pointer, const char *xpath, const char *text,
                         const char *claim, BcError *e) {
    if (!text || !*text || strlen(text) > 65536 || p->count >= 512)
        return bi_error(e, BC_RESOURCE_LIMIT, "EXTRACTED_EVIDENCE_LIMIT");
    char name[1024], id[37];
    int n = snprintf(name, sizeof(name), "%s:%s", p->source->artifact_id, pointer ? pointer : xpath);
    if (n < 0 || (size_t)n >= sizeof(name))
        return bi_error(e, BC_RESOURCE_LIMIT, "EVIDENCE_LOCATOR_LIMIT");
    BcStatus status = bi_uuid(p->metadata->import_id, name, id, e);
    yyjson_mut_doc *d = bi_doc(p->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *locator = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && locator && bi_string(d, v, "id", id) && bi_string(d, v, "workspace_id", p->workspace) &&
              bi_string(d, v, "created_at", p->metadata->created_at) &&
              bi_string(d, v, "created_by", p->metadata->created_by) &&
              bi_string(d, v, "source_document_id", p->source->artifact_id) &&
              bi_string(d, v, "source_content_hash", p->source->artifact.sha256) &&
              bi_string(d, v, "source_text", text) && bi_string(d, v, "supported_claim", claim);
    if (pointer)
        ok = ok && bi_string(d, locator, "kind", "json") && bi_string(d, locator, "pointer", pointer);
    else {
        yyjson_mut_val *ns = d ? yyjson_mut_obj(d) : NULL;
        ok = ok && ns && bi_string(d, locator, "kind", "xml") && bi_string(d, locator, "xpath", xpath) &&
             bi_string(d, ns, "p", "http://lca.jrc.it/ILCD/Process") &&
             bi_string(d, ns, "c", "http://lca.jrc.it/ILCD/Common") &&
             yyjson_mut_obj_add_val(d, locator, "namespaces", ns);
    }
    ok = ok && yyjson_mut_obj_add_val(d, v, "locator", locator);
    BcJson sealed = {0};
    if (status == BC_OK)
        status = ok ? bi_seal(p->allocator, d, v, "content_hash", "record", &sealed, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(p->schemas, "base", "Evidence", yyjson_doc_get_root(sealed.doc), e);
    if (status == BC_OK &&
        !yyjson_mut_arr_append(p->evidence, yyjson_val_mut_copy(p->doc, yyjson_doc_get_root(sealed.doc))))
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        p->count++;
    bc_json_free(&sealed);
    yyjson_mut_doc_free(d);
    return status;
}
static BcStatus openepd(Parser *p, BcStringView bytes, yyjson_mut_val *issues, BcError *e) {
    BcJson input = {0};
    BcStatus status = bc_json_parse(p->allocator, bytes.data, bytes.len, NULL, &input, e);
    if (status != BC_OK) {
        if (status == BC_OUT_OF_MEMORY)
            return status;
        return bi_issue(p->doc, issues, "OPENEPD_JSON_INVALID", "blocking", "/files",
                        "Source is not strict bounded JSON. No candidate values were produced.",
                        "Provide the original valid openEPD JSON.", e);
    }
    yyjson_val *v = yyjson_doc_get_root(input.doc), *version = yyjson_obj_get(v, "version");
    bool identity = yyjson_is_obj(v) && !strcmp(bi_text(v, "doctype"), "openEPD") && *bi_text(v, "id") &&
                    strlen(bi_text(v, "id")) <= 200 && bc_json_number(version).len &&
                    *bi_text(v, "declaration_url") && yyjson_is_obj(yyjson_obj_get(v, "program_operator"));
    if (!identity)
        status = bi_issue(p->doc, issues, "OPENEPD_IDENTITY_INVALID", "blocking", "/files",
                          "Mandatory openEPD identity fields are missing or have the wrong type. Original "
                          "bytes are preserved.",
                          "Provide a valid openEPD document with doctype, id, version, declaration_url and "
                          "program_operator.",
                          e);
    const char *fields[] = {"id",
                            "doctype",
                            "version",
                            "declaration_url",
                            "program_operator",
                            "name",
                            "product_name",
                            "product_description",
                            "declared_unit",
                            "validity_start",
                            "validity_end",
                            "pcr",
                            "standards",
                            "product_sku",
                            "impacts",
                            "mass_per_declared_unit"};
    for (size_t i = 0; identity && status == BC_OK && i < sizeof(fields) / sizeof(fields[0]); i++) {
        yyjson_val *value = yyjson_obj_get(v, fields[i]);
        if (!value)
            continue;
        char pointer[128], claim[200];
        (void)snprintf(pointer, sizeof(pointer), "/%s", fields[i]);
        (void)snprintf(claim, sizeof(claim), "Original openEPD field %s; unreviewed source content.",
                       fields[i]);
        BcString raw = {0};
        /* A serialized JSON value also preserves embedded U+0000 and the
         * distinction between an empty string, null and numeric zero. */
        status = bi_bytes(p->allocator, value, 65536, &raw, e);
        const char *source = raw.data;
        if (status == BC_RESOURCE_LIMIT) {
            status =
                bi_issue(p->doc, issues, "OPENEPD_FIELD_NOT_EXTRACTED", "warning", pointer,
                         "Field exceeds the local Evidence extraction bound; complete original bytes remain "
                         "available.",
                         "Review this field in the original source and author bounded Evidence manually.", e);
        } else if (status == BC_OK && source && *source) {
            if (strlen(source) > 65536)
                status = bi_issue(p->doc, issues, "OPENEPD_FIELD_NOT_EXTRACTED", "warning", pointer,
                                  "Field exceeds the local Evidence extraction bound; complete original "
                                  "bytes remain available.",
                                  "Review the source and author bounded Evidence manually.", e);
            else
                status = evidence(p, pointer, NULL, source, claim, e);
        }
        bc_string_free(&raw);
    }
    if (status == BC_OK && identity)
        status = bi_issue(p->doc, issues, "STRUCTURED_EPD_MANUAL_NORMALIZATION_REQUIRED", "warning", "/files",
                          "The parser preserved original openEPD fields and exact JSON locators. It did not "
                          "infer method, module registry, declared basis, product representativeness, or "
                          "approved impact factors. Unknown extensions remain in the original bytes.",
                          "Review the extracted Evidence, then author explicit Product, Declaration and "
                          "Impact candidates in the manual catalog and review their exact revisions.",
                          e);
    bc_json_free(&input);
    return status;
}
static bool contains(BcStringView bytes, const char *needle) {
    size_t n = strlen(needle);
    if (n > bytes.len)
        return false;
    for (size_t i = 0; i <= bytes.len - n; i++)
        if (!memcmp(bytes.data + i, needle, n))
            return true;
    return false;
}
static bool xml_equal(const xmlChar *a, const char *b) {
    return a && !xmlStrcmp(a, (const xmlChar *)b);
}
static BcStatus ilcd(Parser *p, BcStringView bytes, yyjson_mut_val *issues, BcError *e) {
    if (memchr(bytes.data, 0, bytes.len) || contains(bytes, "<!DOCTYPE") || contains(bytes, "<!ENTITY"))
        return bi_issue(p->doc, issues, "XML_DTD_ENTITY_FORBIDDEN", "blocking", "/files",
                        "ILCD source contains a forbidden DTD, entity declaration or NUL. External "
                        "references are never fetched by this adapter.",
                        "Upload bounded UTF-8 XML without DTD or entity declarations.", e);
    xmlTextReaderPtr r = xmlReaderForMemory(bytes.data, (int)bytes.len, NULL, "UTF-8",
                                            XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!r)
        return bi_error(e, BC_OUT_OF_MEMORY, "XML_READER_UNAVAILABLE");
    BcStatus status = BC_OK;
    int read = 0;
    size_t nodes = 0;
    bool root = false, uuid = false, version = false;
    char path[65][80] = {{0}};
    unsigned positions[65] = {0};
    char wanted[1024] = {0};
    int wanted_depth = -1;
    char value[65537] = {0};
    size_t used = 0;
    bool wanted_uuid = false;
    while (status == BC_OK && (read = xmlTextReaderRead(r)) == 1) {
        int depth = xmlTextReaderDepth(r), type = xmlTextReaderNodeType(r);
        if (depth < 0 || depth > 64 || ++nodes > 100000 || xmlTextReaderAttributeCount(r) > 64) {
            status = bi_issue(p->doc, issues, "ILCD_XML_LIMIT", "blocking", "/files",
                              "ILCD XML exceeds the bounded depth, node or attribute policy.",
                              "Split the source into smaller valid datasets.", e);
            break;
        }
        if (type == XML_READER_TYPE_DOCUMENT_TYPE || type == XML_READER_TYPE_ENTITY_REFERENCE ||
            type == XML_READER_TYPE_ENTITY) {
            status = bi_issue(p->doc, issues, "XML_DTD_ENTITY_FORBIDDEN", "blocking", "/files",
                              "DTD and entity nodes are forbidden.",
                              "Upload XML without DTD or entity declarations.", e);
            break;
        }
        const xmlChar *name = xmlTextReaderConstLocalName(r), *uri = xmlTextReaderConstNamespaceUri(r);
        if (type == XML_READER_TYPE_ELEMENT) {
            positions[depth]++;
            if (depth < 64)
                positions[depth + 1] = 0;
            const char *prefix = xml_equal(uri, "http://lca.jrc.it/ILCD/Process")  ? "p"
                                 : xml_equal(uri, "http://lca.jrc.it/ILCD/Common") ? "c"
                                                                                   : NULL;
            if (!name || xmlStrlen(name) > 70) {
                status = bi_error(e, BC_RESOURCE_LIMIT, "XML_NAME_LIMIT");
                break;
            }
            if (!depth) {
                root = prefix && !strcmp(prefix, "p") && xml_equal(name, "processDataSet");
                xmlChar *attribute = xmlTextReaderGetAttribute(r, (const xmlChar *)"version");
                version = attribute && *attribute;
                xmlFree(attribute);
            }
            (void)snprintf(path[depth], sizeof(path[depth]), "%s:%s", prefix ? prefix : "x",
                           name ? (const char *)name : "");
            bool identity_path = depth >= 2 && !strcmp(path[0], "p:processDataSet") &&
                                 !strcmp(path[1], "p:processInformation") &&
                                 !strcmp(path[2], "p:dataSetInformation");
            bool selected = prefix && identity_path &&
                            ((depth == 3 && xml_equal(name, "UUID") && !strcmp(prefix, "c")) ||
                             (depth == 4 && xml_equal(name, "baseName") && !strcmp(path[3], "p:name")) ||
                             (depth == 3 && xml_equal(name, "generalComment")));
            if (selected) {
                size_t n = 0;
                wanted[0] = 0;
                for (int j = 0; j <= depth; j++) {
                    /* position() counts all element children; the self test
                     * binds that exact child to its authoritative namespace.
                     * Repeated multilingual fields retain distinct locators. */
                    int size =
                        snprintf(wanted + n, sizeof(wanted) - n, "/*[%u][self::%s]", positions[j], path[j]);
                    if (size < 0 || (size_t)size >= sizeof(wanted) - n) {
                        status = bi_error(e, BC_RESOURCE_LIMIT, "XML_LOCATOR_LIMIT");
                        break;
                    }
                    n += (size_t)size;
                }
                wanted_depth = depth;
                wanted_uuid = depth == 3 && xml_equal(name, "UUID");
                used = 0;
                value[0] = 0;
            }
        } else if ((type == XML_READER_TYPE_TEXT || type == XML_READER_TYPE_CDATA ||
                    type == XML_READER_TYPE_SIGNIFICANT_WHITESPACE) &&
                   wanted_depth >= 0) {
            const xmlChar *s = xmlTextReaderConstValue(r);
            size_t n = s ? (size_t)xmlStrlen(s) : 0;
            if (n > sizeof(value) - 1 - used) {
                status = bi_error(e, BC_RESOURCE_LIMIT, "EXTRACTED_EVIDENCE_LIMIT");
                break;
            }
            memcpy(value + used, s, n);
            used += n;
            value[used] = 0;
        } else if (type == XML_READER_TYPE_END_ELEMENT && depth == wanted_depth) {
            if (used) {
                if (wanted_uuid)
                    uuid = bi_id(value);
                status = evidence(p, NULL, wanted, value,
                                  "Original ILCD metadata field; unreviewed source content.", e);
            }
            wanted_depth = -1;
        }
    }
    xmlFreeTextReader(r);
    if (status == BC_OK && (read < 0 || !root || !uuid || !version))
        status =
            bi_issue(p->doc, issues, "ILCD_IDENTITY_INVALID", "blocking", "/files",
                     "Source lacks a well-formed ILCD Process namespace, format version or exact process "
                     "UUID. No impacts were normalized.",
                     "Provide valid ILCD+EPD XML, with its process UUID and exact referenced datasets.", e);
    if (status == BC_OK && root && uuid && version)
        status = bi_issue(
            p->doc, issues, "ILCD_REFERENCE_RESOLUTION_REQUIRED", "warning", "/files",
            "Original XML and extracted metadata are preserved. Referenced flows, units, LCIA methods, "
            "module values and dataset versions have not been resolved; no numeric impacts were inferred.",
            "Resolve exact UUID/version references and author reviewed catalog candidates before calculation "
            "use.",
            e);
    return status;
}
static BcStatus native_evidence(Parser *p, yyjson_val *root, yyjson_val *row, bool pdf, BcError *e) {
    if (p->count >= 512)
        return bi_error(e, BC_RESOURCE_LIMIT, "EXTRACTED_EVIDENCE_LIMIT");
    yyjson_mut_doc *d = bi_doc(p->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *locator = d ? yyjson_mut_obj(d) : NULL;
    BcString key = {0};
    BcStatus status = BC_OK;
    const char *source_text = bi_text(row, pdf ? "text" : "source_step");
    bool ok = v && locator;
    if (pdf) {
        static const char *fields[] = {"page_index",       "page_width", "page_height", "coordinate_origin",
                                       "rotation_degrees", "box_type",   "rectangles"};
        ok = ok && bi_string(d, locator, "kind", "pdf");
        for (size_t i = 0; ok && i < sizeof(fields) / sizeof(fields[0]); i++)
            ok = bi_copy(d, locator, fields[i], yyjson_obj_get(row, fields[i]));
        if (ok)
            status = bi_bytes(p->allocator, yyjson_obj_get(row, "page_index"), 128, &key, e);
    } else {
        yyjson_mut_val *pin = d ? yyjson_mut_obj(d) : NULL, *details = d ? yyjson_val_mut_copy(d, row) : NULL;
        if (details)
            (void)yyjson_mut_obj_remove_key(details, "source_step");
        ok = ok && pin && details && bi_string(d, pin, "kind", "native-ifcopenshell-step-v1") &&
             bi_copy(d, pin, "adapter", yyjson_obj_get(root, "adapter")) &&
             (!yyjson_obj_get(root, "container") ||
              bi_copy(d, pin, "container", yyjson_obj_get(root, "container"))) &&
             yyjson_mut_obj_add_val(d, pin, "locator", details);
        BcJson frozen = {0};
        if (ok)
            status = bi_freeze(p->allocator, d, pin, 65536, &frozen, e);
        if (status == BC_OK && ok)
            status = bc_canonical_encode(p->allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(frozen.doc),
                                         "plain", &key, e);
        bc_json_free(&frozen);
        ok = ok && bi_string(d, locator, "kind", "manual") &&
             bi_string(d, locator, "reason", key.data ? key.data : "") &&
             bi_string(d, locator, "author", p->metadata->created_by);
    }
    char name[128], id[37] = {0}, key_hash[65] = {0}, claim[2048];
    if (status == BC_OK && ok)
        status = bc_sha256(key.data, key.len, key_hash, e);
    if (status == BC_OK && ok) {
        int n = snprintf(name, sizeof(name), "%s:%s", p->source->artifact_id, key_hash);
        if (n < 0 || (size_t)n >= sizeof(name))
            status = bi_error(e, BC_RESOURCE_LIMIT, "EVIDENCE_LOCATOR_LIMIT");
        else
            status = bi_uuid(p->metadata->import_id, name, id, e);
    }
    yyjson_val *adapter = yyjson_obj_get(root, "adapter");
    BcString ocr = {0};
    if (status == BC_OK && pdf && yyjson_obj_get(row, "ocr"))
        status = bc_canonical_encode(p->allocator, BC_CANONICAL_JSON, yyjson_obj_get(row, "ocr"), "plain",
                                     &ocr, e);
    if (status == BC_OK && ocr.len > 1024)
        status = bi_error(e, BC_RESOURCE_LIMIT, "OCR_PROVENANCE_LIMIT");
    int written = snprintf(
        claim, sizeof(claim),
        "%s %s helper SHA-256 %s extracted this original %s. Unreviewed source content; "
        "no accepted quantity, unit normalization, module, method or impact factor is asserted.%s%.*s",
        bi_text(adapter, "name"), bi_text(adapter, "version"), bi_text(adapter, "binary_sha256"),
        pdf ? (ocr.data ? "locally recognized OCR page text" : "PDF page text in native order")
            : "IFC STEP record",
        ocr.data ? " OCR provenance (engine confidence is not reviewed accuracy): " : "", (int)ocr.len,
        ocr.data ? ocr.data : "");
    if (status == BC_OK && (written < 0 || (size_t)written >= sizeof(claim)))
        status = bi_error(e, BC_RESOURCE_LIMIT, "OCR_PROVENANCE_LIMIT");
    ok = status == BC_OK && ok && bi_string(d, v, "id", id) &&
         bi_string(d, v, "workspace_id", p->workspace) &&
         bi_string(d, v, "created_at", p->metadata->created_at) &&
         bi_string(d, v, "created_by", p->metadata->created_by) &&
         bi_string(d, v, "source_document_id", p->source->artifact_id) &&
         bi_string(d, v, "source_content_hash", p->source->artifact.sha256) &&
         bi_string(d, v, "source_text", source_text) && bi_string(d, v, "supported_claim", claim) &&
         yyjson_mut_obj_add_val(d, v, "locator", locator);
    BcJson sealed = {0};
    if (status == BC_OK)
        status = ok ? bi_seal(p->allocator, d, v, "content_hash", "record", &sealed, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(p->schemas, "base", "Evidence", yyjson_doc_get_root(sealed.doc), e);
    if (status == BC_OK &&
        !yyjson_mut_arr_append(p->evidence, yyjson_val_mut_copy(p->doc, yyjson_doc_get_root(sealed.doc))))
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        p->count++;
    bc_json_free(&sealed);
    bc_string_free(&ocr);
    bc_string_free(&key);
    yyjson_mut_doc_free(d);
    return status;
}
static BcStatus native(Parser *p, const char *kind, BcStringView bytes,
                       const BcBaseImportParserOptions *options, yyjson_mut_val *issues, BcError *e) {
    bool pdf = !strcmp(kind, "epd_pdf");
    BcDocumentParserConfig config = {options->document_parser_spool_root};
    BcDocumentLimits limits = bc_document_limits_default();
    limits.max_records = 512;
    limits.stop = options->stop;
    BcJson extraction = {0};
    BcStatus status = bc_document_extract(p->allocator, &config, pdf ? BC_DOCUMENT_PDF : BC_DOCUMENT_IFC,
                                          bytes, p->source->artifact.sha256, &limits, &extraction, e);
    if (status != BC_OK && e &&
        (!strcmp(e->code, "DOCUMENT_SOURCE_INVALID") || !strcmp(e->code, "DOCUMENT_CHILD_LIMIT"))) {
        bool limited = status == BC_RESOURCE_LIMIT;
        *e = (BcError){0};
        return bi_issue(
            p->doc, issues,
            limited ? "NATIVE_DOCUMENT_EXTRACTION_LIMIT"
            : pdf   ? "PDF_NATIVE_SOURCE_INVALID"
                    : "IFC_NATIVE_SOURCE_INVALID",
            "blocking", "/files",
            limited ? "Native extraction exceeded the bounded page, record, text, time or memory policy. "
                      "No partial candidate records were published; the original file is preserved."
                    : "The pinned native parser rejected this source or its permissions/schema. "
                      "No candidate values were inferred; the original bytes are preserved.",
            "Provide a smaller supported source or inspect the original and author explicit reviewed "
            "candidates.",
            e);
    }
    yyjson_val *root = yyjson_doc_get_root(extraction.doc);
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_obj_get(root, "records"));
    yyjson_val *row;
    while (status == BC_OK && (row = yyjson_arr_iter_next(&it)))
        status = native_evidence(p, root, row, pdf, e);
    if (status == BC_OK && !pdf && options->ifc_support_context)
        status = bi_ifc_candidates(p->allocator, p->schemas, p->workspace, p->metadata, p->source,
                                   bytes, options->ifc_model_slot_id, options->ifc_support_context, root, p->doc,
                                   yyjson_mut_doc_get_root(p->doc), issues, e);
    else if (status == BC_OK && !pdf)
        status =
            bi_issue(p->doc, issues, "IFC_CORE_CONTEXT_REQUIRED", "warning", "/files",
                     "Exact source Evidence was extracted, but no pinned project SupportContext was "
                     "supplied. No registry units, application requirements or core quantities are guessed.",
                     "Publish project application requirements and a fresh support context, then import "
                     "against that exact project revision.",
                     e);
    it = yyjson_arr_iter_with(yyjson_obj_get(root, "issues"));
    while (status == BC_OK && (row = yyjson_arr_iter_next(&it)))
        status = bi_issue(p->doc, issues, bi_text(row, "code"), bi_text(row, "severity"), "/files",
                          bi_text(row, "message"),
                          "Inspect exact source locators, then author and review immutable domain candidates "
                          "before calculation use.",
                          e);
    bc_json_free(&extraction);
    return status;
}
BcStatus bc_base_import_parse_source_ex(BcAllocator *a, BcSchemaRegistry *schemas, const char *kind,
                                        const char *workspace, const BcBaseImportMetadata *m,
                                        const BcBaseImportSource *source, BcStringView bytes,
                                        const BcBaseImportParserOptions *options, BcJson *records,
                                        BcJson *issues, BcError *e) {
    if (records)
        *records = (BcJson){0};
    if (issues)
        *issues = (BcJson){0};
    if (!a || !schemas || !kind || !bi_id(workspace) || !m || !bi_id(m->import_id) || !m->created_at ||
        !m->created_by || !source || !bi_id(source->artifact_id) || !records || !issues || !bytes.data ||
        !bytes.len || bytes.len > BC_BASE_IMPORT_SOURCE_BYTES)
        return bi_error(e, BC_INVALID_INPUT, "SOURCE_PARSE_ARGUMENT");
    char hash[65];
    BcStatus status = bc_sha256(bytes.data, bytes.len, hash, e);
    if (status == BC_OK &&
        (bytes.len != source->artifact.byte_length || strcmp(hash, source->artifact.sha256)))
        status = bi_error(e, BC_INVALID_INPUT, "SOURCE_HASH_MISMATCH");
    if (status == BC_OK && options && options->epd_normalization_context &&
        (!strcmp(kind, "openepd") || !strcmp(kind, "ilcd_epd")))
        return bc_epd_context_parse(a, schemas, workspace, m, source, bytes,
                                    options->epd_normalization_context, records, issues, e);
    yyjson_mut_doc *d = bi_doc(a);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *list = d ? yyjson_mut_arr(d) : NULL,
                   *ev = d ? yyjson_mut_arr(d) : NULL;
    const char *empty[] = {"products", "declarations", "impacts"};
    bool ok = v && list && ev && yyjson_mut_obj_add_val(d, v, "evidence", ev);
    for (size_t i = 0; ok && i < 3; i++)
        ok = yyjson_mut_obj_add_val(d, v, empty[i], yyjson_mut_arr(d));
    if (ok)
        yyjson_mut_doc_set_root(d, v);
    if (status == BC_OK && !ok)
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    Parser p = {a, schemas, workspace, m, source, d, ev, 0};
    if (status == BC_OK) {
        if ((!strcmp(kind, "epd_pdf") || !strcmp(kind, "ifc")) && options &&
            options->document_parser_spool_root && *options->document_parser_spool_root)
            status = native(&p, kind, bytes, options, list, e);
        else if (!strcmp(kind, "web"))
            status = bi_web_parse(a, schemas, workspace, m, source, bytes,
                                    options ? options->source_retrieval : NULL, d, ev, list, e);
        else if (!strcmp(kind, "openepd"))
            status = openepd(&p, bytes, list, e);
        else if (!strcmp(kind, "ilcd_epd"))
            status = ilcd(&p, bytes, list, e);
        else if (!strcmp(kind, "epd_pdf")) {
            bool pdf = bytes.len >= 8 && !memcmp(bytes.data, "%PDF-", 5);
            status =
                bi_issue(d, list, pdf ? "PDF_MANUAL_REVIEW_REQUIRED" : "PDF_SIGNATURE_INVALID",
                         pdf ? "warning" : "blocking", "/files",
                         pdf ? "The original PDF is preserved. No PDF page geometry, extracted text, OCR or "
                               "impact factor has been asserted by this source-preservation adapter."
                             : "Source bytes do not begin with the PDF file signature.",
                         pdf ? "Open the source, author exact Evidence and catalog candidates, then review "
                               "their immutable revisions."
                             : "Upload the actual PDF bytes.",
                         e);
        } else if (!strcmp(kind, "ifc"))
            status = bi_issue(
                d, list, "IFC_NATIVE_ADAPTER_UNAVAILABLE", "blocking", "/files",
                "Original IFC bytes are preserved, but an authoritative native geometry/unit/georeferencing "
                "adapter is not linked. No ModelRevision, quantities or geometry were fabricated.",
                "Use the native IFC adapter when available, or import an explicit QI0.2 inventory.", e);
        else
            status = bi_error(e, BC_INVALID_INPUT,
                              !strcmp(kind, "quantity_csv") ? "USE_QUANTITY_IMPORT_0_2"
                                                            : "IMPORT_KIND_UNSUPPORTED");
    }
    if (status == BC_OK)
        status = bi_freeze(a, d, v, BC_BASE_IMPORT_SOURCE_BYTES, records, e);
    if (status == BC_OK)
        status = bi_freeze(a, d, list, BC_BASE_IMPORT_RECORD_BYTES, issues, e);
    if (status != BC_OK) {
        bc_json_free(records);
        bc_json_free(issues);
    }
    yyjson_mut_doc_free(d);
    return status;
}
BcStatus bc_base_import_parse_source(BcAllocator *a, BcSchemaRegistry *schemas, const char *kind,
                                     const char *workspace, const BcBaseImportMetadata *m,
                                     const BcBaseImportSource *source, BcStringView bytes, BcJson *records,
                                     BcJson *issues, BcError *e) {
    return bc_base_import_parse_source_ex(a, schemas, kind, workspace, m, source, bytes, NULL, records,
                                          issues, e);
}
