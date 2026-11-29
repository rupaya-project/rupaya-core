#include "rupx/error.h"

static const char *const names[RUPX_ERR_COUNT_] = {
    "OK", "TRUNCATED", "NONMINIMAL", "OVERFLOW", "TOO_LONG", "BUFFER_FULL",
    "INVALID_SIG", "INVALID_KEY",
    "TRAILING_DATA", "TX_TOO_LARGE", "NO_INPUTS", "NO_OUTPUTS", "TOO_MANY", "RANGE",
    "AMOUNT_RANGE", "NULL_DATA_AMOUNT", "OUTPUT_TYPE", "COINBASE_FORM", "SCRIPT_HASH",
    "MISSING_INPUT", "DUPLICATE_INPUT", "IMMATURE", "OUTPUTS_EXCEED_INPUTS", "LOCKED",
    "CAPACITY",
};

const char *rupx_err_name(int err) {
    return (err >= 0 && err < RUPX_ERR_COUNT_) ? names[err] : "UNKNOWN";
}
