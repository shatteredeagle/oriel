// SPDX-License-Identifier: MIT
// DER <-> raw r||s for ECDSA P-256 signatures (the iOS Secure Enclave returns DER; the gateway wants raw 64 bytes).
#include "sig_format.h"
#include <QRandomGenerator>
#include <QtTest>

using namespace abp::sigformat;

class TstSigFormat : public QObject {
    Q_OBJECT
private slots:
    void roundTripsRandomValues()
    {
        for (int n = 0; n < 500; ++n) {
            QByteArray raw(64, 0);
            for (char &c : raw) c = char(QRandomGenerator::global()->bounded(256));
            if (n % 7 == 0) raw[0] = 0;                       // leading zero in r
            if (n % 11 == 0) { raw[32] = 0; raw[33] = 0; }    // two leading zeros in s
            if (n % 13 == 0) raw[0] = char(0xff);             // high bit: DER needs a sign byte
            const QByteArray der = rawToDer(raw);
            QVERIFY(!der.isEmpty());
            QCOMPARE(derToRaw64(der), raw);
        }
    }
    void knownVector()
    {
        // r = 0x80 00..00 (needs a 0x00 sign byte), s = 0x01
        QByteArray raw(64, 0);
        raw[0] = char(0x80); raw[63] = 1;
        const QByteArray der = rawToDer(raw);
        QCOMPARE(der.left(5).toHex(), QByteArray("3026" "0221" "00"));
        QCOMPARE(derToRaw64(der), raw);
    }
    void shortIntegersArePadded()
    {
        // SEQUENCE { INTEGER 5, INTEGER 7 }
        const QByteArray raw = derToRaw64(QByteArray::fromHex("3006020105020107"));
        QCOMPARE(raw.size(), 64);
        QCOMPARE(uchar(raw[31]), uchar(5));
        QCOMPARE(uchar(raw[63]), uchar(7));
        QCOMPARE(raw.left(31), QByteArray(31, 0));
    }
    void rejectsMalformed()
    {
        QVERIFY(derToRaw64({}).isEmpty());
        QVERIFY(derToRaw64(QByteArray::fromHex("3006020105020107ff")).isEmpty());    // trailing byte
        QVERIFY(derToRaw64(QByteArray::fromHex("3005020105020107")).isEmpty());      // wrong length
        QVERIFY(derToRaw64(QByteArray::fromHex("3006020185020107")).isEmpty());      // negative r
        QVERIFY(derToRaw64(QByteArray::fromHex("3006040105020107")).isEmpty());      // not an INTEGER
        QVERIFY(rawToDer(QByteArray(63, 1)).isEmpty());
        // 33 significant bytes do not fit P-256
        const QByteArray big = QByteArray::fromHex("3027") + QByteArray::fromHex("0221") + QByteArray(33, char(0x01)) + QByteArray::fromHex("020101");
        QVERIFY(derToRaw64(big).isEmpty());
    }
};

QTEST_MAIN(TstSigFormat)
#include "tst_sigformat.moc"
