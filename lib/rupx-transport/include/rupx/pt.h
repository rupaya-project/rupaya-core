/* Tor pluggable-transport launcher (T092): runs a PT 1.0 client (obfs4proxy, lyrebird, webtunnel)
 * as a managed proxy and reports the SOCKS5 address it listens on. The TCP plugin then dials
 * bridges through it with config "pt=<exe>;ptmethod=obfs4[;ptstate=<dir>]"; bridge arguments go
 * after '#' in the peer address: "203.0.113.5:443#cert=...;iat-mode=0". */
#ifndef RUPX_PT_H
#define RUPX_PT_H

#include <stddef.h>
#include <sys/types.h>

typedef struct {
    pid_t pid;
    int stdin_fd;  /* closing it tells the PT to exit (TOR_PT_EXIT_ON_STDIN_CLOSE) */
    int stdout_fd; /* later log lines; drained so the PT never blocks or dies of SIGPIPE */
} rupx_pt;

/* Start exe for method; on success socks_out holds "ip:port". Waits up to timeout_ms. */
int rupx_pt_launch(rupx_pt *pt, const char *exe, const char *method, const char *state_dir, char *socks_out,
                   size_t cap, int timeout_ms);
/* Discard whatever the PT has printed since; call regularly. No-op if not running. */
void rupx_pt_drain(rupx_pt *pt);
void rupx_pt_stop(rupx_pt *pt);

#endif
