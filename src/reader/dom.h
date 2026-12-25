// SPDX-License-Identifier: MIT
// A tiny XML DOM for EPUB content documents, with exactly the node model the word map's paths use:
// an element's children are elements and text; adjacent text (and comments between it) is merged into
// one text node, so "text node k" is the text before element k+1 (k = 0 is the element's leading text).
#pragma once
#include <QHash>
#include <QString>
#include <QVector>
#include <memory>
#include <vector>

namespace abp {

struct DomNode {
    bool isText = false;
    QString name;                       // lower-case local name; empty for text
    QString text;                       // text nodes only (raw, entities decoded, whitespace untouched)
    QHash<QString, QString> attrs;      // lower-case local names
    std::vector<std::unique_ptr<DomNode>> children;
    QString attr(const QString &n) const { return attrs.value(n); }
    // i-th element child (0-based) or nullptr
    const DomNode *element(int i) const;
    int elementCount() const;
    // Text node that sits after the k-th element child (k = 0: text before the first element child).
    const DomNode *textSlot(int k) const;
};

// Elements nested deeper than this are treated as a parse error (the walkers and the node destructor recurse).
constexpr int kMaxXmlDepth = 256;

// Parses XHTML/XML leniently: undefined HTML entities are replaced, a parse error keeps what was read so far.
std::unique_ptr<DomNode> parseXml(const QByteArray &data);

} // namespace abp
