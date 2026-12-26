// SPDX-License-Identifier: MIT
// ReaderController: search, selection, links and footnotes, bookmarks and highlights.
// Every position kept across a re-layout is a plain-text/document offset or a CFI, never a page number.
#include "reader_controller.h"
#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextLayout>
#include <QUrl>
#include <algorithm>

namespace abp {
namespace {
std::function<bool(const QUrl &)> &urlOpener()
{
    static std::function<bool(const QUrl &)> f = [](const QUrl &u) { return QDesktopServices::openUrl(u); };
    return f;
}
constexpr int kMaxHistory = 50;
constexpr int kFootnoteMax = 600;   // a target block up to this long is a "footnote" and opens in a popup
bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('\'') || c == QChar(0x2019) || c == QLatin1Char('_'); }
} // namespace

void ReaderController::setUrlOpener(std::function<bool(const QUrl &)> f)
{
    urlOpener() = f ? std::move(f) : [](const QUrl &u) { return QDesktopServices::openUrl(u); };
}

void ReaderController::initFeatures(const QString &annotationsPath)
{
    m_search = new BookSearch(this);
    connect(m_search, &BookSearch::hitsChanged, this, &ReaderController::onSearchHits);
    connect(m_search, &BookSearch::finished, this, [this] { emit searchChanged(); });
    m_annots = std::make_unique<AnnotationStore>(annotationsPath);
}

void ReaderController::resetFeatures()
{
    m_search->cancel();
    m_search->start({}, nullptr, QString());   // empties the hits
    m_searchList.clear();
    m_matchCur = -1;
    m_plainCache.clear();
    m_selAnchor = m_selFocus = -1;
    m_history.clear();
    m_footValid = false;
    m_hlRanges.clear();
    m_bookmarkOffsets.clear();
    emit searchChanged();
    emit selectionChanged();
    emit historyChanged();
    emit annotationsChanged();
}

// ------------------------------------------------------------------ search

QString ReaderController::plainFor(int spine)
{
    if (spine == m_curSpine && m_cur) return m_cur->plainText();
    auto it = m_plainCache.constFind(spine);
    if (it != m_plainCache.constEnd()) return *it;
    if (!m_book) return {};
    const QString t = ChapterDocument::build(*m_book, spine, renderOptions())->plainText();
    m_plainCache.insert(spine, t);
    return t;
}

void ReaderController::search(const QString &query)
{
    m_searchList.clear();
    m_matchCur = -1;
    if (!m_book) { m_search->start({}, nullptr, QString()); emit searchChanged(); bump(); return; }
    QVector<int> spines;
    for (int i = 0; i < m_book->spine().size(); ++i)
        if (m_book->spine()[i].linear) spines << i;
    BookSearch::ReadyFn ready;
    if (m_asyncBuild)       // chapters not read yet are built in the background; the search waits for each (the window stays alive)
        ready = [this](int spine) {
            if (spine == m_curSpine && m_cur) return true;
            if (m_plainCache.contains(spine)) return true;
            requestPlain(spine);
            return false;
        };
    m_search->start(spines, [this](int spine) { return plainFor(spine); }, query, 1000, 10, std::move(ready));
    emit searchChanged();
    bump();
}

void ReaderController::clearSearch()
{
    m_search->cancel();
    m_search->start({}, nullptr, QString());
    m_searchList.clear();
    m_matchCur = -1;
    emit searchChanged();
    bump();
}

void ReaderController::onSearchHits()
{
    const auto &hits = m_search->hits();
    for (int i = m_searchList.size(); i < hits.size(); ++i) {
        const BookSearch::Hit &h = hits[i];
        QString chapter = m_book ? m_book->chapterTitle(h.spine) : QString();
        if (chapter.isEmpty()) chapter = tr("Section %1").arg(h.spine + 1);
        m_searchList << QVariantMap{{QStringLiteral("index"), i}, {QStringLiteral("spine"), h.spine}, {QStringLiteral("offset"), h.offset},
            {QStringLiteral("chapter"), chapter},
            {QStringLiteral("html"), h.before.toHtmlEscaped() + QStringLiteral("<b>") + h.hit.toHtmlEscaped() + QStringLiteral("</b>") + h.after.toHtmlEscaped()}};
    }
    emit searchChanged();
    bump();     // matches on the page are painted
}

