/* SPEC.md §3: the Rupaya script VM. Depends only on rupx-crypto; no heap; bounded time. */
#ifndef RUPX_VM_H
#define RUPX_VM_H

#include <stddef.h>
#include <stdint.h>

#define RUPX_VM_MAX_SCRIPT 10000
#define RUPX_VM_MAX_PUSH 520
#define RUPX_VM_MAX_STACK 1000 /* main stack + alt-stack */
#define RUPX_VM_MAX_IF_DEPTH 32
#define RUPX_VM_BASE_BUDGET 50
#define RUPX_LOCKTIME_THRESHOLD 500000000u

/* §3.1: everything the VM may know. */
typedef struct {
    const uint8_t *sighash; /* 32 bytes: sighash_i (§2.6) */
    uint64_t locktime;      /* transaction locktime */
    uint32_t sequence;      /* this input's sequence */
} rupx_vm_ctx;

/* A stack item: points into the witness/script, or (ptr == NULL) holds a computed value inline. */
typedef struct {
    const uint8_t *ptr;
    uint16_t len;
    uint8_t buf[32];
} rupx_vm_item;

/* Caller-supplied working memory (~48 KB). Main stack grows up from slot 0, alt-stack grows
 * down from the last slot, so together they can never exceed RUPX_VM_MAX_STACK. */
typedef struct {
    rupx_vm_item slot[RUPX_VM_MAX_STACK];
    size_t n_main;
    size_t n_alt;
} rupx_vm_workspace;

/* Run the script for one PAY_SCRIPT input. witness is that input's §2.1 witness serialization
 * (n_items varint, then items; the last item is the script). Returns RUPX_OK or a §3 error. */
int rupx_vm_run(rupx_vm_workspace *ws, const rupx_vm_ctx *ctx, const uint8_t *witness,
                size_t witness_len);

/* §3.4 numbers, exposed for tests and wallet script building. */
int rupx_num_decode(const uint8_t *p, size_t len, int64_t *out);
size_t rupx_num_encode(int64_t v, uint8_t out[9]);

#endif
