/* Connectors for the TCP plugin (T090-T092): SOCKS5 (Tor, pluggable-transport client proxies) and
 * I2P SAM v3.1. All calls block on fd for at most timeout_ms. Host names go to the proxy
 * unresolved: Rupaya never does a DNS lookup itself (FR-025), so names never leak. */
#ifndef RUPX_PROXY_H
#define RUPX_PROXY_H

#include <stddef.h>
#include <stdint.h>

/* RFC 1928 CONNECT host:port with ATYP=domain; user/pass (RFC 1929) may be NULL; pass "" sends one NUL
 * byte, as PT 1.0 requires when the bridge arguments fit in the username. */
int rupx_socks5_connect(int fd, const char *host, uint16_t port, const char *user, const char *pass, int timeout_ms);

int rupx_sam_hello(int fd, int timeout_ms);
/* SESSION CREATE STYLE=STREAM with a transient destination; the control fd must stay open. */
int rupx_sam_session_create(int fd, const char *id, char *dest, size_t cap, int timeout_ms);
int rupx_sam_lookup(int fd, const char *name, char *dest, size_t cap, int timeout_ms);
int rupx_sam_stream_connect(int fd, const char *id, const char *dest, int timeout_ms);
/* STREAM ACCEPT: returns once the bridge acknowledges; the next line on fd will name the peer. */
int rupx_sam_stream_accept(int fd, const char *id, int timeout_ms);
/* "<base64 destination> FROM_PORT=..." -> "<52 base32 chars>.b32.i2p". */
int rupx_sam_b32(const char *dest_line, char *out, size_t cap);

/* Read one '\n'-terminated line (without it). Returns its length or -1. */
long rupx_read_line(int fd, char *buf, size_t cap, int timeout_ms);

#endif
