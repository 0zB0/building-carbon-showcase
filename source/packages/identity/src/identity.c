#include "bc/identity.h"
#include "internal.h"
#include <jwt.h>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define IDENTITY_TOKEN_LIMIT 65536u
#define IDENTITY_JWKS_LIMIT 1048576u

static BcStatus reject(BcError *e, const char *code, const char *message) {
    return bc_error(e, BC_INVALID_INPUT, code, "", message);
}

static size_t bounded_length(const char *s, size_t maximum) {
    if (!s)
        return maximum + 1u;
    size_t i = 0;
    while (i <= maximum && s[i])
        ++i;
    return i;
}

static bool text_is(yyjson_val *v, const char *expected) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(expected) &&
           memcmp(yyjson_get_str(v), expected, yyjson_get_len(v)) == 0;
}

static bool unicode_bounded(const char *s, size_t n, size_t maximum) {
    size_t points = 0;
    for (size_t i = 0; i < n;) {
        unsigned char lead = (unsigned char)s[i++];
        uint32_t value;
        size_t rest;
        if (lead > 0 && lead < 0x80) { value = lead; rest = 0; }
        else if (lead >= 0xc2 && lead <= 0xdf) { value = lead & 31u; rest = 1; }
        else if (lead >= 0xe0 && lead <= 0xef) { value = lead & 15u; rest = 2; }
        else if (lead >= 0xf0 && lead <= 0xf4) { value = lead & 7u; rest = 3; }
        else return false;
        if (rest > n - i)
            return false;
        size_t continuation = rest;
        while (rest > 0) {
            --rest;
            unsigned char next = (unsigned char)s[i++];
            if ((next & 0xc0u) != 0x80u)
                return false;
            value = (value << 6) | (next & 63u);
        }
        if ((continuation == 1 && value < 0x80) || (continuation == 2 && value < 0x800) ||
            (continuation == 3 && value < 0x10000) || value > 0x10ffff ||
            (value >= 0xd800 && value <= 0xdfff) || ++points > maximum)
            return false;
    }
    return points > 0;
}

static bool text_size(yyjson_val *v, size_t maximum) {
    return yyjson_is_str(v) && yyjson_get_len(v) > 0 && yyjson_get_len(v) <= maximum * 4 &&
           unicode_bounded(yyjson_get_str(v), yyjson_get_len(v), maximum);
}

BcIdentityConfig bc_identity_config_defaults(void) {
    return (BcIdentityConfig){.allowed_algorithms = BC_IDENTITY_RS256 | BC_IDENTITY_ES256,
                               .clock_skew_seconds = 30,
                               .max_token_lifetime_seconds = 3600,
                               .max_authorization_bytes = 16384,
                               .max_jwks_bytes = 1048576,
                               .max_jwks_keys = 100};
}

bool bc_identity_configuration_internal(const BcIdentityConfig *c) {
    if (!c || bounded_length(c->issuer, 2048) < 9 || bounded_length(c->issuer, 2048) > 2048 ||
        bounded_length(c->audience, 800) > 800 || bounded_length(c->spa_client_id, 800) > 800 ||
        strncmp(c->issuer, "https://", 8) != 0 ||
        c->allowed_algorithms == 0 ||
        (c->allowed_algorithms & ~(unsigned)(BC_IDENTITY_RS256 | BC_IDENTITY_ES256)) != 0 ||
        c->clock_skew_seconds > 60 || c->max_token_lifetime_seconds < 60 ||
        c->max_token_lifetime_seconds > 3600 || c->max_authorization_bytes < 16 ||
        c->max_authorization_bytes > IDENTITY_TOKEN_LIMIT || c->max_jwks_bytes < 4096 ||
        c->max_jwks_bytes > IDENTITY_JWKS_LIMIT || c->max_jwks_keys < 1 || c->max_jwks_keys > 100)
        return false;
    if (!unicode_bounded(c->audience, strlen(c->audience), 200) ||
        !unicode_bounded(c->spa_client_id, strlen(c->spa_client_id), 200) ||
        !unicode_bounded(c->issuer, strlen(c->issuer), 2048) ||
        strcmp(c->audience, c->spa_client_id) == 0)
        return false;
    for (const unsigned char *p = (const unsigned char *)c->issuer; *p; ++p)
        if (*p <= 32 || *p == 127 || *p == '@' || *p == '?' || *p == '#')
            return false;
    return c->issuer[8] != '/';
}

