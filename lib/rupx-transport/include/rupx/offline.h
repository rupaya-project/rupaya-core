/* Offline encodings for envelopes (research.md R-9): base45 text (QR codes, text SMS), .rupxb file
 * bundles, binary concatenated-SMS segments, and fountain-coded frames for animated QR codes. */
#ifndef RUPX_OFFLINE_H
#define RUPX_OFFLINE_H

#include <stddef.h>
#include <stdio.h>
#include <stdint.h>

#include "rupx/envelope.h"

/* ---- base45 (RFC 9285) ---- */
size_t rupx_base45_encoded_len(size_t n);
/* out must hold rupx_base45_encoded_len(n) + 1 bytes (NUL-terminated). */
void rupx_base45_encode(const uint8_t *in, size_t n, char *out);
/* Returns decoded length or -1 on invalid input. */
long rupx_base45_decode(const char *in, size_t n, uint8_t *out, size_t cap);

/* "RUPX:" + base45(envelope): the text carried by a QR code or a text SMS. */
#define RUPX_TEXT_PREFIX "RUPX:"
int rupx_text_encode(const uint8_t *env, size_t len, char *out, size_t cap);
long rupx_text_decode(const char *text, uint8_t *env, size_t cap);

/* ---- .rupxb bundles: "RUPXB01\n" | u8 net | envelopes (each self-delimiting, checksummed) ---- */
int rupx_bundle_write(const char *path, rupx_net net, const uint8_t *const *envs, const size_t *lens, size_t n);
/* The same, one envelope at a time (a whole chain need not fit in memory). The file appears under
 * its name only when rupx_bundle_end succeeds. */
typedef struct {
    FILE *f;
    char path[1024], tmp[1032];
    int ok;
} rupx_bundle_writer;
int rupx_bundle_begin(rupx_bundle_writer *w, const char *path, rupx_net net);
int rupx_bundle_add(rupx_bundle_writer *w, const uint8_t *env, size_t len);
int rupx_bundle_end(rupx_bundle_writer *w);
/* Calls cb for each whole envelope; returns the count, or a negative error. A truncated or corrupt
 * tail stops reading there (RUPX_ERR_TRUNCATED / BAD_CHECKSUM as a negative value) after the
 * envelopes before it have been delivered. */
typedef void (*rupx_bundle_cb)(void *ctx, const uint8_t *env, size_t len);
long rupx_bundle_read(const char *path, rupx_net net, rupx_bundle_cb cb, void *ctx);

/* ---- binary concatenated SMS: UDH 05 00 03 ref total seq + up to 134 data bytes ---- */
#define RUPX_SMS_DATA 134
#define RUPX_SMS_MAX_SEGMENTS 8
typedef struct {
    uint8_t ud[140]; /* user data: UDH + data */
    size_t len;
} rupx_sms_segment;
int rupx_sms_split(const uint8_t *env, size_t len, uint8_t ref, rupx_sms_segment *segs, size_t cap, size_t *n);
/* Reassembly of one sender's segments; feed segments in any order. */
typedef struct {
    uint8_t ref, total, have;
    uint8_t got[RUPX_SMS_MAX_SEGMENTS];
    uint8_t data[RUPX_SMS_MAX_SEGMENTS][RUPX_SMS_DATA];
    size_t len[RUPX_SMS_MAX_SEGMENTS];
} rupx_sms_assembly;
/* Returns 1 and the envelope when complete (checksum verified), 0 if more are needed, <0 on error. */
int rupx_sms_add(rupx_sms_assembly *a, rupx_net net, const uint8_t *ud, size_t ud_len, uint8_t *env, size_t cap,
                 size_t *env_len);

/* ---- fountain code (LT, robust soliton, peeling decoder) for animated QR ---- */
#define RUPX_FOUNTAIN_BLOCK 180 /* bytes of payload per frame: base45 frame fits a version-10 QR */
typedef struct {
    uint8_t buf[16 + RUPX_FOUNTAIN_BLOCK];
    size_t len;
} rupx_fountain_frame;
/* Frame `seq` of data (seq < k are the plain blocks; higher ones are XOR combinations). */
void rupx_fountain_frame_make(const uint8_t *data, size_t len, uint32_t seq, rupx_fountain_frame *f);
typedef struct rupx_fountain_decoder rupx_fountain_decoder;
rupx_fountain_decoder *rupx_fountain_new(void);
/* Feed one frame; returns 1 once the data is complete. */
int rupx_fountain_add(rupx_fountain_decoder *d, const uint8_t *frame, size_t len);
const uint8_t *rupx_fountain_data(const rupx_fountain_decoder *d, size_t *len);
void rupx_fountain_free(rupx_fountain_decoder *d);

#endif