void ReaderController::goToMatch(int index)
{
    const auto &hits = m_search->hits();
    if (!m_open || index < 0 || index >= hits.size()) return;
    m_matchCur = index;
    jumpTo(hits[index].spine, hits[index].offset, false);
    emit searchChanged();
    bump();
}

void ReaderController::nextMatch()
{
    const auto &hits = m_search->hits();
    if (hits.isEmpty() || !m_cur) return;
    if (m_matchCur >= 0) { goToMatch((m_matchCur + 1) % hits.size()); return; }
    const int here = viewStart();
    for (int i = 0; i < hits.size(); ++i)
        if (hits[i].spine > m_curSpine || (hits[i].spine == m_curSpine && hits[i].offset >= here)) { goToMatch(i); return; }
    goToMatch(0);
}

void ReaderController::prevMatch()
{
    const auto &hits = m_search->hits();
    if (hits.isEmpty() || !m_cur) return;
    if (m_matchCur >= 0) { goToMatch((m_matchCur - 1 + hits.size()) % hits.size()); return; }
    const int here = viewStart();
    for (int i = hits.size() - 1; i >= 0; --i)
        if (hits[i].spine < m_curSpine || (hits[i].spine == m_curSpine && hits[i].offset < here)) { goToMatch(i); return; }
    goToMatch(hits.size() - 1);
}

// ------------------------------------------------------------------ jumping

void ReaderController::rememberPlace()
{
    if (!m_cur) return;
    const Place p{m_curSpine, viewStart()};
    if (!m_history.isEmpty() && m_history.last().spine == p.spine && m_pager.pageForOffset(m_history.last().offset) == m_pager.pageForOffset(p.offset)) return;
    m_history << p;
    if (m_history.size() > kMaxHistory) m_history.removeFirst();
    emit historyChanged();
}

void ReaderController::jumpTo(int spine, int offset, bool remember)
{
    if (!m_open || !m_book || spine < 0 || spine >= m_book->spine().size()) return;
    if (remember) rememberPlace();
    if (spine == m_curSpine && m_cur) {
        showPosition(qMax(0, offset), false);
        bump();
    } else {
        showChapter(spine, qMax(0, offset));
    }
    userMoved();
}

void ReaderController::goBack()
{
    if (m_history.isEmpty()) return;
    const Place p = m_history.takeLast();
    emit historyChanged();
    jumpTo(p.spine, p.offset, false);
}

// ------------------------------------------------------------------ hit testing and selection

int ReaderController::hitTest(double x, double y, bool exact) const
{
    if (!m_cur) return -1;
    // which column (a spread has two pages side by side) and where inside it
    const double colStep = m_colW + kSpreadGap;
    const int visual = m_slots == 2 && x >= m_colW + kSpreadGap / 2 ? 1 : 0;
    const int slot = rtl() && m_slots == 2 ? 1 - visual : visual;     // right-to-left: the right page is the first
    const double lx = x - visual * colStep;
    double top, height;
    if (m_scroll) { top = m_scrollY; height = qMin<double>(m_viewport.height(), docHeight() - m_scrollY); }
    else {
        const int pg = m_page + slot;
        if (pg < 0 || pg >= m_pager.pageCount()) return -1;
        top = m_pager.pageTop(pg);
        height = m_pager.pageContentHeight(pg);
    }
    if (y < 0 || y > height || lx < 0 || lx > m_colW) return -1;
    return m_cur->document()->documentLayout()->hitTest(QPointF(lx, y + top), exact ? Qt::ExactHit : Qt::FuzzyHit);
}

