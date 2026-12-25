// SPDX-License-Identifier: MIT
#include "chapter_document.h"
#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QBuffer>
#include <QCoreApplication>
#include <QImage>
#include <QImageReader>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextImageFormat>
#include <QTextOption>

namespace abp {

class ChapterBuilder {
public:
    ChapterBuilder(const EpubBook &b, int spine, const RenderOptions &o, ChapterDocument &out)
        : m_book(b), m_spine(spine), m_opt(o), m_out(out), m_cursor(out.m_doc.get()),
          m_px(o.font.pixelSize() > 0 ? o.font.pixelSize() : qMax(6.0, o.font.pointSizeF() * 96 / 72)), m_em(m_px) {}

    struct Fmt {
        bool bold = false, italic = false, underline = false, smallCaps = false, pre = false, mono = false;
        double scale = 1.0;
        int align = -1;
        int vertical = 0;      // 1 super, -1 sub
        double indentEm = 0;
        double leftEm = 0;
    };

    // True when a budget was hit and the chapter must be replaced by the "too large" notice.
    bool overBudget() const { return m_over; }

    void run()
    {
        const QString path = m_book.spine()[m_spine].path;
        const QByteArray src = m_book.readText(path);
        if (src.size() > kMaxChapterSourceBytes) { m_over = true; return; }
        auto dom = parseXml(src);
        if (!dom) return;
        // Style sheets: <link rel=stylesheet> and <style>, in document order.
        collectCss(dom.get(), path);
        const DomNode *body = nullptr;
        for (int i = 0; i < dom->elementCount(); ++i)
            if (dom->element(i)->name == QLatin1String("body")) body = dom->element(i);
        if (!body) return;
        for (int i = 0; i < dom->elementCount(); ++i)
            if (dom->element(i) == body) m_path = {2 * (i + 1)};   // step of <body> under <html>
        m_basePath = path;
        Fmt f;
        walkChildren(body, f);
        flushAnchors();
    }

private:
    void collectCss(const DomNode *n, const QString &docPath)
    {
        for (const auto &c : n->children) {
            if (c->isText) continue;
            if (c->name == QLatin1String("link") && c->attr(QStringLiteral("rel")).toLower().contains(QLatin1String("stylesheet"))) {
                const QString p = EpubBook::resolvePath(docPath, c->attr(QStringLiteral("href")));
                if (m_loadedSheets.contains(p)) continue;            // each sheet is read and parsed once per chapter
                m_loadedSheets.insert(p);
                if (m_styleBytes >= kMaxChapterStyleBytes) continue;
                const QByteArray css = m_book.readText(p);
                m_styleBytes += css.size();
                if (m_styleBytes > kMaxChapterStyleBytes) continue;
                m_sheet.add(QString::fromUtf8(css));
            } else if (c->name == QLatin1String("style")) {
                QString s;
                for (const auto &t : c->children) if (t->isText) s += t->text;
                m_styleBytes += s.size();
                if (m_styleBytes <= kMaxChapterStyleBytes) m_sheet.add(s);
            } else {
                collectCss(c.get(), docPath);
            }
        }
    }

    static QString pathKey(const QVector<int> &p)
    {
        QString k;
        for (int s : p) { if (!k.isEmpty()) k += QLatin1Char('/'); k += QString::number(s); }
        return k;
    }

    void walkChildren(const DomNode *el, const Fmt &f)
    {
        int ei = 0;
        for (const auto &c : el->children) {
            if (m_over) return;
            if (c->isText) {
                m_path.push_back(2 * ei + 1);
                emitText(c->text, f, true);
                m_path.pop_back();
            } else {
                ++ei;
                m_path.push_back(2 * ei);
                walkElement(c.get(), f);
                m_path.pop_back();
            }
        }
    }

