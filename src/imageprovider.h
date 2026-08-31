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

    /// Serve an image already in the cache without ever touching a thread pool.
    /// finished() is queued so it lands after the engine has taken ownership of
    /// this object, which it has not yet done when requestImageResponse returns.
    void finishWithCachedImage(const QImage& image);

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
/// QQuickImageResponse offers cancel(), which the preloader needs to drop
/// decodes that fall out of the prefetch window. See ADR-004.
class ImageProvider : public QQuickAsyncImageProvider {
public:
    ImageProvider();

    QQuickImageResponse* requestImageResponse(const QString& id,
                                              const QSize& requestedSize) override;

private:
    /// Small on purpose: this pool only ever serves the image on screen. Bulk
    /// prefetching has its own pool so it can never delay a visible decode.
    QThreadPool m_pool;
};

} // namespace omaview
