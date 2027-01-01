// SPDX-License-Identifier: MIT
// Invite links (src/api/invite_link.*): the https link, the oriel://invite fallback, the typed code, a bare token, and what is refused.
#include "invite_link.h"
#include <QtTest>

using namespace abp;

class TstInvite : public QObject {
    Q_OBJECT
private slots:
    void https_link_is_read()
    {
        const auto l = parseInvite("https://gw.example.com/i/AbCdEfGh12345678_-xy");
        QVERIFY(l.ok);
        QCOMPARE(l.gateway, QString("https://gw.example.com"));
        QCOMPARE(l.token, QString("AbCdEfGh12345678_-xy"));
        QVERIFY(!l.isCode);
        QVERIFY(parseInvite("  https://gw.example.com:8443/i/AbCdEfGh12345678/?x=1#f \n").ok);
        QCOMPARE(parseInvite("https://gw.example.com:8443/i/AbCdEfGh12345678").gateway, QString("https://gw.example.com:8443"));
    }
    void custom_scheme_is_read()
    {
        const auto l = parseInvite("oriel://invite?u=https%3A%2F%2Fgw.example.com&t=AbCdEfGh12345678");
        QVERIFY(l.ok);
        QCOMPARE(l.gateway, QString("https://gw.example.com"));
        QCOMPARE(l.token, QString("AbCdEfGh12345678"));
        QVERIFY(parseInvite("ORIEL://invite?u=https://gw.example.com&t=AbCdEfGh12345678").ok);
    }
    void typed_code_needs_the_address()
    {
        const auto noAddr = parseInvite("abcd-efgh");
        QVERIFY(!noAddr.ok);
        QVERIFY(noAddr.error.contains("server address first"));
        QVERIFY(parseInvite("hello").error.contains("not an Oriel invite"));   // not even shaped like a code
        const auto l = parseInvite("abcd efgh", "gw.example.com");
        QVERIFY(l.ok);
        QVERIFY(l.isCode);
        QCOMPARE(l.token, QString("ABCD-EFGH"));
        QCOMPARE(l.gateway, QString("https://gw.example.com"));
        QCOMPARE(parseInvite("ABCDEFGH", "https://gw.example.com/").token, QString("ABCD-EFGH"));
        const auto l12 = parseInvite("abcd efgh jkmn", "gw.example.com");   // the 12-symbol codes of the current gateway
        QVERIFY(l12.ok);
        QVERIFY(l12.isCode);
        QCOMPARE(l12.token, QString("ABCD-EFGH-JKMN"));
        QCOMPARE(parseInvite("ABCDEFGHJKMN", "gw.example.com").token, QString("ABCD-EFGH-JKMN"));
        QVERIFY(!parseInvite("ABCD-EFG", "gw.example.com").ok);     // 7 characters
        QVERIFY(!parseInvite("ABCD-EF!H", "gw.example.com").ok);
    }
    void bare_token_with_address()
    {
        const auto l = parseInvite("AbCdEfGh12345678", "gw.example.com");
        QVERIFY(l.ok);
        QVERIFY(!l.isCode);
        QCOMPARE(l.token, QString("AbCdEfGh12345678"));
    }
    void malformed_links_are_refused()
    {
        const char *bad[] = {
            "", "   ", "hello", "https://gw.example.com/", "https://gw.example.com/i/", "https://gw.example.com/x/AbCdEfGh12345678",
            "https://gw.example.com/i/short", "https://gw.example.com/i/AbCdEfGh12345678/extra", "https://gw.example.com/i/Ab Cd!fGh12345678",
            "https://u:p@gw.example.com/i/AbCdEfGh12345678", "oriel://invite?u=https://gw.example.com", "oriel://invite?t=AbCdEfGh12345678",
            "oriel://other?u=https://gw.example.com&t=AbCdEfGh12345678", "oriel://invite?u=ftp://gw.example.com&t=AbCdEfGh12345678",
            "http://gw.example.com/i/AbCdEfGh12345678",   // plain http to the internet
            "file:///i/AbCdEfGh12345678"};
        for (const char *b : bad) {
            const auto l = parseInvite(QString::fromUtf8(b));
            QVERIFY2(!l.ok, b);
            QVERIFY2(!l.error.isEmpty(), b);
        }
    }
    void token_charset_and_length()
    {
        QVERIFY(validInviteToken("AbCdEfGh"));
        QVERIFY(validInviteToken(QString(64, 'a')));
        QVERIFY(validInviteToken("a_b-c_d-e"));
        QVERIFY(!validInviteToken(QString(65, 'a')));
        QVERIFY(!validInviteToken("abcdefg"));
        QVERIFY(!validInviteToken("abcd efgh"));
        QVERIFY(!validInviteToken("abcdefg+"));
        QVERIFY(!validInviteToken("abcdefg|h"));   // the signed message uses | as its separator
        QVERIFY(!validInviteToken(QString::fromUtf8("abcdefgé")));
    }
    void a_link_for_another_server_is_refused()
    {
        const auto l = parseInvite("https://gw.example.com/i/AbCdEfGh12345678", "other.example.com");
        QVERIFY(!l.ok);
        QVERIFY(l.error.contains("different server"));
        QVERIFY(parseInvite("https://gw.example.com/i/AbCdEfGh12345678", "https://GW.example.com/").ok);   // same host, any case
        QVERIFY(!parseInvite("https://gw.example.com:8443/i/AbCdEfGh12345678", "gw.example.com").ok);     // another port is another server
        QVERIFY(!parseInvite("oriel://invite?u=https://gw.example.com&t=AbCdEfGh12345678", "other.example.com").ok);
    }
    void local_http_gateway_is_allowed()
    {
        QVERIFY(parseInvite("http://192.168.1.20:8787/i/AbCdEfGh12345678").ok);
        QVERIFY(parseInvite("http://localhost:8787/i/AbCdEfGh12345678").ok);
    }
};

QTEST_GUILESS_MAIN(TstInvite)
#include "tst_invite.moc"