    static bool isBlock(const QString &n)
    {
        static const QSet<QString> b = {"p", "div", "h1", "h2", "h3", "h4", "h5", "h6", "blockquote", "li", "ul", "ol", "pre", "section",
            "article", "aside", "header", "footer", "figure", "figcaption", "table", "tr", "dd", "dt", "dl", "nav", "hr", "body", "center", "address"};
        return b.contains(n);
    }

    void walkElement(const DomNode *el, const Fmt &parent)
    {
        if (m_over) return;
        if (++m_nodes > kMaxChapterNodes) { m_over = true; return; }
        const QString &n = el->name;
        if (n == QLatin1String("head") || n == QLatin1String("script") || n == QLatin1String("style") || n == QLatin1String("title")) return;
        const QString id = el->attr(QStringLiteral("id"));
        if (!id.isEmpty()) m_pendingAnchors << id;
        const QStringList classes = el->attr(QStringLiteral("class")).toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        CssStyle css = m_sheet.match(n, classes);
        if (!el->attr(QStringLiteral("style")).isEmpty()) css.overlay(StyleSheet::parseDeclarations(el->attr(QStringLiteral("style"))));
        if (css.hidden == 1 || el->attr(QStringLiteral("hidden")).size()) return;

        Fmt f = parent;
        static const double hs[] = {2.0, 1.6, 1.35, 1.2, 1.1, 1.0};
        if (n == QLatin1String("b") || n == QLatin1String("strong")) f.bold = true;
        else if (n == QLatin1String("i") || n == QLatin1String("em") || n == QLatin1String("cite") || n == QLatin1String("dfn") || n == QLatin1String("var")) f.italic = true;
        else if (n == QLatin1String("u") || n == QLatin1String("ins")) f.underline = true;
        else if (n == QLatin1String("small")) f.scale *= 0.85;
        else if (n == QLatin1String("sup")) { f.vertical = 1; f.scale *= 0.75; }
        else if (n == QLatin1String("sub")) { f.vertical = -1; f.scale *= 0.75; }
        else if (n == QLatin1String("pre")) { f.pre = true; f.mono = true; }
        else if (n == QLatin1String("code") || n == QLatin1String("tt") || n == QLatin1String("kbd")) f.mono = true;
        else if (n.size() == 2 && n[0] == QLatin1Char('h') && n[1] >= QLatin1Char('1') && n[1] <= QLatin1Char('6')) { f.bold = true; f.scale *= hs[n[1].unicode() - '1']; }
        if (css.bold >= 0) f.bold = css.bold;
        if (css.italic >= 0) f.italic = css.italic;
        if (css.underline >= 0) f.underline = css.underline;
        if (css.smallCaps >= 0) f.smallCaps = css.smallCaps;
        if (css.fontScale > 0) f.scale *= css.fontScale;
        f.scale = qBound(0.5, f.scale, 3.0);

        if (n == QLatin1String("br")) { insertInline(QString(QChar::LineSeparator), f); m_prevSpace = true; return; }
        if (n == QLatin1String("img") || n == QLatin1String("image")) { emitImage(el); return; }
        if (n == QLatin1String("svg") || n == QLatin1String("math")) { walkChildren(el, f); return; }
        if (n == QLatin1String("hr")) { closeBlock(); startBlock(f, css, n); insertInline(QStringLiteral("* * *"), f); closeBlock(); return; }

        if (n == QLatin1String("a") && !el->attr(QStringLiteral("href")).trimmed().isEmpty()) {
            const QString savedHref = m_linkHref;
            const bool savedNote = m_linkNote;
            const int savedSerial = m_linkSerial;
            m_linkHref = el->attr(QStringLiteral("href")).trimmed();
            const QString type = (el->attr(QStringLiteral("epub:type")) + QLatin1Char(' ') + el->attr(QStringLiteral("type")) + QLatin1Char(' ') + el->attr(QStringLiteral("role"))).toLower();
            m_linkNote = type.contains(QLatin1String("noteref")) || type.contains(QLatin1String("footnote")) || classes.contains(QLatin1String("noteref"));
            m_linkSerial = ++m_serialCounter;
            Fmt lf = f;
            lf.underline = true;
            walkChildren(el, lf);
            m_linkHref = savedHref;
            m_linkNote = savedNote;
            m_linkSerial = savedSerial;
            return;
        }

        if (isBlock(n)) {
            closeBlock();
            Fmt bf = f;
            bf.align = css.align >= 0 ? css.align : (n == QLatin1String("center") ? int(Qt::AlignHCenter) : f.align);
            if (css.indentEm >= 0) bf.indentEm = css.indentEm; else if (n == QLatin1String("p")) bf.indentEm = parent.indentEm;
            if (n == QLatin1String("blockquote")) bf.leftEm += 2;
            if (css.marginLeftEm >= 0) bf.leftEm += css.marginLeftEm;
            m_pendingCss = css;
            m_pendingName = n;
            m_pendingFmt = bf;
            m_havePending = true;
            if (n == QLatin1String("li")) { startBlock(bf, css, n); insertInline(QStringLiteral("• "), bf); m_prevSpace = true; }
            walkChildren(el, bf);
            if (n.size() == 2 && n[0] == QLatin1Char('h') && m_inBlock) m_out.m_headingBlocks.insert(m_cursor.block().position());
            closeBlock();
            return;
        }
        if (n == QLatin1String("td") || n == QLatin1String("th")) {
            walkChildren(el, f);
            insertInline(QStringLiteral("  "), f);
            m_prevSpace = true;
            return;
        }
        walkChildren(el, f);
    }

