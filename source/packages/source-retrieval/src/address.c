#include "internal.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>

/* Conservative public unicast subset. Every IANA special-purpose IPv4 range
 * is denied, including globally reachable protocol/anycast exceptions. IPv6
 * requires 2000::/3 and excludes its special-purpose subranges. Source registry
 * snapshots: IANA IPv4/IPv6 Special-Purpose, updated2025-10-09, read2026-11-08.
 * Reachability is not inferred from membership in an allocated global range. */
static bool ipv4(const struct in_addr *address) {
    uint32_t ip = ntohl(address->s_addr);
    static const struct {
        uint32_t prefix;
        unsigned bits;
    } denied[] = {{0x00000000u, 8},  {0x0a000000u, 8},  {0x64400000u, 10}, {0x7f000000u, 8},
                  {0xa9fe0000u, 16}, {0xac100000u, 12}, {0xc0000000u, 24}, {0xc0000200u, 24},
                  {0xc01fc400u, 24}, {0xc034c100u, 24}, {0xc0586300u, 24}, {0xc0a80000u, 16},
                  {0xc0af3000u, 24}, {0xc6120000u, 15}, {0xc6336400u, 24}, {0xcb007100u, 24},
                  {0xe0000000u, 4},  {0xf0000000u, 4}};
    for (size_t i = 0; i < sizeof(denied) / sizeof(denied[0]); ++i) {
        uint32_t mask = UINT32_MAX << (32u - denied[i].bits);
        if ((ip & mask) == denied[i].prefix)
            return false;
    }
    return true;
}
static bool ipv6(const struct in6_addr *address) {
    const unsigned char *b = address->s6_addr;
    if ((b[0] & 0xe0u) != 0x20u)
        return false;
    if (b[0] == 0x20 && b[1] == 0x01 && (b[2] & 0xfeu) == 0)
        return false;
    if (b[0] == 0x20 && b[1] == 0x01 && b[2] == 0x0d && b[3] == 0xb8)
        return false;
    if (b[0] == 0x20 && b[1] == 0x02)
        return false;
    static const unsigned char as112[] = {0x26, 0x20, 0x00, 0x4f, 0x80, 0x00};
    if (!memcmp(b, as112, sizeof(as112)))
        return false;
    if (b[0] == 0x3f && b[1] == 0xff && (b[2] & 0xf0u) == 0)
        return false;
    return true;
}
bool sf_public_address(const struct sockaddr *address, socklen_t length) {
    if (!address)
        return false;
    if (address->sa_family == AF_INET && length >= sizeof(struct sockaddr_in))
        return ipv4(&((const struct sockaddr_in *)address)->sin_addr);
    if (address->sa_family == AF_INET6 && length >= sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *v = (const struct sockaddr_in6 *)address;
        return v->sin6_scope_id == 0 && ipv6(&v->sin6_addr);
    }
    return false;
}
bool sf_public_ip(const char *text) {
    struct sockaddr_in v4 = {.sin_family = AF_INET};
    struct sockaddr_in6 v6 = {.sin6_family = AF_INET6};
    if (!text || strlen(text) > 63)
        return false;
    if (inet_pton(AF_INET, text, &v4.sin_addr) == 1)
        return sf_public_address((const struct sockaddr *)&v4, sizeof(v4));
    if (inet_pton(AF_INET6, text, &v6.sin6_addr) == 1)
        return sf_public_address((const struct sockaddr *)&v6, sizeof(v6));
    return false;
}
