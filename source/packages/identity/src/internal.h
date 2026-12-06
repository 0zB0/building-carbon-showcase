#ifndef BC_IDENTITY_INTERNAL_H
#define BC_IDENTITY_INTERNAL_H
#include "bc/identity.h"
#include "bc/json.h"

/* Internal test seams. These do not authenticate an actor and must never be used
 * by an HTTP handler in place of bc_identity_verify_bearer(). */
BcStatus bc_identity_claims_internal(const BcIdentityConfig *config, yyjson_val *claims,
                                      int64_t now, BcIdentityActor *actor, BcError *error);
BcStatus bc_identity_signature_internal(const char *compact, unsigned algorithm,
                                        const char *public_jwk, size_t public_jwk_length,
                                        BcError *error);
bool bc_identity_configuration_internal(const BcIdentityConfig *config);
BcStatus bc_identity_jwks_internal(BcAllocator *allocator, const BcIdentityConfig *config,
                                    const char *jwks, size_t length, BcError *error);
#endif