    QTextCharFormat charFormat(const Fmt &f) const
    {
        QTextCharFormat cf;
        QFont font = m_opt.font;
        font.setBold(f.bold);
        font.setItalic(f.italic);
        font.setUnderline(f.underline);
        if (f.smallCaps) font.setCapitalization(QFont::SmallCaps);
        if (f.mono) font.setFamilies({QStringLiteral("monospace")});
        font.setPixelSize(qMax(6, qRound(m_px * f.scale)));
        cf.setFont(font);
        if (f.vertical == 1) cf.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
        if (f.vertical == -1) cf.setVerticalAlignment(QTextCharFormat::AlignSubScript);
        return cf;
    }

    QTextBlockFormat blockFormat(const Fmt &f, const CssStyle &css, const QString &name) const
    {
        QTextBlockFormat bf;
        bf.setAlignment(f.align >= 0 ? Qt::Alignment(f.align) : Qt::AlignLeft);
        bf.setLineHeight(m_opt.lineHeightPercent, QTextBlockFormat::ProportionalHeight);
        bf.setTextIndent(f.indentEm * m_em);
        bf.setLeftMargin(f.leftEm * m_em);
        const bool heading = name.size() == 2 && name[0] == QLatin1Char('h');
        double top = css.marginTopEm >= 0 ? css.marginTopEm : (heading ? 0.8 : 0);
        double bottom = css.marginBottomEm >= 0 ? css.marginBottomEm : (heading ? 0.6 : (f.indentEm > 0 || name == QLatin1String("li") ? 0 : 0.6));
        if (name == QLatin1String("p") || heading || name == QLatin1String("blockquote") || name == QLatin1String("hr")) {
            bf.setTopMargin(top * m_em);
            bf.setBottomMargin(bottom * m_em);
        }
        return bf;
    }

    // Makes sure a block is open for inline content. The very first block reuses the document's empty one.
    void startBlock(const Fmt &f, const CssStyle &css, const QString &name)
    {
        const QTextBlockFormat bf = blockFormat(f, css, name);
        const QTextCharFormat cf = charFormat(f);
        if (m_cursor.block().length() > 1) m_cursor.insertBlock(bf, cf);
        else { m_cursor.setBlockFormat(bf); m_cursor.setBlockCharFormat(cf); }
        m_inBlock = true;
        m_prevSpace = true;
        m_havePending = false;
    }
    void closeBlock() { m_inBlock = false; }
    void ensureBlock(const Fmt &f)
    {
        if (m_inBlock) return;
        if (m_havePending) startBlock(m_pendingFmt, m_pendingCss, m_pendingName);
        else startBlock(f, CssStyle(), QStringLiteral("p"));
    }
    void flushAnchors()
    {
        for (const QString &id : m_pendingAnchors) if (!m_out.m_anchors.contains(id)) m_out.m_anchors.insert(id, m_cursor.position());
        m_pendingAnchors.clear();
    }

