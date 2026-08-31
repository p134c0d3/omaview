#include "omaview.h"
#include "decoder.h"

#include <QtCore/QFileInfo>
#include <QtCore/QUrl>

namespace omaview {

OmaView::OmaView(QObject* parent) : QObject(parent) {}

bool OmaView::open(const QString& path) {
    const QString local =
        path.startsWith(QLatin1String("file://")) ? QUrl(path).toLocalFile() : path;

    if (!m_model.load(local)) {
        m_model.clear();
        m_sourceSize = QSize();
        m_errorString = QFileInfo::exists(local)
                            ? QStringLiteral("No images in %1").arg(local)
                            : QStringLiteral("No such file or directory: %1").arg(local);
        emit currentChanged();
        return false;
    }

    refreshCurrent();
    return !hasError();
}

bool OmaView::openList(const QStringList& paths) {
    if (!m_model.loadList(paths)) {
        m_model.clear();
        m_sourceSize = QSize();
        m_errorString = QStringLiteral("Empty file list");
        emit currentChanged();
        return false;
    }
    refreshCurrent();
    return !hasError();
}

void OmaView::refreshCurrent() {
    m_sourceSize = QSize();
    m_errorString.clear();

    const QString path = m_model.currentPath();
    if (path.isEmpty()) {
        m_errorString = QStringLiteral("Nothing to show");
        emit currentChanged();
        return;
    }

    // Header-only probe, never a decode: navigation stays responsive and the
    // error state is known before the async provider is asked for pixels.
    const DecodeResult result = Decoder::probe(path);
    m_sourceSize = result.sourceSize;
    if (result.error != DecodeError::None) {
        m_errorString = result.errorString.isEmpty()
                            ? QStringLiteral("Cannot read %1").arg(QFileInfo(path).fileName())
                            : result.errorString;
    }

    emit currentChanged();
}

bool OmaView::next() {
    if (!m_model.next(m_wrap))
        return false;
    refreshCurrent();
    return true;
}

bool OmaView::previous() {
    if (!m_model.previous(m_wrap))
        return false;
    refreshCurrent();
    return true;
}

bool OmaView::first() {
    if (!m_model.first())
        return false;
    refreshCurrent();
    return true;
}

bool OmaView::last() {
    if (!m_model.last())
        return false;
    refreshCurrent();
    return true;
}

bool OmaView::setIndex(int index) {
    if (!m_model.setIndex(index))
        return false;
    refreshCurrent();
    return true;
}

QString OmaView::imageSource() const {
    const QString path = m_model.currentPath();
    if (path.isEmpty() || hasError())
        return QString();
    // Percent-encode everything but the separators: real photo libraries have
    // directories with spaces in them. See ADR-005.
    return QStringLiteral("image://omaview") +
           QString::fromLatin1(QUrl::toPercentEncoding(path, "/"));
}

QString OmaView::currentName() const {
    const QString path = m_model.currentPath();
    return path.isEmpty() ? QString() : QFileInfo(path).fileName();
}

QString OmaView::windowTitle() const {
    const QString name = currentName();
    if (name.isEmpty())
        return QStringLiteral("OmaView");

    QString title = name;
    if (m_sourceSize.isValid())
        title += QStringLiteral(" — %1×%2").arg(m_sourceSize.width()).arg(m_sourceSize.height());
    if (count() > 1)
        title += QStringLiteral("  (%1/%2)").arg(currentIndex() + 1).arg(count());
    return title;
}

void OmaView::setWrap(bool wrap) {
    if (m_wrap == wrap)
        return;
    m_wrap = wrap;
    emit wrapChanged();
}

QStringList OmaView::supportedExtensions() const {
    return Decoder::supportedExtensions();
}

} // namespace omaview
