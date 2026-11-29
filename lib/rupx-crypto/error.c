#include "rupx/error.h"

static const char *const names[RUPX_ERR_COUNT_] = {
    "OK", "TRUNCATED", "NONMINIMAL", "OVERFLOW", "TOO_LONG", "BUFFER_FULL",
    "INVALID_SIG", "INVALID_KEY",
};

const char *rupx_err_name(int err) {
    return (err >= 0 && err < RUPX_ERR_COUNT_) ? names[err] : "UNKNOWN";
}
