// SPDX-License-Identifier: MIT
#include "library_model.h"
#include "library_view_model.h"
#include <QDateTime>
#include <limits>
#include <QCollator>
#include <algorithm>

namespace abp {

namespace {
// "The Hobbit" sorts under H, like the server's titleIgnorePrefix.
QString sortableTitle(const QString &t)
{
    for (const QString &p : {QStringLiteral("the "), QStringLiteral("a "), QStringLiteral("an ")})
        if (t.startsWith(p, Qt::CaseInsensitive) && t.size() > p.size())
            return t.mid(p.size());
    return t;
}
// "Oz #10" -> name and number so volumes sort numerically within a series.
void splitSeries(const QString &s, QString &name, double &num)
{
    const int h = s.lastIndexOf(QLatin1Char('#'));
    num = std::numeric_limits<double>::infinity();   // unnumbered volumes sort after the numbered ones
    name = s;
    if (h > 0) {
        bool ok = false;
        const double n = s.mid(h + 1).toDouble(&ok);
        if (ok) {
            num = n;
            name = s.left(h).trimmed();
        }
    }
}
} // namespace

LibraryModel::LibraryModel(QObject *parent)
    : QAbstractListModel(parent), m_series(new GroupModel(GroupModel::Series, this)),
      m_authors(new GroupModel(GroupModel::Author, this))
{
}

static const char *const kSortKeys[] = {"title", "author", "series", "added", "progress", "duration"};

QStringList LibraryModel::sortKeys() const
{
    QStringList l;
    for (const char *k : kSortKeys)
        l << QString::fromLatin1(k);
    return l;
}

QString LibraryModel::sortKeyName() const { return QString::fromLatin1(kSortKeys[m_sortKey]); }

void LibraryModel::setSortKeyName(const QString &name)
{
    const int i = sortKeys().indexOf(name.toLower());
    if (i >= 0)
        setSortKey(SortKey(i));
}

int LibraryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_view.size();
}

QVariant LibraryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_view.size())
        return {};
    const BookSummary &b = m_all.at(m_view.at(index.row()));
    switch (role) {
    case BookIdRole: return b.bookId;
    case Qt::DisplayRole:
    case TitleRole: return b.title;
    case AuthorRole: return b.author;
    case NarratorRole: return b.narrator;
    case SeriesRole: return b.series;
    case DurationSecRole: return b.durationSec;
    case CoverUrlRole: return b.coverUrl;
    case ProgressRole: return b.progress;
    case IsFinishedRole: return b.isFinished;
    case AddedAtRole: return b.addedAt;
    case HasAudioRole: return b.hasAudio;
    case EbookFormatRole: return b.ebookFormat;
    case HasEbookRole: return !b.ebookFormat.isEmpty();
    case EbookProgressRole: return b.ebookProgress;
    case EbookItemIdRole: return b.ebookItemId.isEmpty() ? b.bookId : b.ebookItemId;
    case LastUpdateRole: return b.lastUpdate;
    }
    return {};
}

QHash<int, QByteArray> LibraryModel::roleNames() const
{
    return {{BookIdRole, "bookId"}, {TitleRole, "title"}, {AuthorRole, "author"}, {NarratorRole, "narrator"},
            {SeriesRole, "series"}, {DurationSecRole, "durationSec"}, {CoverUrlRole, "coverUrl"},
            {ProgressRole, "progress"}, {IsFinishedRole, "isFinished"}, {AddedAtRole, "addedAt"},
            {HasAudioRole, "hasAudio"}, {EbookFormatRole, "ebookFormat"}, {HasEbookRole, "hasEbook"},
            {EbookProgressRole, "ebookProgress"}, {EbookItemIdRole, "ebookItemId"}, {LastUpdateRole, "lastUpdate"}};
}

void LibraryModel::setBooks(const QVector<BookSummary> &books)
{
    m_all = books;
    m_index.clear();
    m_index.reserve(m_all.size());
    for (int i = m_all.size() - 1; i >= 0; --i) m_index[m_all.at(i).bookId] = i;   // walking backwards: the first duplicate wins, as the linear scans did
    m_ebookIndex.clear();
    for (int i = m_all.size() - 1; i >= 0; --i)
        if (!m_all.at(i).ebookItemId.isEmpty()) m_ebookIndex[m_all.at(i).ebookItemId] = i;
    m_series->setBooks(books);
    m_authors->setBooks(books);
    rebuild();
}

const BookSummary *LibraryModel::findBook(const QString &bookId) const
{
    const auto it = m_index.constFind(bookId);
    return it == m_index.constEnd() ? nullptr : &m_all.at(*it);
}

