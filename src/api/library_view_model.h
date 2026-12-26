// SPDX-License-Identifier: MIT
#pragma once
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QVariantMap>

namespace abp {

// One screen's filtered view of the library: the same rows and roles as LibraryModel, in its order, narrowed by a search query and a
// "kind" (everything, Continue Listening, one author, one series). Each library page owns its own, so a series page stacked over the
// library does not change the library underneath it (the model's own searchText / filter properties are shared by every reader).
// The walk is C++ over the roles, so a keystroke in a 5,000-book library costs milliseconds instead of the second the QML predicate
// took (R3U-11). Created from QML with LibraryModel::createView(); the QML mock has no such call and keeps its JavaScript filter.
class LibraryViewModel : public QSortFilterProxyModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY kindChanged)             // "all" | "continue" | "author" | "series"
    Q_PROPERTY(QString kindValue READ kindValue WRITE setKindValue NOTIFY kindValueChanged)
    Q_PROPERTY(QString status READ status WRITE setStatus NOTIFY statusChanged)     // "all" | "progress" | "notstarted" | "finished" | "unfinished"
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    explicit LibraryViewModel(QObject *parent = nullptr);

    QString query() const { return m_query; }
    void setQuery(const QString &q);
    QString kind() const { return m_kind; }
    void setKind(const QString &k);
    QString kindValue() const { return m_kindValue; }
    void setKindValue(const QString &v);

    QString status() const { return m_status; }
    void setStatus(const QString &s);

    // The row in this view of a book (-1 when it is filtered out), and one row's roles as a map (the book menu, tests).
    Q_INVOKABLE int indexOfBook(const QString &bookId) const;
    Q_INVOKABLE QVariantMap get(int row) const;

signals:
    void queryChanged();
    void kindChanged();
    void kindValueChanged();
    void statusChanged();
    void countChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    void refilter();
    QString m_query, m_kind = QStringLiteral("all"), m_kindValue, m_status = QStringLiteral("all");
    QStringList m_words;       // the query, lower case, split on white space
};

} // namespace abp
