/* T089: the SMS gateway against a fake GSM modem on a pseudo-terminal: inbound binary and text
 * (single and concatenated) messages become envelopes and are deleted from the SIM; outbound
 * envelopes leave as SMS-SUBMIT PDUs that reassemble to the original. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#else
#define _XOPEN_SOURCE 600
#endif
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx_test.h"
#include "smsgw.h"

/* ---------------- fake modem ---------------- */
static int master = -1;
static volatile int stop_modem;
static char inbox[8][400];
static int n_inbox, deleted;
static char submitted[8][400];
static int n_submitted;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void say(const char *s) {
    if (write(master, s, strlen(s)) < 0) { /* test will time out */ }
}

static void *modem(void *arg) {
    char line[4096];
    size_t n = 0;
    (void)arg;
    while (!stop_modem) {
        char c;
        ssize_t r = read(master, &c, 1);
        if (r <= 0) break;
        if (c != '\r') {
            if (n < sizeof line - 1) line[n++] = c;
            continue;
        }
        line[n] = '\0';
        n = 0;
        pthread_mutex_lock(&lock);
        if (strncmp(line, "AT+CMGL=", 8) == 0) {
            int i;
            char buf[512];
            for (i = 0; i < n_inbox; i++) {
                if (!inbox[i][0]) continue;
                snprintf(buf, sizeof buf, "\r\n+CMGL: %d,0,,%zu\r\n%s", i, strlen(inbox[i]) / 2 - 1, inbox[i]);
                say(buf);
            }
            say("\r\n\r\nOK\r\n");
        } else if (strncmp(line, "AT+CMGD=", 8) == 0) {
            int i = atoi(line + 8);
            if (i >= 0 && i < n_inbox) inbox[i][0] = '\0';
            deleted++;
            say("\r\nOK\r\n");
        } else if (strncmp(line, "AT+CMGS=", 8) == 0) {
            size_t k = 0;
            say("\r\n> ");
            while (k < sizeof submitted[0] - 1 && read(master, &c, 1) == 1 && c != 0x1A) submitted[n_submitted][k++] = c;
            submitted[n_submitted++][k] = '\0';
            say("\r\n+CMGS: 7\r\n\r\nOK\r\n");
        } else {
            say("\r\nOK\r\n");
        }
        pthread_mutex_unlock(&lock);
    }
    return NULL;
}

