#pragma once

#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtGui/QImage>

#include <list>

namespace omaview {

/// Identity of one decoded image.
///
/// `fileSize` and `mtimeMs` together catch a file replaced on disk; either alone
/// misses the common cases (an edit that preserves length, a restore that
/// preserves mtime).
///
/// `requestedSize` is the size the CALLER asked for, not the size actually
/// decoded. See ADR-008 for why.
struct CacheKey {
    QString path;
    qint64 fileSize = 0;
    qint64 mtimeMs = 0;
    QSize requestedSize;

    bool operator==(const CacheKey& other) const = default;

    /// Build a key by stat()ing the file. Returns a key with fileSize == 0 when
    /// the file is gone, which never matches a stored entry.
    static CacheKey forFile(const QString& path, const QSize& requestedSize);
};

size_t qHash(const CacheKey& key, size_t seed = 0) noexcept;

/// Process-wide LRU of decoded images, bounded by total pixel bytes.
///
/// Byte-budgeted rather than count-budgeted because entry sizes vary by two
/// orders of magnitude: a 24 MP image is 96 MB decoded at full resolution and
/// 14.7 MB at 2560x1440. A count budget large enough to be useful for small
/// images would be ruinous for large ones.
///
/// Thread-safe: the provider reads it from the decode pool while the preloader
/// writes it from the preload pool.
class DecodeCache {
public:
    struct Stats {
        qint64 hits = 0;
        qint64 misses = 0;
        qint64 evictions = 0;
        qint64 residentBytes = 0;
        qint64 budgetBytes = 0;
        int entries = 0;

        double hitRate() const {
            const qint64 total = hits + misses;
            return total > 0 ? double(hits) / double(total) : 0.0;
        }
    };

    static DecodeCache& instance();

    /// Null QImage on miss. A hit is promoted to most-recently-used.
    QImage lookup(const CacheKey& key);

    /// Images larger than the whole budget are rejected rather than stored,
    /// which would otherwise evict everything to hold one entry.
    void insert(const CacheKey& key, const QImage& image);

    bool contains(const CacheKey& key);

    void setBudgetBytes(qint64 bytes);
    qint64 budgetBytes() const;

    void clear();
    void resetStats();
    Stats stats() const;

    /// Decoded cost of an image: width * height * bytes-per-pixel.
    static qint64 imageBytes(const QImage& image);

private:
    DecodeCache() = default;

    struct Entry {
        CacheKey key;
        QImage image;
        qint64 bytes = 0;
    };

    void evictLocked();

    mutable QMutex m_mutex;
    std::list<Entry> m_lru; ///< front is most recently used
    QHash<CacheKey, std::list<Entry>::iterator> m_index;
    qint64 m_residentBytes = 0;
    qint64 m_budgetBytes = 256LL * 1000 * 1000; ///< qView's "basic" default
    qint64 m_hits = 0;
    qint64 m_misses = 0;
    qint64 m_evictions = 0;
};

} // namespace omaview
