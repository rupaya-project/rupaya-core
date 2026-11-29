/* QR transport (T087): TINY, STORE_FORWARD. Outgoing envelopes become "RUPX:" base45 text plus an
 * SVG QR code in <dir>/out for a person to show; incoming text (from any phone camera app, or a
 * QR scanner) is read from <dir>/in/ *.txt and the file renamed to .done. Config: "net=...;dir=PATH".
 * Capacity: a version-10, ECC-M QR holds 311 alphanumeric characters = 204 envelope bytes. */
#ifndef RUPX_QR_H
#define RUPX_QR_H

#include <stddef.h>
#include <stdio.h>

#include "rupx/transport.h"

#define RUPX_QR_MAX_VERSION 10
#define RUPX_QR_MAX_ENVELOPE 204

extern const rupx_transport_ops rupx_qr_ops;

/* Render text as an SVG QR code (ECC level M, alphanumeric). *version receives the QR version. */
int rupx_qr_svg(const char *text, const char *path, int *version);
/* Terminal rendering with Unicode half blocks (two module rows per line). */
int rupx_qr_print(const char *text, FILE *out, int *version);

#endif
