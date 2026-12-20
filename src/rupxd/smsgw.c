#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "smsgw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32 /* no serial modem on Windows: the transport refuses to open there */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#endif

#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx/os.h"

#define MAX_SENDERS 32
#define AT_TIMEOUT_MS 5000

typedef struct {
    char number[24];
    rupx_sms_assembly bin;
    char text[RUPX_SMS_MAX_SEGMENTS][160];
    uint8_t text_got[RUPX_SMS_MAX_SEGMENTS], text_ref, text_total;
} sender;

typedef struct {
    rupx_net net;
    int fd;
    uint64_t last_poll;
    uint8_t ref;
    sender senders[MAX_SENDERS];
    size_t n_senders;
    uint8_t ready[4][RUPX_SMSGW_MAX_PAYLOAD + 64]; /* complete envelopes waiting for recv */
    size_t ready_len[4], n_ready;
    char ready_from[4][24];
} gw_state;

/* ---- PDU encoding (3GPP TS 23.040) ---- */
static int put_number(const char *num, uint8_t *out, size_t cap, size_t *n) {
    size_t digits = 0, i, o = 2;
    int intl = num[0] == '+';
    const char *d = num + intl;
    for (i = 0; d[i]; i++)
        if (d[i] < '0' || d[i] > '9') return -1;
    digits = i;
    if (digits == 0 || digits > 20 || 2 + (digits + 1) / 2 > cap) return -1;
    out[0] = (uint8_t)digits;
    out[1] = intl ? 0x91 : 0x81;
    for (i = 0; i < digits; i += 2) { /* semi-octets, low nibble first, F-padded */
        uint8_t lo = (uint8_t)(d[i] - '0'), hi = i + 1 < digits ? (uint8_t)(d[i + 1] - '0') : 0x0F;
        out[o++] = (uint8_t)(hi << 4 | lo);
    }
    *n = o;
    return 0;
}

long rupx_pdu_submit(const char *number, const uint8_t *ud, size_t ud_len, int udhi, uint8_t *pdu, size_t cap) {
    size_t n = 0, da;
    if (ud_len > 140 || cap < 2 + 12 + 4 + ud_len) return -1;
    pdu[n++] = 0x00;                          /* SMSC: modem default */
    pdu[n++] = (uint8_t)(0x01 | (udhi ? 0x40 : 0)); /* SMS-SUBMIT, UDHI */
    pdu[n++] = 0x00;                          /* message reference: modem assigns */
    if (put_number(number, pdu + n, cap - n, &da)) return -1;
    n += da;
    pdu[n++] = 0x00; /* PID */
    pdu[n++] = 0x04; /* DCS: 8-bit data */
    pdu[n++] = (uint8_t)ud_len;
    memcpy(pdu + n, ud, ud_len);
    n += ud_len;
    return (long)(n - 1); /* AT+CMGS takes the length without the SMSC octet */
}

static char gsm7(uint8_t v) {
    /* Only base45's characters matter here; in the GSM default alphabet they equal ASCII except '$'. */
    if (v == 0x02) return '$';
    return v >= 0x20 && v < 0x7f ? (char)v : '?';
}

