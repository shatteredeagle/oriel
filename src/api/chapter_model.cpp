// SPDX-License-Identifier: MIT
#include "chapter_model.h"
#include <algorithm>

namespace abp {

ChapterModel::ChapterModel(QObject *parent) : QAbstractListModel(parent) {}

int ChapterModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_chapters.size();
}

QVariant ChapterModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_chapters.size())
        return {};
    const Chapter &c = m_chapters.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole: return c.title;
    case StartSecRole: return c.startSec;
    case EndSecRole: return c.endSec;
    case IndexRole: return c.index;
    }
    return {};
}

QHash<int, QByteArray> ChapterModel::roleNames() const
{
    return {{TitleRole, "title"}, {StartSecRole, "startSec"}, {EndSecRole, "endSec"}, {IndexRole, "index"}};
}

void ChapterModel::setChapters(const QVector<Chapter> &chapters)
{
    beginResetModel();
    m_chapters = chapters;
    for (int i = 0; i < m_chapters.size(); ++i)
        m_chapters[i].index = i;
    endResetModel();
    emit countChanged();
}

int ChapterModel::indexAt(double sec) const
{
    if (m_chapters.isEmpty())
        return -1;
    // last chapter whose start <= sec
    auto it = std::upper_bound(m_chapters.begin(), m_chapters.end(), sec,
                               [](double s, const Chapter &c) { return s < c.startSec; });
    return it == m_chapters.begin() ? 0 : int(it - m_chapters.begin()) - 1;
}

} // namespace abp
