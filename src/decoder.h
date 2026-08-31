#pragma once

#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QImage>

namespace omaview {

/// Why a decode failed. Drives the themed error states in QML (P1-6).
enum class DecodeError {
    None,
    NotFound,    ///< path does not exist
    Unreadable,  ///< exists but cannot be opened (permissions, I/O)
    Empty,       ///< zero bytes
    Unsupported, ///< no QImageReader plugin can decode the contents
    Corrupt,     ///< a reader claimed it, then failed
};

struct DecodeResult {
    QImage image;
    QSize sourceSize; ///< native size before any scaling
    DecodeError error = DecodeError::None;
    QString errorString;
    qint64 elapsedMs = 0;
    bool scaled = false;     ///< setScaledSize() was used
    bool downscaled = false; ///< resampled after decoding, to fit the target

    bool ok() const { return error == DecodeError::None && !image.isNull(); }
};

/// Stateless image decoding. Deliberately free of Quickshell and of QML types
/// so the module stays portable to a plain QQmlApplicationEngine host
/// (omaview-spec.md section 5, fallback row).
class Decoder {
public:
    /// Largest libjpeg DCT numerator (of 8) at which a scaled decode still beats
    /// a full decode. Measured, not guessed: see ADR-001.
    /// Overridable for experiments via OMAVIEW_MAX_DCT_NUMERATOR.
    static int maxDctNumerator();

    /// The size to hand QImageReader::setScaledSize(), or an INVALID QSize
    /// meaning "decode at full resolution".
    ///
    /// This is the single most consequential decision in the decoder, and the
    /// obvious rule is wrong. Scaling is NOT a win whenever the target is
    /// smaller than the source. Measured over 322 real images (docs/bench.md):
    ///
    ///   JPEG, target <= 1/2 source   1.12-1.34x faster, 46 images, 100% win
    ///   JPEG, target >  1/2 source   0.66-0.90x, 0% win  -- always slower
    ///   PNG,  any ratio              0.79-0.98x, 0% win  -- always slower
    ///   WebP, any ratio              0.78-0.86x, 0% win  -- always slower
    ///
    /// libjpeg can only decode at n/8 of native size and only has reduced IDCT
    /// paths for n <= 4; above that it runs the full IDCT anyway and Qt then
    /// pays for a smooth resample to hit the exact requested size. PNG and WebP
    /// have no scaled decode path at all, so setScaledSize() there is a full
    /// decode plus a resample -- strictly worse.
    ///
    /// Returns an n/8-aligned size for JPEG so no resample is needed; the scene
    /// graph does the final fit on the GPU.
    static QSize scaledDecodeSize(const QByteArray& format, const QSize& source,
                                  const QSize& target);

    /// Decode `path`. An invalid or null `target` means full resolution.
    /// EXIF orientation is always applied.
    static DecodeResult decode(const QString& path, const QSize& target = QSize());

    /// Header-only inspection: existence, size, and whether any installed
    /// QImageReader plugin can decode the CONTENTS. Never reads pixels, so it
    /// is cheap enough to run on the GUI thread during navigation.
    /// `image` is always null; `sourceSize` and `error` carry the answer.
    static DecodeResult probe(const QString& path);

    /// Read the native size without decoding pixels. Invalid if unreadable.
    static QSize probeSize(const QString& path);

    /// Lowercased extensions QImageReader can decode in this process, e.g. "jpg".
    /// Runtime-derived, never hard-coded: kimageformats is an optional dependency
    /// and changes this set. See docs/environment.md E4.
    static QStringList supportedExtensions();

    /// Best-effort name for a format no installed plugin can read, sniffed from
    /// the file's magic bytes. Empty when nothing is recognised.
    ///
    /// QImageReader::imageFormat() only reports formats it can actually DECODE,
    /// so a missing plugin makes it return nothing and the user gets
    /// "unrecognised" for a perfectly ordinary AVIF. Sniffing lets the error
    /// name the format and point at the package that supplies it.
    static QByteArray sniffFormat(const QString& path);

    static QString errorToString(DecodeError error);
};

} // namespace omaview
