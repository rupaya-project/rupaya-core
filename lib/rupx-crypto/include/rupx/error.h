/* Error codes shared by all units. Names match SPEC.md and test-vector "ERR:<code>" strings. */
#ifndef RUPX_ERROR_H
#define RUPX_ERROR_H

typedef enum {
    RUPX_OK = 0,
    /* §1 encoding */
    RUPX_ERR_TRUNCATED,
    RUPX_ERR_NONMINIMAL,
    RUPX_ERR_OVERFLOW,
    RUPX_ERR_TOO_LONG,
    RUPX_ERR_BUFFER_FULL,
    /* §1.5 signatures */
    RUPX_ERR_INVALID_SIG,
    RUPX_ERR_INVALID_KEY,
    RUPX_ERR_COUNT_ /* keep last */
} rupx_err;

/* Stable name, e.g. "NONMINIMAL"; "UNKNOWN" for out-of-range values. */
const char *rupx_err_name(int err);

#endif