QRectF ReaderController::charRect(int pos) const
{
    if (!m_cur) return {};
    QTextDocument *doc = m_cur->document();
    const QTextBlock b = doc->findBlock(pos);
    if (!b.isValid() || !b.layout()) return {};
    const int rel = pos - b.position();
    const QTextLine line = b.layout()->lineForTextPosition(rel);
    if (!line.isValid()) return {};
    const qreal x1 = line.cursorToX(rel), x2 = line.cursorToX(qMin(rel + 1, qMax(0, b.length() - 1)));
    const QPointF o = b.layout()->position();
    qreal top, xOff = 0;
    if (m_scroll) top = m_scrollY;
    else {
        const int pg = m_pager.pageForOffset(pos);
        top = m_pager.pageTop(pg);
        if (m_slots == 2) xOff = slotX(pg > m_page ? 1 : 0);
    }
    return QRectF(xOff + o.x() + qMin(x1, x2), o.y() + line.y() - top, qAbs(x2 - x1), line.height());
}

QRectF ReaderController::offsetRect(int docPos) const
{
    if (!m_cur || docPos < viewStart() || docPos >= viewEnd()) return {};
    return charRect(docPos);
}

TextRange ReaderController::selectionRange() const
{
    if (!hasSelection()) return {};
    return {qMin(m_selAnchor, m_selFocus), qMax(m_selAnchor, m_selFocus)};
}

TextRange ReaderController::highlightRange(const QString &id) const
{
    for (const HlRange &h : m_hlRanges)
        if (h.id == id) return {h.start, h.end};
    return {};
}

QString ReaderController::selectedText() const
{
    const TextRange r = selectionRange();
    if (!m_cur || !r.valid()) return {};
    QString t = m_cur->plainText().mid(r.start, r.end - r.start);
    t.replace(QChar(QChar::LineSeparator), QLatin1Char('\n')).replace(QChar(0xFFFC), QString());
    return t.trimmed();
}

QRectF ReaderController::selectionRect() const
{
    const TextRange r = selectionRange();
    if (!r.valid() || !m_cur) return {};
    const int vs = viewStart(), ve = viewEnd();
    if (m_scroll && (r.end <= vs || r.start >= ve)) {
        // Scrolled out of sight: a thin rect on the nearest edge, so the Copy / Highlight / Note bar stays where it can be reached
        // (below the top edge or above the bottom one) instead of vanishing while the selection is still there.
        const double mid = m_colW / 2;
        return r.end <= vs ? QRectF(mid - 1, 0, 2, 1) : QRectF(mid - 1, qMax(1.0, m_viewport.height() - 1), 2, 1);
    }
    const int a = qBound(vs, r.start, qMax(vs, ve - 1));
    const int b = qBound(vs, r.end - 1, qMax(vs, ve - 1));
    return charRect(a).united(charRect(b));
}

void ReaderController::setSelection(int a, int b)
{
    if (a == m_selAnchor && b == m_selFocus) return;
    m_selAnchor = a;
    m_selFocus = b;
    emit selectionChanged();
    bump();
}

void ReaderController::beginSelection(double x, double y)
{
    if (!m_open || !m_cur) return;
    const int p = hitTest(x, y, false);
    if (p < 0) return;
    setSelection(p, p);
}

void ReaderController::extendSelection(double x, double y)
{
    if (!m_open || !m_cur || m_selAnchor < 0) return;
    const double h = m_scroll ? qMin<double>(m_viewport.height(), docHeight() - m_scrollY) : m_viewport.height();
    const bool above = y < 0, below = y > h;
    // Beside the page (x outside) the nearest column edge is used, so only a pointer above or below the text jumps to the view's ends.
    int p = above || below ? -1 : hitTest(qBound(0.0, x, m_viewport.width() - 0.5), y, false);
    if (p < 0) p = above ? viewStart() : viewEnd();
    p = qBound(viewStart(), p, viewEnd());
    setSelection(m_selAnchor, p);
}

bool ReaderController::autoScrollSelection(double x, double y)
{
    if (!m_scroll || !m_open || !m_cur || m_selAnchor < 0) return false;
    const double edge = 12, h = m_viewport.height();
    double px = 0;
    if (y < edge) px = -qBound(6.0, (edge - y) * 0.6 + 6, 60.0);
    else if (y > h - edge) px = qBound(6.0, (y - (h - edge)) * 0.6 + 6, 60.0);
    const bool moved = px != 0 && scrollBy(px);
    extendSelection(x, qBound(-1.0, y, h + 1));      // the end of the selection tracks the edge, whether or not the view could move
    return moved;
}

