/* DNS-free discovery and connection management (T096). Addresses come from compiled seeds
 * (contrib/seeds/<net>.txt), PEERS messages, peer-list files (or the same text scanned from a QR
 * code) and LAN beacons; none are ever resolved through DNS. Each address is dialed over the
 * transport its form calls for: .onion over Tor, .i2p over I2P, "#args" over a pluggable
 * transport, an IPv4 literal over TCP (or Tor if there is no TCP transport).
 *
 * Liveness: every live peer is pinged every 2 minutes; one silent for 10 minutes is re-handshaken,
 * and dropped if still silent 2 minutes later. */
#ifndef RUPXD_DISCOVERY_H
#define RUPXD_DISCOVERY_H

#include "node.h"

#define RUPX_OUTBOUND_TARGET 8
#define RUPX_PING_SECONDS 120
#define RUPX_SILENT_SECONDS 600

/* Add an address to the known list (deduplicated). Returns 1 if new. */
int rupx_discovery_add(rupx_node *n, const char *addr);
/* Remember a -connect address: redialed every 10 s while it is not a peer. Returns 1 if new. */
int rupx_discovery_add_connect(rupx_node *n, const char *addr);
/* Load the seeds compiled in for n->net. */
void rupx_discovery_load_seeds(rupx_node *n);
/* Load a peer-list file: one address per line, '#' comments. Returns the count added or -1. */
int rupx_discovery_load_file(rupx_node *n, const char *path);
/* The transport index an address should be dialed over, or -1 if none fits. */
int rupx_discovery_transport_for(rupx_node *n, const char *addr);
/* Called from rupx_node_step: liveness, LAN peers, and keeping RUPX_OUTBOUND_TARGET outbound peers. */
void rupx_discovery_step(rupx_node *n);

#endif