int rupx_pdu_deliver(const uint8_t *p, size_t len, char *number, size_t ncap, uint8_t *ud, size_t ucap,
                     size_t *ud_len, int *udhi, int *seven_bit) {
    size_t i = 0, digits, octets, k, udl, start_septet;
    uint8_t dcs, first;
    if (len < 1 || (i = 1 + p[0]) >= len) return -1; /* skip SMSC */
    first = p[i++];
    if ((first & 0x03) != 0x00) return -1;            /* not SMS-DELIVER */
    *udhi = (first & 0x40) != 0;
    if (i + 2 > len) return -1;
    digits = p[i++];
    octets = (digits + 1) / 2;
    if (i + 1 + octets > len || digits + 2 > ncap) return -1;
    {
        size_t o = 0;
        if (p[i] == 0x91) number[o++] = '+';
        i++;
        for (k = 0; k < digits; k++) {
            uint8_t b = p[i + k / 2], nib = k % 2 ? b >> 4 : b & 0x0F;
            if (nib > 9) return -1;
            number[o++] = (char)('0' + nib);
        }
        number[o] = '\0';
        i += octets;
    }
    if (i + 2 + 7 + 1 > len) return -1;
    i++;             /* PID */
    dcs = p[i++];
    i += 7;          /* service-centre timestamp */
    udl = p[i++];
    if ((dcs & 0x0C) == 0x04) { /* 8-bit */
        *seven_bit = 0;
        if (i + udl > len || udl > ucap) return -1;
        memcpy(ud, p + i, udl);
        *ud_len = udl;
        return 0;
    }
    if ((dcs & 0x0C) != 0x00) return -1; /* UCS2 or reserved: not ours */
    *seven_bit = 1;
    {
        size_t ud_octets = (udl * 7 + 7) / 8, hdr = 0, o = 0;
        if (i + ud_octets > len) return -1;
        if (*udhi) {
            hdr = (size_t)p[i] + 1;
            if (hdr > ud_octets || hdr > ucap) return -1;
            memcpy(ud, p + i, hdr);
            o = hdr;
        }
        start_septet = (hdr * 8 + 6) / 7; /* the UDH is padded to a septet boundary */
        for (k = start_septet; k < udl; k++) {
            size_t bit = k * 7, byte = bit / 8, shift = bit % 8;
            unsigned v = p[i + byte] >> shift;
            if (shift > 1 && byte + 1 < ud_octets) v |= (unsigned)p[i + byte + 1] << (8 - shift);
            if (o == ucap) return -1;
            ud[o++] = (uint8_t)gsm7((uint8_t)(v & 0x7F));
        }
        *ud_len = o;
    }
    return 0;
}

/* ---- AT command I/O ---- */
#ifdef _WIN32
static int at_read_until(int fd, char *buf, size_t cap, const char *want, int timeout_ms) {
    (void)fd; (void)cap; (void)want; (void)timeout_ms;
    buf[0] = '\0';
    return -1;
}
#else
static int at_read_until(int fd, char *buf, size_t cap, const char *want, int timeout_ms) {
    size_t n = 0;
    buf[0] = '\0';
    for (;;) {
        struct pollfd pf;
        ssize_t r;
        pf.fd = fd;
        pf.events = POLLIN;
        if (poll(&pf, 1, timeout_ms) != 1) return -1;
        if ((r = read(fd, buf + n, cap - 1 - n)) <= 0) return -1;
        n += (size_t)r;
        buf[n] = '\0';
        if (strstr(buf, want)) return (int)n;
        if (strstr(buf, "\r\nERROR") || strstr(buf, "+CMS ERROR")) return -1;
        if (n == cap - 1) return -1;
    }
}

#endif

static int at_cmd(int fd, const char *cmd, char *reply, size_t cap) {
    if (write(fd, cmd, strlen(cmd)) != (ssize_t)strlen(cmd)) return -1;
    return at_read_until(fd, reply, cap, "\r\nOK\r\n", AT_TIMEOUT_MS);
}

static rupx_transport_caps gw_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    (void)t;
    c.name = "sms";
    c.bandwidth = RUPX_BW_LOW;
    c.direction = RUPX_DIR_DUPLEX;
    c.latency = RUPX_LAT_STORE_FORWARD;
    c.max_payload = RUPX_SMSGW_MAX_PAYLOAD;
    return c;
}

static int cfg_get(const char *cfg, const char *key, char *out, size_t cap) {
    const char *p = strstr(cfg, key), *e;
    size_t n;
    if (!p || p[strlen(key)] != '=') return 0;
    p += strlen(key) + 1;
    e = strchr(p, ';');
    n = e ? (size_t)(e - p) : strlen(p);
    if (n >= cap) return 0;
    memcpy(out, p, n);
    out[n] = '\0';
    return 1;
}

