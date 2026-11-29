/* TCP transport plugin (contract: transport-plugin.md). POSIX sockets.
 *
 * Config: "net=<mainnet|testnet|regtest>;listen=<ip>:<port>" — listen is optional (outbound
 * only if omitted); port 0 picks a free port (see rupx_tcp_listen_port). Peers are "ip:port". */
#ifndef RUPX_TCP_H
#define RUPX_TCP_H

#include "rupx/transport.h"

extern const rupx_transport_ops rupx_tcp_ops;

/* The port actually bound by "listen", or 0 if not listening. */
uint16_t rupx_tcp_listen_port(const rupx_transport *t);

#endif
