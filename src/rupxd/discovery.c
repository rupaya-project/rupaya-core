#define _POSIX_C_SOURCE 200809L
#include "discovery.h"

#include <stdio.h>
#include <string.h>

#include "rupx/error.h"
#include "rupx/lan.h"
#include "seeds.h" /* generated from contrib/seeds/ by CMake */

int rupx_discovery_add(rupx_node *n, const char *addr) {
    size_t i, len = strlen(addr);
    if (len == 0 || len >= RUPX_ADDR_MAX || n->n_addrs == RUPX_MAX_ADDRS) return 0;
    for (i = 0; i < n->n_addrs; i++)
        if (strcmp(n->addrs[i], addr) == 0) return 0;
    memcpy(n->addrs[n->n_addrs++], addr, len + 1);
    return 1;
}

int rupx_discovery_add_connect(rupx_node *n, const char *addr) {
    size_t i, len = strlen(addr);
    if (len == 0 || len >= RUPX_ADDR_MAX || n->n_connects == sizeof n->connects / sizeof n->connects[0]) return 0;
    for (i = 0; i < n->n_connects; i++)
        if (strcmp(n->connects[i], addr) == 0) return 0;
    memcpy(n->connects[n->n_connects++], addr, len + 1);
    return 1;
}

void rupx_discovery_load_seeds(rupx_node *n) {
    const char *const *list = n->net == RUPX_NET_MAINNET ? rupx_seeds_mainnet
                              : n->net == RUPX_NET_TESTNET ? rupx_seeds_testnet : NULL;
    for (; list && *list; list++) rupx_discovery_add(n, *list);
}

int rupx_discovery_load_file(rupx_node *n, const char *path) {
    char line[256];
    int added = 0;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        char *s = line, *e;
        while (*s == ' ' || *s == '\t') s++;
        e = s + strcspn(s, " \t\r\n#");
        *e = '\0';
        if (*s) added += rupx_discovery_add(n, s);
    }
    fclose(f);
    return added;
}

static int find_transport(rupx_node *n, const char *name, int prefix) {
    size_t i;
    for (i = 0; i < n->n_transports; i++) {
        const char *tn = n->transports[i]->ops->caps(n->transports[i]).name;
        if (prefix ? strncmp(tn, name, strlen(name)) == 0 : strcmp(tn, name) == 0) return (int)i;
    }
    return -1;
}

int rupx_discovery_transport_for(rupx_node *n, const char *addr) {
    char host[RUPX_ADDR_MAX];
    size_t hl;
    int t;
    snprintf(host, sizeof host, "%s", addr);
    host[strcspn(host, "#")] = '\0';
    if (strchr(addr, '#')) return find_transport(n, "pt-", 1); /* a bridge line: only its PT can reach it */
    if (strchr(host, ':') && strrchr(host, ':') != host) *strrchr(host, ':') = '\0';
    hl = strlen(host);
    if (hl > 6 && strcmp(host + hl - 6, ".onion") == 0) return find_transport(n, "tor", 0);
    if (hl > 4 && strcmp(host + hl - 4, ".i2p") == 0) return find_transport(n, "i2p", 0);
    if (strchr(addr, '/')) return find_transport(n, "bt", 0); /* "MAC/channel" */
    if (strspn(host, "0123456789.") == hl) {
        if ((t = find_transport(n, "tcp", 0)) >= 0) return t;
        return find_transport(n, "tor", 0); /* Tor exits reach plain addresses too */
    }
    return -1; /* a name we would have to resolve: never */
}

static void drop_peer(rupx_node *n, size_t i) {
    n->peers[i] = n->peers[--n->n_peers];
    if (n->retry_next >= n->n_peers) n->retry_next = 0;
}

static void liveness(rupx_node *n, uint64_t now) {
    size_t i = 0;
    while (i < n->n_peers) {
        rupx_peer *p = &n->peers[i];
        if (!rupx_node_is_live(n, p) || p->banned_until > now) {
            i++;
            continue;
        }
        if (now >= p->last_recv + RUPX_SILENT_SECONDS) {
            if (p->rehandshake_at == 0) { /* the link may have dropped and reconnected: start over */
                p->rehandshake_at = now;
                p->ready = 0;
                p->sent_version = 0;
                rupx_node_send_version(n, p);
            } else if (now >= p->rehandshake_at + RUPX_PING_SECONDS) {
                drop_peer(n, i);
                continue;
            }
        } else if (p->ready && now >= p->last_ping + RUPX_PING_SECONDS) {
            uint8_t nonce[8] = {0};
            p->last_ping = now;
            memcpy(nonce, &now, sizeof nonce);
            rupx_node_send(n, p, RUPX_MSG_PING, nonce, sizeof nonce);
        }
        i++;
    }
}

static void dial(rupx_node *n, size_t t, const char *addr) {
    if (rupx_node_peer(n, t, addr, 0)) return;
    if (rupx_node_connect_via(n, t, addr) != RUPX_OK) {
        rupx_peer *p = rupx_node_peer(n, t, addr, 0);
        if (p) drop_peer(n, (size_t)(p - n->peers)); /* unreachable now; tried again in a later round */
    }
}

void rupx_discovery_step(rupx_node *n) {
    uint64_t now = n->now();
    size_t i, live = 0, tries;
    char addr[RUPX_ADDR_MAX];
    liveness(n, now);
    for (i = 0; i < n->n_transports; i++) /* LAN beacons: dial whoever the transport heard */
        if (strcmp(n->transports[i]->ops->caps(n->transports[i]).name, "lan") == 0)
            while (rupx_lan_next_peer(n->transports[i], addr, sizeof addr)) dial(n, i, addr);
    if (now < n->last_discovery + 10 || (n->n_addrs == 0 && n->n_connects == 0)) return;
    n->last_discovery = now;
    for (i = 0; i < n->n_connects; i++) { /* the peers the user named come back first */
        int t = rupx_discovery_transport_for(n, n->connects[i]);
        if (t >= 0) dial(n, (size_t)t, n->connects[i]); /* no-op while it is still a peer */
    }
    if (n->n_addrs == 0) return;
    for (i = 0; i < n->n_peers; i++) live += n->peers[i].ready && rupx_node_is_live(n, &n->peers[i]);
    /* Two new dials per 10 s round, cycling through known addresses. */
    for (tries = 0; live < RUPX_OUTBOUND_TARGET && tries < n->n_addrs && tries < 2; tries++) {
        const char *a = n->addrs[n->addr_next++ % n->n_addrs];
        int t = rupx_discovery_transport_for(n, a);
        if (t >= 0 && !rupx_node_peer(n, (size_t)t, a, 0)) {
            dial(n, (size_t)t, a);
            live++; /* counted as pending so one round does not over-dial */
        }
    }
}