static int sextet(unsigned char ch) {
    if (ch >= 'A' && ch <= 'Z')
        return (int)(ch - 'A');
    if (ch >= 'a' && ch <= 'z')
        return (int)(ch - 'a') + 26;
    if (ch >= '0' && ch <= '9')
        return (int)(ch - '0') + 52;
    if (ch == '-')
        return 62;
    return ch == '_' ? 63 : -1;
}

static BcStatus decode(BcAllocator *a, const char *s, size_t n, char **out, size_t *length,
                        BcError *e) {
    *out = NULL;
    *length = 0;
    if (!n || n > IDENTITY_TOKEN_LIMIT || n % 4 == 1)
        return reject(e, "AUTH_BASE64URL", "JWT segment is not canonical base64url");
    for (size_t i = 0; i < n; ++i)
        if (sextet((unsigned char)s[i]) < 0)
            return reject(e, "AUTH_BASE64URL", "JWT segment is not canonical base64url");
    int tail = sextet((unsigned char)s[n - 1]);
    if ((n % 4 == 2 && (tail & 15) != 0) || (n % 4 == 3 && (tail & 3) != 0))
        return reject(e, "AUTH_BASE64URL", "JWT segment has nonzero unused base64url bits");
    size_t size = n / 4 * 3 + (n % 4 == 2 ? 1u : n % 4 == 3 ? 2u : 0u);
    char *buffer = bc_alloc(a, size + 1);
    if (!buffer)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JWT allocation failed");
    uint32_t bits = 0;
    unsigned available = 0;
    size_t written = 0;
    for (size_t i = 0; i < n; ++i) {
        bits = (bits << 6) | (uint32_t)sextet((unsigned char)s[i]);
        available += 6;
        if (available >= 8) {
            available -= 8;
            buffer[written++] = (char)((bits >> available) & 255u);
        }
    }
    buffer[written] = '\0';
    *out = buffer;
    *length = written;
    return BC_OK;
}

static bool numeric_date(yyjson_val *v, int64_t *out) {
    if (!yyjson_is_raw(v))
        return false;
    const char *s = yyjson_get_raw(v);
    size_t n = yyjson_get_len(v);
    if (n == 0 || n > 19)
        return false;
    int64_t value = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9' || value > (INT64_MAX - (s[i] - '0')) / 10)
            return false;
        value = value * 10 + (s[i] - '0');
    }
    *out = value;
    return true;
}

BcStatus bc_identity_claims_internal(const BcIdentityConfig *c, yyjson_val *claims, int64_t now,
                                      BcIdentityActor *actor, BcError *e) {
    if (actor)
        memset(actor, 0, sizeof(*actor));
    if (!actor || !bc_identity_configuration_internal(c) || now < 0)
        return reject(e, "AUTH_CONFIGURATION", "Identity configuration or clock is invalid");
    if (!yyjson_is_obj(claims) || !text_is(yyjson_obj_get(claims, "iss"), c->issuer))
        return reject(e, "AUTH_ISSUER", "JWT issuer does not match the configured issuer");
    yyjson_val *subject = yyjson_obj_get(claims, "sub");
    if (!text_size(subject, 200))
        return reject(e, "AUTH_SUBJECT", "JWT subject is missing or invalid");
    if (!text_is(yyjson_obj_get(claims, "typ"), "Bearer"))
        return reject(e, "AUTH_ACCESS_TYPE", "JWT is not the configured access-token type");
    if (!text_is(yyjson_obj_get(claims, "azp"), c->spa_client_id))
        return reject(e, "AUTH_AUTHORIZED_PARTY", "JWT authorized party does not match the SPA client");
    yyjson_val *aud = yyjson_obj_get(claims, "aud");
    bool match = text_is(aud, c->audience);
    if (yyjson_is_arr(aud)) {
        size_t count = yyjson_arr_size(aud);
        if (count == 0 || count > 100)
            return reject(e, "AUTH_AUDIENCE", "JWT audience list is invalid");
        for (size_t i = 0; i < count; ++i) {
            yyjson_val *entry = yyjson_arr_get(aud, i);
            if (!text_size(entry, 200))
                return reject(e, "AUTH_AUDIENCE", "JWT audience member is invalid");
            for (size_t j = 0; j < i; ++j) {
                yyjson_val *previous = yyjson_arr_get(aud, j);
                if (yyjson_get_len(previous) == yyjson_get_len(entry) &&
                    memcmp(yyjson_get_str(previous), yyjson_get_str(entry), yyjson_get_len(entry)) == 0)
                    return reject(e, "AUTH_AUDIENCE", "JWT audience contains a duplicate member");
            }
            match = match || text_is(entry, c->audience);
        }
    }
    if (!match || (yyjson_is_str(aud) && !text_size(aud, 200)))
        return reject(e, "AUTH_AUDIENCE", "JWT audience does not contain the API audience");
    int64_t issued = 0, expiry = 0, not_before = 0;
    yyjson_val *nbf = yyjson_obj_get(claims, "nbf");
    if (!numeric_date(yyjson_obj_get(claims, "iat"), &issued) ||
        !numeric_date(yyjson_obj_get(claims, "exp"), &expiry) || (nbf && !numeric_date(nbf, &not_before)))
        return reject(e, "AUTH_NUMERIC_DATE", "JWT time claims must be nonnegative integer NumericDates");
    int64_t skew = (int64_t)c->clock_skew_seconds;
    if (expiry <= issued || expiry - issued > (int64_t)c->max_token_lifetime_seconds)
        return reject(e, "AUTH_LIFETIME", "JWT lifetime is outside the configured range");
    if (issued > now && issued - now > skew)
        return reject(e, "AUTH_ISSUED_IN_FUTURE", "JWT was issued beyond the permitted clock skew");
    if (now >= expiry && now - expiry >= skew)
        return reject(e, "AUTH_EXPIRED", "JWT is expired");
    if (nbf && not_before > now && not_before - now > skew)
        return reject(e, "AUTH_NOT_YET_VALID", "JWT is not yet valid");
    memcpy(actor->issuer, c->issuer, strlen(c->issuer) + 1);
    memcpy(actor->subject, yyjson_get_str(subject), yyjson_get_len(subject));
    actor->issued_at = issued;
    actor->expires_at = expiry;
    return BC_OK;
}

