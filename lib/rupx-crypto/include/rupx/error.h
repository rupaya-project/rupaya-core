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
    /* §2 transactions */
    RUPX_ERR_TRAILING_DATA,
    RUPX_ERR_TX_TOO_LARGE,
    RUPX_ERR_NO_INPUTS,
    RUPX_ERR_NO_OUTPUTS,
    RUPX_ERR_TOO_MANY,
    RUPX_ERR_RANGE,
    RUPX_ERR_AMOUNT_RANGE,
    RUPX_ERR_NULL_DATA_AMOUNT,
    RUPX_ERR_OUTPUT_TYPE,
    RUPX_ERR_COINBASE_FORM,
    RUPX_ERR_SCRIPT_HASH,
    RUPX_ERR_MISSING_INPUT,
    RUPX_ERR_DUPLICATE_INPUT,
    RUPX_ERR_IMMATURE,
    RUPX_ERR_OUTPUTS_EXCEED_INPUTS,
    RUPX_ERR_LOCKED,
    /* §3 script VM */
    RUPX_ERR_SCRIPT_SIZE,
    RUPX_ERR_PUSH_SIZE,
    RUPX_ERR_STACK_SIZE,
    RUPX_ERR_IF_DEPTH,
    RUPX_ERR_BUDGET,
    RUPX_ERR_BAD_OPCODE,
    RUPX_ERR_NUM_ENCODING,
    RUPX_ERR_NUM_OVERFLOW,
    RUPX_ERR_MINIMALIF,
    RUPX_ERR_STACK_UNDERFLOW,
    RUPX_ERR_UNBALANCED_IF,
    RUPX_ERR_VERIFY,
    RUPX_ERR_RETURN,
    RUPX_ERR_EQUALVERIFY,
    RUPX_ERR_NUMEQUALVERIFY,
    RUPX_ERR_CHECKSIGVERIFY,
    RUPX_ERR_BAD_PUBKEY,
    RUPX_ERR_LOCKTIME,
    RUPX_ERR_SEQUENCE,
    RUPX_ERR_CLEANSTACK,
    RUPX_ERR_EVAL_FALSE,
    /* §4–§5 blocks and consensus */
    RUPX_ERR_BLOCK_TOO_LARGE,
    RUPX_ERR_NO_TXS,
    RUPX_ERR_BAD_COINBASE,
    RUPX_ERR_BAD_MERKLE,
    RUPX_ERR_BAD_WITNESS_COMMITMENT,
    RUPX_ERR_POW_TYPE,
    RUPX_ERR_BAD_TARGET,
    RUPX_ERR_BAD_POW,
    RUPX_ERR_BAD_PREV,
    RUPX_ERR_TIME_TOO_OLD,
    RUPX_ERR_TIME_TOO_NEW,
    RUPX_ERR_BAD_COINBASE_AMOUNT,
    /* §6 envelope */
    RUPX_ERR_BAD_MAGIC,
    RUPX_ERR_BAD_CHECKSUM,
    /* Transports (not consensus) */
    RUPX_ERR_IO,
    RUPX_ERR_BAD_CONFIG,
    /* Mempool relay policy (not consensus) */
    RUPX_ERR_MEMPOOL_CONFLICT,
    RUPX_ERR_FEE_TOO_LOW,
    RUPX_ERR_ALREADY_KNOWN,
    RUPX_ERR_MEMPOOL_FULL,
    /* §9 silent payments (wallet protocol) */
    RUPX_ERR_SP_NOT_ELIGIBLE,
    /* Implementation limit (not a consensus rule): caller-supplied arrays too small. */
    RUPX_ERR_CAPACITY,
    RUPX_ERR_COUNT_ /* keep last */
} rupx_err;

/* Stable name, e.g. "NONMINIMAL"; "UNKNOWN" for out-of-range values. */
const char *rupx_err_name(int err);

#endif
