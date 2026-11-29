/* LAN transport (T093): the TCP plugin plus UDP-multicast discovery, so nodes on one network segment
 * (a mesh Wi-Fi, a campus, a village LAN with no uplink) find each other with no seeds and no DNS.
 *
 * Config: the TCP config (listen= is required) plus optional "group=<ip>:<port>", default
 * 239.255.82.88:7869. Every 10 s each node multicasts "RUPX1 <net> <tcp port> <nonce>"; a node hears
 * a beacon for its own network and queues "<sender ip>:<port>" for rupx_lan_next_peer. Only the
 * side with the smaller nonce queues, so two nodes open one connection between them, not two. */
#ifndef RUPX_LAN_H
#define RUPX_LAN_H

#include <stddef.h>

#include "rupx/transport.h"

extern const rupx_transport_ops rupx_lan_ops;

/* Pop one discovered peer address; returns 1 if one was written, 0 if none. */
int rupx_lan_next_peer(rupx_transport *t, char *out, size_t cap);

#endif
