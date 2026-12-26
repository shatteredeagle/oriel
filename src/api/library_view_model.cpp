// SPDX-License-Identifier: MIT
#include "library_view_model.h"
#include "group_model.h"
#include "library_model.h"
#include <QRegularExpression>

namespace abp {

LibraryViewModel::LibraryViewModel(QObject *parent) : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);   // a progress or finished change re-runs the filter for that row (Continue Listening)
    connect(this, &QAbstractItemModel::rowsInserted, this, &LibraryViewModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &LibraryViewModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &LibraryViewModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &LibraryViewModel::countChanged);
}

void LibraryViewModel::refilter()
{
    invalidateFilter();
    emit countChanged();
}

void LibraryViewModel::setQuery(const QString &q)
{
    if (q == m_query) return;
    m_query = q;
    m_words = q.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    refilter();
    emit queryChanged();
}

void LibraryViewModel::setKind(const QString &k)
{
    if (k == m_kind) return;
    m_kind = k;
    refilter();
    emit kindChanged();
}

void LibraryViewModel::setKindValue(const QString &v)
{
    if (v == m_kindValue) return;
    m_kindValue = v;
    refilter();
    emit kindValueChanged();
}

void LibraryViewModel::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    refilter();
    emit statusChanged();
}

bool LibraryViewModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QAbstractItemModel *m = sourceModel();
    if (!m) return false;
    const QModelIndex ix = m->index(row, 0, parent);
    auto role = [&](int r) { return m->data(ix, r); };
    if (m_kind == QLatin1String("continue")) {
        if (role(LibraryModel::IsFinishedRole).toBool()
            || !(role(LibraryModel::ProgressRole).toDouble() > 0 || role(LibraryModel::EbookProgressRole).toDouble() > 0))
            return false;
    } else if (m_kind == QLatin1String("author")) {
        if (!authorNames(role(LibraryModel::AuthorRole).toString()).contains(m_kindValue)) return false;
    } else if (m_kind == QLatin1String("series")) {
        if (!seriesNames(role(LibraryModel::SeriesRole).toString()).contains(m_kindValue)) return false;
    }
    if (m_status != QLatin1String("all")) {
        const bool finished = role(LibraryModel::IsFinishedRole).toBool();
        const bool started = role(LibraryModel::ProgressRole).toDouble() > 0 || role(LibraryModel::EbookProgressRole).toDouble() > 0;
        if (m_status == QLatin1String("progress") && !(started && !finished)) return false;
        if (m_status == QLatin1String("notstarted") && (started || finished)) return false;
        if (m_status == QLatin1String("finished") && !finished) return false;
        if (m_status == QLatin1String("unfinished") && finished) return false;
    }
    if (m_words.isEmpty()) return true;
    const QString title = role(LibraryModel::TitleRole).toString(), author = role(LibraryModel::AuthorRole).toString(),
                  narrator = role(LibraryModel::NarratorRole).toString(), series = role(LibraryModel::SeriesRole).toString();
    for (const QString &w : m_words) {
        if (w.startsWith(QLatin1String("format:"))) {      // format:ebook / format:audio narrow to one format
            const QString f = w.mid(7);
            if ((f == QLatin1String("ebook") || f == QLatin1String("ebooks")) && !role(LibraryModel::HasEbookRole).toBool()) return false;
            if (f == QLatin1String("audio") && !role(LibraryModel::HasAudioRole).toBool()) return false;
            if (f == QLatin1String("ebook") || f == QLatin1String("ebooks") || f == QLatin1String("audio") || f.isEmpty()) continue;
        }
        if (!title.contains(w, Qt::CaseInsensitive) && !author.contains(w, Qt::CaseInsensitive)
            && !narrator.contains(w, Qt::CaseInsensitive) && !series.contains(w, Qt::CaseInsensitive))
            return false;
    }
    return true;
}

int LibraryViewModel::indexOfBook(const QString &bookId) const
{
    for (int r = 0; r < rowCount(); ++r)
        if (data(index(r, 0), LibraryModel::BookIdRole).toString() == bookId) return r;
    return -1;
}

QVariantMap LibraryViewModel::get(int row) const
{
    QVariantMap out;
    if (row < 0 || row >= rowCount()) return out;
    const auto names = roleNames();
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        out.insert(QString::fromUtf8(it.value()), data(index(row, 0), it.key()));
    return out;
}

} // namespace abp
