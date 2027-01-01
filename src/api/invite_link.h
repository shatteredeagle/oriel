// SPDX-License-Identifier: MIT
// What a person can hand the app to join through an owner's invite (docs/remote-access.md, "Invites"):
//   https://<gateway>/i/<token>              the link the owner sends (an Android App Link / iOS universal link opens the app with it)
//   oriel://invite?u=<gateway url>&t=<token> the fallback the gateway's landing page offers for browsers
//   ABCD-EFGH                                the short code, typed next to the gateway address
//   <token>                                  a bare token pasted next to the gateway address
// The parser only reads text. It never contacts anything and never stores the token.
#pragma once
#include <QString>

namespace abp {

struct InviteLink {
    bool ok = false;
    QString gateway;     // normalized base address (https://host[:port]), never with a path, query or credentials
    QString token;       // what /invite/redeem gets, exactly as it is signed: the link token, or the code as "ABCD-EFGH"
    bool isCode = false; // the short typed code (the gateway tells codes and tokens apart by length)
    QString error;       // user text when !ok
};

// Link tokens are [A-Za-z0-9_-]{8,64} (the gateway's own rule). A pasted bare token must be longer than a code (9 or more).
bool validInviteToken(const QString &token);
// "abcd efgh", "ABCD-EFGH", "abcdefgh" -> "ABCD-EFGH"; empty when it is not 8 letters and digits.
QString normalizeInviteCode(const QString &text);

// `text` is what was pasted or typed. `address` is the gateway address typed next to it (may be empty); a code or bare token needs it,
// a link carries its own. When both are given and their hosts differ the parse fails: the link is for another server.
InviteLink parseInvite(const QString &text, const QString &address = QString());

} // namespace abp
