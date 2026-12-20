// SPDX-License-Identifier: MIT
#include "group_model.h"
#include <QCollator>
#include <algorithm>
#include <limits>

namespace abp {

namespace {
QStringList splitList(const QString &s)
{
    QStringList out;
    for (const QString &p : s.split(QStringLiteral(", "), Qt::SkipEmptyParts))
        if (!p.trimmed().isEmpty())
            out << p.trimmed();
    return out;
}
void splitSeq(const QString &entry, QString &name, double &seq)
{
    name = entry;
    seq = 0;
    const int h = entry.lastIndexOf(QLatin1Char('#'));
    if (h > 0) {
        bool ok = false;
        const double n = entry.mid(h + 1).toDouble(&ok);
        if (ok) {
            seq = n;
            name = entry.left(h).trimmed();
        }
    }
}
} // namespace

QStringList seriesNames(const QString &f)
{
    QStringList out;
    for (const QString &e : splitList(f)) {
        QString n; double q;
        splitSeq(e, n, q);
        out << n;
    }
    return out;
}

double seriesSequence(const QString &f, const QString &name)
{
    for (const QString &e : splitList(f)) {
        QString n; double q;
        splitSeq(e, n, q);
        if (n == name)
            return q;
    }
    return 0;
}

QStringList authorNames(const QString &f) { return splitList(f); }

GroupModel::GroupModel(Kind kind, QObject *parent) : QAbstractListModel(parent), m_kind(kind) {}

int GroupModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_groups.size(); }

QVariant GroupModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_groups.size())
        return {};
    const Group &g = m_groups.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return g.name;
    case CountRole: return g.bookIds.size();
    case BookIdsRole: return g.bookIds;
    case CoverUrlRole: return g.coverUrl;
    case DurationSecRole: return g.durationSec;
    }
    return {};
}

QHash<int, QByteArray> GroupModel::roleNames() const
{
    return {{NameRole, "name"}, {CountRole, "count"}, {BookIdsRole, "bookIds"}, {CoverUrlRole, "coverUrl"},
            {DurationSecRole, "durationSec"}};
}

void GroupModel::setBooks(const QVector<BookSummary> &books)
{
    struct Entry { QString id, title; double seq; };
    QHash<QString, QVector<Entry>> byName;
    QHash<QString, Group> info;
    for (const BookSummary &b : books) {
        const QStringList names = m_kind == Series ? seriesNames(b.series) : authorNames(b.author);
        for (const QString &n : names) {
            byName[n].push_back({b.bookId, b.title, m_kind == Series ? seriesSequence(b.series, n) : 0});
            Group &g = info[n];
            g.durationSec += b.durationSec;
        }
    }
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    for (auto it = byName.begin(); it != byName.end(); ++it)
        std::stable_sort(it->begin(), it->end(), [&](const Entry &a, const Entry &b) {
            // unnumbered volumes (seq 0) go after the numbered ones
            const double sa = a.seq > 0 ? a.seq : std::numeric_limits<double>::infinity();
            const double sb = b.seq > 0 ? b.seq : std::numeric_limits<double>::infinity();
            if (sa != sb) return sa < sb;
            return coll.compare(a.title, b.title) < 0;
        });
    QHash<QString, QUrl> coverById;
    for (const BookSummary &b : books)
        coverById.insert(b.bookId, b.coverUrl);

    QVector<Group> out;
    for (auto it = byName.cbegin(); it != byName.cend(); ++it) {
        Group g = info.value(it.key());
        g.name = it.key();
        for (const Entry &e : it.value())
            g.bookIds << e.id;
        g.coverUrl = coverById.value(g.bookIds.first());
        out.push_back(g);
    }
    std::sort(out.begin(), out.end(), [&](const Group &a, const Group &b) { return coll.compare(a.name, b.name) < 0; });
    beginResetModel();
    m_groups = out;
    endResetModel();
    emit countChanged();
}

int GroupModel::indexOfGroup(const QString &name) const
{
    for (int i = 0; i < m_groups.size(); ++i)
        if (m_groups.at(i).name == name)
            return i;
    return -1;
}

QStringList GroupModel::bookIds(const QString &name) const
{
    const int i = indexOfGroup(name);
    return i < 0 ? QStringList() : m_groups.at(i).bookIds;
}

} // namespace abp
