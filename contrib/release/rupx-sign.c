/* Release signing with SLH-DSA-SHA2-128s (SPEC.md §1.5), replacing OpenSSH keys (FR-031, T138).
 *   rupx-sign keygen <secret key file>          prints the public key (hex)
 *   rupx-sign sign <secret key file> <file> <signature out>
 *   rupx-sign verify <public key hex> <file> <signature file>
 * Signs H_"RUPX/release"(file); keys and signatures are hex text. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/slhdsa.h"

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* A volatile write loop, so the compiler cannot drop the wipe of a secret. */
static void wipe(void *p, size_t n) {
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

static int unhex(const char *s, uint8_t *out, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        int a = hexval(s[2 * i]), b = a < 0 ? -1 : hexval(s[2 * i + 1]);
        if (b < 0) return 0;
        out[i] = (uint8_t)(a << 4 | b);
    }
    return s[2 * n] == 0 || s[2 * n] == '\n';
}

/* Rejects short files and trailing garbage: only an optional final newline may follow the digits. */
static int read_hex_file(const char *path, uint8_t *out, size_t n) {
    static char buf[2 * RUPX_SLHDSA_SIG_LEN + 4];
    FILE *f = fopen(path, "r");
    size_t got = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
    int ok;
    if (f) fclose(f);
    buf[got] = 0;
    ok = (got == 2 * n || (got == 2 * n + 1 && buf[2 * n] == '\n')) && unhex(buf, out, n);
    wipe(buf, sizeof buf);
    return ok;
}

static void write_hex(FILE *f, const uint8_t *p, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) fprintf(f, "%02x", p[i]);
    fputc('\n', f);
}

static int file_hash(const char *path, uint8_t h[32]) {
    rupx_sha256_ctx c;
    uint8_t buf[65536];
    size_t n;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    rupx_sha256_init_tagged(&c, "RUPX/release");
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) rupx_sha256_write(&c, buf, n);
    if (ferror(f)) { fclose(f); return 0; }
    fclose(f);
    rupx_sha256_final(&c, h);
    return 1;
}

int main(int argc, char **argv) {
    static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
    uint8_t sk[64], pk[32], seed[48], h[32];
    if (argc == 3 && strcmp(argv[1], "keygen") == 0) {
        FILE *r = fopen("/dev/urandom", "rb"), *o;
        int fd;
        if (!r || fread(seed, 1, 48, r) != 48) {
            wipe(seed, sizeof seed);
            return 2;
        }
        fclose(r);
        rupx_slhdsa_keygen(seed, pk, sk);
        wipe(seed, sizeof seed);
        if ((fd = open(argv[2], O_WRONLY | O_CREAT | O_EXCL, 0600)) < 0) {
            fprintf(stderr, "cannot create %s (it must not exist)\n", argv[2]);
            wipe(sk, sizeof sk);
            return 2;
        }
        if (!(o = fdopen(fd, "w"))) {
            fprintf(stderr, "cannot open %s for writing\n", argv[2]);
            close(fd);
            unlink(argv[2]);
            wipe(sk, sizeof sk);
            return 2;
        }
        write_hex(o, sk, 64);
        wipe(sk, sizeof sk);
        if ((ferror(o) != 0) + (fclose(o) != 0)) {
            unlink(argv[2]);
            return 2;
        }
        write_hex(stdout, pk, 32);
        return 0;
    }
    if (argc == 5 && strcmp(argv[1], "sign") == 0) {
        FILE *o;
        if (!read_hex_file(argv[2], sk, 64) || !file_hash(argv[3], h)) { fprintf(stderr, "cannot read key or file\n"); wipe(sk, sizeof sk); return 2; }
        rupx_slhdsa_sign(sk, h, 32, sig);
        wipe(sk, sizeof sk);
        if (!(o = fopen(argv[4], "w"))) return 2;
        write_hex(o, sig, sizeof sig);
        return fclose(o) == 0 ? 0 : 2;
    }
    if (argc == 5 && strcmp(argv[1], "verify") == 0) {
        if (!unhex(argv[2], pk, 32) || !file_hash(argv[3], h) || !read_hex_file(argv[4], sig, sizeof sig) ||
            rupx_slhdsa_verify(pk, h, 32, sig) != RUPX_OK) {
            puts("BAD");
            return 1;
        }
        puts("good");
        return 0;
    }
    fprintf(stderr, "usage: rupx-sign keygen <key> | sign <key> <file> <sig> | verify <pubhex> <file> <sig>\n");
    return 2;
}
