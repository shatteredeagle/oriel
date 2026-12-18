// SPDX-License-Identifier: MIT
#include "chapter_fallback.h"
#include <QRegularExpression>
#include <QStringList>

namespace abp {

QString ChapterFallback::normalize(const QString &title)
{
    static const QStringList words = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten",
        "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen", "twenty"};
    QString t = title.toLower();
    t.replace(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}]+")), QStringLiteral(" "));
    t = t.trimmed();
    QStringList out;
    for (QString w : t.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const int idx = words.indexOf(w);
        if (idx >= 0) w = QString::number(idx);
        out << w;
    }
    if (!out.isEmpty() && (out.first() == QLatin1String("chapter") || out.first() == QLatin1String("part")) && out.size() > 1) out.removeFirst();
    return out.join(QLatin1Char(' '));
}

double ChapterFallback::secondsForSpine(int spineIndex) const
{
    if (!m_book) return -1;
    const QString want = normalize(m_book->chapterTitle(spineIndex));
    if (want.isEmpty()) return -1;
    for (const AudioChapter &a : m_audio)
        if (normalize(a.title) == want) return a.startSec;
    return -1;
}

int ChapterFallback::spineForSeconds(double sec) const
{
    if (!m_book || m_audio.isEmpty()) return -1;
    int cur = -1;
    for (int i = 0; i < m_audio.size(); ++i)
        if (m_audio[i].startSec <= sec) cur = i;
    if (cur < 0) return -1;
    const QString want = normalize(m_audio[cur].title);
    if (want.isEmpty()) return -1;
    for (const TocEntry &e : m_book->toc())
        if (e.spineIndex >= 0 && normalize(e.title) == want) return e.spineIndex;
    return -1;
}

} // namespace abp