const BookSummary *LibraryModel::findByItemId(const QString &itemId) const
{
    int best = -1;
    const auto a = m_index.constFind(itemId);
    if (a != m_index.constEnd() && m_all.at(*a).hasAudio) best = *a;
    const auto e = m_ebookIndex.constFind(itemId);
    if (e != m_ebookIndex.constEnd() && (best < 0 || *e < best)) best = *e;
    return best < 0 ? nullptr : &m_all.at(best);
}

void LibraryModel::updateProgress(const QString &bookId, double progress, bool finished, qint64 lastUpdate)
{
    {
        const auto found = m_index.constFind(bookId);
        if (found == m_index.constEnd()) return;
        const int i = *found;
        m_all[i].progress = std::clamp(progress, 0.0, 1.0);
        m_all[i].isFinished = finished;
        if (lastUpdate > 0) m_all[i].lastUpdate = lastUpdate;
        // Filter or sort may depend on progress: rebuild only then, otherwise a cheap dataChanged.
        if (m_filter != FilterAll || m_sortKey == SortProgress) {
            rebuild();
        } else {
            const int row = m_viewRow.value(i, -1);
            if (row >= 0)
                emit dataChanged(index(row), index(row), {ProgressRole, IsFinishedRole, LastUpdateRole});
        }
    }
}

QVariant LibraryModel::itemDetail(const QString &bookId)
{
    const auto it = m_detail.constFind(bookId);
    if (it != m_detail.constEnd()) return *it;
    if (!bookId.isEmpty() && !m_detailPending.contains(bookId)) {
        m_detailPending.insert(bookId);
        emit itemDetailRequested(bookId);
    }
    return QVariant::fromValue(nullptr);   // null in QML: not there yet
}

void LibraryModel::refresh()
{
    m_detail.clear();
    m_detailPending.clear();
    emit refreshRequested();
}

void LibraryModel::setLoading(bool l)
{
    if (l == m_loading) return;
    m_loading = l;
    emit loadingChanged();
}

void LibraryModel::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

void LibraryModel::setItemDetail(const QString &bookId, const QVariantMap &detail)
{
    m_detailPending.remove(bookId);
    m_detail.insert(bookId, detail);
    emit itemDetailReady(bookId);
}

void LibraryModel::failPendingDetails()
{
    const QSet<QString> p = std::exchange(m_detailPending, {});
    for (const QString &id : p) emit itemDetailFailed(id);
}

QString LibraryModel::ebookFormat(const QString &bookId) const
{
    for (const BookSummary &b : m_all)
        if (b.bookId == bookId)
            return b.ebookFormat;
    return {};
}

bool LibraryModel::hasEbook(const QString &bookId) const
{
    for (const BookSummary &b : m_all)
        if (b.bookId == bookId)
            return !b.ebookFormat.isEmpty();
    return false;
}

namespace {
constexpr double kAtEnd = 0.99;   // a position this far in counts as "at the end": "not finished" restarts it instead of leaving 99 %
}

QVariantMap LibraryModel::planFinished(const QString &bookId, bool finished) const
{
    for (const BookSummary &b : m_all) {
        if (b.bookId != bookId) continue;
        const bool hasEbook = !b.ebookFormat.isEmpty();
        const auto pre = m_preMark.constFind(bookId);
        // the position to hold: finished = the end; not finished = what it was (before the mark, else what it is), 0 when that is the end
        double audio = -1, ebook = -1, list;
        if (finished) {
            if (b.hasAudio && b.durationSec > 0) audio = b.durationSec;
            if (hasEbook) ebook = 1;
            list = 1;
        } else {
            const double wasAudio = pre != m_preMark.constEnd() ? pre->progress : b.progress;
            const double wasEbook = pre != m_preMark.constEnd() ? pre->ebookProgress : b.ebookProgress;
            const double keepAudio = wasAudio >= kAtEnd ? 0.0 : wasAudio;
            const double keepEbook = wasEbook >= kAtEnd ? 0.0 : wasEbook;
            if (b.hasAudio && b.durationSec > 0) audio = keepAudio * b.durationSec;
            if (hasEbook) ebook = keepEbook;
            list = b.hasAudio ? keepAudio : keepEbook;   // an ebook-only entry shows its reading progress as `progress`
        }
        return {{"positionSec", audio}, {"durationSec", b.durationSec}, {"ebookFraction", ebook}, {"progress", list}};
    }
    return {};
}

QString LibraryModel::entryOf(const QString &itemId) const
{
    for (const BookSummary &b : m_all)
        if (b.bookId == itemId) return itemId;
    for (const BookSummary &b : m_all)
        if (!b.ebookItemId.isEmpty() && b.ebookItemId == itemId) return b.bookId;
    return {};
}

