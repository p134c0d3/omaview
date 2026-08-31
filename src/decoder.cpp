#include "decoder.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtGui/QImageReader>

namespace omaview {
namespace {

/// Measured on a 322-image corpus: n<=4 wins on 100% of JPEGs, n>=5 loses on
/// 100% of them. See docs/adr/001-scaled-decode-policy.md.
constexpr int kDefaultMaxDctNumerator = 4;

/// Formats whose "decode" is really a render at a requested resolution, so a
/// scaled request is faster (PDF, measured 1.31-3.09x) or outright required for
/// correctness (SVG has no meaningful native pixel size).
bool isRenderedFormat(const QByteArray& format) {
    return format == "pdf" || format == "svg" || format == "svgz";
}

/// libjpeg decodes at n/8 of native size. Find the smallest n whose result
/// still covers `target` in both axes; n == 8 means no scaling is possible.
int dctNumeratorFor(const QSize& source, const QSize& target) {
    for (int n = 1; n <= 8; ++n) {
        if (qMax(1, source.width() * n / 8) >= target.width() &&
            qMax(1, source.height() * n / 8) >= target.height()) {
            return n;
        }
    }
    return 8;
}

/// QImageReader is neither copyable nor movable, so configure in place.
void configureReader(QImageReader& reader) {
    // 4 of 294 files in a real corpus had an extension that lied about their
    // contents (3 AVIF-as-.png, 1 JPEG-as-.png). Content wins over suffix.
    // docs/environment.md E3.
    reader.setDecideFormatFromContent(true);
    // EXIF orientation, applied by the reader so the scaled path benefits too.
    reader.setAutoTransform(true);
}

/// Formats supplied by extra/kimageformats, which is an optional dependency.
const char* packageProviding(const QByteArray& format) {
    if (format == "avif" || format == "heif" || format == "jxl")
        return "kimageformats";
    return nullptr;
}

} // namespace

QByteArray Decoder::sniffFormat(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray head = file.read(32);
    if (head.size() < 12)
        return {};

    // ISO base media format: a 'ftyp' box at offset 4, brand at offset 8.
    if (head.mid(4, 4) == "ftyp") {
        const QByteArray brand = head.mid(8, 4);
        if (brand == "avif" || brand == "avis")
            return "avif";
        if (brand == "heic" || brand == "heix" || brand == "hevc" || brand == "mif1")
            return "heif";
        if (brand == "jxl ")
            return "jxl";
    }
    // JPEG XL codestream, and its ISO-BMFF container.
    if (head.startsWith("\xFF\x0A") ||
        head.startsWith(QByteArray::fromHex("0000000C4A584C200D0A870A")))
        return "jxl";

    return {};
}

int Decoder::maxDctNumerator() {
    static int value = [] {
        bool ok = false;
        const int override = qEnvironmentVariableIntValue("OMAVIEW_MAX_DCT_NUMERATOR", &ok);
        return ok && override >= 0 && override <= 8 ? override : kDefaultMaxDctNumerator;
    }();
    return value;
}

QSize Decoder::scaledDecodeSize(const QByteArray& format, const QSize& source,
                                const QSize& target) {
    if (!source.isValid() || !target.isValid() || source.isEmpty() || target.isEmpty())
        return QSize();

    // The decode only ever has to cover the aspect-fitted box, never the full
    // target rectangle. Using the raw target here overestimates n and throws
    // away wins: a 5328x4000 JPEG into 2560x1440 needs n=3, not n=4.
    QSize fitted = source;
    fitted.scale(target, Qt::KeepAspectRatio);

    if (isRenderedFormat(format))
        return fitted;

    // Everything that is not JPEG or a rendered format measured slower when
    // scaled, at every ratio tested. Decode it whole.
    if (format != "jpeg" && format != "jpg")
        return QSize();

    // An upscale is never worth asking for.
    if (fitted.width() >= source.width() || fitted.height() >= source.height())
        return QSize();

    const int n = dctNumeratorFor(source, fitted);
    if (n > maxDctNumerator() || n >= 8)
        return QSize();

    return QSize(qMax(1, source.width() * n / 8), qMax(1, source.height() * n / 8));
}

QSize Decoder::probeSize(const QString& path) {
    QImageReader reader(path);
    configureReader(reader);
    return reader.size();
}

DecodeResult Decoder::probe(const QString& path) {
    DecodeResult result;

    const QFileInfo info(path);
    if (!info.exists()) {
        result.error = DecodeError::NotFound;
        result.errorString = QStringLiteral("No such file");
        return result;
    }
    if (info.size() == 0) {
        result.error = DecodeError::Empty;
        result.errorString = QStringLiteral("File is empty");
        return result;
    }
    if (!info.isReadable()) {
        result.error = DecodeError::Unreadable;
        result.errorString = QStringLiteral("Permission denied");
        return result;
    }

    QImageReader reader(path);
    configureReader(reader);
    if (!reader.canRead()) {
        result.error = DecodeError::Unsupported;
        // Name the format we detected even when we cannot decode it, so the
        // error state can say "no decoder for AVIF" rather than "unknown".
        // docs/environment.md E4.
        // imageFormat() only names formats it can decode, so fall back to
        // sniffing the container when it comes back empty.
        QByteArray detected = QImageReader::imageFormat(path);
        if (detected.isEmpty())
            detected = sniffFormat(path);

        if (detected.isEmpty()) {
            result.errorString = QStringLiteral("Unrecognised image format");
        } else if (const char* package = packageProviding(detected)) {
            result.errorString =
                QStringLiteral("%1 needs a decoder — install %2")
                    .arg(QString::fromLatin1(detected).toUpper(), QString::fromLatin1(package));
        } else {
            result.errorString =
                QStringLiteral("No decoder for %1").arg(QString::fromLatin1(detected).toUpper());
        }
        return result;
    }

    result.sourceSize = reader.size();
    if (!result.sourceSize.isValid()) {
        result.error = DecodeError::Corrupt;
        result.errorString = reader.errorString();
    }
    return result;
}

DecodeResult Decoder::decode(const QString& path, const QSize& target) {
    DecodeResult result = probe(path);
    if (result.error != DecodeError::None)
        return result;

    QElapsedTimer timer;
    timer.start();

    QImageReader reader(path);
    configureReader(reader);

    const QSize scaledTo = scaledDecodeSize(reader.format(), result.sourceSize, target);
    if (scaledTo.isValid()) {
        reader.setScaledSize(scaledTo);
        result.scaled = true;
    }

    result.image = reader.read();
    result.elapsedMs = timer.elapsed();

    if (result.image.isNull()) {
        result.error = DecodeError::Corrupt;
        result.errorString = reader.errorString();
        return result;
    }

    if (!result.sourceSize.isValid())
        result.sourceSize = result.image.size();

    // Formats with no scaled-decode path (PNG, WebP -- ADR-001) come back at
    // full resolution however small the target is. A 62 MP PNG is 248 MB as
    // ARGB32: one image would eat an eighth of the extended preload budget, and
    // the cache would hold three pictures instead of nine.
    //
    // Resampling here costs what setScaledSize() would have cost anyway -- that
    // path decodes whole and resamples internally, which is exactly why
    // ADR-001 measured it at 0.96-0.98x rather than as a win -- and cuts the
    // resident cost by an order of magnitude. It also stops the scene graph
    // uploading a texture larger than the viewport.
    if (target.isValid() && !target.isEmpty() && result.image.width() > target.width() &&
        result.image.height() > target.height()) {
        result.image = result.image.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        result.downscaled = true;
    }

    // The scene graph uploads premultiplied ARGB; converting here keeps the
    // conversion off the render thread. omaview-spec.md section 3.4.
    if (result.image.format() != QImage::Format_ARGB32_Premultiplied)
        result.image.convertTo(QImage::Format_ARGB32_Premultiplied);

    return result;
}

QStringList Decoder::supportedExtensions() {
    static QMutex mutex;
    static QStringList cached;
    QMutexLocker locker(&mutex);
    if (cached.isEmpty()) {
        const QList<QByteArray> formats = QImageReader::supportedImageFormats();
        cached.reserve(formats.size());
        for (const QByteArray& format : formats)
            cached.append(QString::fromLatin1(format).toLower());
        cached.sort();
    }
    return cached;
}

QString Decoder::errorToString(DecodeError error) {
    switch (error) {
    case DecodeError::None:
        return QStringLiteral("ok");
    case DecodeError::NotFound:
        return QStringLiteral("not found");
    case DecodeError::Unreadable:
        return QStringLiteral("unreadable");
    case DecodeError::Empty:
        return QStringLiteral("empty");
    case DecodeError::Unsupported:
        return QStringLiteral("unsupported");
    case DecodeError::Corrupt:
        return QStringLiteral("corrupt");
    }
    return QStringLiteral("unknown");
}

} // namespace omaview
