// SPDX-License-Identifier: MIT
// The small slice of CSS that matters for reading: emphasis, alignment, indent, relative size, hidden.
// Selectors: `tag`, `.class`, `tag.class`, comma lists. Everything else is ignored.
#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

namespace abp {

struct CssStyle {
    int bold = -1, italic = -1, underline = -1, smallCaps = -1;   // -1 unset
    int hidden = -1;
    double fontScale = 0;        // 0 unset, else multiplier of the parent size
    int align = -1;              // Qt::Alignment value, -1 unset
    double indentEm = -1;        // text-indent in em, -1 unset
    double marginTopEm = -1, marginBottomEm = -1, marginLeftEm = -1;
    void overlay(const CssStyle &o);   // o wins where it is set
};

class StyleSheet {
public:
    void add(const QString &css);
    // A book can bring any number of sheets; past this many rules the rest are ignored.
    static constexpr int kMaxRules = 20000;
    CssStyle match(const QString &tag, const QStringList &classes) const;
    static CssStyle parseDeclarations(const QString &decls);
private:
    struct Rule { QString tag, cls; int weight; CssStyle style; };
    QVector<Rule> m_rules;
};

} // namespace abp
