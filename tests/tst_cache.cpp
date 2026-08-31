#include "decodecache.h"
#include "preloader.h"

#include <QtCore/QTemporaryDir>
#include <QtGui/QImage>
#include <QtTest/QtTest>

using namespace omaview;

namespace {

QImage solid(int width, int height) {
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::red);
    return image;
}

} // namespace

class TestCache : public QObject {
    Q_OBJECT

private slots:
    void init();

    void insertAndLookup();
    void missDoesNotPromote();
    void keyIncludesRequestedSize();
    void keyChangesWhenFileChanges();
    void evictsLeastRecentlyUsed();
    void refusesImagesLargerThanBudget();
    void shrinkingBudgetEvictsImmediately();
    void reinsertReplacesWithoutDoubleCounting();
    void statsTrackHitRate();

    void offsets_data();
    void offsets();
    void offsetWindowIsConstantSize();
    void budgetAlwaysHoldsTheWholeWindow();

private:
    QTemporaryDir m_dir;
};

void TestCache::init() {
    QVERIFY(m_dir.isValid());
    DecodeCache::instance().clear();
    DecodeCache::instance().resetStats();
    DecodeCache::instance().setBudgetBytes(256LL * 1000 * 1000);
}

void TestCache::insertAndLookup() {
    const QString path = m_dir.filePath(QStringLiteral("a.png"));
    QVERIFY(solid(8, 8).save(path, "png"));

    const CacheKey key = CacheKey::forFile(path, QSize(100, 100));
    QVERIFY(DecodeCache::instance().lookup(key).isNull());

    DecodeCache::instance().insert(key, solid(64, 64));
    const QImage got = DecodeCache::instance().lookup(key);
    QCOMPARE(got.size(), QSize(64, 64));
    QCOMPARE(DecodeCache::instance().stats().entries, 1);
}

void TestCache::missDoesNotPromote() {
    const QString path = m_dir.filePath(QStringLiteral("b.png"));
    QVERIFY(solid(8, 8).save(path, "png"));
    const CacheKey present = CacheKey::forFile(path, QSize(10, 10));
    DecodeCache::instance().insert(present, solid(16, 16));

    CacheKey absent = present;
    absent.path = QStringLiteral("/nowhere/at/all.png");
    QVERIFY(DecodeCache::instance().lookup(absent).isNull());
    QCOMPARE(DecodeCache::instance().stats().entries, 1);
}

void TestCache::keyIncludesRequestedSize() {
    // Two decode targets of the same file are different images and must not
    // alias, or a resize would serve pixels at the wrong resolution.
    const QString path = m_dir.filePath(QStringLiteral("c.png"));
    QVERIFY(solid(8, 8).save(path, "png"));

    const CacheKey small = CacheKey::forFile(path, QSize(256, 256));
    const CacheKey large = CacheKey::forFile(path, QSize(2560, 1440));
    QVERIFY(!(small == large));

    DecodeCache::instance().insert(small, solid(32, 32));
    QVERIFY(DecodeCache::instance().lookup(large).isNull());
    QCOMPARE(DecodeCache::instance().lookup(small).size(), QSize(32, 32));
}

void TestCache::keyChangesWhenFileChanges() {
    const QString path = m_dir.filePath(QStringLiteral("d.png"));
    QVERIFY(solid(8, 8).save(path, "png"));
    const CacheKey before = CacheKey::forFile(path, QSize(64, 64));
    DecodeCache::instance().insert(before, solid(8, 8));

    // Rewrite with different content, so both size and mtime move.
    QTest::qWait(1100);
    QVERIFY(solid(16, 16).save(path, "png"));

    const CacheKey after = CacheKey::forFile(path, QSize(64, 64));
    QVERIFY(!(before == after));
    QVERIFY2(DecodeCache::instance().lookup(after).isNull(),
             "a replaced file must not serve the previous image");
}

void TestCache::evictsLeastRecentlyUsed() {
    // Budget fits exactly two 100x100 ARGB32 images.
    const qint64 one = DecodeCache::imageBytes(solid(100, 100));
    DecodeCache::instance().setBudgetBytes(one * 2);

    QList<CacheKey> keys;
    for (int i = 0; i < 3; ++i) {
        const QString path = m_dir.filePath(QStringLiteral("lru%1.png").arg(i));
        QVERIFY(solid(4, 4).save(path, "png"));
        keys.append(CacheKey::forFile(path, QSize(64, 64)));
    }

    DecodeCache::instance().insert(keys[0], solid(100, 100));
    DecodeCache::instance().insert(keys[1], solid(100, 100));

    // Touch 0 so 1 becomes the least recently used.
    QVERIFY(!DecodeCache::instance().lookup(keys[0]).isNull());

    DecodeCache::instance().insert(keys[2], solid(100, 100));

    QVERIFY2(!DecodeCache::instance().lookup(keys[0]).isNull(), "recently used entry was evicted");
    QVERIFY2(DecodeCache::instance().lookup(keys[1]).isNull(), "LRU entry survived");
    QVERIFY(!DecodeCache::instance().lookup(keys[2]).isNull());
    QCOMPARE(DecodeCache::instance().stats().entries, 2);
}

void TestCache::refusesImagesLargerThanBudget() {
    // Storing it would evict everything else and still not fit.
    DecodeCache::instance().setBudgetBytes(1024);
    const QString path = m_dir.filePath(QStringLiteral("huge.png"));
    QVERIFY(solid(4, 4).save(path, "png"));

    DecodeCache::instance().insert(CacheKey::forFile(path, QSize(64, 64)), solid(500, 500));
    QCOMPARE(DecodeCache::instance().stats().entries, 0);
    QCOMPARE(DecodeCache::instance().stats().residentBytes, 0);
}