void ReaderController::selectWordAt(double x, double y)
{
    if (!m_open || !m_cur) return;
    int p = hitTest(x, y, true);
    if (p < 0) p = hitTest(x, y, false);
    const QString &t = m_cur->plainText();
    if (p < 0 || p >= t.size()) return;
    if (!isWordChar(t[p]) && p > 0 && isWordChar(t[p - 1])) --p;     // the click fell just past the end of a word
    if (!isWordChar(t[p])) return;
    int s = p, e = p;
    while (s > 0 && isWordChar(t[s - 1])) --s;
    while (e < t.size() && isWordChar(t[e])) ++e;
    setSelection(s, e);
}

void ReaderController::selectSentenceAt(double x, double y)
{
    if (!m_open || !m_cur) return;
    int p = hitTest(x, y, true);
    if (p < 0) p = hitTest(x, y, false);
    if (p < 0) return;
    const TextRange r = m_sentences.rangeAt(p);
    if (r.valid()) setSelection(r.start, r.end);
}

void ReaderController::clearSelection()
{
    if (m_selAnchor < 0) return;
    setSelection(-1, -1);
}

bool ReaderController::copySelection()
{
    const QString t = selectedText();
    if (t.isEmpty()) return false;
    if (QClipboard *c = QGuiApplication::clipboard()) c->setText(t);
    return true;
}

// ------------------------------------------------------------------ links and footnotes

bool ReaderController::tapAt(double x, double y)
{
    if (!m_open || !m_cur) return false;
    const int p = hitTest(x, y, true);
    if (p < 0) return false;
    const QPointF pt(x, y);
    for (int cand : {p, p - 1}) {
        if (cand < 0) continue;
        const int li = m_cur->linkAt(cand);
        if (li < 0) continue;
        const QRectF r = charRect(cand);
        if (!r.adjusted(-1, -2, 1, 2).contains(pt)) continue;
        const ChapterDocument::Link l = m_cur->links()[li];
        return activateLink(l.href, l.noteref);
    }
    for (const HlRange &h : m_hlRanges)
        if (p >= h.start && p < h.end) { emit highlightActivated(h.id); return true; }
    return false;
}

bool ReaderController::activateLink(const QString &href, bool noteref)
{
    const QUrl u(href);
    const QString scheme = u.scheme().toLower();
    if (!scheme.isEmpty() && scheme.size() > 1) {      // http, https, mailto, ...
        if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) emit externalLinkRequested(u.toString(QUrl::FullyEncoded));
        return true;                                    // never follow anything else
    }
    QString frag;
    int spine = m_curSpine;
    if (href.startsWith(QLatin1Char('#'))) {
        frag = QUrl::fromPercentEncoding(href.mid(1).toUtf8());
    } else {
        const QString path = EpubBook::resolvePath(m_book->spine()[m_curSpine].path, href, &frag);
        spine = m_book->spineIndexForPath(path);
        if (spine < 0) return true;                     // points outside the book
    }
    if (awaitDoc(spine, false, [this, href, noteref] { activateLink(href, noteref); })) return true;
    const ChapterDocument *doc = docFor(spine);
    if (!doc) return true;
    int off = frag.isEmpty() ? 0 : doc->anchorOffset(frag);
    const bool known = off >= 0;
    off = qMax(0, off);
    if (!frag.isEmpty() && known && !doc->isHeadingAt(off)) {
        const QString block = doc->document()->findBlock(off).text().simplified();
        if (!block.isEmpty() && block.size() <= kFootnoteMax) {
            m_footTarget = {spine, off};
            m_footValid = true;
            emit footnoteRequested(block);
            return true;
        }
    }
    Q_UNUSED(noteref)
    jumpTo(spine, off, true);
    return true;
}

void ReaderController::jumpToFootnote()
{
    if (!m_footValid) return;
    m_footValid = false;
    jumpTo(m_footTarget.spine, m_footTarget.offset, true);
}

bool ReaderController::openExternal(const QString &url)
{
    const QUrl u(url);
    const QString s = u.scheme().toLower();
    if (!u.isValid() || (s != QLatin1String("http") && s != QLatin1String("https")) || u.host().isEmpty()) return false;
    return urlOpener()(u);
}

