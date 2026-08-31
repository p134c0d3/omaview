// Navigation benchmark: does the preloader actually keep up with a held arrow
// key? This is the measurement behind the Phase 2 exit criterion.
//
//   omaview-navbench <dir> [--mode off|adjacent|extended] [--steps 200]
//                          [--rate 30] [--target WxH]
//
// It drives the same DirectoryModel, Preloader and DecodeCache the application
// does, at a fixed step cadence, and reports the latency of getting each image
// on screen. A cache hit is ~0; a miss pays a full decode on the foreground
// path, which is exactly what the user would feel.

#include "decodecache.h"
#include "decoder.h"
#include "directorymodel.h"
#include "preloader.h"

#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QThread>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace omaview;

namespace {

/// Peak resident set size in bytes, from the kernel rather than from our own
/// accounting -- the point is to catch memory the cache does not know about.
qint64 peakRssBytes() {
    // Deliberately stdio, not QFile. Files under /proc report st_size == 0, so
    // QFileDevice::atEnd() is true before a single byte is read and readAll()
    // comes back empty -- the loop silently never runs.
    std::FILE* status = std::fopen("/proc/self/status", "r");
    if (!status)
        return -1;

    qint64 bytes = -1;
    char line[256];
    while (std::fgets(line, sizeof(line), status)) {
        qint64 kilobytes = 0;
        if (std::sscanf(line, "VmHWM: %lld kB", reinterpret_cast<long long*>(&kilobytes)) == 1) {
            bytes = kilobytes * 1024;
            break;
        }
    }
    std::fclose(status);
    return bytes;
}

double percentile(std::vector<double> values, double fraction) {
    if (values.empty())
        return 0;
    std::sort(values.begin(), values.end());
    const auto index = qBound<size_t>(0, size_t(fraction * (values.size() - 1)), values.size() - 1);
    return values[index];
}

Preloader::Mode parseMode(const QString& name) {
    if (name == QLatin1String("off"))
        return Preloader::Off;
    if (name == QLatin1String("extended"))
        return Preloader::Extended;
    return Preloader::Adjacent;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Simulate held-arrow navigation and measure preloader effectiveness"));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("dir"), QStringLiteral("Directory to walk"));

    QCommandLineOption modeOption(QStringLiteral("mode"),
                                  QStringLiteral("off | adjacent | extended"),
                                  QStringLiteral("mode"), QStringLiteral("extended"));
    QCommandLineOption stepsOption(QStringLiteral("steps"), QStringLiteral("Navigation steps"),
                                   QStringLiteral("n"), QStringLiteral("200"));
    QCommandLineOption rateOption(QStringLiteral("rate"),
                                  QStringLiteral("Steps per second, 0 for as fast as possible"),
                                  QStringLiteral("hz"), QStringLiteral("30"));
    QCommandLineOption targetOption(QStringLiteral("target"), QStringLiteral("Decode target WxH"),
                                    QStringLiteral("WxH"), QStringLiteral("2560x1440"));
    parser.addOption(modeOption);
    parser.addOption(stepsOption);
    parser.addOption(rateOption);
    parser.addOption(targetOption);
    parser.process(app);

    const QStringList args = parser.positionalArguments();
    if (args.isEmpty()) {
        std::fprintf(stderr, "usage: omaview-navbench <dir> [--mode M] [--steps N] [--rate HZ]\n");
        return 2;
    }

    const QStringList targetParts = parser.value(targetOption).split(QLatin1Char('x'));
    if (targetParts.size() != 2) {
        std::fprintf(stderr, "bad --target, expected WxH\n");
        return 2;
    }
    const QSize target(targetParts.at(0).toInt(), targetParts.at(1).toInt());
    const Preloader::Mode mode = parseMode(parser.value(modeOption));
    const int steps = parser.value(stepsOption).toInt();
    const double rate = parser.value(rateOption).toDouble();

    // Walk recursively: the exit criterion calls for a 200-image corpus, and a
    // photo library is organised in subdirectories. Revisiting a short list
    // would inflate the hit rate, because everything is cached after one pass.
    QStringList filters;
    for (const QString& extension : Decoder::supportedExtensions())
        filters.append(QStringLiteral("*.") + extension);

    QStringList corpus;
    QDirIterator it(args.first(), filters, QDir::Files | QDir::Readable,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
        corpus.append(it.next());
    DirectoryModel::naturalSort(corpus);

    DirectoryModel model;
    if (corpus.isEmpty() || !model.loadList(corpus)) {
        std::fprintf(stderr, "no images under %s\n", qPrintable(args.first()));
        return 1;
    }
    if (model.count() < steps) {
        std::fprintf(stderr,
                     "warning: %d images for %d steps -- the walk wraps and revisits, "
                     "which inflates the hit rate\n\n",
                     model.count(), steps);
    }

    Preloader preloader;
    preloader.setMode(mode);
    preloader.setDecodeTarget(target);
    DecodeCache::instance().setBudgetBytes(Preloader::budgetFor(mode));
    DecodeCache::instance().clear();
    DecodeCache::instance().resetStats();

    const char* modeNames[] = {"off", "adjacent", "extended"};
    std::printf("corpus:   %s (%d images)\n", qPrintable(args.first()), model.count());
    std::printf("mode:     %s (radius %d, budget %lld MB)\n", modeNames[int(mode)],
                Preloader::radiusFor(mode), Preloader::budgetFor(mode) / (1000 * 1000));
    std::printf("target:   %dx%d\n", target.width(), target.height());
    std::printf("steps:    %d at %.0f Hz\n\n", steps, rate);

    const double stepBudgetMs = rate > 0 ? 1000.0 / rate : 0.0;
    std::vector<double> latencies;
    latencies.reserve(steps);
    int overBudget = 0;

    model.first();
    preloader.schedule(model.entries(), model.currentIndex(), 0);

    for (int step = 0; step < steps; ++step) {
        QElapsedTimer stepTimer;
        stepTimer.start();

        if (!model.next(true))
            break;
        preloader.schedule(model.entries(), model.currentIndex(), 1);

        // What the foreground path costs: a cache lookup, and on a miss a full
        // decode the user waits for.
        QElapsedTimer fetchTimer;
        fetchTimer.start();
        const QString path = model.currentPath();
        const CacheKey key = CacheKey::forFile(path, target);
        QImage image = DecodeCache::instance().lookup(key);
        if (image.isNull()) {
            const DecodeResult result = Decoder::decode(path, target);
            if (result.ok()) {
                image = result.image;
                DecodeCache::instance().insert(key, result.image);
            }
        }
        const double latency = fetchTimer.nsecsElapsed() / 1e6;
        latencies.push_back(latency);
        if (stepBudgetMs > 0 && latency > stepBudgetMs)
            ++overBudget;

        // Hold the cadence, giving the preloader the same wall-clock time it
        // would have between real key repeats.
        if (stepBudgetMs > 0) {
            const double elapsed = stepTimer.nsecsElapsed() / 1e6;
            if (elapsed < stepBudgetMs)
                QThread::usleep(useconds_t((stepBudgetMs - elapsed) * 1000));
        }
    }

    preloader.cancelAll();
    preloader.waitForDone();

    const DecodeCache::Stats stats = DecodeCache::instance().stats();
    const double p50 = percentile(latencies, 0.50);
    const double p95 = percentile(latencies, 0.95);
    const double p99 = percentile(latencies, 0.99);
    const double worst =
        latencies.empty() ? 0 : *std::max_element(latencies.begin(), latencies.end());
    const double first = latencies.empty() ? 0 : latencies.front();
    std::vector<double> steady(latencies.begin() + (latencies.empty() ? 0 : 1), latencies.end());
    const double steadyWorst = steady.empty() ? 0 : *std::max_element(steady.begin(), steady.end());

    std::printf("%-22s %10s\n", "metric", "value");
    std::printf("%-22s %10s\n", "----------------------", "----------");
    std::printf("%-22s %9.1f%%\n", "cache hit rate", stats.hitRate() * 100);
    std::printf("%-22s %10lld\n", "hits", stats.hits);
    std::printf("%-22s %10lld\n", "misses", stats.misses);
    std::printf("%-22s %10lld\n", "evictions", stats.evictions);
    std::printf("%-22s %10.2f\n", "latency p50 (ms)", p50);
    std::printf("%-22s %10.2f\n", "latency p95 (ms)", p95);
    std::printf("%-22s %10.2f\n", "latency p99 (ms)", p99);
    std::printf("%-22s %10.2f\n", "latency max (ms)", worst);
    std::printf("%-22s %10.2f\n", "  first step (cold)", first);
    std::printf("%-22s %10.2f\n", "  max after first", steadyWorst);
    if (stepBudgetMs > 0) {
        std::printf("%-22s %6d/%zu\n", "steps over budget", overBudget, latencies.size());
        std::printf("%-22s %9.1f%%\n", "sustained at rate",
                    100.0 * double(latencies.size() - overBudget) / double(latencies.size()));
    }
    std::printf("%-22s %10d\n", "cache entries", stats.entries);
    std::printf("%-22s %10lld\n", "mean entry (MB)",
                stats.entries > 0 ? stats.residentBytes / stats.entries / (1000 * 1000) : 0);
    std::printf("%-22s %10lld\n", "cache resident (MB)", stats.residentBytes / (1000 * 1000));
    std::printf("%-22s %10lld\n", "cache budget (MB)", stats.budgetBytes / (1000 * 1000));
    const qint64 rss = peakRssBytes();
    std::printf("%-22s %10lld\n", "peak RSS (MB)", rss / (1000 * 1000));
    std::printf("%-22s %9.2fx\n", "peak RSS / budget",
                stats.budgetBytes > 0 ? double(rss) / double(stats.budgetBytes) : 0.0);

    return 0;
}
