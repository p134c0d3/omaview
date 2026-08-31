// Real-corpus decode benchmark: full QImageReader::read() versus a scaled
// decode via setScaledSize(), across every image in a directory tree.
//
// This exists because omaview-spec.md section 3.3 was measured on SYNTHETIC
// flat-colour JPEGs, which compress unrealistically well. Task P0-4 replaces
// those numbers; ADR-001 records the threshold this produces.
//
// Output goes to stdout via std::printf, not qInfo: qInfo is suppressed in this
// environment even with QT_LOGGING_RULES='*.info=true'.
//
//   omaview-bench <dir> [targetW targetH] [--csv out.csv]

#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTextStream>
#include <QtGui/QImageReader>

#include "decoder.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

constexpr int kRuns = 3;

struct Row {
    QString path;
    QString format;
    QSize source;
    double fullMs = 0;
    double scaledMs = 0; ///< setScaledSize() to the exact fitted size
    double dctMs = 0;    ///< setScaledSize() to the nearest n/8 of the source
    double policyMs = 0; ///< what Decoder::scaledDecodeSize() actually does
    QSize dctSize;
    QSize policySize;
    bool didScale = false;
    bool didDct = false;
};

/// libjpeg can only decode at n/8 of the native size. Asking QImageReader for
/// any other size makes it decode at the nearest n/8 and then run a smooth
/// scale to hit the exact number -- paying for a full-quality resample on top
/// of the decode. Round the request onto that grid instead and let the scene
/// graph do the final fit, which it does on the GPU for free.
QSize dctAlignedSize(const QSize& source, const QSize& target) {
    for (int n = 1; n <= 8; ++n) {
        const QSize candidate(qMax(1, source.width() * n / 8), qMax(1, source.height() * n / 8));
        if (candidate.width() >= target.width() && candidate.height() >= target.height())
            return n == 8 ? QSize() : candidate;
    }
    return QSize();
}

double medianOf(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

/// QImageReader is neither copyable nor movable, so configure in place.
void configureReader(QImageReader& reader) {
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
}

/// Pull the file through the page cache so the timings measure decode, not I/O.
void warmCache(const QString& path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly))
        file.readAll();
}

double timeDecode(const QString& path, const QSize& scaledTo) {
    std::vector<double> samples;
    samples.reserve(kRuns);
    for (int run = 0; run < kRuns; ++run) {
        QImageReader reader(path);
        configureReader(reader);
        if (scaledTo.isValid())
            reader.setScaledSize(scaledTo);
        QElapsedTimer timer;
        timer.start();
        const QImage image = reader.read();
        const double elapsed = timer.nsecsElapsed() / 1e6;
        if (image.isNull())
            return -1;
        samples.push_back(elapsed);
    }
    return medianOf(samples);
}