// ------------------------------------------------------------------ bookmarks and highlights

QString ReaderController::snippetAt(int spine, int off)
{
    const QString t = spine == m_curSpine && m_cur ? m_cur->plainText() : plainFor(spine);
    QString s = t.mid(qMax(0, off), 120);
    s.replace(QChar(0xFFFC), QString());
    s = s.simplified();
    if (s.size() > 80) { s.truncate(80); s = s.left(s.lastIndexOf(QLatin1Char(' ')) > 40 ? s.lastIndexOf(QLatin1Char(' ')) : 80) + QChar(0x2026); }
    return s;
}

int ReaderController::resolveOffset(int spine, const QString &cfiStr, int hint)
{
    const cfi::Parsed c = cfi::parse(cfiStr);
    if (c.valid() && !c.path.isEmpty())
        if (const ChapterDocument *d = docFor(spine))
            if (const int o = d->docOffsetNear(c.path); o >= 0) return o;
    return hint;
}

void ReaderController::rebuildAnnotationCache()
{
    m_hlRanges.clear();
    m_bookmarkOffsets.clear();
    if (!m_cur || bookKey().isEmpty() || !m_annots) return;
    const QString key = bookKey();
    for (const EbookBookmark &b : m_annots->bookmarks(key))
        if (b.spine == m_curSpine) m_bookmarkOffsets << resolveOffset(m_curSpine, b.cfi, b.off);
    for (const EbookHighlight &h : m_annots->highlights(key)) {
        if (h.spine != m_curSpine) continue;
        HlRange r;
        r.id = h.id;
        r.start = resolveOffset(m_curSpine, h.cfi, h.off);
        const cfi::Parsed e = cfi::parse(h.endCfi);
        const int eo = e.valid() && !e.path.isEmpty() ? m_cur->docOffsetNear(e.path) : -1;
        r.end = eo >= 0 ? eo + 1 : h.end;
        r.end = qMin(r.end, m_cur->plainText().size());
        if (r.end > r.start) m_hlRanges << r;
    }
}

bool ReaderController::pageBookmarked() const
{
    if (!m_cur) return false;
    const int a = viewStart(), b = viewEnd();
    for (int o : m_bookmarkOffsets)
        if (o >= a && o < b) return true;
    return false;
}

void ReaderController::toggleBookmark()
{
    if (!canAnnotate()) return;
    const QString key = bookKey();
    const int a = viewStart(), b = viewEnd();
    bool removed = false;
    for (const EbookBookmark &bm : m_annots->bookmarks(key)) {
        if (bm.spine != m_curSpine) continue;
        const int o = resolveOffset(m_curSpine, bm.cfi, bm.off);
        if (o >= a && o < b) { m_annots->removeBookmark(key, bm.id); removed = true; }
    }
    if (!removed) {
        int off = a;
        const QString &t = m_cur->plainText();
        while (off < t.size() && (t[off].isSpace() || t[off] == QChar(0xFFFC)) && off < b) ++off;
        if (off >= t.size()) off = a;
        EbookBookmark bm;
        bm.cfi = cfi::make(m_curSpine, m_cur->pathAt(off));
        bm.spine = m_curSpine;
        bm.off = off;
        bm.chapter = chapterTitle();
        bm.snippet = snippetAt(m_curSpine, off);
        m_annots->addBookmark(key, bm);
    }
    rebuildAnnotationCache();
    emit annotationsChanged();
}

QVariantList ReaderController::bookmarks() const
{
    QVariantList out;
    if (!m_annots || bookKey().isEmpty()) return out;
    QVector<EbookBookmark> v = m_annots->bookmarks(bookKey());
    std::sort(v.begin(), v.end(), [](const EbookBookmark &x, const EbookBookmark &y) { return x.spine != y.spine ? x.spine < y.spine : x.off < y.off; });
    for (const EbookBookmark &b : v)
        out << QVariantMap{{QStringLiteral("id"), b.id}, {QStringLiteral("chapter"), b.chapter}, {QStringLiteral("snippet"), b.snippet},
                           {QStringLiteral("spine"), b.spine}, {QStringLiteral("off"), b.off}};
    return out;
}