static int gw_open(rupx_transport *t, const char *cfg) {
    gw_state *s = calloc(1, sizeof *s);
    char dev[256], net[16], reply[512];
#ifndef _WIN32
    struct termios tio;
#endif
    if (!s) return -RUPX_ERR_IO;
    t->impl = s;
    s->fd = -1;
    if (!cfg_get(cfg, "device", dev, sizeof dev) || !cfg_get(cfg, "net", net, sizeof net)) return -RUPX_ERR_BAD_CONFIG;
    s->net = strcmp(net, "mainnet") == 0 ? RUPX_NET_MAINNET : strcmp(net, "testnet") == 0 ? RUPX_NET_TESTNET : RUPX_NET_REGTEST;
#ifdef _WIN32
    (void)reply;
    fprintf(stderr, "rupxd: the SMS gateway (-sms) is not available on Windows\n");
    return -RUPX_ERR_BAD_CONFIG;
#else
    if ((s->fd = open(dev, O_RDWR | O_NOCTTY)) < 0) return -RUPX_ERR_IO;
    if (tcgetattr(s->fd, &tio) == 0) { /* raw 8N1, 115200 (ignored by USB modems and ptys) */
        tio.c_iflag &= (tcflag_t) ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
        tio.c_oflag &= (tcflag_t)~OPOST;
        tio.c_lflag &= (tcflag_t) ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
        tio.c_cflag &= (tcflag_t) ~(CSIZE | PARENB);
        tio.c_cflag |= CS8 | CLOCAL | CREAD;
        cfsetispeed(&tio, B115200);
        cfsetospeed(&tio, B115200);
        tcsetattr(s->fd, TCSANOW, &tio);
    }
    if (at_cmd(s->fd, "AT\r", reply, sizeof reply) < 0 || at_cmd(s->fd, "ATE0\r", reply, sizeof reply) < 0 ||
        at_cmd(s->fd, "AT+CMGF=0\r", reply, sizeof reply) < 0)
        return -RUPX_ERR_IO;
    return 0;
#endif
}

static int gw_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    gw_state *s = t->impl;
    rupx_sms_segment segs[RUPX_SMS_MAX_SEGMENTS];
    size_t n, i;
    if (rupx_sms_split(env, len, s->ref++, segs, RUPX_SMS_MAX_SEGMENTS, &n)) return -RUPX_ERR_TOO_LONG;
    for (i = 0; i < n; i++) {
        uint8_t pdu[200];
        char cmd[32], hex[420], reply[256];
        long tl = rupx_pdu_submit(peer, segs[i].ud, segs[i].len, 1, pdu, sizeof pdu);
        size_t k;
        if (tl < 0) return -RUPX_ERR_BAD_CONFIG;
        for (k = 0; k < (size_t)tl + 1; k++) snprintf(hex + 2 * k, 3, "%02X", pdu[k]);
        hex[2 * (tl + 1)] = 0x1A; /* Ctrl-Z ends the PDU */
        hex[2 * (tl + 1) + 1] = '\0';
        snprintf(cmd, sizeof cmd, "AT+CMGS=%ld\r", tl);
        if (write(s->fd, cmd, strlen(cmd)) < 0 || at_read_until(s->fd, reply, sizeof reply, "> ", AT_TIMEOUT_MS) < 0 ||
            write(s->fd, hex, strlen(hex)) < 0 || at_read_until(s->fd, reply, sizeof reply, "\r\nOK\r\n", 30000) < 0)
            return -RUPX_ERR_IO;
    }
    return 0;
}

static sender *sender_for(gw_state *s, const char *number) {
    size_t i;
    for (i = 0; i < s->n_senders; i++)
        if (strcmp(s->senders[i].number, number) == 0) return &s->senders[i];
    i = s->n_senders < MAX_SENDERS ? s->n_senders++ : (size_t)(rand() % MAX_SENDERS); /* evict at random */
    memset(&s->senders[i], 0, sizeof s->senders[i]);
    snprintf(s->senders[i].number, sizeof s->senders[i].number, "%s", number);
    return &s->senders[i];
}

static void deliver(gw_state *s, const char *from, const uint8_t *env, size_t len) {
    if (s->n_ready == 4 || len > sizeof s->ready[0]) return;
    memcpy(s->ready[s->n_ready], env, len);
    s->ready_len[s->n_ready] = len;
    snprintf(s->ready_from[s->n_ready++], 24, "%s", from);
}

