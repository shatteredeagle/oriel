// SPDX-License-Identifier: MIT
#pragma once
#include "types.h"
#include <QAbstractListModel>
#include <QVector>

namespace abp {

class ChapterModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { TitleRole = Qt::UserRole + 1, StartSecRole, EndSecRole, IndexRole };
    explicit ChapterModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setChapters(const QVector<Chapter> &chapters);
    const QVector<Chapter> &chapters() const { return m_chapters; }
    // Index of the chapter containing `sec` (clamped to first/last); -1 when there are no chapters.
    Q_INVOKABLE int indexAt(double sec) const;

signals:
    void countChanged();

private:
    QVector<Chapter> m_chapters;
};

} // namespace abp