QString LibraryModel::titleOf(const QString &itemId) const
{
    const QString id = entryOf(itemId);
    for (const BookSummary &b : m_all)
        if (b.bookId == id) return b.title;
    return {};
}

bool LibraryModel::isFinishedBook(const QString &itemId) const
{
    const QString id = entryOf(itemId);
    for (const BookSummary &b : m_all)
        if (b.bookId == id) return b.isFinished;
    return false;
}

QVariantMap LibraryModel::nextInSeries(const QString &itemId) const
{
    const BookSummary *cur = findBook(entryOf(itemId));
    if (!cur) return {};
    for (const QString &name : seriesNames(cur->series)) {
        const double seq = seriesSequence(cur->series, name);
        if (seq <= 0) continue;
        const BookSummary *best = nullptr;
        double bestSeq = 0;
        for (const BookSummary &b : m_all) {
            if (!b.hasAudio || b.bookId == cur->bookId) continue;
            const double s = seriesSequence(b.series, name);
            if (s <= seq || !seriesNames(b.series).contains(name)) continue;
            if (!best || s < bestSeq || (s == bestSeq && b.title < best->title)) { best = &b; bestSeq = s; }
        }
        if (best) return {{QStringLiteral("bookId"), best->bookId}, {QStringLiteral("title"), best->title}, {QStringLiteral("series"), name}};
    }
    return {};
}

void LibraryModel::markFinished(const QString &itemId, bool finished)
{
    const QString bookId = entryOf(itemId);
    const QVariantMap plan = planFinished(bookId, finished);
    if (plan.isEmpty()) return;
    emit finishedRequested(bookId, finished, plan);     // first: the owner reads the entry as it was
    for (const BookSummary &b : std::as_const(m_all)) {
        if (b.bookId != bookId) continue;
        if (finished) m_preMark.insert(bookId, {b.progress, b.hasAudio ? b.ebookProgress : b.progress});
        else m_preMark.remove(bookId);
        break;
    }
    const double eb = plan.value("ebookFraction").toDouble();
    setFinishedState(bookId, finished, plan.value("progress").toDouble(), eb, QDateTime::currentMSecsSinceEpoch());
}

void LibraryModel::setFinishedState(const QString &bookId, bool finished, double progress, double ebookProgress, qint64 lastUpdate)
{
    {
        const auto found = m_index.constFind(bookId);
        if (found == m_index.constEnd()) return;
        const int i = *found;
        m_all[i].isFinished = finished;
        m_all[i].progress = std::clamp(progress, 0.0, 1.0);
        if (ebookProgress >= 0 && m_all[i].hasAudio) m_all[i].ebookProgress = std::clamp(ebookProgress, 0.0, 1.0);
        if (lastUpdate > 0) m_all[i].lastUpdate = lastUpdate;
        if (m_filter != FilterAll || m_sortKey == SortProgress) {
            rebuild();
        } else {
            const int row = m_viewRow.value(i, -1);
            if (row >= 0) emit dataChanged(index(row), index(row), {ProgressRole, IsFinishedRole, EbookProgressRole, LastUpdateRole});
        }
    }
}

QString LibraryModel::ebookItemIdOf(const QString &bookId) const
{
    for (const BookSummary &b : m_all)
        if (b.bookId == bookId)
            return b.ebookItemId.isEmpty() ? b.bookId : b.ebookItemId;
    return bookId;
}

void LibraryModel::updateEbookProgress(const QString &ebookItemId, double progress)
{
    for (int i = 0; i < m_all.size(); ++i) {
        if (m_all[i].ebookItemId.isEmpty() ? m_all[i].bookId != ebookItemId : m_all[i].ebookItemId != ebookItemId)
            continue;
        m_all[i].ebookProgress = std::clamp(progress, 0.0, 1.0);
        const int row = m_view.indexOf(i);
        if (row >= 0)
            emit dataChanged(index(row), index(row), {EbookProgressRole});
        return;
    }
}

bool LibraryModel::isEbookOnly(const QString &bookId) const
{
    for (const BookSummary &b : m_all)
        if (b.bookId == bookId)
            return !b.hasAudio && !b.ebookFormat.isEmpty();
    return false;
}

int LibraryModel::indexOfBook(const QString &bookId) const
{
    for (int r = 0; r < m_view.size(); ++r)
        if (m_all.at(m_view.at(r)).bookId == bookId)
            return r;
    return -1;
}

QObject *LibraryModel::createView()
{
    auto *v = new LibraryViewModel;      // no parent: the caller's QML engine owns it (it is returned to JavaScript)
    v->setSourceModel(this);
    return v;
}

