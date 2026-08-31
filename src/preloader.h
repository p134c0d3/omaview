#pragma once

#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QSemaphore>
#include <QtCore/QSet>
#include <QtCore/QSize>
#include <QtCore/QStringList>
#include <QtCore/QThreadPool>

namespace omaview {

/// Warms DecodeCache with the images around the one being viewed.
///
/// Runs on its own thread pool, deliberately separate from the pool serving the
/// visible image. Sharing one pool means a foreground decode can queue behind
/// eight preload jobs, and a 24 MP JPEG takes ~60 ms to decode -- four frames
/// of latency on the one request the user is actually waiting for. Priorities
/// do not fix that: a job already running holds its thread regardless.
class Preloader : public QObject {
    Q_OBJECT

public:
    enum Mode {
        Off,      ///< no prefetching
        Adjacent, ///< +-1, qView's "basic": 250 MB
        Extended, ///< +-4, qView's "enhanced": 2 GB
    };
    Q_ENUM(Mode)

    explicit Preloader(QObject* parent = nullptr);
    ~Preloader() override;

    void setMode(Mode mode);
    Mode mode() const { return m_mode; }

    /// Decode target the viewport is currently asking for. Must match what the
    /// image provider requests, or every preloaded entry is a key that nobody
    /// looks up. See ADR-008.
    void setDecodeTarget(const QSize& target);
    QSize decodeTarget() const;

    /// Warm the cache around `index`. `direction` is +1 forward, -1 backward,
    /// 0 when the travel direction is not known yet.
    void schedule(const QStringList& paths, int index, int direction);

    /// Forget everything queued. Jobs already decoding run to completion --
    /// QImageReader::read() cannot be interrupted -- but drop their result.
    void cancelAll();

    void waitForDone();

    /// Ceiling on the FULL-RESOLUTION bytes prefetch decodes may hold at once,
    /// across all preload threads.
    ///
    /// The cache budget bounds what is kept, not what is transiently allocated
    /// to produce it. PNG and WebP have no scaled-decode path (ADR-001), so a
    /// 62 MP PNG materialises 248 MB before it can be resampled down to the
    /// ~10 MB that gets cached. Five threads doing that at once added 1.7 GB of
    /// resident memory the cache budget knew nothing about.
    static qint64 concurrentDecodeCapBytes();

    static int radiusFor(Mode mode);
    static qint64 budgetFor(Mode mode);

    /// Offsets this policy prefetches, nearest first and weighted toward travel.
    ///
    /// The window holds 2R entries either way; direction only redistributes it.
    /// qView prefetches symmetrically, which spends half the budget on images
    /// behind a user who is moving forward. Exposed for testing.
    static QList<int> offsetsFor(Mode mode, int direction);

private:
    class Job;

    /// Reserve/release transient decode megabytes. Called from pool threads.
    int reserveDecodeBudget(const QSize& sourceSize);
    void releaseDecodeBudget(int units);

    bool isWanted(const QString& path) const;

    mutable QMutex m_mutex;
    QSet<QString> m_wanted;
    QSize m_decodeTarget;
    QThreadPool m_pool;
    /// Units are megabytes; a job reserves its estimated full-resolution cost
    /// before decoding and releases it after.
    QSemaphore m_decodeBudgetMb;
    Mode m_mode = Adjacent;
};

} // namespace omaview