void TestCache::shrinkingBudgetEvictsImmediately() {
    const qint64 one = DecodeCache::imageBytes(solid(100, 100));
    DecodeCache::instance().setBudgetBytes(one * 4);
    for (int i = 0; i < 4; ++i) {
        const QString path = m_dir.filePath(QStringLiteral("shrink%1.png").arg(i));
        QVERIFY(solid(4, 4).save(path, "png"));
        DecodeCache::instance().insert(CacheKey::forFile(path, QSize(64, 64)), solid(100, 100));
    }
    QCOMPARE(DecodeCache::instance().stats().entries, 4);

    DecodeCache::instance().setBudgetBytes(one * 2);
    QCOMPARE(DecodeCache::instance().stats().entries, 2);
    QVERIFY(DecodeCache::instance().stats().residentBytes <= one * 2);
}

void TestCache::reinsertReplacesWithoutDoubleCounting() {
    const QString path = m_dir.filePath(QStringLiteral("again.png"));
    QVERIFY(solid(4, 4).save(path, "png"));
    const CacheKey key = CacheKey::forFile(path, QSize(64, 64));

    DecodeCache::instance().insert(key, solid(50, 50));
    const qint64 afterFirst = DecodeCache::instance().stats().residentBytes;
    DecodeCache::instance().insert(key, solid(50, 50));

    QCOMPARE(DecodeCache::instance().stats().entries, 1);
    QCOMPARE(DecodeCache::instance().stats().residentBytes, afterFirst);
}

void TestCache::statsTrackHitRate() {
    const QString path = m_dir.filePath(QStringLiteral("stats.png"));
    QVERIFY(solid(4, 4).save(path, "png"));
    const CacheKey key = CacheKey::forFile(path, QSize(64, 64));

    DecodeCache::instance().lookup(key); // miss
    DecodeCache::instance().insert(key, solid(20, 20));
    DecodeCache::instance().lookup(key); // hit
    DecodeCache::instance().lookup(key); // hit

    const DecodeCache::Stats stats = DecodeCache::instance().stats();
    QCOMPARE(stats.hits, 2);
    QCOMPARE(stats.misses, 1);
    QVERIFY(qFuzzyCompare(stats.hitRate(), 2.0 / 3.0));
}

void TestCache::offsets_data() {
    QTest::addColumn<int>("mode");
    QTest::addColumn<int>("direction");
    QTest::addColumn<QList<int>>("expected");

    QTest::newRow("off") << int(Preloader::Off) << 1 << QList<int>{};

    QTest::newRow("adjacent, no travel yet") << int(Preloader::Adjacent) << 0 << QList<int>{1, -1};
    QTest::newRow("adjacent stays symmetric forward")
        << int(Preloader::Adjacent) << 1 << QList<int>{1, -1};
    QTest::newRow("adjacent stays symmetric backward")
        << int(Preloader::Adjacent) << -1 << QList<int>{-1, 1};

    QTest::newRow("extended, no travel yet")
        << int(Preloader::Extended) << 0 << QList<int>{1, -1, 2, -2, 3, -3, 4, -4};
    QTest::newRow("extended weights forward")
        << int(Preloader::Extended) << 1 << QList<int>{1, -1, 2, -2, 3, 4, 5, 6};
    QTest::newRow("extended weights backward")
        << int(Preloader::Extended) << -1 << QList<int>{-1, 1, -2, 2, -3, -4, -5, -6};
}

void TestCache::offsets() {
    QFETCH(int, mode);
    QFETCH(int, direction);
    QFETCH(QList<int>, expected);
    QCOMPARE(Preloader::offsetsFor(Preloader::Mode(mode), direction), expected);
}

void TestCache::offsetWindowIsConstantSize() {
    // Direction redistributes the window, it must never enlarge it -- otherwise
    // travelling would quietly raise memory use above the configured budget.
    for (const Preloader::Mode mode : {Preloader::Adjacent, Preloader::Extended}) {
        const int symmetric = Preloader::offsetsFor(mode, 0).size();
        QCOMPARE(Preloader::offsetsFor(mode, 1).size(), symmetric);
        QCOMPARE(Preloader::offsetsFor(mode, -1).size(), symmetric);
        QCOMPARE(symmetric, 2 * Preloader::radiusFor(mode));
    }
}

void TestCache::budgetAlwaysHoldsTheWholeWindow() {
    // A budget smaller than the prefetch window would evict entries the
    // preloader is still fetching, turning the cache into a treadmill: every
    // decode immediately displaced by the next one, zero hit rate, full cost.
    constexpr qint64 generousEntryBytes = 32LL * 1024 * 1024;
    for (const Preloader::Mode mode : {Preloader::Off, Preloader::Adjacent, Preloader::Extended}) {
        const qint64 window = 2 * Preloader::radiusFor(mode) + 1;
        QVERIFY2(Preloader::budgetFor(mode) >= window * generousEntryBytes,
                 "budget cannot hold one entry per window slot");
    }
    // And it must grow with the window, or extended mode would thrash where
    // adjacent does not.
    QVERIFY(Preloader::budgetFor(Preloader::Extended) > Preloader::budgetFor(Preloader::Adjacent));
}

QTEST_GUILESS_MAIN(TestCache)
#include "tst_cache.moc"