bool LibraryModel::accepts(const BookSummary &b) const
{
    switch (m_filter) {
    case FilterAll: break;
    case FilterInProgress: if (b.isFinished || (b.progress <= 0 && b.ebookProgress <= 0)) return false; break;
    case FilterNotStarted: if (b.isFinished || b.progress > 0 || b.ebookProgress > 0) return false; break;
    case FilterFinished: if (!b.isFinished) return false; break;
    case FilterNotFinished: if (b.isFinished) return false; break;
    }
    if (!m_seriesFilter.isEmpty() && !seriesNames(b.series).contains(m_seriesFilter))
        return false;
    if (!m_authorFilter.isEmpty() && !authorNames(b.author).contains(m_authorFilter))
        return false;
    const QString q = m_search.trimmed();
    if (q.isEmpty())
        return true;
    // every word must appear in title, author or series
    // "format:ebook" / "format:audio" narrow to entries that can be read / listened to
    for (const QString &w : q.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (w.startsWith(QLatin1String("format:"), Qt::CaseInsensitive)) {
            const QString f = w.mid(7).toLower();
            if ((f == QLatin1String("ebook") || f == QLatin1String("ebooks")) && b.ebookFormat.isEmpty()) return false;
            if (f == QLatin1String("audio") && !b.hasAudio) return false;
            if (f == QLatin1String("ebook") || f == QLatin1String("ebooks") || f == QLatin1String("audio") || f.isEmpty()) continue;
        }
        if (!b.title.contains(w, Qt::CaseInsensitive) && !b.author.contains(w, Qt::CaseInsensitive)
            && !b.series.contains(w, Qt::CaseInsensitive))
            return false;
    }
    return true;
}

void LibraryModel::rebuild()
{
    QVector<int> view;
    for (int i = 0; i < m_all.size(); ++i)
        if (accepts(m_all.at(i)))
            view.push_back(i);

    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    auto cmpTitle = [&](const BookSummary &a, const BookSummary &b) {
        return coll.compare(sortableTitle(a.title), sortableTitle(b.title));
    };
    auto cmp = [&](int ia, int ib) -> int {
        const BookSummary &a = m_all.at(ia), &b = m_all.at(ib);
        switch (m_sortKey) {
        case SortTitle: return cmpTitle(a, b);
        case SortAuthor:
            if (int c = coll.compare(a.author, b.author)) return c;
            return cmpTitle(a, b);
        case SortSeries: {
            // books without a series go last
            if (a.series.isEmpty() != b.series.isEmpty()) return a.series.isEmpty() ? 1 : -1;
            QString na, nb; double xa, xb;
            splitSeries(a.series, na, xa); splitSeries(b.series, nb, xb);
            if (int c = coll.compare(na, nb)) return c;
            if (xa != xb) return xa < xb ? -1 : 1;
            return cmpTitle(a, b);
        }
        case SortAdded:
            if (a.addedAt != b.addedAt) return a.addedAt < b.addedAt ? -1 : 1;
            return cmpTitle(a, b);
        case SortDuration:
            if (a.durationSec != b.durationSec) return a.durationSec < b.durationSec ? -1 : 1;
            return cmpTitle(a, b);
        case SortProgress:
            if (a.progress != b.progress) return a.progress < b.progress ? -1 : 1;
            return cmpTitle(a, b);
        }
        return 0;
    };
    std::stable_sort(view.begin(), view.end(), [&](int a, int b) {
        const int c = cmp(a, b);
        return m_desc ? c > 0 : c < 0;
    });

    beginResetModel();
    m_view = view;
    m_viewRow.fill(-1, m_all.size());
    for (int r = 0; r < m_view.size(); ++r) m_viewRow[m_view.at(r)] = r;
    endResetModel();
    emit countChanged();
}

#define ABP_SETTER(Type, name, member, sig) \
    void LibraryModel::name(Type v) { if (member == v) return; member = v; rebuild(); emit sig(); }
ABP_SETTER(const QString &, setSearchText, m_search, searchTextChanged)
ABP_SETTER(SortKey, setSortKey, m_sortKey, sortKeyChanged)
ABP_SETTER(bool, setSortDescending, m_desc, sortDescendingChanged)
ABP_SETTER(Filter, setFilter, m_filter, filterChanged)
ABP_SETTER(const QString &, setSeriesFilter, m_seriesFilter, groupFilterChanged)
ABP_SETTER(const QString &, setAuthorFilter, m_authorFilter, groupFilterChanged)
#undef ABP_SETTER

} // namespace abp
