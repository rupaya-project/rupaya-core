/* SMS gateway transport (T089): a GSM modem driven with AT commands in PDU mode. LOW bandwidth,
 * STORE_FORWARD, peers are phone numbers ("+15551234567"). Incoming messages are either binary
 * concatenated segments (rupx_sms_*) or text "RUPX:" + base45 in the GSM 7-bit alphabet, so any
 * phone can submit a payment by text. Gateways are untrusted: they can drop or delay messages,
 * never alter them undetected (every envelope is checksummed and every transaction signed).
 * Config: "net=...;device=/dev/ttyUSB0". */
#ifndef RUPXD_SMSGW_H
#define RUPXD_SMSGW_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/transport.h"

#define RUPX_SMSGW_POLL_SECONDS 5
#define RUPX_SMSGW_MAX_PAYLOAD (8 * 134)

extern const rupx_transport_ops rupx_smsgw_ops;

/* PDU helpers, exposed for tests. Returns the TPDU length (excluding the SMSC octet) or -1. */
long rupx_pdu_submit(const char *number, const uint8_t *ud, size_t ud_len, int udhi, uint8_t *pdu, size_t cap);
/* Parse an SMS-DELIVER PDU (with its SMSC prefix). For 7-bit messages, ud receives one ASCII
 * byte per septet after any UDH (which is copied first as raw octets). Returns 0 or -1. */
int rupx_pdu_deliver(const uint8_t *pdu, size_t len, char *number, size_t ncap, uint8_t *ud, size_t ucap,
                     size_t *ud_len, int *udhi, int *seven_bit);

#endif