/* One incoming message: binary segment, or (possibly concatenated) "RUPX:" text. */
static void handle(gw_state *s, const char *from, const uint8_t *ud, size_t ud_len, int udhi, int seven) {
    sender *sd = sender_for(s, from);
    uint8_t env[RUPX_SMSGW_MAX_PAYLOAD + 64];
    size_t elen;
    if (!seven) {
        if (rupx_sms_add(&sd->bin, s->net, ud, ud_len, env, sizeof env, &elen) == 1) deliver(s, from, env, elen);
        return;
    }
    {
        uint8_t ref = 0, total = 1, seq = 1;
        size_t hdr = 0, i;
        char text[RUPX_SMS_MAX_SEGMENTS * 160 + 1];
        long n;
        if (udhi) {
            hdr = (size_t)ud[0] + 1;
            if (hdr >= 6 && ud[1] == 0x00 && ud[2] == 0x03) {
                ref = ud[3];
                total = ud[4];
                seq = ud[5];
            }
        }
        if (total == 0 || total > RUPX_SMS_MAX_SEGMENTS || seq == 0 || seq > total || ud_len - hdr >= 160) return;
        if (sd->text_ref != ref || sd->text_total != total) {
            memset(sd->text_got, 0, sizeof sd->text_got);
            sd->text_ref = ref;
            sd->text_total = total;
        }
        memcpy(sd->text[seq - 1], ud + hdr, ud_len - hdr);
        sd->text[seq - 1][ud_len - hdr] = '\0';
        sd->text_got[seq - 1] = 1;
        for (i = 0; i < total; i++)
            if (!sd->text_got[i]) return;
        text[0] = '\0';
        for (i = 0; i < total; i++) strcat(text, sd->text[i]);
        sd->text_total = 0;
        if ((n = rupx_text_decode(text, env, sizeof env)) > 0) {
            uint8_t type;
            const uint8_t *pl;
            size_t plen, used;
            if (rupx_envelope_decode(s->net, env, (size_t)n, &type, &pl, &plen, &used) == RUPX_OK && used == (size_t)n)
                deliver(s, from, env, (size_t)n);
        }
    }
}

static void poll_modem(gw_state *s) {
    static char reply[65536];
    char *line, *save = NULL;
    int ids[64], n_ids = 0, k;
    if (at_cmd(s->fd, "AT+CMGL=4\r", reply, sizeof reply) < 0) return; /* 4 = all messages */
    for (line = strtok_r(reply, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        int idx;
        char *pdu_hex;
        uint8_t pdu[200], ud[200];
        size_t plen = 0, ud_len;
        int udhi, seven;
        char from[24];
        if (sscanf(line, "+CMGL: %d", &idx) != 1 || !(pdu_hex = strtok_r(NULL, "\r\n", &save))) continue;
        while (pdu_hex[2 * plen] && pdu_hex[2 * plen + 1] && plen < sizeof pdu) {
            unsigned v;
            if (sscanf(pdu_hex + 2 * plen, "%2x", &v) != 1) break;
            pdu[plen++] = (uint8_t)v;
        }
        if (n_ids < 64) ids[n_ids++] = idx;
        if (rupx_pdu_deliver(pdu, plen, from, sizeof from, ud, sizeof ud, &ud_len, &udhi, &seven) == 0)
            handle(s, from, ud, ud_len, udhi, seven);
    }
    for (k = 0; k < n_ids; k++) { /* read once, then delete from the SIM */
        char cmd[32];
        snprintf(cmd, sizeof cmd, "AT+CMGD=%d\r", ids[k]);
        at_cmd(s->fd, cmd, reply, sizeof reply);
    }
}

static int gw_recv(rupx_transport *t, char *peer, size_t peer_cap, uint8_t *buf, size_t cap) {
    gw_state *s = t->impl;
    uint64_t now = (uint64_t)time(NULL);
    size_t len;
    if (!s->n_ready && now >= s->last_poll + RUPX_SMSGW_POLL_SECONDS) {
        s->last_poll = now;
        poll_modem(s);
    }
    if (!s->n_ready) return 0;
    len = s->ready_len[0];
    if (len > cap) return -RUPX_ERR_BUFFER_FULL;
    memcpy(buf, s->ready[0], len);
    snprintf(peer, peer_cap, "%s", s->ready_from[0]);
    memmove(s->ready[0], s->ready[1], sizeof s->ready[0] * 3);
    memmove(s->ready_len, s->ready_len + 1, sizeof s->ready_len[0] * 3);
    memmove(s->ready_from[0], s->ready_from[1], sizeof s->ready_from[0] * 3);
    s->n_ready--;
    return (int)len;
}

static void gw_close(rupx_transport *t) {
    gw_state *s = t->impl;
    if (!s) return;
    if (s->fd >= 0) close(s->fd);
    free(s);
    t->impl = NULL;
}

const rupx_transport_ops rupx_smsgw_ops = {gw_caps, gw_open, gw_send, gw_recv, gw_close};