BcStatus bc_identity_signature_internal(const char *compact, unsigned algorithm,
                                        const char *public_jwk, size_t length, BcError *e) {
    jwt_alg_t alg = algorithm == BC_IDENTITY_RS256 ? JWT_ALG_RS256 : JWT_ALG_ES256;
    if (!compact || !public_jwk ||
        (algorithm != BC_IDENTITY_RS256 && algorithm != BC_IDENTITY_ES256))
        return reject(e, "AUTH_SIGNATURE", "JWT signature configuration is invalid");
    jwk_set_t *keys = jwks_create_strn(public_jwk, length);
    if (!keys)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JOSE allocation failed");
    const jwk_item_t *key = jwks_item_get(keys, 0);
    BcStatus status = BC_OK;
    jwt_checker_t *checker = NULL;
    if (jwks_error_any(keys) || !key || jwks_item_is_private(key)) {
        status = reject(e, "AUTH_JWK_MATERIAL", "Trusted public JWK could not be imported");
        goto done;
    }
    checker = jwt_checker_new();
    if (!checker) {
        status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JOSE allocation failed");
        goto done;
    }
    /* Claim validation uses the injected clock and exact frozen Keycloak policy
     * above, rather than libjwt's wall clock or validate-if-present defaults. */
    if (jwt_checker_time_leeway(checker, JWT_CLAIM_EXP, (time_t)-1) ||
        jwt_checker_time_leeway(checker, JWT_CLAIM_NBF, (time_t)-1) ||
        jwt_checker_setkey(checker, alg, key) || jwt_checker_verify(checker, compact))
        status = reject(e, "AUTH_SIGNATURE", "JWT signature verification failed");
done:
    jwt_checker_free(checker);
    jwks_free(keys);
    return status;
}

static bool forbidden_key_material(yyjson_val *key) {
    static const char *const names[] = {"d", "p", "q", "dp", "dq", "qi", "oth", "k"};
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
        if (yyjson_obj_get(key, names[i]))
            return true;
    return text_is(yyjson_obj_get(key, "kty"), "oct");
}

