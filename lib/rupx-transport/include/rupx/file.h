/* File / USB transport (T088): HIGH bandwidth, STORE_FORWARD. Each outgoing envelope becomes a
 * one-envelope .rupxb bundle in <dir>/out; bundles dropped into <dir>/in (from a USB stick, an
 * SD card, a shared folder) are delivered and renamed to .done. Config: "net=...;dir=PATH". */
#ifndef RUPX_FILE_TRANSPORT_H
#define RUPX_FILE_TRANSPORT_H

#include "rupx/transport.h"

extern const rupx_transport_ops rupx_file_ops;

#endif
