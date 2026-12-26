// SPDX-License-Identifier: MIT
// Full-text search over the chapters of a book, case-insensitive, done in short slices on the GUI thread so a big book
// never freezes the window: every slice scans chapters for at most ~10 ms, then yields to the event loop.
// Offsets are positions in the chapter's plain text, which equal QTextDocument positions and do not depend on font or
// window size, so hits stay valid across re-layout.
#pragma once
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>
#include <functional>

namespace abp {

class BookSearch : public QObject {
    Q_OBJECT
public:
    struct Hit {
        int spine = 0;
        int offset = 0;       // start in the chapter's plain text
        int length = 0;
        QString before, hit, after;   // snippet around the match, whitespace collapsed
    };
    using TextFn = std::function<QString(int spine)>;
    // Optional: false means "the text of this chapter is still being prepared". The search then waits (no polling) until resume().
    using ReadyFn = std::function<bool(int spine)>;

    explicit BookSearch(QObject *parent = nullptr);
    // Starts a new search over these spine indexes (in this order); a running one is cancelled. Queries shorter than two
    // characters (after trimming) find nothing.
    void start(const QVector<int> &spines, TextFn text, const QString &query, int maxHits = 1000, int sliceMs = 10, ReadyFn ready = nullptr);
    void resume();          // a chapter the search was waiting for may be ready now
    void cancel();
    bool running() const { return m_running; }
    bool truncated() const { return m_truncated; }
    QString query() const { return m_query; }
    const QVector<Hit> &hits() const { return m_hits; }
    double progress() const { return m_spines.isEmpty() ? 1.0 : double(m_next) / m_spines.size(); }

    // All hits of one chapter text (used by start(), public for tests).
    static QVector<Hit> scan(int spine, const QString &text, const QString &query, int limit);

signals:
    void hitsChanged();     // after a slice that found something, and once at the end
    void finished();

private:
    void step();

    QTimer m_timer;
    QVector<int> m_spines;
    TextFn m_text;
    ReadyFn m_ready;
    bool m_waiting = false;
    QString m_query;
    QVector<Hit> m_hits;
    int m_next = 0, m_max = 1000, m_slice = 10;
    bool m_running = false, m_truncated = false;
};

} // namespace abp
