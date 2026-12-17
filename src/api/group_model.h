// SPDX-License-Identifier: MIT
// Series / author grouping of the loaded library, derived locally from BookSummary (no extra requests).
#pragma once
#include "types.h"
#include <QAbstractListModel>
#include <QStringList>
#include <QVector>

namespace abp {

// ABS joins several series/authors with ", " ("Dune #1, Arrakis Saga #3"; "Mark Twain, Terry Pratchett").
QStringList seriesNames(const QString &seriesField);                           // names without the "#N"
double seriesSequence(const QString &seriesField, const QString &name);        // 0 when unnumbered
QStringList authorNames(const QString &authorField);

class GroupModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Kind { Series, Author };
    Q_ENUM(Kind)
    enum Roles { NameRole = Qt::UserRole + 1, CountRole, BookIdsRole, CoverUrlRole, DurationSecRole };

    explicit GroupModel(Kind kind, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setBooks(const QVector<BookSummary> &books);
    Q_INVOKABLE int indexOfGroup(const QString &name) const;
    Q_INVOKABLE QStringList bookIds(const QString &name) const;   // series: in volume order

signals:
    void countChanged();

private:
    struct Group {
        QString name;
        QStringList bookIds;
        QUrl coverUrl;
        double durationSec = 0;
    };
    Kind m_kind;
    QVector<Group> m_groups;
};

} // namespace abp
