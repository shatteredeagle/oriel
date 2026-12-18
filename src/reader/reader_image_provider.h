// SPDX-License-Identifier: MIT
// image://reader/<anything>: the current reader page, rendered by ReaderController. The id (the controller's revision)
// only exists to make QML ask again; it is not used. Runs on the GUI thread (a synchronous provider).
#pragma once
#include "reader_controller.h"
#include <QQuickImageProvider>

namespace abp {

class ReaderImageProvider : public QQuickImageProvider {
public:
    explicit ReaderImageProvider(ReaderController *c) : QQuickImageProvider(QQuickImageProvider::Image), m_c(c) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override
    {
        QImage img = m_c->renderPage();
        if (size) *size = img.size();
        return img;
    }
private:
    ReaderController *m_c;
};

} // namespace abp