static BcStatus select_key(const BcIdentityConfig *c, yyjson_val *root, yyjson_val *kid,
                            unsigned algorithm, yyjson_val **selected, BcError *e) {
    yyjson_val *keys = yyjson_obj_get(root, "keys");
    if (!yyjson_is_obj(root) || !yyjson_is_arr(keys) || yyjson_arr_size(keys) == 0 ||
        yyjson_arr_size(keys) > c->max_jwks_keys)
        return reject(e, "AUTH_JWKS_KEYS", "Trusted JWKS key collection is invalid or exceeds its limit");
    yyjson_val *match = NULL;
    for (size_t i = 0; i < yyjson_arr_size(keys); ++i) {
        yyjson_val *key = yyjson_arr_get(keys, i), *id = yyjson_obj_get(key, "kid");
        if (!yyjson_is_obj(key) || !text_size(id, 200) || forbidden_key_material(key))
            return reject(e, "AUTH_JWK_MATERIAL", "JWKS must contain identified public keys only");
        for (size_t j = 0; j < i; ++j) {
            yyjson_val *previous = yyjson_obj_get(yyjson_arr_get(keys, j), "kid");
            if (yyjson_get_len(previous) == yyjson_get_len(id) &&
                memcmp(yyjson_get_str(previous), yyjson_get_str(id), yyjson_get_len(id)) == 0)
                return reject(e, "AUTH_JWK_AMBIGUOUS", "JWKS contains a duplicate key identifier");
        }
        if (yyjson_get_len(id) == yyjson_get_len(kid) &&
            memcmp(yyjson_get_str(id), yyjson_get_str(kid), yyjson_get_len(id)) == 0)
            match = key;
    }
    if (!match)
        return reject(e, "AUTH_UNKNOWN_KID", "JWT key identifier is absent from the trusted JWKS");
    const char *name = algorithm == BC_IDENTITY_RS256 ? "RS256" : "ES256";
    if (!text_is(yyjson_obj_get(match, "alg"), name) ||
        !text_is(yyjson_obj_get(match, "use"), "sig") ||
        !text_is(yyjson_obj_get(match, "kty"), algorithm == BC_IDENTITY_RS256 ? "RSA" : "EC"))
        return reject(e, "AUTH_JWK_POLICY", "Selected JWK algorithm, type or use is incompatible");
    yyjson_val *ops = yyjson_obj_get(match, "key_ops");
    if (ops && (!yyjson_is_arr(ops) || yyjson_arr_size(ops) != 1 ||
                !text_is(yyjson_arr_get(ops, 0), "verify")))
        return reject(e, "AUTH_JWK_OPERATIONS", "Selected JWK permits an unsupported operation");
    if (algorithm == BC_IDENTITY_ES256 && !text_is(yyjson_obj_get(match, "crv"), "P-256"))
        return reject(e, "AUTH_JWK_CURVE", "ES256 requires the P-256 curve");
    *selected = match;
    return BC_OK;
}

static BcStatus validate_public_key(BcAllocator *a, yyjson_val *key, unsigned algorithm,
                                    size_t signature_length, char **json, size_t *length, BcError *e) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    *json = yyjson_val_write_opts(key, 0, &alc, length, NULL);
    if (!*json)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JWK serialization failed");
    jwk_set_t *set = jwks_create_strn(*json, *length);
    const jwk_item_t *item = set ? jwks_item_get(set, 0) : NULL;
    const char *pem = item ? jwks_item_pem(item) : NULL;
    BcStatus status = BC_OK;
    BIO *bio = NULL;
    EVP_PKEY *pkey = NULL;
    EVP_PKEY_CTX *check = NULL;
    if (!set || jwks_error_any(set) || !pem || jwks_item_is_private(item)) {
        status = reject(e, "AUTH_JWK_MATERIAL", "Selected JWK is not usable public material");
        goto done;
    }
    bio = BIO_new_mem_buf(pem, -1);
    pkey = bio ? PEM_read_bio_PUBKEY(bio, NULL, NULL, NULL) : NULL;
    check = pkey ? EVP_PKEY_CTX_new_from_pkey(NULL, pkey, NULL) : NULL;
    if (!pkey || !check || EVP_PKEY_public_check(check) != 1) {
        status = reject(e, "AUTH_JWK_MATERIAL", "Selected JWK public parameters are invalid");
        goto done;
    }
    if (algorithm == BC_IDENTITY_RS256) {
        int bits = EVP_PKEY_get_bits(pkey), size = EVP_PKEY_get_size(pkey);
        if (!EVP_PKEY_is_a(pkey, "RSA") || bits < 2048 || bits > 8192 || size <= 0 ||
            (signature_length && (size_t)size != signature_length))
            status = reject(e, "AUTH_JWK_RSA_SIZE", "RSA key or signature size is outside its limit");
    } else if (!EVP_PKEY_is_a(pkey, "EC") || EVP_PKEY_get_bits(pkey) != 256 ||
               (signature_length && signature_length != 64))
        status = reject(e, "AUTH_JWK_EC_SIZE", "ES256 key or signature size is invalid");
