#include "omaview.h"
#include "decodecache.h"
#include "decoder.h"

#include <QtCore/QFileInfo>
#include <QtCore/QUrl>

namespace omaview {

OmaView::OmaView(QObject* parent) : QObject(parent), m_preloader(new Preloader) {
    DecodeCache::instance().setBudgetBytes(Preloader::budgetFor(m_preloader->mode()));
}

OmaView::~OmaView() = default;

OmaView::PreloadMode OmaView::preloadMode() const {
    return PreloadMode(m_preloader->mode());
}

void OmaView::setPreloadMode(PreloadMode mode) {
    if (preloadMode() == mode)
        return;
    m_preloader->setMode(Preloader::Mode(mode));
    schedulePreload();
    emit preloadModeChanged();
    emit cacheStatsChanged();
}

QSize OmaView::decodeTarget() const {
    return m_decodeTarget;
}

void OmaView::setDecodeTarget(const QSize& target) {
    if (m_decodeTarget == target)
        return;
    m_decodeTarget = target;

    // Every cached entry is keyed on the old target, so none of them will ever
    // be looked up again. Dropping them frees the budget immediately instead of
    // waiting for the LRU to age them out behind the new ones.
    DecodeCache::instance().clear();
    m_preloader->setDecodeTarget(target);
    schedulePreload();

    emit decodeTargetChanged();
    emit cacheStatsChanged();
}

void OmaView::schedulePreload() {
    m_preloader->schedule(m_model.entries(), m_model.currentIndex(), m_direction);
}

QVariantMap OmaView::cacheStats() const {
    const DecodeCache::Stats stats = DecodeCache::instance().stats();
    return QVariantMap{
        {QStringLiteral("hits"), QVariant::fromValue(stats.hits)},
        {QStringLiteral("misses"), QVariant::fromValue(stats.misses)},
        {QStringLiteral("hitRate"), stats.hitRate()},
        {QStringLiteral("evictions"), QVariant::fromValue(stats.evictions)},
        {QStringLiteral("residentBytes"), QVariant::fromValue(stats.residentBytes)},
        {QStringLiteral("budgetBytes"), QVariant::fromValue(stats.budgetBytes)},
        {QStringLiteral("entries"), stats.entries},
    };
}

void OmaView::resetCacheStats() {
    DecodeCache::instance().resetStats();
    emit cacheStatsChanged();
}

bool OmaView::open(const QString& path) {
    const QString local =
        path.startsWith(QLatin1String("file://")) ? QUrl(path).toLocalFile() : path;

    m_direction = 0;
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
    m_direction = 0;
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

    schedulePreload();

    emit currentChanged();
    emit cacheStatsChanged();
}

bool OmaView::next() {
    if (!m_model.next(m_wrap))
        return false;
    m_direction = 1;
    refreshCurrent();
    return true;
}

bool OmaView::previous() {
    if (!m_model.previous(m_wrap))
        return false;
    m_direction = -1;
    refreshCurrent();
    return true;
}

bool OmaView::first() {
    if (!m_model.first())
        return false;
    // A jump to an end is not travel; the next step could go either way, so
    // prefetch symmetrically rather than guessing.
    m_direction = 0;
    refreshCurrent();
    return true;
}

bool OmaView::last() {
    if (!m_model.last())
        return false;
    m_direction = 0;
    refreshCurrent();
    return true;
}

bool OmaView::setIndex(int index) {
    const int previousIndex = m_model.currentIndex();
    if (!m_model.setIndex(index))
        return false;
    // A single step is travel; a jump of several is not.
    const int delta = m_model.currentIndex() - previousIndex;
    m_direction = qAbs(delta) == 1 ? (delta > 0 ? 1 : -1) : 0;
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
