#include "decodecache.h"

#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QMutexLocker>

namespace omaview {

CacheKey CacheKey::forFile(const QString& path, const QSize& requestedSize) {
    const QFileInfo info(path);
    CacheKey key;
    key.path = info.absoluteFilePath();
    key.requestedSize = requestedSize;
    if (info.exists()) {
        key.fileSize = info.size();
        key.mtimeMs = info.lastModified().toMSecsSinceEpoch();
    }
    return key;
}

size_t qHash(const CacheKey& key, size_t seed) noexcept {
    return qHashMulti(seed, key.path, key.fileSize, key.mtimeMs, key.requestedSize.width(),
                      key.requestedSize.height());
}

DecodeCache& DecodeCache::instance() {
    static DecodeCache cache;
    return cache;
}

qint64 DecodeCache::imageBytes(const QImage& image) {
    if (image.isNull())
        return 0;
    // sizeInBytes() accounts for row padding, which a naive w*h*4 misses.
    return image.sizeInBytes();
}

QImage DecodeCache::lookup(const CacheKey& key) {
    QMutexLocker locker(&m_mutex);
    const auto it = m_index.constFind(key);
    if (it == m_index.constEnd()) {
        ++m_misses;
        return {};
    }
    ++m_hits;
    // Promote to most recently used. splice() moves the node without copying
    // the QImage or invalidating the iterator we have stored in m_index.
    m_lru.splice(m_lru.begin(), m_lru, *it);
    return m_lru.front().image;
}

bool DecodeCache::contains(const CacheKey& key) {
    QMutexLocker locker(&m_mutex);
    return m_index.contains(key);
}

void DecodeCache::insert(const CacheKey& key, const QImage& image) {
    if (image.isNull() || key.fileSize == 0)
        return;

    const qint64 bytes = imageBytes(image);

    QMutexLocker locker(&m_mutex);

    // A single image bigger than the whole budget would evict everything else
    // and still not fit. Refuse it; the caller keeps its own copy either way.
    if (bytes > m_budgetBytes)
        return;

    if (const auto it = m_index.constFind(key); it != m_index.constEnd()) {
        m_residentBytes -= it.value()->bytes;
        m_lru.erase(*it);
        m_index.erase(it);
    }

    m_lru.push_front(Entry{key, image, bytes});
    m_index.insert(key, m_lru.begin());
    m_residentBytes += bytes;

    evictLocked();
}

void DecodeCache::evictLocked() {
    while (m_residentBytes > m_budgetBytes && !m_lru.empty()) {
        const Entry& victim = m_lru.back();
        m_residentBytes -= victim.bytes;
        m_index.remove(victim.key);
        m_lru.pop_back();
        ++m_evictions;
    }
}

void DecodeCache::setBudgetBytes(qint64 bytes) {
    QMutexLocker locker(&m_mutex);
    m_budgetBytes = qMax(qint64(0), bytes);
    evictLocked();
}

qint64 DecodeCache::budgetBytes() const {
    QMutexLocker locker(&m_mutex);
    return m_budgetBytes;
}

void DecodeCache::clear() {
    QMutexLocker locker(&m_mutex);
    m_lru.clear();
    m_index.clear();
    m_residentBytes = 0;
}

void DecodeCache::resetStats() {
    QMutexLocker locker(&m_mutex);
    m_hits = 0;
    m_misses = 0;
    m_evictions = 0;
}

DecodeCache::Stats DecodeCache::stats() const {
    QMutexLocker locker(&m_mutex);
    return Stats{m_hits, m_misses, m_evictions, m_residentBytes, m_budgetBytes, int(m_lru.size())};
}

} // namespace omaview
