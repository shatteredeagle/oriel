// SPDX-License-Identifier: MIT
// ECDSA signature encodings. The gateway wants the raw 64-byte r||s (docs/remote-access.md); Apple's Security framework
// (Secure Enclave keys) returns an ASN.1 DER SEQUENCE { INTEGER r, INTEGER s }. Pure C++ so a desktop test covers it.
#pragma once
#include <QByteArray>

namespace abp::sigformat {

// DER (X9.62) ECDSA signature -> 64 bytes r||s for P-256 (each integer left-padded or stripped of its sign byte to 32).
// Empty when `der` is not a well-formed signature or an integer does not fit 32 bytes.
QByteArray derToRaw64(const QByteArray &der);

// The inverse, for tests and for a software verifier: 64 bytes r||s -> DER. Empty when `raw` is not 64 bytes.
QByteArray rawToDer(const QByteArray &raw);

} // namespace abp::sigformat