    void insertInline(const QString &text, const Fmt &f)
    {
        ensureBlock(f);
        flushAnchors();
        m_cursor.insertText(text, charFormat(f));
    }

    void emitText(const QString &raw, const Fmt &f, bool mapped)
    {
        if (m_over) return;
        m_chars += raw.size();
        if (m_chars > kMaxChapterChars) { m_over = true; return; }
        QString run;
        QVector<int> rel(raw.size() + 1);
        bool prev = m_inBlock ? m_prevSpace : true;
        for (int i = 0; i < raw.size(); ++i) {
            rel[i] = run.size();
            QChar c = raw[i];
            if (f.pre) {
                run += c == QLatin1Char('\n') ? QChar(QChar::LineSeparator) : c;
                prev = false;
            } else if (c.isSpace() || c == QChar(0x200B)) {
                if (!prev && c != QChar(0x200B)) { run += QLatin1Char(' '); prev = true; }
            } else {
                run += c;
                prev = false;
            }
        }
        rel[raw.size()] = run.size();
        int base;
        if (run.isEmpty()) {
            base = m_cursor.position();
        } else {
            ensureBlock(f);
            flushAnchors();
            base = m_cursor.position();
            m_cursor.insertText(run, charFormat(f));
            m_prevSpace = prev;
            if (!m_linkHref.isEmpty()) addLink(base, base + run.size());
        }
        if (mapped) {
            QVector<int> map(raw.size() + 1);
            for (int i = 0; i <= raw.size(); ++i) map[i] = base + rel[i];
            m_out.m_textMaps.insert(pathKey(m_path), map);
        }
    }

    void addLink(int start, int end)
    {
        if (end <= start) return;
        auto &v = m_out.m_links;
        if (!v.isEmpty() && v.last().serial == m_linkSerial && v.last().end == start) { v.last().end = end; return; }
        ChapterDocument::Link l;
        l.start = start; l.end = end; l.href = m_linkHref; l.noteref = m_linkNote; l.serial = m_linkSerial;
        v << l;
    }

