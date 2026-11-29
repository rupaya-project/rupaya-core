/* TCP transport plugin (contract: transport-plugin.md). POSIX sockets.
 *
 * Config: "net=<mainnet|testnet|regtest>;listen=<ip>:<port>" — listen is optional (outbound
 * only if omitted); port 0 picks a free port (see rupx_tcp_listen_port). Peers are "ip:port".
 * One of these switches outbound streams to a connector (and the reported name):
 *   proxy=<ip>:<port>             Tor SOCKS5 ("tor"); peers may be "<name>.onion:port"
 *   pt=<exe>;ptmethod=<m>[;ptstate=<dir>]  PT 1.0 client ("pt-<m>"); peers "ip:port#bridge-args"
 *   sam=<ip>:<port>[;samid=<id>]  I2P SAM 3.1 ("i2p"); peers "<b32>.b32.i2p"; inbound via STREAM ACCEPT
 *   bt=1                          Bluetooth RFCOMM ("bt", Linux + BlueZ only); peers "MAC/channel"
 * name=<n> overrides the reported transport name. */
#ifndef RUPX_TCP_H
#define RUPX_TCP_H

#include "rupx/transport.h"

extern const rupx_transport_ops rupx_tcp_ops;

/* The port actually bound by "listen", or 0 if not listening. */
uint16_t rupx_tcp_listen_port(const rupx_transport *t);

#endif
