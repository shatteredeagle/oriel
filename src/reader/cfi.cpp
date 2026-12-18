// SPDX-License-Identifier: MIT
#include "cfi.h"
#include <QRegularExpression>

namespace abp::cfi {

QString make(int spineIndex, const QString &docPath)
{
    return QStringLiteral("epubcfi(/6/%1!%2)").arg(2 * (spineIndex + 1)).arg(docPath);
}

Parsed parse(const QString &in)
{
    QString s = in.trimmed();
    if (s.startsWith(QLatin1String("epubcfi(")) && s.endsWith(QLatin1Char(')')))
        s = s.mid(8, s.size() - 9);
    static const QRegularExpression assertion(QStringLiteral("\\[[^\\]]*\\]"));
    static const QRegularExpression offsets(QStringLiteral("[~@][0-9.:,@~]*"));   // temporal / spatial offsets
    s.remove(assertion);
    s.remove(offsets);
    // A range "parent,start,end" means parent+start; a plain CFI has no comma.
    const QStringList parts = s.split(QLatin1Char(','));
    if (parts.size() >= 2) s = parts[0] + parts[1];
    const QStringList docs = s.split(QLatin1Char('!'));   // package part ! document part [! deeper indirection, ignored]
    if (docs.isEmpty() || !docs[0].startsWith(QLatin1String("/6/"))) return {};
    bool ok = false;
    const int step = docs[0].mid(3).section(QLatin1Char('/'), 0, 0).toInt(&ok);
    if (!ok || step < 2 || step % 2) return {};
    Parsed p;
    p.spineIndex = step / 2 - 1;
    if (docs.size() > 1 && docs[1].startsWith(QLatin1Char('/'))) p.path = docs[1];
    return p;
}

} // namespace abp::cfi
