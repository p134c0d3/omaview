#include "decoder.h"
#include "directorymodel.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtGui/QImage>
#include <QtGui/QImageWriter>
#include <QtGui/QPainter>
#include <QtTest/QtTest>

using namespace omaview;

namespace {

/// A deliberately asymmetric image: wide, with a red block in the top-left.
/// Both properties are needed to detect an EXIF rotation.
QImage makeAsymmetricImage(int width = 64, int height = 32) {
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::black);
    QPainter painter(&image);
    painter.fillRect(0, 0, width / 2, height / 2, Qt::red);
    return image;
}

/// Build a minimal EXIF APP1 segment carrying nothing but an Orientation tag,
/// and splice it into a JPEG right after SOI.
///
/// Generated rather than checked in because the real corpus contains no
/// EXIF-rotated JPEGs at all -- every one reads "Undefined"
/// (docs/environment.md E5) -- so there is no natural test data to borrow.
QByteArray withExifOrientation(const QByteArray& jpeg, quint16 orientation) {
    QByteArray tiff;
    tiff.append("II", 2);               // little-endian
    tiff.append("\x2A\x00", 2);         // magic 42
    tiff.append("\x08\x00\x00\x00", 4); // IFD0 at offset 8
    tiff.append("\x01\x00", 2);         // one entry
    tiff.append("\x12\x01", 2);         // tag 0x0112 Orientation
    tiff.append("\x03\x00", 2);         // type SHORT
    tiff.append("\x01\x00\x00\x00", 4); // count 1
    tiff.append(char(orientation & 0xFF));
    tiff.append(char((orientation >> 8) & 0xFF));
    tiff.append("\x00\x00", 2);         // pad to 4 bytes
    tiff.append("\x00\x00\x00\x00", 4); // no next IFD

    QByteArray payload;
    payload.append("Exif\0\0", 6);
    payload.append(tiff);

    const int segmentLength = payload.size() + 2;
    QByteArray app1;
    app1.append("\xFF\xE1", 2);
    app1.append(char((segmentLength >> 8) & 0xFF));
    app1.append(char(segmentLength & 0xFF));
    app1.append(payload);

    QByteArray out = jpeg;
    out.insert(2, app1); // immediately after SOI (FF D8)
    return out;
}

bool isReddish(QRgb pixel) {
    return qRed(pixel) > 120 && qRed(pixel) > qGreen(pixel) + 40 && qRed(pixel) > qBlue(pixel) + 40;
}

} // namespace

class TestDecoder : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void scaledDecodeSize_data();
    void scaledDecodeSize();

    void supportedExtensions_isRuntimeDerived();

    void sniffFormat_data();
    void sniffFormat();

    void probe_classifiesFailures_data();
    void probe_classifiesFailures();

    void decode_appliesExifOrientation_data();
    void decode_appliesExifOrientation();

    void decode_producesPremultipliedArgb();
    void decode_downscaleHonoursAspectRatio();

    void directoryModel_sortsNaturally_data();
    void directoryModel_sortsNaturally();
    void directoryModel_compareIsATotalOrder();
    void directoryModel_navigatesAndWraps();
    void directoryModel_keepsExplicitlyOpenedFile();

private:
    QTemporaryDir m_dir;
    QByteArray m_baselineJpeg;
};

void TestDecoder::initTestCase() {
    QVERIFY(m_dir.isValid());

    QBuffer buffer(&m_baselineJpeg);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QImageWriter writer(&buffer, "jpeg");
    writer.setQuality(100);
    QVERIFY2(writer.write(makeAsymmetricImage()), qPrintable(writer.errorString()));
}

