#include "bc/identity.h"
#include "internal.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

struct BcIdentityJwksCache {
    BcAllocator *allocator;
    BcIdentityCacheConfig config;
    char issuer[2049], audience[801], client[801], uri[2049];
    BcIdentityJwksFetch fetch;
    void *fetch_context;
    pthread_mutex_t mutex;
    BcString public_keys;
    int64_t fetched_at, attempted_at;
    bool attempted;
};

BcIdentityCacheConfig bc_identity_cache_config_defaults(void) {
    return (BcIdentityCacheConfig){.identity = bc_identity_config_defaults(), .refresh_seconds = 300,
                                    .max_stale_seconds = 3600,
                                    .unknown_kid_refresh_min_interval_seconds = 10,
                                    .request_timeout_ms = 3000};
}

static bool uri_parts(CURLU *url, char **host, char **port) {
    char *scheme = NULL, *user = NULL, *password = NULL, *query = NULL, *fragment = NULL;
    bool valid = curl_url_get(url, CURLUPART_SCHEME, &scheme, 0) == CURLUE_OK &&
                 scheme && strcmp(scheme, "https") == 0 &&
                 curl_url_get(url, CURLUPART_HOST, host, 0) == CURLUE_OK &&
                 curl_url_get(url, CURLUPART_PORT, port, CURLU_DEFAULT_PORT) == CURLUE_OK;
    if (curl_url_get(url, CURLUPART_USER, &user, 0) == CURLUE_OK ||
        curl_url_get(url, CURLUPART_PASSWORD, &password, 0) == CURLUE_OK ||
        curl_url_get(url, CURLUPART_QUERY, &query, 0) == CURLUE_OK ||
        curl_url_get(url, CURLUPART_FRAGMENT, &fragment, 0) == CURLUE_OK)
        valid = false;
    curl_free(scheme); curl_free(user); curl_free(password); curl_free(query); curl_free(fragment);
    return valid;
}

static bool same_https_origin(const char *issuer, const char *uri) {
    if (!issuer || !uri)
        return false;
    size_t n = 0;
    while (n <= 2048 && uri[n]) ++n;
    if (n < 9 || n > 2048)
        return false;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)uri[i] <= 32 || (unsigned char)uri[i] == 127 || uri[i] == '\\')
            return false;
    CURLU *origin = curl_url(), *endpoint = curl_url();
    char *a_host = NULL, *a_port = NULL, *b_host = NULL, *b_port = NULL;
    bool valid = origin && endpoint &&
                 curl_url_set(origin, CURLUPART_URL, issuer, 0) == CURLUE_OK &&
                 curl_url_set(endpoint, CURLUPART_URL, uri, 0) == CURLUE_OK &&
                 uri_parts(origin, &a_host, &a_port) && uri_parts(endpoint, &b_host, &b_port) &&
                 strcasecmp(a_host, b_host) == 0 && strcmp(a_port, b_port) == 0;
    curl_free(a_host); curl_free(a_port); curl_free(b_host); curl_free(b_port);
    curl_url_cleanup(origin); curl_url_cleanup(endpoint);
    return valid;
}

BcStatus bc_identity_jwks_cache_new(BcAllocator *a, const BcIdentityCacheConfig *c,
                                    BcIdentityJwksFetch fetch, void *context,
                                    BcIdentityJwksCache **out, BcError *e) {
    if (out) *out = NULL;
    if (!out || !a || !c || !bc_identity_configuration_internal(&c->identity) ||
        !same_https_origin(c->identity.issuer, c->jwks_uri) ||
        c->refresh_seconds < 30 || c->refresh_seconds > 3600 || c->max_stale_seconds < c->refresh_seconds ||
        c->max_stale_seconds > 86400 || c->unknown_kid_refresh_min_interval_seconds < 1 ||
        c->unknown_kid_refresh_min_interval_seconds > 60 || c->request_timeout_ms < 100 ||
        c->request_timeout_ms > 10000)
        return bc_error(e, BC_INVALID_INPUT, "AUTH_CACHE_CONFIGURATION", "", "Pinned JWKS cache configuration is invalid");
    BcIdentityJwksCache *cache = bc_alloc(a, sizeof(*cache));
    if (!cache)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JWKS cache allocation failed");
    memset(cache, 0, sizeof(*cache));
    cache->allocator = a;
    cache->config = *c;
    strcpy(cache->issuer, c->identity.issuer);
    strcpy(cache->audience, c->identity.audience);
    strcpy(cache->client, c->identity.spa_client_id);
    strcpy(cache->uri, c->jwks_uri);
    cache->config.identity.issuer = cache->issuer;
    cache->config.identity.audience = cache->audience;
    cache->config.identity.spa_client_id = cache->client;
    cache->config.jwks_uri = cache->uri;
    cache->fetch = fetch ? fetch : bc_identity_jwks_fetch_https;
    cache->fetch_context = context;
    if (pthread_mutex_init(&cache->mutex, NULL)) {
        bc_free(a, cache);
        return bc_error(e, BC_INTERNAL_ERROR, "AUTH_CACHE_MUTEX", "", "JWKS cache synchronization failed");
    }
    *out = cache;
    return BC_OK;
}

