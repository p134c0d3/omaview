#pragma once

#include "decoder.h"

#include <QtCore/QAtomicInt>
#include <QtCore/QRunnable>
#include <QtCore/QThreadPool>
#include <QtQuick/QQuickAsyncImageProvider>
#include <QtQuick/QQuickImageResponse>

namespace omaview {

/// One in-flight decode. Both a QQuickImageResponse (what the QML engine holds)
/// and a QRunnable (what the pool runs).
///
/// Lifetime contract, per QQuickPixmapReader: the engine deletes a response only
/// after it emits finished(). run() therefore emits finished() on EVERY path,
/// including cancellation, and auto-delete is off so the pool never frees an
/// object the engine still owns.
class DecodeResponse : public QQuickImageResponse, public QRunnable {
    Q_OBJECT

public:
    DecodeResponse(QString path, QSize requestedSize);

    QQuickTextureFactory* textureFactory() const override;
    QString errorString() const override;
    void cancel() override;
    void run() override;

private:
    QString m_path;
    QSize m_requestedSize;
    QImage m_image;
    QString m_errorString;
    QAtomicInt m_cancelled = 0;
};

/// Serves "image://omaview/<absolute path>".
///
/// Asynchronous rather than the simpler QQuickImageProvider because only
/// QQuickImageResponse offers cancel(), which the Phase 2 preloader needs to
/// drop decodes that fall out of the prefetch window. See ADR-004.
class ImageProvider : public QQuickAsyncImageProvider {
public:
    ImageProvider();

    QQuickImageResponse* requestImageResponse(const QString& id,
                                              const QSize& requestedSize) override;

private:
    QThreadPool m_pool;
};

} // namespace omaview
