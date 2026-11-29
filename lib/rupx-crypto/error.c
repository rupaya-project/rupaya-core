#include "rupx/error.h"

static const char *const names[] = {
    "OK", "TRUNCATED", "NONMINIMAL", "OVERFLOW", "TOO_LONG", "BUFFER_FULL",
    "INVALID_SIG", "INVALID_KEY",
    "TRAILING_DATA", "TX_TOO_LARGE", "NO_INPUTS", "NO_OUTPUTS", "TOO_MANY", "RANGE",
    "AMOUNT_RANGE", "NULL_DATA_AMOUNT", "OUTPUT_TYPE", "COINBASE_FORM", "SCRIPT_HASH",
    "MISSING_INPUT", "DUPLICATE_INPUT", "IMMATURE", "OUTPUTS_EXCEED_INPUTS", "LOCKED",
    "SCRIPT_SIZE", "PUSH_SIZE", "STACK_SIZE", "IF_DEPTH", "BUDGET", "BAD_OPCODE", "NUM_ENCODING",
    "NUM_OVERFLOW", "MINIMALIF", "STACK_UNDERFLOW", "UNBALANCED_IF", "VERIFY", "RETURN",
    "EQUALVERIFY", "NUMEQUALVERIFY", "CHECKSIGVERIFY", "BAD_PUBKEY", "LOCKTIME", "SEQUENCE",
    "CLEANSTACK", "EVAL_FALSE",
    "BLOCK_TOO_LARGE", "NO_TXS", "BAD_COINBASE", "BAD_MERKLE", "BAD_WITNESS_COMMITMENT",
    "POW_TYPE", "BAD_TARGET", "BAD_POW", "BAD_PREV", "TIME_TOO_OLD", "TIME_TOO_NEW",
    "BAD_COINBASE_AMOUNT",
    "BAD_MAGIC", "BAD_CHECKSUM", "IO", "BAD_CONFIG",
    "MEMPOOL_CONFLICT", "FEE_TOO_LOW", "ALREADY_KNOWN", "MEMPOOL_FULL",
    "CAPACITY",
};

const char *rupx_err_name(int err) {
    return (err >= 0 && err < RUPX_ERR_COUNT_) ? names[err] : "UNKNOWN";
}

/* Compile-time check that every error code has a name. */
typedef char rupx_err_names_complete[sizeof names / sizeof names[0] == RUPX_ERR_COUNT_ ? 1 : -1];