void bc_identity_jwks_cache_free(BcIdentityJwksCache *cache) {
    if (!cache) return;
    bc_string_free(&cache->public_keys);
    pthread_mutex_destroy(&cache->mutex);
    bc_free(cache->allocator, cache);
}

static bool clock_valid(const BcIdentityJwksCache *cache, int64_t now) {
    return now >= 0 && (!cache->attempted || now >= cache->attempted_at) &&
           (!cache->public_keys.data || now >= cache->fetched_at);
}

static bool can_attempt(const BcIdentityJwksCache *cache, int64_t now) {
    return !cache->attempted ||
           now - cache->attempted_at >= (int64_t)cache->config.unknown_kid_refresh_min_interval_seconds;
}

static BcStatus refresh_locked(BcIdentityJwksCache *cache, int64_t now, BcError *e) {
    if (!clock_valid(cache, now))
        return bc_error(e, BC_INVALID_INPUT, "AUTH_CACHE_CLOCK", "", "JWKS cache clock is invalid");
    if (!can_attempt(cache, now))
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "AUTH_JWKS_COOLDOWN", "", "JWKS refresh is rate limited");
    cache->attempted = true;
    cache->attempted_at = now;
    BcString fetched = {0};
    BcStatus status = cache->fetch(cache->fetch_context, cache->allocator, cache->uri,
                                    cache->config.request_timeout_ms, cache->config.identity.max_jwks_bytes,
                                    &fetched, e);
    if (status == BC_OK && (!fetched.data || !fetched.allocator || !fetched.len ||
                            fetched.len > cache->config.identity.max_jwks_bytes))
        status = bc_error(e, BC_INVALID_INPUT, "AUTH_JWKS_SIZE", "", "JWKS response is empty or exceeds its limit");
    if (status == BC_OK)
        status = bc_identity_jwks_internal(cache->allocator, &cache->config.identity, fetched.data, fetched.len, e);
    if (status == BC_OK) {
        bc_string_free(&cache->public_keys);
        cache->public_keys = fetched;
        fetched = (BcString){0};
        cache->fetched_at = now;
    }
    bc_string_free(&fetched);
    return status;
}

BcStatus bc_identity_jwks_cache_refresh(BcIdentityJwksCache *cache, int64_t now, BcError *e) {
    if (!cache)
        return bc_error(e, BC_INVALID_INPUT, "AUTH_CACHE_CONFIGURATION", "", "JWKS cache is unavailable");
    if (pthread_mutex_lock(&cache->mutex))
        return bc_error(e, BC_INTERNAL_ERROR, "AUTH_CACHE_MUTEX", "", "JWKS cache synchronization failed");
    BcStatus status = refresh_locked(cache, now, e);
    pthread_mutex_unlock(&cache->mutex);
    return status;
}

bool bc_identity_jwks_cache_ready(BcIdentityJwksCache *cache, int64_t now) {
    if (!cache || pthread_mutex_lock(&cache->mutex))
        return false;
    bool ready = clock_valid(cache, now) && cache->public_keys.data &&
                 now - cache->fetched_at < (int64_t)cache->config.refresh_seconds;
    pthread_mutex_unlock(&cache->mutex);
    return ready;
}

BcStatus bc_identity_verify_cached(BcIdentityJwksCache *cache, BcAllocator *a,
                                    const char *authorization, size_t length, int64_t now,
                                    BcIdentityActor *actor, BcError *e) {
    if (actor) memset(actor, 0, sizeof(*actor));
    if (!cache || !a || !actor)
        return bc_error(e, BC_INVALID_INPUT, "AUTH_CACHE_CONFIGURATION", "", "JWKS cache is unavailable");
    if (pthread_mutex_lock(&cache->mutex))
        return bc_error(e, BC_INTERNAL_ERROR, "AUTH_CACHE_MUTEX", "", "JWKS cache synchronization failed");
    BcStatus status = BC_OK;
    if (!clock_valid(cache, now)) {
        status = bc_error(e, BC_INVALID_INPUT, "AUTH_CACHE_CLOCK", "", "JWKS cache clock is invalid");
        goto done;
    }
    if (!cache->public_keys.data || now - cache->fetched_at >= (int64_t)cache->config.refresh_seconds) {
        if (can_attempt(cache, now)) {
            BcError ignored = {0};
            (void)refresh_locked(cache, now, &ignored);
        }
    }
    if (!cache->public_keys.data || now - cache->fetched_at > (int64_t)cache->config.max_stale_seconds) {
        status = bc_error(e, BC_CAPABILITY_UNAVAILABLE, "AUTH_JWKS_UNAVAILABLE", "", "JWKS cache has no usable current key set");
        goto done;
    }
    BcError verification = {0};
    status = bc_identity_verify_bearer(a, &cache->config.identity, authorization, length,
                                       cache->public_keys.data, cache->public_keys.len, now, actor, &verification);
    if (status != BC_OK && strcmp(verification.code, "AUTH_UNKNOWN_KID") == 0 && can_attempt(cache, now)) {
        BcError ignored = {0};
        if (refresh_locked(cache, now, &ignored) == BC_OK)
            status = bc_identity_verify_bearer(a, &cache->config.identity, authorization, length,
                                               cache->public_keys.data, cache->public_keys.len, now, actor, &verification);
    }
    if (status != BC_OK && e)
        *e = verification;
done:
    pthread_mutex_unlock(&cache->mutex);
    if (status != BC_OK) memset(actor, 0, sizeof(*actor));
    return status;
}

