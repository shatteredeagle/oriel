// SPDX-License-Identifier: MIT
#include "css.h"
#include <QRegularExpression>
#include <Qt>

namespace abp {

void CssStyle::overlay(const CssStyle &o)
{
    if (o.bold >= 0) bold = o.bold;
    if (o.italic >= 0) italic = o.italic;
    if (o.underline >= 0) underline = o.underline;
    if (o.smallCaps >= 0) smallCaps = o.smallCaps;
    if (o.hidden >= 0) hidden = o.hidden;
    if (o.fontScale > 0) fontScale = o.fontScale;
    if (o.align >= 0) align = o.align;
    if (o.indentEm >= 0) indentEm = o.indentEm;
    if (o.marginTopEm >= 0) marginTopEm = o.marginTopEm;
    if (o.marginBottomEm >= 0) marginBottomEm = o.marginBottomEm;
    if (o.marginLeftEm >= 0) marginLeftEm = o.marginLeftEm;
}

namespace {
// "1.5em", "120%", "12px" (16px = 1em), "large"; returns <0 when unusable. Negative values are not meaningful here.
double lengthEm(const QString &v)
{
    static const QRegularExpression re(QStringLiteral("^(-?[0-9]*\\.?[0-9]+)\\s*(em|rem|%|px|pt)?$"));
    auto m = re.match(v.trimmed());
    if (!m.hasMatch()) return -1;
    double n = m.captured(1).toDouble();
    const QString u = m.captured(2);
    if (u == QLatin1String("%")) return n / 100;
    if (u == QLatin1String("px")) return n / 16;
    if (u == QLatin1String("pt")) return n / 12;
    return n;
}
double fontScaleOf(const QString &v)
{
    const QString s = v.trimmed().toLower();
    if (s == QLatin1String("xx-large")) return 2.0;
    if (s == QLatin1String("x-large")) return 1.5;
    if (s == QLatin1String("large") || s == QLatin1String("larger")) return 1.2;
    if (s == QLatin1String("small") || s == QLatin1String("smaller")) return 0.85;
    if (s == QLatin1String("x-small") || s == QLatin1String("xx-small")) return 0.7;
    double e = lengthEm(s);
    return e > 0 ? qBound(0.5, e, 3.0) : 0;
}
}

CssStyle StyleSheet::parseDeclarations(const QString &decls)
{
    CssStyle st;
    for (const QString &d : decls.split(QLatin1Char(';'))) {
        int c = d.indexOf(QLatin1Char(':'));
        if (c < 0) continue;
        const QString k = d.left(c).trimmed().toLower();
        QString v = d.mid(c + 1).trimmed().toLower();
        v.remove(QStringLiteral("!important"));
        v = v.trimmed();
        if (k == QLatin1String("font-weight")) st.bold = (v == QLatin1String("bold") || v == QLatin1String("bolder") || v.toInt() >= 600) ? 1 : 0;
        else if (k == QLatin1String("font-style")) st.italic = (v == QLatin1String("italic") || v == QLatin1String("oblique")) ? 1 : 0;
        else if (k == QLatin1String("text-decoration")) st.underline = v.contains(QLatin1String("underline")) ? 1 : 0;
        else if (k == QLatin1String("font-variant")) st.smallCaps = v.contains(QLatin1String("small-caps")) ? 1 : 0;
        else if (k == QLatin1String("display")) { if (v == QLatin1String("none")) st.hidden = 1; }
        else if (k == QLatin1String("font-size")) st.fontScale = fontScaleOf(v);
        else if (k == QLatin1String("text-align")) {
            if (v == QLatin1String("center")) st.align = int(Qt::AlignHCenter);
            else if (v == QLatin1String("right")) st.align = int(Qt::AlignRight);
            else if (v == QLatin1String("justify")) st.align = int(Qt::AlignJustify);
            else if (v == QLatin1String("left") || v == QLatin1String("start")) st.align = int(Qt::AlignLeft);
        }
        else if (k == QLatin1String("text-indent")) { double e = lengthEm(v); if (e >= 0) st.indentEm = qMin(e, 4.0); }
        else if (k == QLatin1String("margin-top")) st.marginTopEm = qMin(lengthEm(v), 4.0);
        else if (k == QLatin1String("margin-bottom")) st.marginBottomEm = qMin(lengthEm(v), 4.0);
        else if (k == QLatin1String("margin-left")) st.marginLeftEm = qMin(lengthEm(v), 6.0);
    }
    return st;
}

void StyleSheet::add(const QString &cssIn)
{
    QString css = cssIn;
    css.remove(QRegularExpression(QStringLiteral("/\\*.*?\\*/"), QRegularExpression::DotMatchesEverythingOption));
    static const QRegularExpression block(QStringLiteral("([^{}@]+)\\{([^{}]*)\\}"));
    auto it = block.globalMatch(css);
    while (it.hasNext()) {
        auto m = it.next();
        const CssStyle st = parseDeclarations(m.captured(2));
        for (QString sel : m.captured(1).split(QLatin1Char(','))) {
            sel = sel.trimmed().toLower();
            if (sel.isEmpty() || sel.contains(QLatin1Char(' ')) || sel.contains(QLatin1Char('>')) || sel.contains(QLatin1Char(':')) || sel.contains(QLatin1Char('['))) continue;
            if (m_rules.size() >= kMaxRules) return;
            Rule r;
            int dot = sel.indexOf(QLatin1Char('.'));
            r.tag = dot < 0 ? sel : sel.left(dot);
            r.cls = dot < 0 ? QString() : sel.mid(dot + 1);
            if (r.tag == QLatin1String("*")) r.tag.clear();
            if (r.cls.contains(QLatin1Char('.'))) continue;
            r.weight = (r.tag.isEmpty() ? 0 : 1) + (r.cls.isEmpty() ? 0 : 2);
            r.style = st;
            m_rules << r;
        }
    }
}

CssStyle StyleSheet::match(const QString &tag, const QStringList &classes) const
{
    CssStyle out;
    for (int w = 0; w <= 3; ++w)
        for (const Rule &r : m_rules) {
            if (r.weight != w) continue;
            if (!r.tag.isEmpty() && r.tag != tag) continue;
            if (!r.cls.isEmpty() && !classes.contains(r.cls)) continue;
            out.overlay(r.style);
        }
    return out;
}

} // namespace abp
