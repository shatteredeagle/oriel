// SPDX-License-Identifier: MIT
#include "dom.h"
#include <QXmlStreamReader>
#include <cstring>

namespace abp {

const DomNode *DomNode::element(int i) const
{
    for (const auto &c : children)
        if (!c->isText && i-- == 0) return c.get();
    return nullptr;
}

int DomNode::elementCount() const
{
    int n = 0;
    for (const auto &c : children) n += !c->isText;
    return n;
}

const DomNode *DomNode::textSlot(int k) const
{
    int seen = 0;
    for (const auto &c : children) {
        if (c->isText) {
            if (seen == k) return c.get();
        } else {
            ++seen;
        }
    }
    return nullptr;
}

namespace {

// Named entities that XHTML allows through its DTD but XML does not predefine.
QByteArray fixEntities(const QByteArray &in)
{
    static const QHash<QByteArray, int> known = {
        {"nbsp", 160}, {"copy", 169}, {"reg", 174}, {"mdash", 8212}, {"ndash", 8211}, {"hellip", 8230},
        {"lsquo", 8216}, {"rsquo", 8217}, {"ldquo", 8220}, {"rdquo", 8221}, {"sbquo", 8218}, {"bdquo", 8222},
        {"laquo", 171}, {"raquo", 187}, {"bull", 8226}, {"middot", 183}, {"deg", 176}, {"times", 215},
        {"eacute", 233}, {"egrave", 232}, {"agrave", 224}, {"aacute", 225}, {"ccedil", 231}, {"uuml", 252},
        {"ouml", 246}, {"auml", 228}, {"ntilde", 241}, {"iacute", 237}, {"oacute", 243}, {"uacute", 250},
        {"ecirc", 234}, {"acirc", 226}, {"ocirc", 244}, {"icirc", 238}, {"iuml", 239}, {"euml", 235},
        {"thinsp", 8201}, {"ensp", 8194}, {"emsp", 8195}, {"shy", 173}, {"dagger", 8224}, {"sect", 167},
        {"frac12", 189}, {"frac14", 188}, {"trade", 8482}, {"lrm", 8206}, {"rlm", 8207}, {"zwj", 8205}, {"zwnj", 8204}};
    QByteArray out;
    out.reserve(in.size());
    for (int i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            // Look for the ';' within the next 10 bytes only: scanning to the end of the document for every '&' was quadratic.
            const qsizetype maxLen = qMin<qsizetype>(11, in.size() - i);
            const char *hit = static_cast<const char *>(memchr(in.constData() + i, ';', size_t(maxLen)));
            const int semi = hit ? int(hit - in.constData()) : -1;
            if (semi > i + 1 && semi - i <= 10) {
                const QByteArray name = in.mid(i + 1, semi - i - 1);
                static const QList<QByteArray> xml = {"amp", "lt", "gt", "quot", "apos"};
                if (name[0] != '#' && !xml.contains(name)) {
                    auto it = known.constFind(name);
                    out += it != known.constEnd() ? "&#" + QByteArray::number(*it) + ";" : QByteArray(" ");
                    i = semi;
                    continue;
                }
            }
        }
        out += in[i];
    }
    return out;
}

} // namespace

std::unique_ptr<DomNode> parseXml(const QByteArray &data)
{
    QXmlStreamReader xr(fixEntities(data));
    xr.setNamespaceProcessing(true);
    std::unique_ptr<DomNode> root;
    std::vector<DomNode *> stack;
    auto addText = [&](const QString &t) {
        if (stack.empty() || t.isEmpty()) return;
        DomNode *p = stack.back();
        if (!p->children.empty() && p->children.back()->isText) {
            p->children.back()->text += t;
        } else {
            auto n = std::make_unique<DomNode>();
            n->isText = true;
            n->text = t;
            p->children.push_back(std::move(n));
        }
    };
    while (!xr.atEnd()) {
        switch (xr.readNext()) {
        case QXmlStreamReader::StartElement: {
            if (stack.size() >= size_t(kMaxXmlDepth)) return root;   // deeper than any real book: keep what was read (the tree stays shallow)
            auto n = std::make_unique<DomNode>();
            n->name = xr.name().toString().toLower();
            const auto attrs = xr.attributes();
            for (const auto &a : attrs) n->attrs.insert(a.name().toString().toLower(), a.value().toString());
            DomNode *raw = n.get();
            if (stack.empty()) {
                if (root) return root;
                root = std::move(n);
            } else {
                stack.back()->children.push_back(std::move(n));
            }
            stack.push_back(raw);
            break;
        }
        case QXmlStreamReader::EndElement:
            if (!stack.empty()) stack.pop_back();
            break;
        case QXmlStreamReader::Characters:
            addText(xr.text().toString());   // CDATA included
            break;
        default: break;
        }
    }
    return root;
}

} // namespace abp
