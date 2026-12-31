// SPDX-License-Identifier: MIT
#include "cast_audio_output.h"
#include "cast_message.h"
#include <QtTest>

using namespace abp::cast;

class TstCastCodec : public QObject {
    Q_OBJECT
private slots:
    void knownBytes()
    {
        CastMessage m;
        m.source = QStringLiteral("sender-0");
        m.destination = QStringLiteral("receiver-0");
        m.ns = QStringLiteral("urn:x");
        m.payload = QStringLiteral("{}");
        // 08 00 version | 12 08 source | 1a 0a destination | 22 05 namespace | 28 00 payload type | 32 02 payload
        const QByteArray want = QByteArray::fromHex("0800" "1208" + QByteArray("sender-0").toHex() + "1a0a" + QByteArray("receiver-0").toHex()
                                                    + "2205" + QByteArray("urn:x").toHex() + "2800" "3202" + QByteArray("{}").toHex());
        QCOMPARE(encodeMessage(m), want);
        const QByteArray f = frameMessage(m);
        QCOMPARE(f.left(4), QByteArray::fromHex("000000") + QByteArray(1, char(want.size())));
        QCOMPARE(f.mid(4), want);
    }
    void roundTripUnicodeAndBinary()
    {
        CastMessage m{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("urn:y"), false, QStringLiteral("{\"t\":\"\xc3\xa9\xe2\x82\xac\"}"), {}};
        CastMessage out;
        QVERIFY(decodeMessage(encodeMessage(m), &out));
        QCOMPARE(out, m);
        CastMessage b{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("urn:y"), true, {}, QByteArray("\x00\x01\xff", 3)};
        QVERIFY(decodeMessage(encodeMessage(b), &out));
        QCOMPARE(out, b);
    }
    void longPayloadUsesMultiByteLength()
    {
        CastMessage m{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("n"), false, QString(300, QLatin1Char('x')), {}};
        CastMessage out;
        QVERIFY(decodeMessage(encodeMessage(m), &out));
        QCOMPARE(out.payload.size(), 300);
    }
    void unknownFieldsAreSkipped()
    {
        CastMessage m{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("n"), false, QStringLiteral("{}"), {}};
        QByteArray b = encodeMessage(m);
        b += QByteArray::fromHex("4801");                 // field 9, varint
        b += QByteArray::fromHex("52026869");             // field 10, length delimited
        b += QByteArray::fromHex("5d01020304");           // field 11, fixed32
        b += QByteArray::fromHex("610102030405060708");   // field 12, fixed64
        CastMessage out;
        QVERIFY(decodeMessage(b, &out));
        QCOMPARE(out, m);
    }
    void malformedIsRejected()
    {
        CastMessage out;
        const QByteArray ok = encodeMessage({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("n"), false, QStringLiteral("{}"), {}});
        for (int cut = 1; cut < ok.size(); ++cut) {
            // a cut at a field boundary is a valid shorter message; anything else must fail without crashing
            decodeMessage(ok.left(cut), &out);
        }
        QVERIFY(!decodeMessage(QByteArray::fromHex("1205ab"), &out));     // length past the end
        QVERIFY(!decodeMessage(QByteArray::fromHex("0b"), &out));         // start group
        QVERIFY(!decodeMessage(QByteArray::fromHex("80808080808080808080"), &out));   // varint that never ends
    }
    void frameDecoderByteByByte()
    {
        CastMessage a{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("n1"), false, QStringLiteral("{\"x\":1}"), {}};
        CastMessage b{QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("n2"), false, QStringLiteral("{\"y\":2}"), {}};
        const QByteArray stream = frameMessage(a) + frameMessage(b);
        FrameDecoder d;
        QVector<CastMessage> got;
        for (char c : stream) {
            d.feed(QByteArray(1, c));
            CastMessage m;
            while (d.next(&m)) got.append(m);
        }
        QCOMPARE(got.size(), 2);
        QCOMPARE(got[0], a);
        QCOMPARE(got[1], b);
        QVERIFY(!d.bad());
    }
    void oversizeFrameIsBad()
    {
        FrameDecoder d;
        d.feed(QByteArray::fromHex("00ffffff"));
        CastMessage m;
        QVERIFY(!d.next(&m));
        QVERIFY(d.bad());
        CastMessage big{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("n"), false, QString(70000, QLatin1Char('x')), {}};
        QVERIFY(frameMessage(big).isEmpty());
    }
    // What may leave for a device: only a tokenless public session url on a non-loopback host.
    void urlRules()
    {
        QVERIFY(castUrlProblem(QUrl(QStringLiteral("http://abs.example.test/public/session/abc/track/1"))).isEmpty());
        QVERIFY(castUrlProblem(QUrl(QStringLiteral("https://abs.example.test/sub/public/session/abc/track/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("http://abs.example.test/public/session/abc/track/1?token=secret"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("http://abs.example.test/api/items/x/file/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("http://user:pw@abs.example.test/public/session/abc/track/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("file:///public/session/abc/track/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("http://localhost:13378/public/session/abc/track/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("http://127.0.0.1/public/session/abc/track/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl(QStringLiteral("http://[::1]/public/session/abc/track/1"))).isEmpty());
        QVERIFY(!castUrlProblem(QUrl()).isEmpty());
    }
    void contentTypes()
    {
        QCOMPARE(castContentType(QStringLiteral("audio/x-m4b")), QStringLiteral("audio/mp4"));
        QCOMPARE(castContentType(QStringLiteral("audio/mp4")), QStringLiteral("audio/mp4"));
        QCOMPARE(castContentType(QStringLiteral("audio/mpeg")), QStringLiteral("audio/mpeg"));
        QCOMPARE(castContentType(QStringLiteral("audio/ogg")), QStringLiteral("audio/ogg"));
        QCOMPARE(castContentType(QString()), QStringLiteral("audio/mp4"));
    }
};

QTEST_GUILESS_MAIN(TstCastCodec)
#include "tst_cast_codec.moc"
