#ifndef BC_IDENTITY_H
#define BC_IDENTITY_H

#include "bc/error.h"
#include "bc/memory.h"
#include <stdint.h>

enum { BC_IDENTITY_RS256 = 1u, BC_IDENTITY_ES256 = 2u };

typedef struct {
    const char *issuer;
    const char *audience;
    const char *spa_client_id;
    unsigned allowed_algorithms;
    unsigned clock_skew_seconds;
    unsigned max_token_lifetime_seconds;
    size_t max_authorization_bytes;
    size_t max_jwks_bytes;
    size_t max_jwks_keys;
} BcIdentityConfig;

typedef struct {
    char issuer[2049];
    /* server-0.1 permits 200 Unicode code points, at most 800 UTF-8 bytes. */
    char subject[801];
    int64_t issued_at;
    int64_t expires_at;
} BcIdentityActor;

/* Set the three borrowed exact identity strings before use. A zero/partial
 * configuration does not authenticate. Config/JWKS ownership stays with caller. */
BcIdentityConfig bc_identity_config_defaults(void);

/* Only this entry point authenticates an actor. Authorization is the complete
 * HTTP header value (no cookie/query fallback). Output is zero on every failure.
 * JWKS bytes must come from the caller's pinned issuer/JWKS cache: this function
 * performs no I/O, discovery, key lifecycle, cache refresh or membership lookup.
 * The caller must enforce hard cache expiry before calling and must check active
 * workspace/project membership after success. `now` is an injected Unix second.
 * The module never logs or returns a bearer value, source JSON or library errors.
 * Use a separate per-call allocator; libjwt/Jansson use their own allocators. */
BcStatus bc_identity_verify_bearer(BcAllocator *allocator, const BcIdentityConfig *config,
                                  const char *authorization, size_t authorization_length,
                                  const char *trusted_jwks, size_t jwks_length, int64_t now,
                                  BcIdentityActor *actor, BcError *error);

typedef struct BcIdentityJwksCache BcIdentityJwksCache;
typedef struct {
    BcIdentityConfig identity;
    const char *jwks_uri;
    unsigned refresh_seconds;
    unsigned max_stale_seconds;
    unsigned unknown_kid_refresh_min_interval_seconds;
    unsigned request_timeout_ms;
} BcIdentityCacheConfig;

/* A fetch callback returns owned public bytes; it never receives a bearer.
 * Non-OK responses must be empty or safely destroyable with bc_string_free(). */
typedef BcStatus (*BcIdentityJwksFetch)(void *context, BcAllocator *allocator,
                                        const char *configured_uri, unsigned timeout_ms,
                                        size_t maximum_bytes, BcString *response, BcError *error);

BcIdentityCacheConfig bc_identity_cache_config_defaults(void);
/* Copies the nonsecret configuration. One mutex serializes refreshes and cache
 * reads; use a thread-safe allocator for shared caches. NULL fetch selects the
 * strict HTTPS transport below. No discovery or token-specified URL is used. */
BcStatus bc_identity_jwks_cache_new(BcAllocator *allocator, const BcIdentityCacheConfig *config,
                                    BcIdentityJwksFetch fetch, void *fetch_context,
                                    BcIdentityJwksCache **cache, BcError *error);
/* Destroy only after all request/refresh callers have stopped. */
void bc_identity_jwks_cache_free(BcIdentityJwksCache *cache);
BcStatus bc_identity_jwks_cache_refresh(BcIdentityJwksCache *cache, int64_t now, BcError *error);
/* Readiness requires fresh usable keys, stricter than the permitted outage
 * grace period for authentication with a previously known key. No network I/O. */
bool bc_identity_jwks_cache_ready(BcIdentityJwksCache *cache, int64_t now);
BcStatus bc_identity_verify_cached(BcIdentityJwksCache *cache, BcAllocator *request_allocator,
                                    const char *authorization, size_t authorization_length,
                                    int64_t now, BcIdentityActor *actor, BcError *error);

/* Uses libcurl with HTTPS-only/no redirects/no environment proxy/no netrc,
 * normal CA + hostname validation and bounded body/connect/total time. Caller
 * initializes curl globally once before starting request threads. Configured
 * public issuer/JWKS routing and CA trust remain deployment responsibilities. */
BcStatus bc_identity_jwks_fetch_https(void *context, BcAllocator *allocator,
                                      const char *configured_uri, unsigned timeout_ms,
                                      size_t maximum_bytes, BcString *response, BcError *error);

#endif