done:
    EVP_PKEY_CTX_free(check);
    EVP_PKEY_free(pkey);
    BIO_free(bio);
    jwks_free(set);
    return status;
}

BcStatus bc_identity_jwks_internal(BcAllocator *a, const BcIdentityConfig *c,
                                    const char *jwks, size_t length, BcError *e) {
    if (!a || !bc_identity_configuration_internal(c) || !jwks || !length || length > c->max_jwks_bytes)
        return reject(e, "AUTH_JWKS_SIZE", "Trusted JWKS is unavailable or exceeds its byte limit");
    BcJson parsed = {0};
    BcJsonLimits limits = {c->max_jwks_bytes, 20000, 32, IDENTITY_TOKEN_LIMIT, 32};
    BcStatus status = bc_json_parse(a, jwks, length, &limits, &parsed, e);
    if (status != BC_OK)
        return status;
    yyjson_val *root = yyjson_doc_get_root(parsed.doc), *keys = yyjson_obj_get(root, "keys");
    size_t usable = 0;
    if (!yyjson_is_obj(root) || !yyjson_is_arr(keys) || yyjson_arr_size(keys) == 0 ||
        yyjson_arr_size(keys) > c->max_jwks_keys) {
        status = reject(e, "AUTH_JWKS_KEYS", "JWKS key collection is invalid or exceeds its limit");
        goto done;
    }
    for (size_t i = 0; i < yyjson_arr_size(keys); ++i) {
        yyjson_val *candidate = yyjson_arr_get(keys, i);
        unsigned algorithm = text_is(yyjson_obj_get(candidate, "alg"), "RS256") ? BC_IDENTITY_RS256 :
                             text_is(yyjson_obj_get(candidate, "alg"), "ES256") ? BC_IDENTITY_ES256 : 0u;
        if (!algorithm || !(c->allowed_algorithms & algorithm) ||
            !text_is(yyjson_obj_get(candidate, "use"), "sig"))
            continue;
        yyjson_val *key = NULL;
        status = select_key(c, root, yyjson_obj_get(candidate, "kid"), algorithm, &key, e);
        if (status != BC_OK)
            goto done;
        char *encoded = NULL;
        size_t encoded_length = 0;
        status = validate_public_key(a, key, algorithm, 0, &encoded, &encoded_length, e);
        bc_free(a, encoded);
        if (status != BC_OK)
            goto done;
        ++usable;
    }
    if (!usable)
        status = reject(e, "AUTH_JWKS_KEYS", "JWKS contains no permitted usable public signing key");
done:
    bc_json_free(&parsed);
    return status;
}

