// SPDX-License-Identifier: MIT
// Raw DEFLATE (RFC 1951) decoder, written for this project. EPUBs are zip files and Qt only exposes its
// zip reader as private API, so this small decoder (plus zip_reader) avoids a new dependency.
#pragma once
#include <QByteArray>

namespace abp {

// Decodes a raw deflate stream. expectedSize is a hint (and an upper bound of maxSize protects against
// decompression bombs). Returns false on corrupt or truncated input.
bool inflateRaw(const QByteArray &in, QByteArray *out, qint64 maxSize = 256LL * 1024 * 1024, qint64 expectedSize = 0);

} // namespace abp