typedef struct {
    BcAllocator *allocator;
    char *data;
    size_t length, capacity, maximum;
    BcStatus failure;
} PublicBody;

static size_t collect_public_bytes(char *data, size_t size, size_t count, void *context) {
    PublicBody *body = context;
    if (size && count > SIZE_MAX / size) { body->failure = BC_RESOURCE_LIMIT; return 0; }
    size_t n = size * count;
    if (n > body->maximum - body->length) { body->failure = BC_RESOURCE_LIMIT; return 0; }
    size_t needed = body->length + n + 1;
    if (needed > body->capacity) {
        size_t capacity = body->capacity ? body->capacity : 4096;
        while (capacity < needed && capacity < body->maximum + 1) {
            capacity = capacity > (body->maximum + 1) / 2 ? body->maximum + 1 : capacity * 2;
        }
        char *grown = bc_resize(body->allocator, body->data, body->capacity, capacity);
        if (!grown) { body->failure = BC_OUT_OF_MEMORY; return 0; }
        body->data = grown;
        body->capacity = capacity;
    }
    if (n) memcpy(body->data + body->length, data, n);
    body->length += n;
    body->data[body->length] = '\0';
    return n;
}

BcStatus bc_identity_jwks_fetch_https(void *context, BcAllocator *a, const char *uri,
                                      unsigned timeout_ms, size_t maximum,
                                      BcString *response, BcError *e) {
    (void)context;
    if (response) *response = (BcString){0};
    if (!a || !response || !uri || timeout_ms < 100 || timeout_ms > 10000 ||
        maximum < 4096 || maximum > 1048576 || !same_https_origin(uri, uri))
        return bc_error(e, BC_INVALID_INPUT, "AUTH_JWKS_TRANSPORT_CONFIGURATION", "", "JWKS HTTPS transport configuration is invalid");
    CURL *curl = curl_easy_init();
    if (!curl)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JWKS transport allocation failed");
    PublicBody body = {.allocator = a, .maximum = maximum};
    struct curl_slist *headers = curl_slist_append(NULL, "Accept: application/json, application/jwk-set+json");
    BcStatus status = BC_OK;
    if (!headers) {
        status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JWKS transport allocation failed");
        goto done;
    }
#define SET(option, value) do { if (curl_easy_setopt(curl, option, value) != CURLE_OK) { \
    status = bc_error(e, BC_INTERNAL_ERROR, "AUTH_JWKS_TRANSPORT_CONFIGURATION", "", "JWKS HTTPS transport could not be configured"); \
    goto done; } } while (0)
    SET(CURLOPT_URL, uri);
    SET(CURLOPT_PROTOCOLS_STR, "https");
    SET(CURLOPT_REDIR_PROTOCOLS_STR, "https");
    SET(CURLOPT_FOLLOWLOCATION, 0L);
    SET(CURLOPT_MAXREDIRS, 0L);
    SET(CURLOPT_PROXY, "");
    SET(CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
    SET(CURLOPT_HTTPAUTH, (long)CURLAUTH_NONE);
    SET(CURLOPT_SSL_VERIFYPEER, 1L);
    SET(CURLOPT_SSL_VERIFYHOST, 2L);
    SET(CURLOPT_TIMEOUT_MS, (long)timeout_ms);
    SET(CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms);
    SET(CURLOPT_NOSIGNAL, 1L);
    SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)maximum);
    SET(CURLOPT_HTTPHEADER, headers);
    SET(CURLOPT_WRITEFUNCTION, collect_public_bytes);
    SET(CURLOPT_WRITEDATA, &body);
    CURLcode result = curl_easy_perform(curl);
    long http_status = 0;
    if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_status) != CURLE_OK ||
        result != CURLE_OK || http_status != 200 || !body.length) {
        status = bc_error(e, body.failure ? body.failure : BC_CAPABILITY_UNAVAILABLE,
                           body.failure == BC_OUT_OF_MEMORY ? "ALLOCATION_FAILED" :
                           body.failure == BC_RESOURCE_LIMIT ? "AUTH_JWKS_SIZE" : "AUTH_JWKS_FETCH_FAILED",
                           "", "Pinned JWKS HTTPS retrieval failed");
        goto done;
    }
    *response = (BcString){body.data, body.length, a};
    body.data = NULL;
done:
    bc_free(a, body.data);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
#undef SET
    return status;
}