BcStatus bc_identity_verify_bearer(BcAllocator *a, const BcIdentityConfig *c,
                                  const char *authorization, size_t authorization_length,
                                  const char *jwks, size_t jwks_length, int64_t now,
                                  BcIdentityActor *actor, BcError *e) {
    if (actor)
        memset(actor, 0, sizeof(*actor));
    if (!actor || !a || !bc_identity_configuration_internal(c) || now < 0)
        return reject(e, "AUTH_CONFIGURATION", "Identity configuration or clock is invalid");
    if (!authorization || authorization_length <= 7 ||
        authorization_length > c->max_authorization_bytes)
        return reject(e, "AUTH_BEARER", "A single Authorization Bearer header is required");
    static const char scheme[] = "bearer";
    for (size_t i = 0; i < 6; ++i) {
        unsigned char ch = (unsigned char)authorization[i];
        if (ch >= 'A' && ch <= 'Z')
            ch = (unsigned char)(ch + ('a' - 'A'));
        if (ch != (unsigned char)scheme[i])
            return reject(e, "AUTH_BEARER", "A single Authorization Bearer header is required");
    }
    if (authorization[6] != ' ')
        return reject(e, "AUTH_BEARER", "A single Authorization Bearer header is required");
    size_t token_offset = 7;
    while (token_offset < authorization_length && authorization[token_offset] == ' ')
        ++token_offset;
    if (!jwks || !jwks_length || jwks_length > c->max_jwks_bytes)
        return reject(e, "AUTH_JWKS_SIZE", "Trusted JWKS is unavailable or exceeds its byte limit");
    const char *token = authorization + token_offset;
    size_t token_length = authorization_length - token_offset;
    const char *dot1 = memchr(token, '.', token_length);
    if (!dot1)
        return reject(e, "AUTH_COMPACT", "JWT must have three nonempty compact segments");
    size_t left = token_length - (size_t)(dot1 + 1 - token);
    const char *dot2 = memchr(dot1 + 1, '.', left);
    if (!dot2 || memchr(dot2 + 1, '.', token_length - (size_t)(dot2 + 1 - token)))
        return reject(e, "AUTH_COMPACT", "JWT must have three nonempty compact segments");
    BcStatus status;
    char *header = NULL, *payload = NULL, *signature = NULL, *compact = NULL, *key_json = NULL;
    size_t header_length = 0, payload_length = 0, signature_length = 0, key_length = 0;
    BcJson h = {0}, p = {0}, j = {0};
    BcJsonLimits limits = {IDENTITY_JWKS_LIMIT, 20000, 32, IDENTITY_TOKEN_LIMIT, 32};
    status = decode(a, token, (size_t)(dot1 - token), &header, &header_length, e);
    if (status != BC_OK)
        goto done;
    status = decode(a, dot1 + 1, (size_t)(dot2 - dot1 - 1), &payload, &payload_length, e);
    if (status != BC_OK)
        goto done;
    status = decode(a, dot2 + 1, token_length - (size_t)(dot2 + 1 - token), &signature, &signature_length, e);
    if (status != BC_OK)
        goto done;
    status = bc_json_parse(a, header, header_length, &limits, &h, e);
    if (status != BC_OK)
        goto done;
    yyjson_val *root = yyjson_doc_get_root(h.doc);
    if (!yyjson_is_obj(root) || !text_is(yyjson_obj_get(root, "typ"), "JWT")) {
        status = reject(e, "AUTH_HEADER_TYPE", "JWT protected header type must be JWT");
        goto done;
    }
    static const char *const forbidden[] = {"jku", "jwk", "x5u", "crit", "b64"};
    for (size_t i = 0; i < sizeof(forbidden) / sizeof(*forbidden); ++i)
        if (yyjson_obj_get(root, forbidden[i])) {
            status = reject(e, "AUTH_HEADER_PARAMETER", "JWT contains a forbidden protected header");
            goto done;
        }
    yyjson_val *alg = yyjson_obj_get(root, "alg"), *kid = yyjson_obj_get(root, "kid");
    unsigned algorithm = text_is(alg, "RS256") ? BC_IDENTITY_RS256 :
                         text_is(alg, "ES256") ? BC_IDENTITY_ES256 : 0u;
    if (!algorithm || !(c->allowed_algorithms & algorithm) || !text_size(kid, 200)) {
        status = reject(e, "AUTH_HEADER_ALGORITHM", "JWT algorithm or key identifier is not permitted");
        goto done;
    }
    status = bc_json_parse(a, jwks, jwks_length, &limits, &j, e);
    if (status != BC_OK)
        goto done;
    yyjson_val *selected = NULL;
    status = select_key(c, yyjson_doc_get_root(j.doc), kid, algorithm, &selected, e);
    if (status != BC_OK)
        goto done;
    status = validate_public_key(a, selected, algorithm, signature_length, &key_json, &key_length, e);
    if (status != BC_OK)
        goto done;
    compact = bc_alloc(a, token_length + 1);
    if (!compact) {
        status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JWT allocation failed");
        goto done;
    }
    memcpy(compact, token, token_length);
    compact[token_length] = '\0';
    status = bc_identity_signature_internal(compact, algorithm, key_json, key_length, e);
    if (status != BC_OK)
        goto done;
    /* No claim is trusted until the configured public-key signature succeeds. */
    status = bc_json_parse(a, payload, payload_length, &limits, &p, e);
    if (status == BC_OK)
        status = bc_identity_claims_internal(c, yyjson_doc_get_root(p.doc), now, actor, e);
done:
    bc_json_free(&p);
    bc_json_free(&h);
    bc_json_free(&j);
    bc_free(a, header);
    bc_free(a, payload);
    bc_free(a, signature);
    bc_free(a, compact);
    bc_free(a, key_json);
    if (status != BC_OK)
        memset(actor, 0, sizeof(*actor));
    return status;
}
