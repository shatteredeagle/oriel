// SPDX-License-Identifier: MIT
#include "epub_book.h"
#include "dom.h"
#include <QDir>
#include <QUrl>
#include <functional>

namespace abp {
namespace {

void walkAll(const DomNode *n, const std::function<void(const DomNode *)> &fn)
{
    fn(n);
    for (const auto &c : n->children)
        if (!c->isText) walkAll(c.get(), fn);
}

QString textOf(const DomNode *n)
{
    QString s;
    for (const auto &c : n->children) s += c->isText ? c->text : textOf(c.get());
    return s.simplified();
}

const DomNode *firstNamed(const DomNode *n, const QString &name)
{
    const DomNode *found = nullptr;
    walkAll(n, [&](const DomNode *x) { if (!found && x->name == name) found = x; });
    return found;
}

QString dirOf(const QString &p)
{
    int i = p.lastIndexOf(QLatin1Char('/'));
    return i < 0 ? QString() : p.left(i + 1);
}

} // namespace

QString EpubBook::resolvePath(const QString &fromPath, const QString &href, QString *fragment)
{
    QString h = href;
    int hash = h.indexOf(QLatin1Char('#'));
    if (fragment) *fragment = hash < 0 ? QString() : QUrl::fromPercentEncoding(h.mid(hash + 1).toUtf8());
    if (hash >= 0) h.truncate(hash);
    h = QUrl::fromPercentEncoding(h.toUtf8());
    QString full = h.startsWith(QLatin1Char('/')) ? h.mid(1) : dirOf(fromPath) + h;
    QStringList out;
    for (const QString &part : full.split(QLatin1Char('/'))) {
        if (part == QLatin1String("..")) { if (!out.isEmpty()) out.removeLast(); }
        else if (part != QLatin1String(".") && !part.isEmpty()) out << part;
    }
    return out.join(QLatin1Char('/'));
}

// The text read while opening (container, package, navigation, the first document) shares one budget: a book whose
// bookkeeping files alone inflate to hundreds of MB is refused, not decoded.
QByteArray EpubBook::readOpen(const QString &path)
{
    const qint64 size = m_zip.uncompressedSize(path);
    if (size > m_openBudget) return {};
    const QByteArray d = m_zip.read(path, nullptr, ZipReader::kMaxTextEntry);
    m_openBudget -= d.size();
    return d;
}

std::unique_ptr<EpubBook> EpubBook::open(const QByteArray &data, QString *error)
{
    auto fail = [&](const QString &m) { if (error) *error = m; return std::unique_ptr<EpubBook>(); };
    std::unique_ptr<EpubBook> b(new EpubBook(data));
    if (!b->m_zip.ok()) return fail(b->m_zip.error());

    auto container = parseXml(b->readOpen(QStringLiteral("META-INF/container.xml")));
    const DomNode *rf = container ? firstNamed(container.get(), QStringLiteral("rootfile")) : nullptr;
    if (!rf || rf->attr(QStringLiteral("full-path")).isEmpty()) return fail(QStringLiteral("no rootfile in container.xml"));
    const QString opfPath = QUrl::fromPercentEncoding(rf->attr(QStringLiteral("full-path")).toUtf8());
    auto opf = parseXml(b->readOpen(opfPath));
    if (!opf) return fail(QStringLiteral("cannot read the package document"));

    struct Item { QString href, type, props; };
    QHash<QString, Item> manifest;
    QStringList spineIds, spineLinear;
    QString tocId;
    QString startHref;      // <guide><reference type="text|bodymatter">
    bool ppdLtr = false;
    walkAll(opf.get(), [&](const DomNode *n) {
        if (n->name == QLatin1String("title") && b->m_title.isEmpty()) b->m_title = textOf(n);
        else if (n->name == QLatin1String("creator") && b->m_author.isEmpty()) b->m_author = textOf(n);
        else if (n->name == QLatin1String("item"))
            manifest.insert(n->attr(QStringLiteral("id")), {n->attr(QStringLiteral("href")), n->attr(QStringLiteral("media-type")), n->attr(QStringLiteral("properties"))});
        else if (n->name == QLatin1String("spine")) {
            tocId = n->attr(QStringLiteral("toc"));
            const QString ppd = n->attr(QStringLiteral("page-progression-direction")).trimmed().toLower();
            if (ppd == QLatin1String("rtl")) b->m_rtl = true;
            else if (ppd == QLatin1String("ltr")) ppdLtr = true;
        }
        else if (n->name == QLatin1String("reference")) {
            const QString t = n->attr(QStringLiteral("type")).trimmed().toLower();
            if ((t == QLatin1String("text") || t == QLatin1String("bodymatter")) && startHref.isEmpty()) startHref = n->attr(QStringLiteral("href"));
        }
        else if (n->name == QLatin1String("itemref")) {
            spineIds << n->attr(QStringLiteral("idref"));
            spineLinear << n->attr(QStringLiteral("linear"));
        }
    });
    for (int i = 0; i < spineIds.size(); ++i) {
        auto it = manifest.constFind(spineIds[i]);
        if (it == manifest.constEnd()) continue;
        SpineItem s;
        s.id = spineIds[i];
        s.path = resolvePath(opfPath, it->href);
        s.mediaType = it->type;
        s.linear = spineLinear[i] != QLatin1String("no");
        b->m_spine << s;
    }
    if (b->m_spine.isEmpty()) return fail(QStringLiteral("the book has an empty spine"));
    QString nav, ncx;
    for (auto it = manifest.constBegin(); it != manifest.constEnd(); ++it) {
        if (it->props.split(QLatin1Char(' ')).contains(QStringLiteral("nav"))) nav = resolvePath(opfPath, it->href);
        if (it.key() == tocId || it->type == QLatin1String("application/x-dtbncx+xml")) ncx = resolvePath(opfPath, it->href);
    }
    b->parseToc(nav, ncx);
    if (startHref.isEmpty() && !nav.isEmpty() && b->m_zip.contains(nav)) {      // EPUB 3 landmarks
        if (auto d = parseXml(b->readOpen(nav))) {
            walkAll(d.get(), [&](const DomNode *n) {
                if (n->name == QLatin1String("a") && startHref.isEmpty() && n->attr(QStringLiteral("type")).toLower().split(QLatin1Char(' ')).contains(QStringLiteral("bodymatter")))
                    startHref = QStringLiteral("\x01") + n->attr(QStringLiteral("href"));   // relative to the nav document
            });
        }
    }
    if (!startHref.isEmpty()) {
        const bool fromNav = startHref.startsWith(QLatin1Char('\x01'));
        const QString p = EpubBook::resolvePath(fromNav ? nav : opfPath, fromNav ? startHref.mid(1) : startHref);
        b->m_startSpine = b->spineIndexForPath(p);
    }
    // No page-progression-direction (or "default"): the first readable document may say dir="rtl" on <html> or <body>.
    if (!b->m_rtl && !ppdLtr) {
        for (const SpineItem &it : std::as_const(b->m_spine)) {
            if (!it.linear) continue;
            if (auto d = parseXml(b->readOpen(it.path))) {
                walkAll(d.get(), [&](const DomNode *n) {
                    if ((n->name == QLatin1String("html") || n->name == QLatin1String("body")) && n->attr(QStringLiteral("dir")).trimmed().toLower() == QLatin1String("rtl"))
                        b->m_rtl = true;
                });
            }
            break;
        }
    }
    return b;
}

void EpubBook::parseToc(const QString &navPath, const QString &ncxPath)
{
    auto add = [&](const QString &title, const QString &from, const QString &href, int level) {
        TocEntry e;
        e.title = title;
        e.path = resolvePath(from, href, &e.fragment);
        e.level = level;
        e.spineIndex = spineIndexForPath(e.path);
        if (!title.isEmpty()) m_toc << e;
    };
    if (!navPath.isEmpty() && m_zip.contains(navPath)) {
        auto doc = parseXml(readOpen(navPath));
        // <nav epub:type="toc"> ol > li > a (+ nested ol)
        std::function<void(const DomNode *, int)> list = [&](const DomNode *ol, int level) {
            for (const auto &li : ol->children) {
                if (li->isText || li->name != QLatin1String("li")) continue;
                for (const auto &c : li->children) {
                    if (c->isText) continue;
                    if (c->name == QLatin1String("a") || c->name == QLatin1String("span")) {
                        if (c->name == QLatin1String("a")) add(textOf(c.get()), navPath, c->attr(QStringLiteral("href")), level);
                    } else if (c->name == QLatin1String("ol")) {
                        list(c.get(), level + 1);
                    }
                }
            }
        };
        if (doc) {
            const DomNode *tocNav = nullptr;
            walkAll(doc.get(), [&](const DomNode *n) {
                if (n->name == QLatin1String("nav") && !tocNav) {
                    const QString t = n->attr(QStringLiteral("type"));   // epub:type with namespace processing
                    if (t.isEmpty() || t.contains(QStringLiteral("toc"))) tocNav = n;
                }
            });
            if (tocNav)
                if (const DomNode *ol = firstNamed(tocNav, QStringLiteral("ol"))) list(ol, 0);
        }
        if (!m_toc.isEmpty()) return;
    }
    if (!ncxPath.isEmpty() && m_zip.contains(ncxPath)) {
        auto doc = parseXml(readOpen(ncxPath));
        std::function<void(const DomNode *, int)> points = [&](const DomNode *parent, int level) {
            for (const auto &c : parent->children) {
                if (c->isText || c->name != QLatin1String("navpoint")) continue;
                const DomNode *label = firstNamed(c.get(), QStringLiteral("text"));
                const DomNode *content = firstNamed(c.get(), QStringLiteral("content"));
                if (label && content) add(textOf(label), ncxPath, content->attr(QStringLiteral("src")), level);
                points(c.get(), level + 1);
            }
        };
        if (doc)
            if (const DomNode *map = firstNamed(doc.get(), QStringLiteral("navmap"))) points(map, 0);
    }
}

int EpubBook::spineIndexForPath(const QString &path) const
{
    for (int i = 0; i < m_spine.size(); ++i)
        if (m_spine[i].path == path) return i;
    return -1;
}

QString EpubBook::chapterTitle(int spineIndex) const
{
    for (const TocEntry &e : m_toc)
        if (e.spineIndex == spineIndex) return e.title;
    return {};
}

} // namespace abp