const char* bucketOf(qint64 pixels) {
    const double mp = pixels / 1e6;
    if (mp < 2)
        return "<2MP";
    if (mp < 8)
        return "2-8MP";
    if (mp < 16)
        return "8-16MP";
    if (mp < 30)
        return "16-30MP";
    return ">30MP";
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("omaview-bench"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Full vs scaled decode over an image corpus"));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("dir"), QStringLiteral("Directory to walk"));
    QCommandLineOption targetOption({QStringLiteral("t"), QStringLiteral("target")},
                                    QStringLiteral("Scaled-decode target, WxH"),
                                    QStringLiteral("WxH"), QStringLiteral("2560x1440"));
    QCommandLineOption csvOption(QStringLiteral("csv"), QStringLiteral("Write per-file CSV here"),
                                 QStringLiteral("path"));
    parser.addOption(targetOption);
    parser.addOption(csvOption);
    parser.process(app);

    const QStringList args = parser.positionalArguments();
    if (args.isEmpty()) {
        std::fprintf(stderr, "usage: omaview-bench <dir> [--target WxH] [--csv out.csv]\n");
        return 2;
    }

    const QStringList targetParts = parser.value(targetOption).split(QLatin1Char('x'));
    if (targetParts.size() != 2) {
        std::fprintf(stderr, "bad --target, expected WxH\n");
        return 2;
    }
    const QSize target(targetParts.at(0).toInt(), targetParts.at(1).toInt());

    QStringList filters;
    for (const QByteArray& format : QImageReader::supportedImageFormats())
        filters.append(QStringLiteral("*.") + QString::fromLatin1(format));

    std::printf("corpus:  %s\n", qPrintable(args.first()));
    std::printf("target:  %dx%d\n", target.width(), target.height());
    std::printf("runs:    %d (median reported)\n", kRuns);
    std::printf("formats: %lld readable\n\n", static_cast<long long>(filters.size()));

    std::vector<Row> rows;
    QDirIterator it(args.first(), filters, QDir::Files | QDir::Readable,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();

        QImageReader probe(path);
        configureReader(probe);
        if (!probe.canRead())
            continue;
        const QSize source = probe.size();
        if (!source.isValid() || source.isEmpty())
            continue;

        warmCache(path);

        Row row;
        row.path = path;
        row.format = QString::fromLatin1(probe.format()).toLower();
        row.source = source;
        row.fullMs = timeDecode(path, QSize());
        if (row.fullMs < 0)
            continue;

        // Only ever ask for a DOWNSCALE. Requesting an upscale is what made the
        // synthetic 2 MP case 2.4x slower than a plain decode.
        QSize fitted = source;
        fitted.scale(target, Qt::KeepAspectRatio);
        if (fitted.width() < source.width() && fitted.height() < source.height()) {
            row.scaledMs = timeDecode(path, fitted);
            row.didScale = row.scaledMs > 0;

            row.dctSize = dctAlignedSize(source, fitted);
            if (row.dctSize.isValid()) {
                row.dctMs = timeDecode(path, row.dctSize);
                row.didDct = row.dctMs > 0;
            }
        }
        // The shipped policy, timed end to end. This is the number that matters:
        // it includes the images the policy declines to scale.
        const QSize policySize = omaview::Decoder::scaledDecodeSize(probe.format(), source, target);
        row.policySize = policySize;
        row.policyMs = policySize.isValid() ? timeDecode(path, policySize) : row.fullMs;

        rows.push_back(row);
    }

    if (rows.empty()) {
        std::fprintf(stderr, "no decodable images found\n");
        return 1;
    }

    // Per-bucket aggregation.
    struct Bucket {
        const char* name;
        int count = 0;
        int scaledCount = 0;
        double full = 0;
        double scaled = 0;
        int dctCount = 0;
        double dct = 0;
    };
    Bucket buckets[] = {{"<2MP"}, {"2-8MP"}, {"8-16MP"}, {"16-30MP"}, {">30MP"}};

    for (const Row& row : rows) {
        const qint64 pixels = static_cast<qint64>(row.source.width()) * row.source.height();
        for (Bucket& bucket : buckets) {
            if (qstrcmp(bucket.name, bucketOf(pixels)) != 0)
                continue;
            ++bucket.count;
            bucket.full += row.fullMs;
            if (row.didScale) {
                ++bucket.scaledCount;
                bucket.scaled += row.scaledMs;
            }
            if (row.didDct) {
                ++bucket.dctCount;
                bucket.dct += row.dctMs;
            }
        }
    }

    std::printf("%-9s %6s %10s %12s %9s %10s %9s\n", "bucket", "n", "full ms", "exact ms",
                "speedup", "n/8 ms", "speedup");
    std::printf("%-9s %6s %10s %12s %9s %10s %9s\n", "---------", "-----", "---------",
                "-----------", "--------", "---------", "--------");
    for (const Bucket& bucket : buckets) {
        if (bucket.count == 0)
            continue;
        const double fullAvg = bucket.full / bucket.count;
        if (bucket.scaledCount == 0) {
            std::printf("%-9s %6d %10.1f %12s %9s %10s %9s\n", bucket.name, bucket.count, fullAvg,
                        "n/a", "never down", "n/a", "-");
            continue;
        }
        const double scaledAvg = bucket.scaled / bucket.scaledCount;
        if (bucket.dctCount == 0) {
            std::printf("%-9s %6d %10.1f %12.1f %8.2fx %10s %9s\n", bucket.name, bucket.count,
                        fullAvg, scaledAvg, fullAvg / scaledAvg, "n/a", "-");
            continue;
        }
        const double dctAvg = bucket.dct / bucket.dctCount;
        std::printf("%-9s %6d %10.1f %12.1f %8.2fx %10.1f %8.2fx\n", bucket.name, bucket.count,
                    fullAvg, scaledAvg, fullAvg / scaledAvg, dctAvg, fullAvg / dctAvg);
    }

    // Rendered formats (PDF, SVG) are excluded from the speed accounting on
    // purpose. For a vector source, rendering at display resolution is a
    // QUALITY decision: a 612x792 PDF page rendered at 1112x1440 costs more
    // time and looks correct, where rendering small and letting the GPU upscale
    // is cheap and blurry. Mixing that into a speed ratio would be dishonest.
    double totalFull = 0;
    double totalPolicy = 0;
    int scaledByPolicy = 0;
    int regressions = 0;
    int renderedCount = 0;
    for (const Row& row : rows) {
        if (row.format == QLatin1String("pdf") || row.format == QLatin1String("svg")) {
            ++renderedCount;
            continue;
        }
        totalFull += row.fullMs;
        totalPolicy += row.policyMs;
        if (row.policyMs != row.fullMs) {
            ++scaledByPolicy;
            if (row.policyMs > row.fullMs)
                ++regressions;
        }
    }

    std::printf("\ntotal images: %zu\n", rows.size());
    std::printf("\nSHIPPED POLICY (Decoder::scaledDecodeSize), raster formats only\n");
    std::printf("  raster images          : %8zu (%d rendered formats excluded)\n",
                rows.size() - renderedCount, renderedCount);
    std::printf("  full decode everywhere : %8.0f ms\n", totalFull);
    std::printf("  policy                 : %8.0f ms  (%.3fx)\n", totalPolicy,
                totalFull / totalPolicy);
    std::printf("  images scaled          : %8d\n", scaledByPolicy);
    std::printf("  images made SLOWER     : %8d\n", regressions);

    const QString csvPath = parser.value(csvOption);
    if (!csvPath.isEmpty()) {
        QFile csv(csvPath);
        if (csv.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&csv);
            out << "path,format,width,height,megapixels,full_ms,scaled_ms,dct_ms,dct_w,dct_h,"
                   "policy_ms,policy_w,policy_h\n";
            for (const Row& row : rows) {
                const double mp = row.source.width() * double(row.source.height()) / 1e6;
                out << QFileInfo(row.path).fileName() << ',' << row.format << ','
                    << row.source.width() << ',' << row.source.height() << ','
                    << QString::number(mp, 'f', 2) << ',' << QString::number(row.fullMs, 'f', 2)
                    << ','
                    << (row.didScale ? QString::number(row.scaledMs, 'f', 2) : QStringLiteral(""))
                    << ',' << (row.didDct ? QString::number(row.dctMs, 'f', 2) : QStringLiteral(""))
                    << ','
                    << (row.didDct ? QString::number(row.dctSize.width()) : QStringLiteral(""))
                    << ','
                    << (row.didDct ? QString::number(row.dctSize.height()) : QStringLiteral(""))
                    << ',' << QString::number(row.policyMs, 'f', 2) << ','
                    << (row.policySize.isValid() ? QString::number(row.policySize.width())
                                                 : QStringLiteral(""))
                    << ','
                    << (row.policySize.isValid() ? QString::number(row.policySize.height())
                                                 : QStringLiteral(""))
                    << '\n';
            }
            std::printf("csv: %s\n", qPrintable(csvPath));
        }
    }

    return 0;
}