QVariantList ReaderController::highlights() const
{
    QVariantList out;
    if (!m_annots || bookKey().isEmpty()) return out;
    QVector<EbookHighlight> v = m_annots->highlights(bookKey());
    std::sort(v.begin(), v.end(), [](const EbookHighlight &x, const EbookHighlight &y) { return x.spine != y.spine ? x.spine < y.spine : x.off < y.off; });
    for (const EbookHighlight &h : v)
        out << QVariantMap{{QStringLiteral("id"), h.id}, {QStringLiteral("chapter"), h.chapter}, {QStringLiteral("text"), h.text},
                           {QStringLiteral("note"), h.note}, {QStringLiteral("spine"), h.spine}, {QStringLiteral("off"), h.off}};
    return out;
}

void ReaderController::goToBookmark(const QString &id)
{
    if (!m_open || bookKey().isEmpty()) return;
    for (const EbookBookmark &b : m_annots->bookmarks(bookKey()))
        if (b.id == id) { jumpTo(b.spine, resolveOffset(b.spine, b.cfi, b.off), true); return; }
}

void ReaderController::removeBookmark(const QString &id)
{
    if (bookKey().isEmpty()) return;
    EbookBookmark gone;
    for (const EbookBookmark &b : m_annots->bookmarks(bookKey())) if (b.id == id) gone = b;
    if (!m_annots->removeBookmark(bookKey(), id)) return;
    m_removedBookmark = gone;
    rebuildAnnotationCache();
    emit annotationsChanged();
}

QString ReaderController::addHighlight(const QString &note)
{
    if (!canAnnotate() || !hasSelection()) return {};
    TextRange r = selectionRange();
    const QString &t = m_cur->plainText();
    while (r.start < r.end && (t[r.start].isSpace() || t[r.start] == QChar(0xFFFC))) ++r.start;
    while (r.end > r.start && (t[r.end - 1].isSpace() || t[r.end - 1] == QChar(0xFFFC))) --r.end;
    if (r.end <= r.start) return {};
    EbookHighlight h;
    h.cfi = cfi::make(m_curSpine, m_cur->pathAt(r.start));
    h.endCfi = cfi::make(m_curSpine, m_cur->pathAt(r.end - 1));
    h.spine = m_curSpine;
    h.off = r.start;
    h.end = r.end;
    h.chapter = chapterTitle();
    h.text = selectedText();
    h.note = note.trimmed();
    const QString id = m_annots->addHighlight(bookKey(), h);
    clearSelection();
    rebuildAnnotationCache();
    emit annotationsChanged();
    bump();
    return id;
}

void ReaderController::restoreRemoved(const QString &id)
{
    if (bookKey().isEmpty() || id.isEmpty()) return;
    if (m_removedBookmark.id == id) { m_annots->addBookmark(bookKey(), m_removedBookmark); m_removedBookmark = {}; }
    else if (m_removedHighlight.id == id) { m_annots->addHighlight(bookKey(), m_removedHighlight); m_removedHighlight = {}; }
    else return;
    rebuildAnnotationCache();
    emit annotationsChanged();
    bump();
}

void ReaderController::removeHighlight(const QString &id)
{
    if (bookKey().isEmpty()) return;
    EbookHighlight gone;
    for (const EbookHighlight &h : m_annots->highlights(bookKey())) if (h.id == id) gone = h;
    if (!m_annots->removeHighlight(bookKey(), id)) return;
    m_removedHighlight = gone;
    rebuildAnnotationCache();
    emit annotationsChanged();
    bump();
}

void ReaderController::setHighlightNote(const QString &id, const QString &note)
{
    if (bookKey().isEmpty() || !m_annots->setNote(bookKey(), id, note.trimmed())) return;
    emit annotationsChanged();
}

void ReaderController::goToHighlight(const QString &id)
{
    if (!m_open || bookKey().isEmpty()) return;
    for (const EbookHighlight &h : m_annots->highlights(bookKey()))
        if (h.id == id) { jumpTo(h.spine, resolveOffset(h.spine, h.cfi, h.off), true); return; }
}

} // namespace abp
