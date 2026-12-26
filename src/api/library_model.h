// SPDX-License-Identifier: MIT
#pragma once
#include "group_model.h"
#include "types.h"
#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QVariantMap>
#include <QVector>

namespace abp {

// Filterable, sortable list of books. Search/sort/filter are properties so QML binds to them directly.
class LibraryModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)
    Q_PROPERTY(SortKey sortKey READ sortKey WRITE setSortKey NOTIFY sortKeyChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY sortDescendingChanged)
    // QML-friendly sorting: sortKeyName is one of sortKeys ("title","author","series","added","progress","duration"),
    // sortOrder is Qt.AscendingOrder / Qt.DescendingOrder. They alias sortKey / sortDescending.
    Q_PROPERTY(QString sortKeyName READ sortKeyName WRITE setSortKeyName NOTIFY sortKeyChanged)
    Q_PROPERTY(Qt::SortOrder sortOrder READ sortOrder WRITE setSortOrder NOTIFY sortDescendingChanged)
    Q_PROPERTY(QStringList sortKeys READ sortKeys CONSTANT)
    // Grouping data (derived from the loaded books) and filters that narrow the view to one series/author.
    Q_PROPERTY(abp::GroupModel *seriesGroups READ seriesGroups CONSTANT)
    Q_PROPERTY(abp::GroupModel *authorGroups READ authorGroups CONSTANT)
    Q_PROPERTY(QString seriesFilter READ seriesFilter WRITE setSeriesFilter NOTIFY groupFilterChanged)
    Q_PROPERTY(QString authorFilter READ authorFilter WRITE setAuthorFilter NOTIFY groupFilterChanged)
    Q_PROPERTY(Filter filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    // Catalog state, set by whoever loads the books (OrielCore from the catalog, the remote client from the core).
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
public:
    enum Roles {
        BookIdRole = Qt::UserRole + 1, TitleRole, AuthorRole, NarratorRole, SeriesRole,
        DurationSecRole, CoverUrlRole, ProgressRole, IsFinishedRole, AddedAtRole, HasAudioRole, EbookFormatRole, HasEbookRole, EbookProgressRole, EbookItemIdRole, LastUpdateRole
    };
    enum SortKey { SortTitle, SortAuthor, SortSeries, SortAdded, SortProgress, SortDuration };
    Q_ENUM(SortKey)
    enum Filter { FilterAll, FilterInProgress, FilterNotStarted, FilterFinished, FilterNotFinished };
    Q_ENUM(Filter)

    explicit LibraryModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setBooks(const QVector<BookSummary> &books);
    // Live progress update (e.g. from the player); keeps current view order stable unless sorting by progress.
    // `lastUpdate` > 0 also sets the role of that name (ms since epoch); 0 leaves it as it was.
    Q_INVOKABLE void updateProgress(const QString &bookId, double progress, bool finished, qint64 lastUpdate = 0);
    Q_INVOKABLE QString ebookFormat(const QString &bookId) const;
    Q_INVOKABLE bool hasEbook(const QString &bookId) const;      // has an ebook file (with or without audio)
    Q_INVOKABLE bool isEbookOnly(const QString &bookId) const;   // an ebook with no audio: open it in the reader, not the player
    Q_INVOKABLE int indexOfBook(const QString &bookId) const;   // row in the current view, -1 if hidden/unknown
    // A new filtered view of this model for one screen (abp::LibraryViewModel: query, kind, kindValue), owned by the caller's
    // QML object. It follows this model's rows, order and role changes; its filter is its own, not this model's searchText.
    Q_INVOKABLE QObject *createView();
    // The item that holds the ebook of an entry: its companion's id, its own id, or `bookId` back when unknown (so an
    // id that is already an ebook item passes through).
    Q_INVOKABLE QString ebookItemIdOf(const QString &bookId) const;
    // Reading progress of the ebook item `ebookItemId` (a merged entry shows it next to its audio progress).
    void updateEbookProgress(const QString &ebookItemId, double progress);
    // The user's "Mark as finished / not finished" (docs/sync.md). Updates the entry at once (optimistic; finishing remembers the
    // position it had, so the matching "not finished" puts it back) and emits finishedRequested for the owner of the data (OrielCore;
    // the phone UI forwards it to the core). Finished: progress 1 and, when the entry has an ebook, reading progress 1. Not finished
    // keeps the position unless it is at the very end, then it starts from 0.
    Q_INVOKABLE void markFinished(const QString &bookId, bool finished);
    // What markFinished(bookId, finished) would do to the entry, without doing it: {positionSec, durationSec, ebookFraction, progress}
    // (-1 = untouched). Empty map for an unknown id.
    QVariantMap planFinished(const QString &bookId, bool finished) const;
    // Sets the flag and the two progress values of an entry without any request (the core applying a server or queued value).
    void setFinishedState(const QString &bookId, bool finished, double progress, double ebookProgress = -1, qint64 lastUpdate = 0);
    Q_INVOKABLE bool isFinishedBook(const QString &itemId) const;
    // The next playable book after `itemId` in its series (the smallest higher sequence number among books with audio):
    // {bookId, title, series}, or an empty map when there is none or the book has no numbered series entry.
    Q_INVOKABLE QVariantMap nextInSeries(const QString &itemId) const;
    // The entry that holds an ABS item: itemId itself, or the entry whose merged ebook companion it is. "" when unknown.
    Q_INVOKABLE QString titleOf(const QString &itemId) const;
    Q_INVOKABLE QString entryOf(const QString &itemId) const;
    // Description and chapters of one title ({description, chapters:[{title,startSec,endSec}]}). Answers from the cache or
    // returns null and asks for it (itemDetailRequested); itemDetailReady(bookId) follows when setItemDetail delivers it.
    Q_INVOKABLE QVariant itemDetail(const QString &bookId);
    // Asks whoever owns the catalog to reload the library (and forgets the cached details). Nothing happens without a listener.
    Q_INVOKABLE void refresh();
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    void setLoading(bool l);
    void setError(const QString &e);
    void setItemDetail(const QString &bookId, const QVariantMap &detail);   // the answer to itemDetailRequested
    QVariantMap cachedItemDetail(const QString &bookId) const { return m_detail.value(bookId); }
    // The request could not be answered (offline, server error): every pending detail gets itemDetailFailed and may be asked again.
    void failPendingDetails();
    void clearItemDetails() { m_detail.clear(); }
    int totalCount() const { return m_all.size(); }
    const QVector<BookSummary> &allBooks() const { return m_all; }   // every entry, unfiltered, in load order
    // The entry with this id (the first one when an id repeats), or nullptr. O(1): a hash built when the books are set.
    const BookSummary *findBook(const QString &bookId) const;
    // The first entry (in load order) that is this audio item (bookId, with audio) or whose ebook item it is. O(1).
    const BookSummary *findByItemId(const QString &itemId) const;

    QString searchText() const { return m_search; }
    void setSearchText(const QString &s);
    SortKey sortKey() const { return m_sortKey; }
    void setSortKey(SortKey k);
    bool sortDescending() const { return m_desc; }
    void setSortDescending(bool d);
    QString sortKeyName() const;
    void setSortKeyName(const QString &name);
    Qt::SortOrder sortOrder() const { return m_desc ? Qt::DescendingOrder : Qt::AscendingOrder; }
    void setSortOrder(Qt::SortOrder o) { setSortDescending(o == Qt::DescendingOrder); }
    QStringList sortKeys() const;
    GroupModel *seriesGroups() const { return m_series; }
    GroupModel *authorGroups() const { return m_authors; }
    QString seriesFilter() const { return m_seriesFilter; }
    void setSeriesFilter(const QString &s);
    QString authorFilter() const { return m_authorFilter; }
    void setAuthorFilter(const QString &s);
    Filter filter() const { return m_filter; }
    void setFilter(Filter f);

signals:
    void searchTextChanged();
    void sortKeyChanged();
    void sortDescendingChanged();
    void filterChanged();
    void groupFilterChanged();
    void countChanged();
    void loadingChanged();
    void errorChanged();
    void itemDetailReady(const QString &bookId);
    void itemDetailFailed(const QString &bookId);
    void itemDetailRequested(const QString &bookId);   // for the owner of the data: fetch it, then setItemDetail
    // A user marked an entry (not) finished; plan = planFinished() computed before the entry changed. For the owner of the data.
    void finishedRequested(const QString &bookId, bool finished, const QVariantMap &plan);
    void refreshRequested();

private:
    void rebuild();
    bool accepts(const BookSummary &b) const;

    QVector<BookSummary> m_all;
    QVector<int> m_view;    // indices into m_all
    QHash<QString, int> m_index;   // bookId -> first index in m_all
    QHash<QString, int> m_ebookIndex;   // ebookItemId -> first index in m_all
    QVector<int> m_viewRow;        // index in m_all -> row in m_view, -1 when filtered out
    QString m_search;
    SortKey m_sortKey = SortTitle;
    bool m_desc = false;
    Filter m_filter = FilterAll;
    QString m_seriesFilter, m_authorFilter;
    GroupModel *m_series, *m_authors;
    QHash<QString, QVariantMap> m_detail;
    struct PreMark { double progress = 0, ebookProgress = 0; };
    QHash<QString, PreMark> m_preMark;   // position an entry had when it was marked finished: the matching "not finished" restores it
    QSet<QString> m_detailPending;
    bool m_loading = false;
    QString m_error;
};

} // namespace abp
