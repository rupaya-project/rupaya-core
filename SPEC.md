# Rupaya (RUPX) Protocol Specification

**Status**: Draft skeleton, v1 in progress. This document is normative. Where code and this
document disagree, this document is correct and the code has a bug.

The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119. Every rule is backed by
test vectors in `tests/vectors/`, named in the section that defines the rule. Every consensus
rule is also listed in [docs/shariah-rationale.md](docs/shariah-rationale.md).

Design inputs: `specs/001-rupx-protocol-v1/` (spec, research, data model, contracts).

## §1 Encoding

_To be written in T015._ Integers, canonical LEB128 varints, byte strings, tagged hashes.

Vectors: `tests/vectors/encoding.hex`

## §2 Transactions

_To be written in T016._ Layout, txid/wtxid, output types, relative locks, signature hash,
validation rules.

Vectors: `tests/vectors/tx.hex`, `tests/vectors/sighash.hex`

## §3 Script VM

_To be written in T017._ Opcodes, costs, limits, success conditions.

Vectors: `tests/vectors/script_*.hex`

## §4 Blocks

_To be written in T018._ Header, Merkle tree, block hash, size limit, coinbase rules.

Vectors: `tests/vectors/block.hex`, `tests/vectors/merkle.hex`

## §5 Consensus

_To be written in T019._ Issuance schedule, proof of work (standalone and merge-mined),
difficulty adjustment, timestamps, chain selection.

Vectors: `tests/vectors/subsidy.hex`, `tests/vectors/lwma.hex`, `tests/vectors/auxpow.hex`

## §6 Envelope

_To be written in T020._ Message envelope, message types, network magics and ports.

Vectors: `tests/vectors/envelope.hex`

## §7 Partially-signed transactions

_To be written in T101._ Format for passing transactions between co-signers over QR or file.

## §8 Upgrades

_To be written in T125._ Version-bits soft-fork deployment.
