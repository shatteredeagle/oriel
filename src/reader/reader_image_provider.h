// SPDX-License-Identifier: MIT
// image://reader/page/<revision>: the current reader page, rendered by ReaderController. The revision (the controller's) makes
// QML ask again. image://reader/prev/<revision>: the page that was shown before the one asked for last, for the page-turn
// animation (the old page leaves while the new one arrives); a blank page the size of the view when there was none.
// Runs on the GUI thread (a synchronous provider).
#pragma once
#include "reader_controller.h"
#include <QQuickImageProvider>

namespace abp {

class ReaderImageProvider : public QQuickImageProvider {
public:
    explicit ReaderImageProvider(ReaderController *c) : QQuickImageProvider(QQuickImageProvider::Image), m_c(c) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        QImage img;
        if (id.startsWith(QLatin1String("prev"))) {
            img = m_prev.isNull() ? m_cur : m_prev;
            if (img.isNull()) img = m_c->renderPage();
        } else {
            const QString rev = id.section(QLatin1Char('/'), 1);
            img = m_c->renderPage();
            if (rev != m_curRev) { m_prev = m_cur; m_cur = img; m_curRev = rev; }
        }
        if (size) *size = img.size();
        return img;
    }
private:
    ReaderController *m_c;
    QImage m_cur, m_prev;
    QString m_curRev;
};

} // namespace abp
