#include "imageprovider.h"
#include "decodecache.h"

#include <QtCore/QLoggingCategory>
#include <QtCore/QMetaObject>
#include <QtCore/QThread>
#include <QtCore/QUrl>
#include <QtQuick/QQuickTextureFactory>

Q_DECLARE_LOGGING_CATEGORY(lcOmaView)

namespace omaview {

/// QQuickPixmap hands the provider everything after "image://omaview/", with
/// the leading slash already stripped and the path still percent-encoded.
/// Absolute paths and paths containing spaces both depend on undoing that.
QString pathFromProviderId(const QString& id) {
    QString path = QUrl::fromPercentEncoding(id.toUtf8());
    if (!path.startsWith(QLatin1Char('/')))
        path.prepend(QLatin1Char('/'));
    return path;
}

DecodeResponse::DecodeResponse(QString path, QSize requestedSize)
    : m_path(std::move(path)), m_requestedSize(requestedSize) {
    setAutoDelete(false);
}

QQuickTextureFactory* DecodeResponse::textureFactory() const {
    return QQuickTextureFactory::textureFactoryForImage(m_image);
}

QString DecodeResponse::errorString() const {
    return m_errorString;
}

void DecodeResponse::cancel() {
    m_cancelled.storeRelease(1);
}

void DecodeResponse::finishWithCachedImage(const QImage& image) {
    m_image = image;
    QMetaObject::invokeMethod(this, &QQuickImageResponse::finished, Qt::QueuedConnection);
}

void DecodeResponse::run() {
    if (m_cancelled.loadAcquire()) {
        emit finished();
        return;
    }

    const CacheKey key = CacheKey::forFile(m_path, m_requestedSize);
    const QImage cached = DecodeCache::instance().lookup(key);
    if (!cached.isNull()) {
        m_image = cached;
        emit finished();
        return;
    }

    const DecodeResult result = Decoder::decode(m_path, m_requestedSize);

    if (m_cancelled.loadAcquire()) {
        emit finished();
        return;
    }

    if (result.ok()) {
        m_image = result.image;
        DecodeCache::instance().insert(key, result.image);
    } else {
        m_errorString = result.errorString;
    }

    emit finished();
}

ImageProvider::ImageProvider() {
    // Two is enough: at most one image is on screen, plus one in flight during
    // a navigation step. Everything else belongs to the preloader's pool.
    m_pool.setMaxThreadCount(2);
    m_pool.setObjectName(QStringLiteral("omaview-decode"));
}

QQuickImageResponse* ImageProvider::requestImageResponse(const QString& id,
                                                         const QSize& requestedSize) {
    const QString path = pathFromProviderId(id);
    auto* response = new DecodeResponse(path, requestedSize);

    // Check the cache on the calling thread. A hit is the whole point of
    // preloading, and making it wait for a pool slot would put it behind
    // whatever decode is already running -- up to ~60 ms for a large JPEG,
    // four frames of latency on an image we already have in memory.
    const QImage cached = DecodeCache::instance().lookup(CacheKey::forFile(path, requestedSize));
    if (!cached.isNull()) {
        qCDebug(lcOmaView) << "cache hit" << path << requestedSize;
        response->finishWithCachedImage(cached);
        return response;
    }

    qCDebug(lcOmaView) << "decode request" << id << "->" << path << requestedSize;
    m_pool.start(response);
    return response;
}

} // namespace omaview
