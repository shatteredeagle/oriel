// SPDX-License-Identifier: MIT
#include "qr_code.h"
#include "qrcodegen.hpp"

namespace abp {

QStringList qrRows(const QString &text)
{
    if (text.isEmpty()) return {};
    try {
        const QByteArray utf8 = text.toUtf8();
        const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(utf8.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
        QStringList rows;
        for (int y = 0; y < qr.getSize(); ++y) {
            QString row;
            row.reserve(qr.getSize());
            for (int x = 0; x < qr.getSize(); ++x) row.append(qr.getModule(x, y) ? QLatin1Char('1') : QLatin1Char('0'));
            rows << row;
        }
        return rows;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace abp
