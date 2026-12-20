// SPDX-License-Identifier: MIT
// QR code as a module matrix, for the pairing screen. Encoder: Project Nayuki's QR Code generator (MIT, third_party/qrcodegen).
#pragma once
#include <QString>
#include <QStringList>

namespace abp {

// One string per row, '1' dark and '0' light, no quiet zone (the UI draws it). Empty when `text` is empty or too long (> ~1 kB).
QStringList qrRows(const QString &text);

} // namespace abp
