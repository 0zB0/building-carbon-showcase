#ifndef BC_HTTP_H
#define BC_HTTP_H
#include "api.h"
#include <stdint.h>
typedef struct BcHttpServer BcHttpServer;
typedef struct {
    BcApiConfig api;
    BcIdentityJwksCache *identity;
    const char *bind_address;
    uint16_t port;
    unsigned connection_limit, per_ip_connection_limit, request_timeout_seconds, threads;
    bool allow_container_bind;
} BcHttpConfig;
/* Configuration is borrowed for the server lifetime. No migrations or identity
 * provisioning occur. Public reverse proxies must exclude health endpoints. */
BcStatus bc_http_start(const BcHttpConfig *, BcHttpServer **, BcError *);
void bc_http_stop(BcHttpServer *);
unsigned bc_http_port(const BcHttpServer *);
#endif
