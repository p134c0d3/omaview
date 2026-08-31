#include "imageprovider.h"

#include <QtCore/QLoggingCategory>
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

void DecodeResponse::run() {
    if (m_cancelled.loadAcquire()) {
        emit finished();
        return;
    }

    const DecodeResult result = Decoder::decode(m_path, m_requestedSize);

    if (m_cancelled.loadAcquire()) {
        emit finished();
        return;
    }

    if (result.ok())
        m_image = result.image;
    else
        m_errorString = result.errorString;

    emit finished();
}

ImageProvider::ImageProvider() {
    // Leave one thread for the GUI and render threads. Measured
    // idealThreadCount() on the target machine is 8. omaview-spec.md P2-2.
    m_pool.setMaxThreadCount(qMax(2, QThread::idealThreadCount() - 1));
}

QQuickImageResponse* ImageProvider::requestImageResponse(const QString& id,
                                                         const QSize& requestedSize) {
    const QString path = pathFromProviderId(id);
    qCDebug(lcOmaView) << "decode request" << id << "->" << path << requestedSize;
    auto* response = new DecodeResponse(path, requestedSize);
    m_pool.start(response);
    return response;
}

} // namespace omaview
