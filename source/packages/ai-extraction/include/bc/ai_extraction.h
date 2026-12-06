#ifndef BC_AI_EXTRACTION_H
#define BC_AI_EXTRACTION_H
#include "bc/json.h"

/* Preparatory inference only. Callers enforce project/source authorization and
 * persist the attempt before invoking a billable provider. No automatic retry. */
typedef enum { BC_AI_OLLAMA, BC_AI_OPENAI, BC_AI_ANTHROPIC } BcAiProvider;
typedef struct {
    BcAiProvider provider;
    const char *model;
    const char *system;
    const char *text;
    const char *png_base64; /* optional bounded PNG, never a URL */
    yyjson_val *output_schema; /* NULL for a dedicated OCR recognition model */
    unsigned max_output_tokens;
    unsigned context_tokens;
    unsigned timeout_ms;
} BcAiRequest;
typedef struct {
    BcAiProvider provider;
    const char *endpoint; /* fixed owner configuration; checked against provider */
    const char *api_key;  /* borrowed, existing, server-only; never returned/logged */
    bool cloud_enabled;
    bool exact_source_permission;
    bool private_cloud_relay; /* fixed loopback TLS passthrough, never arbitrary URLs */
} BcAiTransport;
typedef struct {
    char models[5][201]; /* local, OpenAI, Anthropic, OCR, material matching */
    bool cloud_enabled, ocr_enabled, private_cloud_relay;
    bool key_configured[3];
} BcAiSettings;
void bc_ai_settings(const char *read_only_directory, BcAiSettings *);
bool bc_ai_read_key(BcAiProvider, const char *read_only_directory, char out[4097]);
/* Metadata-only checks: never load a model or contact a cloud provider. */
bool bc_ai_local_available(const char *model);
bool bc_ai_layout_available(void);

const char *bc_ai_provider_name(BcAiProvider);
const char *bc_ai_local_endpoint(const char *model);
bool bc_ai_model_identifier(const char *);
BcStatus bc_ai_local_model_proof(const char *model, yyjson_val *tags, char digest[65], BcError *);
/* Pure protocol functions allow offline tests without keys or network. Caller
 * frees a successful request document/response JSON. */
BcStatus bc_ai_build_request(const BcAiRequest *, yyjson_mut_doc **, BcError *);
BcStatus bc_ai_parse_response(const BcAiRequest *, const char *, size_t, BcJson *, BcError *);
BcStatus bc_ai_infer(const BcAiTransport *, const BcAiRequest *, BcJson *, BcError *);
/* Fixed loopback CPU detector. No provider keys, URL selection or cloud fallback. */
BcStatus bc_ai_detect_tables(const char *png_base64, unsigned timeout_ms, BcJson *, BcError *);
#endif
