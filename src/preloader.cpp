#include "preloader.h"
#include "decodecache.h"
#include "decoder.h"

#include <QtCore/QLoggingCategory>
#include <QtCore/QMutexLocker>
#include <QtCore/QRunnable>
#include <QtCore/QThread>

Q_DECLARE_LOGGING_CATEGORY(lcOmaView)

namespace omaview {

class Preloader::Job : public QRunnable {
public:
    Job(Preloader* owner, QString path, QSize target)
        : m_owner(owner), m_path(std::move(path)), m_target(target) {
        setAutoDelete(true);
    }

    void run() override {
        // Queued but no longer in the window: this is the cancellation path for
        // everything that has not started yet.
        if (!m_owner->isWanted(m_path))
            return;

        const CacheKey key = CacheKey::forFile(m_path, m_target);
        if (DecodeCache::instance().contains(key))
            return;

        // Reserve the transient cost before allocating it. Without this the
        // pool cheerfully holds one full-resolution image per thread, which for
        // large PNGs is hundreds of megabytes each.
        const DecodeResult probe = Decoder::probe(m_path);
        if (probe.error != DecodeError::None)
            return;
        const int reserved = m_owner->reserveDecodeBudget(probe.sourceSize);

        const DecodeResult result = Decoder::decode(m_path, m_target);
        m_owner->releaseDecodeBudget(reserved);

        if (!result.ok())
            return;

        // Re-check: the user may have travelled while this was decoding. The
        // work is already spent, but inserting an image nobody wants would push
        // a wanted one out of the LRU.
        if (!m_owner->isWanted(m_path))
            return;

        DecodeCache::instance().insert(key, result.image);
    }

private:
    Preloader* m_owner;
    QString m_path;
    QSize m_target;
};

qint64 Preloader::concurrentDecodeCapBytes() {
    // Overridable so the memory model can be verified rather than asserted:
    // peak RSS should track this term. See docs/adr/009-preload-memory-model.md.
    static const qint64 bytes = [] {
        bool ok = false;
        const int megabytes = qEnvironmentVariableIntValue("OMAVIEW_DECODE_CAP_MB", &ok);
        return ok && megabytes > 0 ? qint64(megabytes) * 1024 * 1024 : 512LL * 1024 * 1024;
    }();
    return bytes;
}

int Preloader::reserveDecodeBudget(const QSize& sourceSize) {
    const int total = int(concurrentDecodeCapBytes() / (1024 * 1024));
    // 4 bytes per pixel, matching Format_ARGB32_Premultiplied.
    const qint64 estimateMb =
        (qint64(sourceSize.width()) * sourceSize.height() * 4) / (1024 * 1024);
    // Never ask for more than exists, or the acquire can never be satisfied.
    // An image bigger than the whole cap simply gets exclusive use of it.
    const int units = int(qBound<qint64>(1, estimateMb, qint64(total)));
    m_decodeBudgetMb.acquire(units);
    return units;
}

void Preloader::releaseDecodeBudget(int units) {
    m_decodeBudgetMb.release(units);
}

Preloader::Preloader(QObject* parent)
    : QObject(parent), m_decodeBudgetMb(int(concurrentDecodeCapBytes() / (1024 * 1024))) {
    // Leave headroom for the foreground decode pool (2) plus the GUI and render
    // threads. Measured idealThreadCount() on the target machine is 8.
    // Three, measured rather than derived from core count. A sweep from 2 to 12
    // threads moved the hit rate by less than the run-to-run noise (89-92%)
    // while peak RSS climbed from 1572 MB to 2081 MB: the residual misses are a
    // heavy tail of very large images that cannot be decoded inside the lead
    // time at any width, so extra threads buy memory and nothing else.
    // Overridable so that claim stays checkable. See ADR-009.
    bool ok = false;
    const int override = qEnvironmentVariableIntValue("OMAVIEW_PRELOAD_THREADS", &ok);
    m_pool.setMaxThreadCount(
        ok && override > 0 ? override : qMin(3, qMax(1, QThread::idealThreadCount() - 1)));
    m_pool.setObjectName(QStringLiteral("omaview-preload"));
}

Preloader::~Preloader() {
    cancelAll();
    m_pool.waitForDone();
}

int Preloader::radiusFor(Mode mode) {
    switch (mode) {
    case Off:
        return 0;
    case Adjacent:
        return 1;
    case Extended:
        return 4;
    }
    return 0;
}

qint64 Preloader::budgetFor(Mode mode) {
    // Deliberately NOT qView's 256 MB / 2 GB constants. Those are sized for
    // full-resolution entries; OmaView resamples to the display target before
    // caching (see Decoder::decode), which measured a mean entry of 10 MB on a
    // real corpus at 2560x1440 instead of the 100-250 MB a large image costs at
    // full resolution.
    //
    // Inheriting 2 GB with 10 MB entries just accumulated 200 images of history
    // nobody asked for and pushed peak RSS to 3.7 GB, for no hit-rate gain: the
    // prefetch window is only 2R+1 images, so anything beyond a couple of
    // windows of history is dead weight. Derive it instead.
    constexpr qint64 assumedEntryBytes = 32LL * 1024 * 1024; // 3840x2160 ARGB32
    constexpr int historyFactor = 2;                         // room to walk back
    const qint64 window = 2 * radiusFor(mode) + 1;
    return window * historyFactor * assumedEntryBytes;
}

QList<int> Preloader::offsetsFor(Mode mode, int direction) {
    const int radius = radiusFor(mode);
    if (radius == 0)
        return {};

    // The window always holds 2R entries; direction only redistributes them.
    int ahead = radius;
    int behind = radius;
    if (direction != 0) {
        // R=4 becomes 6 ahead and 2 behind. R=1 stays 1 and 1, because dropping
        // the only entry behind would make a single backward step always miss.
        const int shift = radius / 2;
        ahead = radius + shift;
        behind = radius - shift;
    }

    // "Ahead" means the way the user is travelling. Direction 0 has no travel
    // yet, and the split is symmetric, so either sign gives the same set.
    const int sign = direction < 0 ? -1 : 1;

    QList<int> offsets;
    offsets.reserve(ahead + behind);
    for (int distance = 1; distance <= qMax(ahead, behind); ++distance) {
        if (distance <= ahead)
            offsets.append(sign * distance);
        if (distance <= behind)
            offsets.append(-sign * distance);
    }
    return offsets;
}

void Preloader::setMode(Mode mode) {
    if (m_mode == mode)
        return;
    m_mode = mode;
    DecodeCache::instance().setBudgetBytes(budgetFor(mode));
    if (mode == Off)
        cancelAll();
}

void Preloader::setDecodeTarget(const QSize& target) {
    QMutexLocker locker(&m_mutex);
    m_decodeTarget = target;
}

QSize Preloader::decodeTarget() const {
    QMutexLocker locker(&m_mutex);
    return m_decodeTarget;
}

bool Preloader::isWanted(const QString& path) const {
    QMutexLocker locker(&m_mutex);
    return m_wanted.contains(path);
}

void Preloader::cancelAll() {
    QMutexLocker locker(&m_mutex);
    m_wanted.clear();
}

void Preloader::waitForDone() {
    m_pool.waitForDone();
}

void Preloader::schedule(const QStringList& paths, int index, int direction) {
    if (m_mode == Off || paths.isEmpty() || index < 0 || index >= paths.size()) {
        cancelAll();
        return;
    }

    const QList<int> offsets = offsetsFor(m_mode, direction);

    QStringList queue;
    QSet<QString> wanted;
    queue.reserve(offsets.size());
    for (const int offset : offsets) {
        const int at = index + offset;
        if (at < 0 || at >= paths.size())
            continue;
        const QString& path = paths.at(at);
        if (wanted.contains(path))
            continue;
        wanted.insert(path);
        queue.append(path);
    }

    QSize target;
    {
        QMutexLocker locker(&m_mutex);
        // Replacing the set is what cancels everything queued for the old
        // window: those jobs will find themselves unwanted and return.
        m_wanted = wanted;
        target = m_decodeTarget;
    }

    // Nearest first, so the most likely next image is decoded first.
    for (const QString& path : queue)
        m_pool.start(new Job(this, path, target));
}

} // namespace omaview