    void emitImage(const DomNode *el)
    {
        QString href = el->attr(QStringLiteral("src"));
        if (href.isEmpty()) href = el->attr(QStringLiteral("href"));
        if (href.isEmpty()) return;
        const QString p = EpubBook::resolvePath(m_basePath, href);
        const QUrl key(QStringLiteral("epub:///") + p);
        double w, h;
        if (m_skippedImages.contains(p)) return;
        auto seen = m_images.constFind(p);
        if (seen != m_images.constEnd()) {                      // the same picture again: reuse the stored copy
            w = seen->width(); h = seen->height();
        } else {
            const QByteArray bytes = m_book.read(p);
            // Only the formats a book needs reach an image plugin; the header gives the size before anything is decoded.
            static const QSet<QByteArray> allowed = {"png", "jpeg", "jpg", "gif", "webp", "bmp"};
            QBuffer buf;
            buf.setData(bytes);
            buf.open(QIODevice::ReadOnly);
            if (!allowed.contains(QImageReader::imageFormat(&buf).toLower())) { m_skippedImages.insert(p); return; }
            buf.seek(0);
            QImageReader rd(&buf);
            const QSize sz = rd.size();
            if (!sz.isValid() || sz.width() <= 0 || sz.height() <= 0 || qint64(sz.width()) * sz.height() > kMaxImageSourcePixels) { m_skippedImages.insert(p); return; }
            w = sz.width(); h = sz.height();
            const double maxW = qMax(40.0, m_opt.viewport.width()), maxH = qMax(40.0, m_opt.viewport.height() * 0.85);
            const double k = qMin(1.0, qMin(maxW / w, maxH / h));
            w *= k; h *= k;
            // Keep at most twice the displayed size (a 2x screen): a 2000 x 2000 scan costs one screenful, not 16 MB.
            const double keep = qMin(1.0, 2.0 * k);
            const QSize stored(qMax(1, qRound(sz.width() * keep)), qMax(1, qRound(sz.height() * keep)));
            if (m_imagePixels + qint64(stored.width()) * stored.height() > kMaxChapterImagePixels) { m_skippedImages.insert(p); return; }   // over budget: left out
            if (keep < 1.0) rd.setScaledSize(stored);
            QImage img = rd.read();
            if (img.isNull()) { m_skippedImages.insert(p); return; }
            if (img.size() != stored && keep < 1.0) img = img.scaled(stored, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            m_imagePixels += qint64(img.width()) * img.height();
            m_images.insert(p, QSizeF(w, h));
            m_out.m_doc->addResource(QTextDocument::ImageResource, key, img);
        }
        QTextImageFormat imf;
        imf.setName(key.toString());
        imf.setWidth(w);
        imf.setHeight(h);
        Fmt f;
        f.align = int(Qt::AlignHCenter);
        const bool alone = !m_inBlock;
        if (alone) { m_pendingFmt = f; m_pendingFmt.indentEm = 0; m_pendingCss = CssStyle(); m_pendingName = QStringLiteral("p"); m_havePending = true; }
        ensureBlock(f);
        flushAnchors();
        m_cursor.insertImage(imf);
        m_prevSpace = false;
    }

    const EpubBook &m_book;
    int m_spine;
    RenderOptions m_opt;
    ChapterDocument &m_out;
    QTextCursor m_cursor;
    double m_px;
    double m_em;
    StyleSheet m_sheet;
    QVector<int> m_path;
    QString m_basePath;
    QSet<QString> m_loadedSheets, m_skippedImages;
    QHash<QString, QSizeF> m_images;      // path -> display size of an image already stored
    qint64 m_styleBytes = 0, m_chars = 0, m_imagePixels = 0;
    int m_nodes = 0;
    bool m_over = false;
    bool m_inBlock = false, m_prevSpace = true, m_havePending = false;
    Fmt m_pendingFmt;
    CssStyle m_pendingCss;
    QString m_pendingName;
    QStringList m_pendingAnchors;
    QString m_linkHref;
    bool m_linkNote = false;
    int m_linkSerial = 0, m_serialCounter = 0;
};

std::unique_ptr<ChapterDocument> ChapterDocument::build(const EpubBook &book, int spineIndex, const RenderOptions &opts)
{
    auto cd = std::make_unique<ChapterDocument>();
    cd->m_spine = spineIndex;
    cd->m_doc = std::make_unique<QTextDocument>();
    cd->m_doc->setDocumentMargin(0);
    cd->m_doc->setDefaultFont(opts.font);
    if (opts.rtl) {
        QTextOption to = cd->m_doc->defaultTextOption();
        to.setTextDirection(Qt::RightToLeft);
        cd->m_doc->setDefaultTextOption(to);
    }
    if (spineIndex >= 0 && spineIndex < book.spine().size()) {
        ChapterBuilder b(book, spineIndex, opts, *cd);
        b.run();
        if (b.overBudget()) {
            // Over a budget: drop everything built so far and show a one-line notice instead.
            cd->m_doc->clear();
            cd->m_doc->setDefaultFont(opts.font);
            cd->m_textMaps.clear(); cd->m_anchors.clear(); cd->m_links.clear(); cd->m_headingBlocks.clear();
            cd->m_tooLarge = true;
            QTextCursor c(cd->m_doc.get());
            c.insertText(QCoreApplication::translate("ChapterDocument", "This chapter is too large to display."));
        }
    }
    cd->m_plain = cd->m_doc->toPlainText();
    return cd;
}

int ChapterDocument::linkAt(int pos) const
{
    for (int i = 0; i < m_links.size(); ++i)    // links are in document order; a page holds a handful
        if (pos >= m_links[i].start && pos < m_links[i].end) return i;
    return -1;
}

bool ChapterDocument::isHeadingAt(int pos) const
{
    return m_headingBlocks.contains(m_doc->findBlock(qBound(0, pos, qMax(0, m_doc->characterCount() - 1))).position());
}

bool ChapterDocument::parseCfi(const QString &cfi, QVector<int> *steps, int *offset)
{
    steps->clear();
    *offset = 0;
    if (!cfi.startsWith(QLatin1Char('/'))) return false;
    const int colon = cfi.indexOf(QLatin1Char(':'));
    const QString path = colon < 0 ? cfi : cfi.left(colon);
    for (const QString &s : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        bool ok;
        int v = s.toInt(&ok);
        if (!ok || v < 0) return false;
        steps->push_back(v);
    }
    if (colon >= 0) {
        bool ok;
        *offset = cfi.mid(colon + 1).toInt(&ok);
        if (!ok || *offset < 0) return false;
    }
    return !steps->isEmpty();
}

int ChapterDocument::docOffset(const QVector<int> &steps, int rawOffset) const
{
    QString k;
    for (int s : steps) { if (!k.isEmpty()) k += QLatin1Char('/'); k += QString::number(s); }
    auto it = m_textMaps.constFind(k);
    if (it == m_textMaps.constEnd()) return -1;
    return (*it)[qBound(0, rawOffset, int(it->size()) - 1)];
}

int ChapterDocument::docOffset(const QString &cfi) const
{
    QVector<int> s;
    int off;
    return parseCfi(cfi, &s, &off) ? docOffset(s, off) : -1;
}

int ChapterDocument::docOffsetNear(const QString &cfi) const
{
    QVector<int> steps;
    int off;
    if (!parseCfi(cfi, &steps, &off)) return -1;
    if (const int exact = docOffset(steps, off); exact >= 0) return exact;
    // Walk up the path until some text under it exists; take the first one in document order.
    while (!steps.isEmpty()) {
        QString k;
        for (int s : steps) { if (!k.isEmpty()) k += QLatin1Char('/'); k += QString::number(s); }
        int best = -1;
        for (auto it = m_textMaps.constBegin(); it != m_textMaps.constEnd(); ++it) {
            if (it.key() == k || it.key().startsWith(k + QLatin1Char('/')))
                if (best < 0 || it->first() < best) best = it->first();
        }
        if (best >= 0) return best;
        steps.removeLast();
    }
    return -1;
}

QString ChapterDocument::pathAt(int docPos) const
{
    const QString *bestKey = nullptr;
    const QVector<int> *bestMap = nullptr;
    for (auto it = m_textMaps.constBegin(); it != m_textMaps.constEnd(); ++it) {
        const int first = it->first();
        if (first <= docPos && (!bestMap || first > bestMap->first())) { bestKey = &it.key(); bestMap = &it.value(); }
    }
    if (!bestMap) {              // before every text: the earliest one
        for (auto it = m_textMaps.constBegin(); it != m_textMaps.constEnd(); ++it)
            if (!bestMap || it->first() < bestMap->first()) { bestKey = &it.key(); bestMap = &it.value(); }
        if (!bestMap) return {};
        return QLatin1Char('/') + *bestKey + QLatin1String(":0");
    }
    int raw = 0;
    for (int i = 0; i < bestMap->size(); ++i) {
        if ((*bestMap)[i] <= docPos) raw = i; else break;
    }
    return QLatin1Char('/') + *bestKey + QLatin1Char(':') + QString::number(raw);
}

} // namespace abp