void TestDecoder::scaledDecodeSize_data() {
    QTest::addColumn<QByteArray>("format");
    QTest::addColumn<QSize>("source");
    QTest::addColumn<QSize>("target");
    QTest::addColumn<QSize>("expected");

    const QSize target(2560, 1440);

    // JPEG, target at or below half the source: n <= 4, measured 100% win rate.
    QTest::newRow("jpeg 12MP -> n=4")
        << QByteArray("jpeg") << QSize(4032, 3024) << target << QSize(2016, 1512);
    QTest::newRow("jpeg 21MP -> n=3")
        << QByteArray("jpeg") << QSize(5328, 4000) << target << QSize(1998, 1500);
    QTest::newRow("jpeg 36MP -> n=3")
        << QByteArray("jpeg") << QSize(7360, 4912) << target << QSize(2760, 1842);

    // JPEG needing n >= 5: measured 0% win rate, so decode whole.
    QTest::newRow("jpeg 8MP needs n=6")
        << QByteArray("jpeg") << QSize(3840, 2160) << target << QSize();
    QTest::newRow("jpeg 4.5MP needs n=7")
        << QByteArray("jpeg") << QSize(2560, 1740) << target << QSize();
    QTest::newRow("jpeg upscale") << QByteArray("jpeg") << QSize(1920, 1080) << target << QSize();

    // No scaled decode path exists for these; scaling measured strictly slower.
    QTest::newRow("png never scales")
        << QByteArray("png") << QSize(6000, 4000) << target << QSize();
    QTest::newRow("webp never scales")
        << QByteArray("webp") << QSize(6000, 4000) << target << QSize();

    // Rendered formats: the request is the render resolution.
    QTest::newRow("pdf renders to fit")
        << QByteArray("pdf") << QSize(4000, 2000) << target << QSize(2560, 1280);
    QTest::newRow("svg renders to fit")
        << QByteArray("svg") << QSize(800, 800) << QSize(400, 400) << QSize(400, 400);

    QTest::newRow("invalid target")
        << QByteArray("jpeg") << QSize(4032, 3024) << QSize() << QSize();
    QTest::newRow("invalid source") << QByteArray("jpeg") << QSize() << target << QSize();
}

void TestDecoder::scaledDecodeSize() {
    QFETCH(QByteArray, format);
    QFETCH(QSize, source);
    QFETCH(QSize, target);
    QFETCH(QSize, expected);
    QCOMPARE(Decoder::scaledDecodeSize(format, source, target), expected);
}

void TestDecoder::supportedExtensions_isRuntimeDerived() {
    const QStringList extensions = Decoder::supportedExtensions();
    QVERIFY(!extensions.isEmpty());
    QVERIFY(extensions.contains(QStringLiteral("jpg")));
    QVERIFY(extensions.contains(QStringLiteral("png")));
    // Lowercased and sorted, so the directory filter is deterministic.
    QStringList sorted = extensions;
    sorted.sort();
    QCOMPARE(extensions, sorted);
    for (const QString& extension : extensions)
        QCOMPARE(extension, extension.toLower());
}

void TestDecoder::sniffFormat_data() {
    QTest::addColumn<QByteArray>("head");
    QTest::addColumn<QByteArray>("expected");

    auto isoBmff = [](const char* brand) {
        QByteArray b = QByteArray::fromHex("0000002066747970"); // size + 'ftyp'
        b.append(brand, 4);
        b.append(16, '\0');
        return b;
    };

    QTest::newRow("avif") << isoBmff("avif") << QByteArray("avif");
    QTest::newRow("avis") << isoBmff("avis") << QByteArray("avif");
    QTest::newRow("heic") << isoBmff("heic") << QByteArray("heif");
    QTest::newRow("mif1") << isoBmff("mif1") << QByteArray("heif");
    QTest::newRow("jxl codestream")
        << (QByteArray::fromHex("FF0A") + QByteArray(30, '\0')) << QByteArray("jxl");
    QTest::newRow("png is decodable, not sniffed here")
        << (QByteArray::fromHex("89504E470D0A1A0A") + QByteArray(24, '\0')) << QByteArray();
    QTest::newRow("too short") << QByteArray("abc") << QByteArray();
}