/* ---------------- independent PDU builders for the test ---------------- */
static void hex(const uint8_t *p, size_t n, char *out) {
    size_t i;
    for (i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02X", p[i]);
}

/* SMS-DELIVER from +447700900123. dcs 0x04 = 8-bit (ud raw); dcs 0x00 = 7-bit (text packed). */
static void deliver_pdu(int udhi, uint8_t dcs, const uint8_t *udh, size_t udh_len, const uint8_t *body, size_t body_len,
                        char *out) {
    static const uint8_t head[] = {0x00, 0x00, 0x0C, 0x91, 0x44, 0x77, 0x00, 0x09, 0x10, 0x32, 0x00};
    uint8_t p[300];
    size_t n = sizeof head;
    memcpy(p, head, n);
    p[1] = udhi ? 0x44 : 0x04; /* SMS-DELIVER, more-messages flag, UDHI */
    p[n++] = dcs;
    memset(p + n, 0x11, 7); /* timestamp */
    n += 7;
    if (dcs == 0x04) {
        p[n++] = (uint8_t)(udh_len + body_len);
        if (udh_len) memcpy(p + n, udh, udh_len); /* udh may be NULL when empty */
        memcpy(p + n + udh_len, body, body_len);
        n += udh_len + body_len;
    } else {
        /* Septets: UDH octets, fill bits to the next septet boundary, then 7-bit characters. */
        size_t hdr_septets = (udh_len * 8 + 6) / 7, total = hdr_septets + body_len, octets = (total * 7 + 7) / 8, k;
        uint8_t *ud = p + n + 1;
        p[n] = (uint8_t)total;
        memset(ud, 0, octets);
        if (udh_len) memcpy(ud, udh, udh_len);
        for (k = 0; k < body_len; k++) {
            size_t bit = (hdr_septets + k) * 7;
            unsigned v = body[k] == '$' ? 0x02 : body[k];
            ud[bit / 8] |= (uint8_t)(v << (bit % 8));
            if (bit % 8 > 1) ud[bit / 8 + 1] |= (uint8_t)(v >> (8 - bit % 8));
        }
        n += 1 + octets;
    }
    hex(p, n, out);
}

static uint8_t got[4][1200];
static size_t got_len[4];
static char got_from[4][24];

RUPX_TEST(test_gateway) {
    rupx_transport gw = {&rupx_smsgw_ops, NULL, 0};
    pthread_t tid;
    char cfg[300];
    uint8_t pay[300], small[80], pbody[200], sbody[60];
    rupx_writer w;
    size_t plen, slen, i, n;
    rupx_sms_segment segs[RUPX_SMS_MAX_SEGMENTS];
    char text[400];
    int k, received = 0;

    master = posix_openpt(O_RDWR | O_NOCTTY);
    RUPX_CHECK(master >= 0 && grantpt(master) == 0 && unlockpt(master) == 0);
    pthread_create(&tid, NULL, modem, NULL);
    snprintf(cfg, sizeof cfg, "net=regtest;device=%s", ptsname(master));
    RUPX_CHECK_EQ_INT(gw.ops->open(&gw, cfg), 0);

    for (i = 0; i < sizeof pbody; i++) pbody[i] = (uint8_t)(i * 7);
    for (i = 0; i < sizeof sbody; i++) sbody[i] = (uint8_t)(255 - i);
    rupx_writer_init(&w, pay, sizeof pay);
    rupx_envelope_encode(&w, RUPX_NET_REGTEST, 0x08, pbody, 188); /* a payment-sized envelope */
    plen = w.len;
    rupx_writer_init(&w, small, sizeof small);
    rupx_envelope_encode(&w, RUPX_NET_REGTEST, 0x08, sbody, 40);
    slen = w.len;

    pthread_mutex_lock(&lock);
    rupx_sms_split(pay, plen, 0x21, segs, RUPX_SMS_MAX_SEGMENTS, &n); /* binary, 2 parts */
    for (i = 0; i < n; i++) deliver_pdu(1, 0x04, segs[i].ud, 6, segs[i].ud + 6, segs[i].len - 6, inbox[n_inbox++]);
    rupx_text_encode(small, slen, text, sizeof text);                 /* text, 1 part */
    deliver_pdu(0, 0x00, NULL, 0, (const uint8_t *)text, strlen(text), inbox[n_inbox++]);
    rupx_text_encode(pay, plen, text, sizeof text);                   /* text, 2 parts (as a phone splits it) */
    {
        size_t tl = strlen(text), half = 153;
        uint8_t udh1[6] = {5, 0, 3, 0x33, 2, 1}, udh2[6] = {5, 0, 3, 0x33, 2, 2};
        deliver_pdu(1, 0x00, udh2, 6, (const uint8_t *)text + half, tl - half, inbox[n_inbox++]); /* out of order */
        deliver_pdu(1, 0x00, udh1, 6, (const uint8_t *)text, half, inbox[n_inbox++]);
    }
    pthread_mutex_unlock(&lock);

    for (k = 0; k < 200 && received < 3; k++) {
        int r = gw.ops->recv(&gw, got_from[received], 24, got[received], sizeof got[0]);
        if (r > 0) got_len[received++] = (size_t)r;
        else usleep(10000);
    }
    RUPX_CHECK_EQ_INT(received, 3);
    RUPX_CHECK(got_len[0] == plen && memcmp(got[0], pay, plen) == 0 && strcmp(got_from[0], "+447700900123") == 0);
    RUPX_CHECK(got_len[1] == slen && memcmp(got[1], small, slen) == 0);
    RUPX_CHECK(got_len[2] == plen && memcmp(got[2], pay, plen) == 0);
    RUPX_CHECK_EQ_INT(deleted, 5); /* every message removed from the SIM after reading */

    /* Outbound: two SMS-SUBMIT PDUs that reassemble to the envelope. */
    RUPX_CHECK_EQ_INT(gw.ops->send(&gw, "+15550001234", pay, plen), 0);
    RUPX_CHECK_EQ_INT(n_submitted, 2);
    {
        rupx_sms_assembly a;
        uint8_t back[1200];
        size_t blen = 0;
        int done = 0;
        memset(&a, 0, sizeof a);
        for (k = 0; k < n_submitted; k++) {
            uint8_t p[300];
            size_t pl = 0, off;
            unsigned v;
            while (submitted[k][2 * pl] && sscanf(submitted[k] + 2 * pl, "%2x", &v) == 1) p[pl++] = (uint8_t)v;
            RUPX_CHECK(p[0] == 0x00 && p[1] == 0x41);          /* default SMSC; SUBMIT with UDHI */
            RUPX_CHECK(p[3] == 11 && p[4] == 0x91);             /* 11 digits, international */
            off = 5 + (11 + 1) / 2;
            RUPX_CHECK(p[off + 1] == 0x04);                     /* 8-bit data */
            done = rupx_sms_add(&a, RUPX_NET_REGTEST, p + off + 3, p[off + 2], back, sizeof back, &blen);
        }
        RUPX_CHECK(done == 1 && blen == plen && memcmp(back, pay, plen) == 0);
    }
    gw.ops->close(&gw);
    stop_modem = 1;
    close(master);
    pthread_join(tid, NULL);
}

int main(void) {
    RUPX_RUN(test_gateway);
    return RUPX_TEST_RESULT();
}