void TestDecoder::sniffFormat() {
    QFETCH(QByteArray, head);
    QFETCH(QByteArray, expected);

    const QString path =
        m_dir.filePath(QStringLiteral("sniff-%1.bin").arg(QTest::currentDataTag()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(head);
    file.close();

    QCOMPARE(Decoder::sniffFormat(path), expected);
}

void TestDecoder::probe_classifiesFailures_data() {
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QByteArray>("contents");
    QTest::addColumn<int>("expectedError");

    QTest::newRow("missing") << QString() << QByteArray() << int(DecodeError::NotFound);
    QTest::newRow("zero bytes") << QStringLiteral("empty.jpg") << QByteArray()
                                << int(DecodeError::Empty);
    QTest::newRow("not an image") << QStringLiteral("notes.png")
                                  << QByteArray("this is plain text, not a PNG")
                                  << int(DecodeError::Unsupported);
}

void TestDecoder::probe_classifiesFailures() {
    QFETCH(QString, fileName);
    QFETCH(QByteArray, contents);
    QFETCH(int, expectedError);

    QString path = m_dir.filePath(QStringLiteral("does-not-exist.jpg"));
    if (!fileName.isEmpty()) {
        path = m_dir.filePath(fileName);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
        file.close();
    }

    const DecodeResult result = Decoder::probe(path);
    QCOMPARE(int(result.error), expectedError);
    QVERIFY(!result.errorString.isEmpty());
    QVERIFY(result.image.isNull()); // probe never reads pixels
}

void TestDecoder::decode_appliesExifOrientation_data() {
    QTest::addColumn<int>("orientation");
    QTest::addColumn<bool>("swapsAxes");

    QTest::newRow("1 normal") << 1 << false;
    QTest::newRow("2 mirrored") << 2 << false;
    QTest::newRow("3 rotated 180") << 3 << false;
    QTest::newRow("4 mirrored vertical") << 4 << false;
    QTest::newRow("5 transposed") << 5 << true;
    QTest::newRow("6 rotated 90 CW") << 6 << true;
    QTest::newRow("7 transversed") << 7 << true;
    QTest::newRow("8 rotated 90 CCW") << 8 << true;
}

void TestDecoder::decode_appliesExifOrientation() {
    QFETCH(int, orientation);
    QFETCH(bool, swapsAxes);

    const QString path = m_dir.filePath(QStringLiteral("orient-%1.jpg").arg(orientation));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(withExifOrientation(m_baselineJpeg, quint16(orientation)));
    file.close();

    const DecodeResult result = Decoder::decode(path);
    QVERIFY2(result.ok(), qPrintable(result.errorString));

    const QSize expected = swapsAxes ? QSize(32, 64) : QSize(64, 32);
    QCOMPARE(result.image.size(), expected);

    // Orientation 1 leaves the red block in the top-left; orientation 3 rotates
    // it by 180 degrees, so it must land in the bottom-right.
    if (orientation == 1)
        QVERIFY(isReddish(result.image.pixel(4, 4)));
    if (orientation == 3)
        QVERIFY(isReddish(result.image.pixel(result.image.width() - 5, result.image.height() - 5)));
}

void TestDecoder::decode_producesPremultipliedArgb() {
    const QString path = m_dir.filePath(QStringLiteral("plain.jpg"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(m_baselineJpeg);
    file.close();

    const DecodeResult result = Decoder::decode(path);
    QVERIFY(result.ok());
    QCOMPARE(result.image.format(), QImage::Format_ARGB32_Premultiplied);
    QCOMPARE(result.sourceSize, QSize(64, 32));
    QVERIFY(!result.scaled); // no target requested, so a full decode
}

void TestDecoder::decode_downscaleHonoursAspectRatio() {
    // Two separate behaviours, easy to conflate:
    //   scaled     -- setScaledSize() was used. Never true for PNG (ADR-001).
    //   downscaled -- resampled AFTER a full decode, to bound the cached bytes.
    // A PNG asked for a small target must show the first false and the second
    // true, and must come back fitted with its aspect ratio intact.
    const QString path = m_dir.filePath(QStringLiteral("wide.png"));
    QVERIFY(makeAsymmetricImage(800, 400).save(path, "png"));

    const DecodeResult fitted = Decoder::decode(path, QSize(200, 200));
    QVERIFY(fitted.ok());
    QCOMPARE(fitted.sourceSize, QSize(800, 400));
    QVERIFY2(!fitted.scaled, "PNG must never take the setScaledSize path");
    QVERIFY2(fitted.downscaled, "an oversized PNG must be resampled before caching");
    QCOMPARE(fitted.image.size(), QSize(200, 100));

    // No target means no resampling: full resolution, as the zoom path needs.
    const DecodeResult full = Decoder::decode(path);
    QVERIFY(full.ok());
    QVERIFY(!full.downscaled);
    QCOMPARE(full.image.size(), QSize(800, 400));

    // A target larger than the source must not upscale.
    const DecodeResult big = Decoder::decode(path, QSize(4000, 4000));
    QVERIFY(big.ok());
    QVERIFY(!big.downscaled);
    QCOMPARE(big.image.size(), QSize(800, 400));
}

void TestDecoder::directoryModel_sortsNaturally_data() {
    QTest::addColumn<QStringList>("input");
    QTest::addColumn<QStringList>("expected");

    QTest::newRow("numeric runs, not lexicographic")
        << QStringList{"img10.jpg", "img2.jpg", "IMG1.jpg", "img20.jpg"}
        << QStringList{"IMG1.jpg", "img2.jpg", "img10.jpg", "img20.jpg"};

    QTest::newRow("leading zeros compare by value") << QStringList{"p10.png", "p007.png", "p9.png"}
                                                    << QStringList{"p007.png", "p9.png", "p10.png"};

    QTest::newRow("multiple numeric groups") << QStringList{"s2e10.jpg", "s10e2.jpg", "s2e2.jpg"}
                                             << QStringList{"s2e2.jpg", "s2e10.jpg", "s10e2.jpg"};

    QTest::newRow("prefix sorts before longer name")
        << QStringList{"photo.jpg", "photo copy.jpg"} << QStringList{"photo copy.jpg", "photo.jpg"};

    QTest::newRow("very long numbers do not overflow")
        << QStringList{"a99999999999999999999.jpg", "a100000000000000000000.jpg"}
        << QStringList{"a99999999999999999999.jpg", "a100000000000000000000.jpg"};

    QTest::newRow("case-insensitive but deterministic")
        << QStringList{"b.jpg", "A.jpg", "a.jpg", "B.jpg"}
        << QStringList{"A.jpg", "a.jpg", "B.jpg", "b.jpg"};
}

void TestDecoder::directoryModel_sortsNaturally() {
    QFETCH(QStringList, input);
    QFETCH(QStringList, expected);

    QStringList names = input;
    DirectoryModel::naturalSort(names);
    QCOMPARE(names, expected);

    // Sorting must not depend on the order it started in.
    QStringList reversed = input;
    std::reverse(reversed.begin(), reversed.end());
    DirectoryModel::naturalSort(reversed);
    QCOMPARE(reversed, expected);
}

void TestDecoder::directoryModel_compareIsATotalOrder() {
    // A comparator that is not a strict weak ordering makes std::sort undefined
    // behaviour, so assert antisymmetry and identity directly.
    const QStringList samples{"a.jpg", "A.jpg", "a1.jpg", "a01.jpg", "a2.jpg", "a10.jpg", "b.jpg",
                              "",      "10",    "9",      "a b.jpg", "ab.jpg", "0",       "00"};

    for (const QString& x : samples) {
        QCOMPARE(DirectoryModel::naturalCompare(x, x), 0);
        for (const QString& y : samples) {
            const int forward = DirectoryModel::naturalCompare(x, y);
            const int backward = DirectoryModel::naturalCompare(y, x);
            QVERIFY2((forward < 0 && backward > 0) || (forward > 0 && backward < 0) ||
                         (forward == 0 && backward == 0),
                     qPrintable(QStringLiteral("asymmetry between '%1' and '%2'").arg(x, y)));
        }
    }
}

void TestDecoder::directoryModel_navigatesAndWraps() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QImage image = makeAsymmetricImage(8, 8);
    for (const QString& name :
         {QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("c.png")})
        QVERIFY(image.save(dir.filePath(name), "png"));

    DirectoryModel model;
    QVERIFY(model.load(dir.filePath(QStringLiteral("b.png"))));
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.currentIndex(), 1);

    QVERIFY(model.next(false));
    QCOMPARE(model.currentIndex(), 2);
    QVERIFY(!model.next(false)); // at the end, wrap off
    QVERIFY(model.next(true));   // at the end, wrap on
    QCOMPARE(model.currentIndex(), 0);
    QVERIFY(!model.previous(false));
    QVERIFY(model.previous(true));
    QCOMPARE(model.currentIndex(), 2);
    QVERIFY(model.first());
    QCOMPARE(model.currentIndex(), 0);
}

void TestDecoder::directoryModel_keepsExplicitlyOpenedFile() {
    // A file whose extension is not in the supported list was still asked for
    // by name. Honour it rather than silently showing a different image.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeAsymmetricImage(8, 8).save(dir.filePath(QStringLiteral("real.png")), "png"));

    const QString odd = dir.filePath(QStringLiteral("photo.unknownext"));
    QFile file(odd);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(m_baselineJpeg);
    file.close();

    DirectoryModel model;
    QVERIFY(model.load(odd));
    QCOMPARE(model.currentPath(), odd);
    QCOMPARE(model.count(), 2);
}

// GUILESS: these tests decode images, they never open a window. QTEST_MAIN
// would build a QGuiApplication and drag in a platform plugin, making the suite
// depend on the display stack of whatever machine runs it. QImageReader and its
// format plugins need only a QCoreApplication.
QTEST_GUILESS_MAIN(TestDecoder)
#include "tst_decoder.moc"
