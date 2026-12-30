#include "imageio.h"
#include "dicom.h"
#include "webpformat.h"
#include "jpegreader.h"
#include "jpegwriter.h"
#include "pngreader.h"
#include "filebands.h"
#include "rawopen.h"
#include "psdfiles.h"
#include "fileinfodialog.h"

#include "core/xmp.h"
#include "core/fileformat.h"
#include "core/gif.h"
#include "core/gps.h"
#include "core/heiffile.h"
#include "core/jp2file.h"
#include "core/jxlfile.h"
#include "core/tifflayers.h"
#include "core/psd/psd.h"
#include "core/parallel.h"
#include "core/rastercodecs.h"
#include "core/xcf.h"
#include "session.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QtEndian>
#include <QImageWriter>
#include <QPainter>
#include <QRegion>
#include <QRgba64>
#include <QUrl>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <atomic>
#include <climits>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>

#include <QSettings>
#include <zlib.h>

namespace imageio {

namespace {
std::atomic<int> piloted{0};

QString tr(const char* s) { return QCoreApplication::translate("MainWindow", s); }

std::vector<uint8_t> bytesOf(const QByteArray& b) { return {b.begin(), b.end()}; }
QByteArray arrayOf(const std::vector<uint8_t>& v) { return QByteArray(reinterpret_cast<const char*>(v.data()), static_cast<qsizetype>(v.size())); }

// Ce que l'en-tête d'un PNG dit et que QImage ne garde pas
struct PngHead {
    int type = -1; // 0 gris, 2 RVB, 3 palette, 4 gris et alpha, 6 RVBA
    int depth = 8;
    QByteArray icc; // bloc iCCP : QImage refuse le profil gris d'un PNG gris avec transparence, qu'il lit en RVB
    double dpi = 0, dpiY = 0;
    int stereo = -1; // bloc sTER
};
// Des points par mètre en ppp : 300 ppp s'écrivent 11811 et se relisent 300, pas 299,9994 (PhotoCraft #4857)
double perInch(double perMeter)
{
    const double ppi = perMeter * 0.0254, whole = std::round(ppi);
    return whole > 0 && std::round(whole / 0.0254) == perMeter ? whole : ppi;
}
PngHead pngHead(const QByteArray& b)
{
    PngHead h;
    if (!b.startsWith("\x89PNG") || b.size() < 33) return h;
    h.depth = static_cast<uchar>(b[24]);
    h.type = static_cast<uchar>(b[25]);
    const auto u32 = [&](qsizetype i) { return (static_cast<quint32>(static_cast<uchar>(b[i])) << 24) | static_cast<quint32>(static_cast<uchar>(b[i + 1]) << 16) | static_cast<quint32>(static_cast<uchar>(b[i + 2]) << 8) | static_cast<uchar>(b[i + 3]); };
    bool stereo = false;
    for (qsizetype at = 8; at + 12 <= b.size();) {
        const qsizetype n = u32(at);
        const QByteArray kind = b.mid(at + 4, 4);
        if (n > b.size() - at - 12 || kind == "IDAT") break;
        const auto sound = [&] { return crc32(0, reinterpret_cast<const Bytef*>(b.constData()) + at + 4, static_cast<uInt>(n + 4)) == u32(at + 8 + n); };
        // Un bloc iCCP abîmé (somme de contrôle fausse) ne compte pas : le premier sain donne le profil (PhotoCraft #8599)
        if (kind == "iCCP" && h.icc.isEmpty() && sound())
            if (const qsizetype name = b.indexOf('\0', at + 8); name > 0 && name + 2 < at + 8 + n) // qUncompress attend la taille devant, il s'en passe si elle est fausse
                h.icc = qUncompress(QByteArray("\0\0\x10\0", 4) + b.mid(name + 2, at + 8 + n - name - 2));
        if (kind == "sTER" && n == 1 && !stereo && sound()) { // le premier sain compte (PhotoCraft #6063)
            stereo = true;
            if (static_cast<uchar>(b[at + 8]) <= 1) h.stereo = b[at + 8];
        }
        if (kind == "pHYs" && n == 9 && b[at + 16] == 1) h.dpi = perInch(u32(at + 8)), h.dpiY = perInch(u32(at + 12));
        at += n + 12;
    }
    return h;
}

// La couleur transparente d'un PNG RVB 16 bits, ôtée du fichier : Qt se trompe de largeur de pixel quand elle y est. Le premier
// bloc sain compte ; rien si elle vient après les pixels
std::optional<std::array<quint16, 3>> takeColorKey(QByteArray& b)
{
    if (!b.startsWith("\x89PNG") || b.size() < 33 || b[24] != 16 || b[25] != 2) return std::nullopt;
    const auto* p = reinterpret_cast<const uchar*>(b.constData());
    for (qsizetype at = 8; at + 12 <= b.size();) {
        const qsizetype n = qFromBigEndian<quint32>(p + at);
        if (n > b.size() - at - 12 || !std::memcmp(p + at + 4, "IDAT", 4)) break;
        if (n == 6 && !std::memcmp(p + at + 4, "tRNS", 4) && crc32(0, p + at + 4, 10) == qFromBigEndian<quint32>(p + at + 14)) {
            const std::array key{qFromBigEndian<quint16>(p + at + 8), qFromBigEndian<quint16>(p + at + 10), qFromBigEndian<quint16>(p + at + 12)};
            b.remove(at, n + 12);
            return key;
        }
        at += n + 12;
    }
    return std::nullopt;
}

// Densité que disent les métadonnées d'un JPEG, d'un PNG ou d'un WebP : le paquet XMP, puis le bloc EXIF
img::Density metadataDensity(const QByteArray& b)
{
    const img::MetadataBlocks blocks = img::metadataBlocks({reinterpret_cast<const uint8_t*>(b.constData()), static_cast<size_t>(b.size())});
    const img::Density found = img::xmpDensity(blocks.xmp);
    return found ? found : img::exifDensity(blocks.exif);
}

// Un PNG sans bloc pHYs a la densité de ses métadonnées
PngHead openedPng(const QByteArray& b)
{
    PngHead h = pngHead(b);
    if (h.type >= 0 && h.dpi <= 0) {
        const img::Density found = metadataDensity(b);
        h.dpi = found.x, h.dpiY = found.y;
    }
    return h;
}

// Profil d'un JPEG, en segments APP2 numérotés : Qt ne l'écrit ni ne le rend pour une image en gris
constexpr char kIccTag[] = "ICC_PROFILE"; // avec son zéro final
// Les segments d'un JPEG avant ses pixels : f(marqueur, début, longueur de son contenu)
template <class F> void eachJpegSegment(const QByteArray& b, const F& f)
{
    const auto u8 = [&](qsizetype i) { return static_cast<uchar>(b[i]); };
    for (qsizetype at = 2; at + 4 <= b.size() && u8(at) == 0xff && u8(at + 1) != 0xda;) {
        if (u8(at + 1) == 0xff) { // remplissage
            ++at;
            continue;
        }
        const qsizetype n = u8(at + 2) << 8 | u8(at + 3);
        if (n < 2 || at + 2 + n > b.size()) break;
        f(int(u8(at + 1)), at + 4, n - 2);
        at += 2 + n;
    }
}
QByteArray jpegIcc(const QByteArray& b)
{
    std::map<int, QByteArray> parts;
    eachJpegSegment(b, [&](int marker, qsizetype at, qsizetype n) {
        if (marker == 0xe2 && n > 14 && !std::memcmp(b.constData() + at, kIccTag, 12)) parts[static_cast<uchar>(b[at + 12])] = b.mid(at + 14, n - 14);
    });
    QByteArray out;
    for (const auto& [i, part] : parts) out += part;
    return out;
}
// Ce que Photoshop range dans les segments APP13
std::vector<uint8_t> jpegResources(const QByteArray& b)
{
    constexpr char kTag[] = "Photoshop 3.0"; // avec son zéro final
    QByteArray resources;
    eachJpegSegment(b, [&](int marker, qsizetype at, qsizetype n) {
        if (marker == 0xed && n > 14 && !std::memcmp(b.constData() + at, kTag, 14)) resources += b.mid(at + 14, n - 14);
    });
    return bytesOf(resources);
}
// Densité d'un JPEG : celle de Photoshop, puis les paquets XMP et EXIF, puis le bloc JFIF (PhotoCraft codecs/resolution.rs)
img::Density jpegDensity(const QByteArray& b, const std::vector<uint8_t>& resources)
{
    if (const auto found = img::resourceDensity(resources)) return found;
    if (const auto found = metadataDensity(b)) return found;
    if (b.size() < 20 || !b.startsWith("\xff\xd8") || std::memcmp(b.constData() + 6, "JFIF", 5) != 0) return {};
    const auto u16 = [&](qsizetype i) { return static_cast<uchar>(b[i]) << 8 | static_cast<uchar>(b[i + 1]); };
    const double unit = b[13] == 1 ? 1 : b[13] == 2 ? 2.54 : 0;
    return {u16(14) * unit, u16(16) * unit};
}
// Les repères, la résolution et l'avertissement de ses deux sens
void readJpegExtras(const QByteArray& b, img::Document& doc, QStringList* warnings)
{
    const std::vector<uint8_t> resources = jpegResources(b);
    doc.guides = img::resourceGuides(resources);
    const img::Density density = jpegDensity(b, resources);
    if (density) doc.resolution = density.x;
    if (warnings)
        if (const auto note = img::unequalResolution(density.x, density.y)) *warnings << QString::fromStdString(*note);
}
// Comment finissent les données d'un JPEG, d'après ses marqueurs : une vignette ou des octets après la fin ne comptent pas
enum class JpegEnd { Complete, Truncated, Empty };
JpegEnd jpegEnd(const QByteArray& b)
{
    const auto at = [&](qsizetype i) { return i < b.size() ? static_cast<uchar>(b[i]) : -1; };
    bool scan = false; // des données d'image ont été vues
    const auto cut = [&](bool data) { return data ? JpegEnd::Truncated : JpegEnd::Empty; };
    for (qsizetype i = 2;;) {
        const int mark = at(i), code = at(i + 1);
        if (mark < 0) return cut(scan);
        if (mark != 0xff) return JpegEnd::Complete; // trop étrange pour en juger
        if (code < 0) return cut(scan);
        if (code == 0xd9) return JpegEnd::Complete;
        if (code == 0xff) { ++i; continue; }
        if (code == 0x01 || (code >= 0xd0 && code <= 0xd8)) { i += 2; continue; }
        if (at(i + 3) < 0) return cut(scan);
        i += 2 + (at(i + 2) << 8 | at(i + 3));
        if (code != 0xda) continue;
        const qsizetype start = i;
        for (;;) {
            i = i < b.size() ? b.indexOf('\xff', i) : -1;
            if (i < 0) return cut(scan || b.size() > start);
            const int next = at(i + 1);
            if (next == 0 || (next >= 0xd0 && next <= 0xd7)) i += 2;
            else if (next == 0xff) ++i;
            else break;
        }
        scan = scan || i > start;
    }
}

// Les images d'un GIF, d'un APNG ou d'un WebP animé, comptées sans les décoder ; 1 : une seule, 0 : plusieurs, on ne sait pas combien
int frameCount(const QByteArray& b)
{
    const auto at = [&](qsizetype i) { return i >= 0 && i < b.size() ? static_cast<uchar>(b[i]) : -1; };
    if (b.startsWith("GIF8")) {
        const auto table = [](int flags) { return flags >= 0 && (flags & 0x80) ? 3 << ((flags & 7) + 1) : 0; };
        const auto skip = [&](qsizetype i) -> qsizetype { // les sous-blocs, jusqu'à celui de longueur nulle
            for (int n = at(i); n >= 0; n = at(i)) {
                i += 1 + n;
                if (!n) return i;
            }
            return -1;
        };
        int frames = 0;
        for (qsizetype i = 13 + table(at(10));;) {
            const int block = at(i);
            if (block == 0x3b) return std::max(frames, 1);
            if (block == 0x2c) {
                ++frames;
                i = at(i + 9) < 0 ? -1 : skip(i + 11 + table(at(i + 9)));
            } else i = block == 0x21 ? skip(i + 2) : -1;
            if (i < 0) return frames > 1 ? 0 : 1;
        }
    }
    if (b.startsWith("\x89PNG")) { // l'image par défaut est la première, sauf si aucun bloc fcTL ne la précède
        quint32 frames = 0;
        bool first = false;
        for (qsizetype i = 8; i + 12 <= b.size();) {
            const QByteArrayView kind(b.constData() + i + 4, 4);
            if (kind == "IDAT") break;
            if (kind == "acTL" && i + 16 <= b.size()) frames = qFromBigEndian<quint32>(b.constData() + i + 8);
            first = first || kind == "fcTL";
            i += 12 + qsizetype(qFromBigEndian<quint32>(b.constData() + i));
        }
        return frames ? int(std::min<quint32>(frames, 1000000)) + !first : 1;
    }
    if (isWebp(b)) {
        int frames = 0;
        for (qsizetype i = 12; i + 8 <= b.size();) {
            if (QByteArrayView(b.constData() + i, 4) == "ANMF") ++frames;
            const qsizetype size = qFromLittleEndian<quint32>(b.constData() + i + 4);
            i += 8 + size + (size & 1);
        }
        return std::max(frames, 1);
    }
    return 1;
}
// Ce que l'image lue ne montre pas du fichier (PhotoCraft #523)
void noteFrames(const QByteArray& b, QStringList* warnings)
{
    const int frames = warnings ? frameCount(b) : 1;
    if (frames == 0) *warnings << tr("Seule la première image de l'animation a été importée.");
    else if (frames > 1) *warnings << tr("Seule la première des %1 images de l'animation a été importée.").arg(frames);
}
QByteArray jpegWithIcc(const QByteArray& b, const QByteArray& icc)
{
    constexpr qsizetype most = 65535 - 16;
    const qsizetype count = (icc.size() + most - 1) / most;
    if (icc.isEmpty() || count > 255 || b.size() < 6) return b;
    QByteArray seg;
    for (qsizetype i = 0; i < count; ++i) {
        const QByteArray part = icc.mid(i * most, most);
        const qsizetype n = part.size() + 16;
        for (const qsizetype v : {qsizetype(0xff), qsizetype(0xe2), n >> 8, n & 255}) seg += static_cast<char>(v);
        seg += QByteArray(kIccTag, 12);
        seg += static_cast<char>(i + 1);
        seg += static_cast<char>(count);
        seg += part;
    }
    // Après le bloc JFIF, qui doit rester le premier
    const bool jfif = static_cast<uchar>(b[3]) == 0xe0;
    return QByteArray(b).insert(jfif ? 4 + (static_cast<uchar>(b[4]) << 8 | static_cast<uchar>(b[5])) : 2, seg);
}

// Image de Qt vers l'image à plat du cœur
bool flatOf(const QImage& source, img::ColorMode mode, img::FlatImage& out)
{
    using img::ColorMode;
    using img::SampleType;
    const bool deep = source.depth() > 32 || source.format() == QImage::Format_Grayscale16;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (source.format() == QImage::Format_CMYK8888) {
        if (!out.allocate(source.width(), source.height(), {ColorMode::Cmyk, SampleType::U8})) return false;
        for (int y = 0; y < source.height(); ++y) {
            const uchar* p = source.constScanLine(y);
            uint8_t* o = out.at(static_cast<size_t>(y) * static_cast<size_t>(out.width));
            for (int x = 0; x < source.width(); ++x, p += 4, o += 5) {
                std::memcpy(o, p, 4);
                o[4] = 255;
            }
        }
        return true;
    }
#endif
    out.alpha = source.hasAlphaChannel();
    const QImage im = source.convertToFormat(deep ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
    const bool gray = mode == ColorMode::Grayscale;
    if (im.isNull() || !out.allocate(im.width(), im.height(), {mode, deep ? SampleType::U16 : SampleType::U8})) return false;
    const size_t unit = deep ? 2 : 1;
    for (int y = 0; y < im.height(); ++y) {
        const uchar* p = im.constScanLine(y);
        uint8_t* o = out.at(static_cast<size_t>(y) * static_cast<size_t>(out.width));
        for (int x = 0; x < im.width(); ++x, p += 4 * unit) {
            if (gray) {
                std::memcpy(o, p, unit);
                std::memcpy(o + unit, p + 3 * unit, unit);
                o += 2 * unit;
            } else {
                std::memcpy(o, p, 4 * unit);
                o += 4 * unit;
            }
        }
    }
    return true;
}

// L'image à plat, prête pour un écrivain de Qt
QImage imageOf(const img::FlatBands& bands, int top = 0, int count = 0)
{
    const img::FlatImage& f = bands.head;
    const bool deep = f.format.sample == img::SampleType::U16;
    const int w = f.width, h = count ? count : f.height;
    img::FlatImage band;
    const int step = img::bandRows(f);
    int from = 0;
    bool ok = true;
    // La rangée y, demandées de haut en bas
    const auto row = [&](int y) -> const uint8_t* {
        if (y % step == 0) ok = ok && bands.rows(top + (from = y), std::min(step, h - y), band);
        return ok ? band.at(static_cast<size_t>(y - from) * static_cast<size_t>(w)) : nullptr;
    };
    QImage out;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (f.format.mode == img::ColorMode::Cmyk) {
        out = QImage(w, h, QImage::Format_CMYK8888);
        for (int y = 0; y < h && !out.isNull(); ++y) {
            const uint8_t* p = row(y);
            if (!p) return {};
            for (int x = 0; x < w; ++x) std::memcpy(out.scanLine(y) + 4 * x, p + 5 * x, 4);
        }
    } else
#endif
        if (f.format.colors() == 1) {
        out = QImage(w, h, deep ? QImage::Format_Grayscale16 : QImage::Format_Grayscale8);
        const size_t unit = deep ? 2 : 1;
        for (int y = 0; y < h && !out.isNull(); ++y) {
            uchar* o = out.scanLine(y);
            const uint8_t* p = row(y);
            if (!p) return {};
            for (int x = 0; x < w; ++x, o += unit, p += 2 * unit) std::memcpy(o, p, unit);
        }
    } else if (f.format.mode == img::ColorMode::Indexed && f.table && !f.table->colors.empty() && f.table->colors.size() <= 256) {
        out = QImage(w, h, QImage::Format_Indexed8);
        const auto& colors = f.table->colors;
        QList<QRgb> table;
        for (size_t i = 0; i < colors.size(); ++i) table << qRgba(colors[i][0], colors[i][1], colors[i][2], static_cast<int>(i) == f.table->transparent ? 0 : 255);
        out.setColorTable(table);
        // L'entrée notée du pixel tant qu'elle a sa couleur, sinon la couleur la plus proche de la table ; l'entrée
        // transparente ne sert qu'aux pixels transparents (PhotoCraft)
        img::DocumentColor noted;
        noted.table = f.table;
        noted.indices = f.indices;
        uint32_t last = 0;
        int index = -1;
        for (int y = 0; y < h && !out.isNull(); ++y) {
            const uint8_t* line = row(y);
            if (!line) return {};
            for (int x = 0; x < w; ++x) {
                const uint8_t* p = line + 4 * x;
                if (const auto known = p[3] >= 128 ? img::knownEntry(noted, x, top + y, {p[0], p[1], p[2]}) : std::nullopt;
                    known && *known < static_cast<int>(colors.size()) && *known != f.table->transparent) {
                    out.scanLine(y)[x] = static_cast<uchar>(*known);
                    continue;
                }
                uint32_t v;
                std::memcpy(&v, p, 4);
                if (index < 0 || v != last) {
                    last = v;
                    if (p[3] < 128 && f.table->transparent >= 0) {
                        index = f.table->transparent;
                    } else {
                        int best = INT_MAX;
                        for (size_t i = 0; i < colors.size(); ++i) {
                            if (static_cast<int>(i) == f.table->transparent) continue;
                            const int r = p[0] - colors[i][0], g = p[1] - colors[i][1], b = p[2] - colors[i][2], d = r * r + g * g + b * b;
                            if (d < best) {
                                best = d;
                                index = static_cast<int>(i);
                            }
                        }
                        index = std::max(index, 0);
                    }
                }
                out.scanLine(y)[x] = static_cast<uchar>(index);
            }
        }
    } else {
        out = QImage(w, h, deep ? (f.alpha ? QImage::Format_RGBA64 : QImage::Format_RGBX64) : f.alpha ? QImage::Format_RGBA8888 : QImage::Format_RGBX8888);
        for (int y = 0; y < h && !out.isNull(); ++y) {
            const uint8_t* p = row(y);
            if (!p) return {};
            std::memcpy(out.scanLine(y), p, static_cast<size_t>(w) * (deep ? 8 : 4));
        }
    }
    if (f.dpi > 0) {
        out.setDotsPerMeterX(static_cast<int>(std::lround(f.dpi / 0.0254)));
        out.setDotsPerMeterY(out.dotsPerMeterX());
    }
    return out;
}

// Un PNG par bandes. Qt écrit un PNG d'une rangée : ses blocs de tête (format, profil, table, résolution, texte) sont ceux du fichier,
// à la hauteur près. Les pixels suivent, sans tenir l'image entière
bool writePng(const img::FlatBands& bands, const img::FileSink& sink, const QString& copyright, QString& why)
{
    const img::FlatImage& f = bands.head;
    QImage first = imageOf(bands, 0, 1);
    if (first.isNull()) {
        why = tr("Image trop grande.");
        return false;
    }
    if (!f.icc.empty()) tag(first, img::IccProfile::parse(f.icc));
    QByteArray head;
    QBuffer buffer(&head);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "png");
    if (!copyright.isEmpty()) writer.setText(QStringLiteral("Copyright"), copyright);
    if (!writer.write(first)) {
        why = writer.errorString();
        return false;
    }
    qsizetype at = 8;
    const auto size = [&](qsizetype i) { return static_cast<qsizetype>(qFromBigEndian<quint32>(head.constData() + i)); };
    while (at + 12 <= head.size() && head.mid(at + 4, 4) != "IDAT") at += 12 + size(at);
    if (at + 12 > head.size() ) return false;
    head.truncate(at);
    img::setPngHeight({reinterpret_cast<uint8_t*>(head.data()), size_t(head.size())}, f.height);

    const QImage::Format format = first.format();
    const bool deep = format == QImage::Format_Grayscale16 || format == QImage::Format_RGBA64 || format == QImage::Format_RGBX64;
    const bool opaque = format == QImage::Format_RGBX8888 || format == QImage::Format_RGBX64; // la quatrième valeur n'est pas écrite
    const size_t sample = deep ? 2 : 1, stored = static_cast<size_t>(first.depth()) / 8, unit = opaque ? 3 * sample : stored, w = static_cast<size_t>(f.width);
    first = {};
    img::SinkWriter out(sink);
    out.put({reinterpret_cast<const uint8_t*>(head.constData()), static_cast<size_t>(head.size())});
    const img::PngRows rows{f.height, w * unit, unit, format != QImage::Format_Indexed8, [&](int y, int n, uint8_t* to) {
                                const QImage part = imageOf(bands, y, n);
                                if (part.isNull()) return false;
                                img::parallelFor(static_cast<size_t>(n), [&](size_t k) {
                                    const uint8_t* p = part.constScanLine(static_cast<int>(k));
                                    uint8_t* o = to + k * w * unit;
                                    if (!deep && !opaque) {
                                        std::memcpy(o, p, w * unit);
                                        return;
                                    }
                                    for (size_t x = 0; x < w; ++x, p += stored, o += unit)
                                        for (size_t c = 0; c < unit; c += sample) {
                                            if (!deep) {
                                                o[c] = p[c];
                                                continue;
                                            }
                                            quint16 v;
                                            std::memcpy(&v, p + c, 2);
                                            qToBigEndian(v, o + c);
                                        }
                                });
                                return true;
                            }};
    if (!img::writePngRows(out, rows)) {
        why = tr("Image trop grande.");
        return false;
    }
    out.put(std::array<uint8_t, 12>{0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xae, 0x42, 0x60, 0x82});
    return out.ok();
}
// Ce que les tuiles d'une grande image peuvent prendre, en gardant de la place pour la vue, les autres documents et le système
uint64_t pixelBudget()
{
    const uint64_t free = availableMemory();
    const uint64_t limit = QImageReader::allocationLimit() > 0 ? uint64_t(QImageReader::allocationLimit()) << 20 : 1ull << 32;
    return free && sizeof(void*) == 8 ? free - free / 4 : limit;
}

// Un TIFF, dont les pixels passent par bandes du fichier aux tuiles
bool readTiff(filebands::Input& input, img::Document& doc, QString& error, QStringList* warnings)
{
    const std::string background = Session::tr("Arrière-plan").toStdString(), layer = Session::tr("Calque 0").toStdString();
    const img::FileSource source = input.source();
    img::PsdReadOptions options = psdfiles::layerReadOptions();
    const uint64_t budget = std::max(pixelBudget(), options.pixelBudget);
    options.pixelBudget = budget;
    std::string why;
    std::vector<std::string> notes;
    img::TiffLayers layers;
    img::Document opened(1, 1);
    bool ok = img::openTiff(source, opened, background, layer, notes, why, &layers, budget);
    if (ok && !layers.empty()) {
        if (img::restoreTiffLayers(layers, opened, notes, options)) {
            opened.xmp = img::psdXmp(opened);
            opened.info = img::readFileInfo(opened.xmp);
        } else {
            // Pile illisible : l'image fusionnée, avec l'avertissement
            std::vector<std::string> merged;
            ok = img::openTiff(source, opened, background, layer, merged, why, nullptr, budget);
        }
    }
    if (!ok || !input.failure().isEmpty()) {
        error = input.failure().isEmpty() ? QString::fromStdString(why) : input.failure();
        return false;
    }
    doc = std::move(opened);
    if (warnings)
        for (const std::string& w : notes) *warnings << QString::fromStdString(w);
    return true;
}
bool readDds(const std::vector<uint8_t>& data, img::Document& doc, QString& error, QStringList* warnings)
{
    img::RasterImage raster;
    std::vector<img::NamedFlat> layers;
    std::string why;
    QStringList notes;
    const bool ok = img::decodeDds(data, raster, why, [&](const img::DdsSurface& surface) {
        if (!surface.index && surface.count > 1) {
            // Les petites textures occupent au moins une tuile chacune.
            const auto padded = [](int side) { return uint64_t((side + img::kTile - 1) / img::kTile) * img::kTile; };
            const uint64_t pixels = padded(raster.width) * padded(raster.height);
            if (surface.count > (uint64_t{1} << 30) / pixels) {
                why = tr("La série de textures DDS est trop volumineuse pour un seul document.").toStdString();
                return false;
            }
        }
        img::FlatImage flat;
        if (!img::rasterToFlat(img::RasterFormat::Dds, raster, flat, why)) return false;
        for (const auto& w : flat.warnings) notes << QString::fromStdString(w);
        if (surface.face < 0 && surface.count == 1) {
            doc = img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), Session::tr("Calque 0").toStdString());
            return true;
        }
        QString name;
        if (surface.face < 0) name = tr("Texture %1").arg(surface.item + 1);
        else {
            static const char* const axes[] = {"+X", "-X", "+Y", "-Y", "+Z", "-Z"};
            const auto axis = QLatin1String(axes[surface.face]);
            name = surface.arraySize == 1 ? tr("Face %1").arg(axis) : tr("Cube %1 · %2").arg(surface.item + 1).arg(axis);
        }
        layers.push_back({name.toStdString(), std::move(flat)});
        return true;
    });
    if (!ok) {
        error = QString::fromStdString(why);
        return false;
    }
    if (!layers.empty()) {
        // La première face est au-dessus. Les autres ne doivent pas apparaître
        // au travers de ses zones transparentes.
        std::reverse(layers.begin(), layers.end());
        doc = img::documentFromLayers(layers);
        doc.setActive(doc.layerCount() - 1);
        for (int i = 0; i + 1 < doc.layerCount(); ++i) doc.layer(i).visible = false;
    }
    if (warnings) *warnings += notes;
    return true;
}

} // namespace

// Extensions des petits formats de PhotoCraft (core/rastercodecs.h), dans l'ordre des types de son Ouvrir
constexpr const char* kRasterSuffixes[] = {"iff", "lbm", "ilbm", "dds", "dcm", "dicom", "dc3", "dic", "dpx", "cin", "fits", "fit", "fts", "pcx",
                                           "pbm", "pgm", "ppm", "pnm", "pam", "pfm", "qoi", "tga", "icb", "vda", "vst"};

OwnFilesOnly::OwnFilesOnly() { ++piloted; }
OwnFilesOnly::~OwnFilesOnly() { --piloted; }
bool ownFilesOnly() { return piloted > 0; }

bool svgRefused(const QByteArray& bytes)
{
    if (!ownFilesOnly()) return false;
    // Le même lecteur XML que celui de Qt SVG : il s'arrête à la même erreur
    QXmlStreamReader xml(plainSvg(bytes));
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::ProcessingInstruction && xml.processingInstructionTarget() == QLatin1String("xml-stylesheet")) return true;
        if (token != QXmlStreamReader::StartElement || xml.name() != QLatin1String("image")) continue;
        for (const QXmlStreamAttribute& a : xml.attributes()) {
            const auto name = a.qualifiedName();
            if (name.mid(name.lastIndexOf(u':') + 1) != QLatin1String("href")) continue;
            if (const QStringView v = a.value(); !v.isEmpty() && !(v.startsWith(QLatin1String("data:")) && v.contains(QLatin1String("base64,")))) return true;
        }
    }
    return false;
}

QByteArray ownSvg(const QByteArray& bytes, bool* lost)
{
    // Une image en base64 que Qt lit sans rouvrir de SVG
    const auto own = [](QStringView v) {
        const auto at = v.lastIndexOf(QLatin1String("base64,"));
        if (!v.startsWith(QLatin1String("data:")) || at < 0) return false;
        QByteArray data = QByteArray::fromBase64(v.mid(at + 7).toLatin1());
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        const QByteArray format = QImageReader::imageFormat(&buffer);
        return !format.isEmpty() && !format.startsWith("svg");
    };
    QByteArray out;
    QXmlStreamReader xml(bytes);
    QXmlStreamWriter copy(&out);
    xml.setNamespaceProcessing(false); // les noms gardent leur préfixe
    bool dropped = false;
    while (!xml.atEnd()) {
        switch (xml.readNext()) {
        case QXmlStreamReader::ProcessingInstruction: dropped |= xml.processingInstructionTarget() == QLatin1String("xml-stylesheet"); break;
        case QXmlStreamReader::StartElement: {
            const auto name = xml.qualifiedName();
            if (name.mid(name.lastIndexOf(u':') + 1) == QLatin1String("image") && std::ranges::any_of(xml.attributes(), [&](const QXmlStreamAttribute& a) {
                    const auto key = a.qualifiedName();
                    return key.mid(key.lastIndexOf(u':') + 1) == QLatin1String("href") && !a.value().isEmpty() && !own(a.value());
                })) {
                xml.skipCurrentElement();
                dropped = true;
                if (lost) *lost = true;
                break;
            }
            copy.writeStartElement(name.toString());
            for (const QXmlStreamAttribute& a : xml.attributes()) copy.writeAttribute(a.qualifiedName().toString(), a.value().toString());
            break;
        }
        case QXmlStreamReader::EndElement: copy.writeEndElement(); break;
        case QXmlStreamReader::Characters: copy.writeCharacters(xml.text().toString()); break;
        default: break;
        }
    }
    if (xml.hasError() || out.isEmpty()) return {};
    return dropped ? out : bytes;
}

bool svgLosesImage(const QByteArray& bytes)
{
    if (!svgTrap(bytes).isEmpty()) return false; // sa lecture le refusera, et dira pourquoi
    QXmlStreamReader xml(plainSvg(bytes));
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("svg")) return false;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("image")) continue;
        for (const QXmlStreamAttribute& a : xml.attributes()) {
            const auto name = a.qualifiedName();
            const QStringView v = a.value();
            if (name.mid(name.lastIndexOf(u':') + 1) != QLatin1String("href") || v.isEmpty()) continue;
            // Comme Qt SVG : une donnée en base64, sinon un fichier
            if (!v.startsWith(QLatin1String("data:"))) {
                const QUrl url(v.toString());
                if (!QFileInfo(url.isLocalFile() ? url.toLocalFile() : v.toString()).isFile()) return true;
                continue;
            }
            const auto at = v.lastIndexOf(QLatin1String("base64,"));
            if (at < 0 || QImage::fromData(QByteArray::fromBase64(v.mid(at + 7).toLatin1())).isNull()) return true;
        }
    }
    return false;
}

QSize svgPageSize(const QByteArray& bytes, QSize drawn)
{
    QXmlStreamReader xml(plainSvg(bytes));
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("svg")) return {};
    // Un côté : sa longueur à 72 pixels par pouce ; 0 s'il manque, -1 en pixels ou en % : la page garde alors sa taille (PhotoCraft #31734)
    const auto side = [&](const char* name) {
        if (!xml.attributes().hasAttribute(QLatin1String(name))) return 0.0;
        const QString v = xml.attributes().value(QLatin1String(name)).toString().trimmed();
        static constexpr std::pair<const char*, double> units[] = {{"in", 72}, {"cm", 72 / 2.54}, {"mm", 72 / 25.4}, {"pt", 1}, {"pc", 12}};
        for (const auto& [unit, scale] : units)
            if (v.endsWith(QLatin1String(unit), Qt::CaseInsensitive)) {
                const double n = QStringView(v).chopped(2).trimmed().toDouble();
                return n > 0 && std::isfinite(n) ? n * scale : 0.0;
            }
        return -1.0;
    };
    double w = side("width"), h = side("height");
    if (w < 0 || h < 0 || (w == 0 && h == 0)) return {};
    if (w == 0 || h == 0) { // l'autre suit les proportions du dessin
        if (drawn.isEmpty()) return {};
        if (w == 0) w = h * drawn.width() / drawn.height();
        else h = w * drawn.height() / drawn.width();
    }
    if (w > 30000 || h > 30000) return {};
    return {std::max(1, static_cast<int>(std::lround(w))), std::max(1, static_cast<int>(std::lround(h)))};
}

QStringList readableSuffixes()
{
    QStringList out;
    for (const QByteArray& f : QImageReader::supportedImageFormats())
        if (f != kWebpFormat) out << QString::fromLatin1(f).toLower();
    for (const char* s : {"tif", "tiff", "exr", "hdr", "heic", "heif", "avif", "jxl", "jp2", "j2k", "j2c", "jpc"})
        if (!out.contains(QLatin1String(s))) out << QString::fromLatin1(s);
    for (const char* s : img::rawExtensions)
        if (!out.contains(QLatin1String(s))) out << QString::fromLatin1(s);
    for (const char* s : kRasterSuffixes)
        if (!out.contains(QLatin1String(s))) out << QString::fromLatin1(s);
    return out;
}

QStringList writableSuffixes()
{
    QStringList out;
    for (const QByteArray& f : QImageWriter::supportedImageFormats())
        if (f != kWebpFormat) out << QString::fromLatin1(f).toLower();
    out.removeAll(QStringLiteral("avif"));
    if (img::canEncodeAvif()) out << QStringLiteral("avif");
    for (const char* s : {"tif", "tiff", "exr", "hdr", "gif", "jxl", "jp2"})
        if (!out.contains(QLatin1String(s))) out << QString::fromLatin1(s);
    for (const char* s : kRasterSuffixes)
        if (img::rasterWritable(img::rasterFormatForSuffix(s)) && !out.contains(QLatin1String(s))) out << QString::fromLatin1(s);
    return out;
}

// BMP dont l'en-tête annonce 0 plan de couleur : lu comme 1, le seul nombre qu'un BMP ait jamais (PhotoCraft #26850)
static QByteArray withOnePlane(const QByteArray& data)
{
    if (!data.startsWith("BM") || data.size() < 28) return data;
    const quint32 header = qFromLittleEndian<quint32>(data.constData() + 14);
    const int at = header == 12 ? 22 : header >= 40 ? 26 : -1;
    if (at < 0 || data[at] || data[at + 1]) return data;
    QByteArray fixed = data;
    fixed[at] = 1;
    return fixed;
}

// XPM2, le même texte sans les guillemets du C : Qt ne lit que XPM3 (PhotoCraft #4264). Un guillemet y est une clé comme
// une autre ; en XPM3 il finirait la ligne : un caractère absent du fichier prend sa place
static QByteArray asXpm3(QByteArray data)
{
    if (!data.startsWith("! XPM2\n") && !data.startsWith("! XPM2\r\n")) return data;
    if (data.contains('"')) {
        char other = '#';
        while (other <= '~' && data.contains(other)) ++other;
        if (other > '~')
            for (other = 1; other < ' ' && (data.contains(other) || std::isspace(static_cast<uchar>(other)));) ++other;
        if (other == ' ') return {}; // plus aucun de libre : illisible
        data.replace('"', other);
    }
    QByteArray out("/* XPM */\nstatic char* image[] = {\n");
    bool header = false;
    for (QByteArray line : data.mid(data.indexOf('\n') + 1).split('\n')) {
        if (line.endsWith('\r')) line.chop(1);
        // Avant l'en-tête, des remarques ; après lui, « ! » peut être une clé de la palette
        if (!header && (line.isEmpty() || line.startsWith('!'))) continue;
        if (line.isEmpty()) continue;
        header = true;
        out += '"' + line + "\",\n";
    }
    return out + "};\n";
}

// Les rangées d'un BMP tiennent un multiple de quatre octets ; Qt laisse au hasard ceux qui suivent une rangée de gris
static void clearBmpPadding(QByteArray& data)
{
    if (!data.startsWith("BM") || data.size() < 54) return;
    const auto u32 = [&](qsizetype at) { return qFromLittleEndian<quint32>(data.constData() + at); };
    const qint64 start = u32(10), width = qint32(u32(18)), height = std::abs(qint64(qint32(u32(22)))), bits = qFromLittleEndian<quint16>(data.constData() + 28);
    const qint64 used = (width * bits + 7) / 8, row = (width * bits + 31) / 32 * 4;
    if (u32(30) != 0 || width <= 0 || used == row || start + row * height > data.size()) return; // rangées compressées, ou déjà pleines
    char* const px = data.data() + start;
    for (qint64 y = 0; y < height; ++y) std::fill(px + y * row + used, px + (y + 1) * row, '\0');
}

namespace {
// Le fichier en mémoire que lit Qt : la lecture s'arrête dès que le calcul est abandonné (core/parallel.h)
class StoppableBuffer : public QBuffer {
protected:
    qint64 readData(char* to, qint64 most) override
    {
        const std::atomic<bool>* const stop = img::detail::cancelFlag;
        return stop && *stop ? -1 : QBuffer::readData(to, most);
    }
};
} // namespace

bool read(const QString& path, const QByteArray& wanted, img::Document& doc, QString& error, QImage* shown, QStringList* warnings, bool asStored, bool svgPage)
{
    filebands::Input input(path);
    if (!input.open(error)) return false;
    QFile& file = input.file;
    const QByteArray chosen = wanted.toLower();
    if (chosen.isEmpty() ? img::isTiff(bytesOf(file.peek(16))) : chosen == "tif" || chosen == "tiff") {
        // Un raw a souvent la forme d'un TIFF : son répertoire peut être n'importe où dans le fichier
        uchar* mapped = file.size() ? file.map(0, file.size()) : nullptr;
        const bool raw = rawio::matches(path, wanted, mapped ? QByteArray::fromRawData(reinterpret_cast<const char*>(mapped), file.size()) : file.readAll());
        if (mapped) file.unmap(mapped);
        file.seek(0);
        if (!raw) return readTiff(input, doc, error, warnings);
    }
    QByteArray data = file.readAll();
    if (rawio::matches(path, wanted, data)) return rawio::open(path, data, doc, error, warnings, nullptr);
    const auto colorKey = takeColorKey(data);
    const std::string background = Session::tr("Arrière-plan").toStdString(), layer = Session::tr("Calque 0").toStdString();
    const QByteArray& format = chosen;
    img::FlatImage flat;
    const std::vector<uint8_t> head = bytesOf(data.first(std::min<qsizetype>(data.size(), 16)));
    const std::span bytes(reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size()));
    const bool jp2 = format.isEmpty() ? img::isJp2(bytes) : format == "jp2" || format == "j2k" || format == "j2c" || format == "jpc";
    const bool jxl = !jp2 && (format.isEmpty() ? img::isJxl(bytes) : format == "jxl");
    const bool heif = !jp2 && !jxl && (format.isEmpty() ? img::isHeif(bytes) : format == "heic" || format == "heif" || format == "avif");
    std::optional<img::FlatReader> tiles; // OpenEXR, HEIF, JPEG XL, JPEG 2000 : les bandes passent du décodeur aux tuiles
    const auto tooLong = [](const QSize& s) { return std::max(s.width(), s.height()) > img::kMaxDocumentSide; };
    const img::FlatSink bands{[&](const img::FlatImage& described) {
                                  if (tooLong({described.width, described.height})) return false;
                                  if (static_cast<double>(described.pixels()) * described.format.pixelBytes() > 32e9) return false; // comme FlatImage::allocate
                                  flat = described.described();
                                  tiles.emplace(described);
                                  return true;
                              },
                              [&](const img::FlatImage& band) {
                                  tiles->add(band);
                                  return true;
                              }};
    if (heif || jxl || jp2) {
        std::string why;
        if (!(jp2 ? img::decodeJp2(bytes, bands, why) : jxl ? img::decodeJxl(bytes, bands, why) : img::decodeHeif(bytes, bands, why))) { error = QString::fromStdString(why); return false; }
        if (warnings) for (const auto& w : flat.warnings) *warnings << QString::fromStdString(w);
        doc = tiles->finish(background, layer);
        return true;
    }
    const bool exr = format.isEmpty() ? img::isExr(head) : format == "exr";
    const bool hdr = format.isEmpty() ? img::isHdr(head) : format == "hdr";
    if (exr || hdr) {
        std::string why;
        const std::vector<uint8_t> all = bytesOf(data);
        data.clear(); // une seule copie du fichier
        if (!(exr ? img::decodeExr(all, bands, why) : img::decodeHdr(all, flat, why))) {
            error = QString::fromStdString(why);
            return false;
        }
        doc = tiles ? tiles->finish(background, layer) : img::documentFromFlat(flat, background, layer);
        // Un fichier qui déclare ses primaires n'est pas sans espace colorimétrique (PhotoCraft #4908)
        if (exr && !flat.ownPrimaries && doc.color.profile && doc.color.profile->hash() == img::IccProfile::builtin("linear-srgb")->hash()) doc.color.setProfile(exrProfile());
        if (warnings)
            for (const std::string& w : flat.warnings) *warnings << QString::fromStdString(w);
        return true;
    }
    const bool jpeg = data.startsWith("\xff\xd8");
    // Un JPEG coupé s'ouvre avec ce qu'il a, et le dit ; sans aucune donnée d'image, il est refusé (PhotoCraft #518)
    const JpegEnd jpegStop = jpeg ? jpegEnd(data) : JpegEnd::Complete;
    if (jpegStop == JpegEnd::Empty) {
        error = tr("Le fichier s'arrête avant les données de l'image.");
        return false;
    }
    if (jpegStop == JpegEnd::Truncated && warnings) *warnings << tr("Les données JPEG s'arrêtent trop tôt (fichier tronqué ou endommagé) : une partie de l'image manque.");
    const bool openJpeg = jpeg && (format.isEmpty() || format == "jpeg" || format == "jpg");
    // Targa, DDS, QOI, FITS, DICOM, DPX, Cineon, Amiga IFF, PCX et Netpbm (PhotoCraft) : d'après le contenu, sinon
    // l'extension (Targa n'a pas de signature sûre) ; Ouvrir sous : le format choisi
    const bool openPng = data.startsWith("\x89PNG") && (format.isEmpty() ? img::rasterFormatForSuffix(QFileInfo(path).suffix().toLower().toStdString()) == img::RasterFormat::None : format == "png");
    if (!openJpeg && !openPng) {
        const std::vector<uint8_t> all = bytesOf(data);
        img::RasterFormat raster = img::rasterFormatForSuffix(format.toStdString());
        if (format.isEmpty()) {
            raster = img::rasterFormatOf(all);
            if (raster == img::RasterFormat::None) raster = img::rasterFormatForSuffix(QFileInfo(path).suffix().toLower().toStdString());
        }
        if (raster == img::RasterFormat::Dds) return readDds(all, doc, error, warnings);
        if (raster == img::RasterFormat::Dicom) return dicom::read(all, doc, error);
        if (raster != img::RasterFormat::None) {
            std::string why;
            if (!img::decodeRasterFile(raster, all, flat, why)) {
                error = QString::fromStdString(why);
                return false;
            }
            if (tooLong({flat.width, flat.height})) {
                error = tr("Image trop grande.");
                return false;
            }
            if (warnings)
                for (const std::string& w : flat.warnings) *warnings << QString::fromStdString(w);
            doc = img::documentFromFlat(flat, background, layer);
            return true;
        }
    }

    if (error = svgTrap(data); !error.isEmpty()) return false;
    if (svgRefused(data)) {
        error = tr("ce SVG montre un autre fichier : il ne s'ouvre pas pendant un pilotage externe");
        return false;
    }
    img::cancellationPoint();
    StoppableBuffer buffer;
    buffer.setData(asXpm3(withOnePlane(data)));
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    if (format == "webp" || (format.isEmpty() && isWebp(data))) {
        reader.setFormat(kWebpFormat);
        reader.setAutoDetectImageFormat(false);
    } else if (!format.isEmpty()) { // Ouvrir sous : le format choisi, quelle que soit l'extension
        reader.setFormat(format);
        reader.setDecideFormatFromContent(false);
    }
    const bool animatedWebp = isWebp(data) && data.size() > 20 && data.mid(12, 4) == "VP8X" && (data[20] & 2);
    const bool turned = !asStored || !(jpeg || data.startsWith("\x89PNG") || (isWebp(data) && !animatedWebp));
    reader.setAutoTransform(turned); // orientation EXIF
    // Un en-tête abîmé peut annoncer des millions de pixels sur une rangée : bien plus de tuiles que d'image, et un document
    // qu'aucun format ne reprendrait
    const QByteArray found = reader.format();
    const bool drawing = found.startsWith("svg");
    if (!drawing && tooLong(reader.size())) {
        error = tr("Image trop grande.");
        return false;
    }
    if (openJpeg) {
        const QSize size = reader.size();
        if (size.isValid() && uint64_t(size.width()) * size.height() * 4 >= (32u << 20) &&
            (!turned || reader.transformation() == QImageIOHandler::TransformationNone)) {
            const QByteArray icc = jpegIcc(data);
            const auto profile = icc.isEmpty() ? img::IccProfilePtr{} : img::IccProfile::parse(bytesOf(icc));
            const auto result = readJpegBands(data, doc, background, profile, pixelBudget());
            if (result == JpegRead::Read) {
                doc.sourceJpegQuality = img::jpegFileQuality(bytes);
                readJpegExtras(data, doc, warnings);
                if (shown) *shown = {};
                return true;
            }
            if (result == JpegRead::TooLarge || result == JpegRead::Invalid) {
                error = result == JpegRead::TooLarge ? tr("Mémoire insuffisante pour ouvrir cette image JPEG.") : tr("Impossible de décoder cette image JPEG.");
                return false;
            }
        }
    }
    if (openPng && !colorKey) {
        const QSize size = reader.size();
        if (size.isValid() && uint64_t(size.width()) * size.height() * 4 >= (32u << 20) &&
            (!turned || reader.transformation() == QImageIOHandler::TransformationNone)) {
            const PngHead png = openedPng(data);
            const auto result = readPngBands(data, doc, background, layer, png.icc, png.dpi, pixelBudget());
            if (result == PngRead::Read) {
                doc.pngStereo = png.stereo;
                if (const auto note = img::unequalResolution(png.dpi, png.dpiY); note && warnings) *warnings << QString::fromStdString(*note);
                noteFrames(data, warnings);
                if (shown) *shown = {};
                return true;
            }
            if (result == PngRead::TooLarge) {
                error = tr("Mémoire insuffisante pour ouvrir cette image PNG.");
                return false;
            }
        }
    }
    if (warnings && drawing && svgLosesImage(data)) *warnings << tr("Une image de ce SVG n'a pas pu être lue : elle ne s'affiche pas.");
    QImage image;
    if (drawing) image = svgImage(data, error, [data, svgPage](QSize own) { return svgPage ? svgPageSize(data, own) : QSize(); }, found);
    else if (image = reader.read(); image.isNull()) error = reader.errorString();
    img::cancellationPoint();
    if (image.isNull()) {
        return false;
    }
    if (colorKey) {
        image.convertTo(QImage::Format_RGBA64);
        for (int y = 0; y < image.height(); ++y) {
            auto* row = reinterpret_cast<QRgba64*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if (std::array{row[x].red(), row[x].green(), row[x].blue()} == *colorKey) row[x].setAlpha(0);
        }
    }
    // Un GIF dont l'image ne couvre pas l'écran : le reste est transparent, Qt le remplit d'une couleur (PhotoCraft #30999)
    if (int x = 0, y = 0, w = 0, h = 0; data.startsWith("GIF8") && img::gifFirstFrame(bytesOf(data.first(std::min(data.size(), qsizetype(65536)))), x, y, w, h))
        if (const QRect all = image.rect(), frame = QRect(x, y, w, h) & all; frame != all) {
            image.convertTo(QImage::Format_ARGB32_Premultiplied);
            QPainter p(&image);
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            for (const QRect& r : QRegion(all) - frame) p.fillRect(r, Qt::black);
        }
    const bool ours = reader.format() == kWebpFormat || reader.format() == "webp" || openPng; // une image que personne d'autre ne lit : ses tuiles faites, ses rangées partent
    if (shown && !ours) *shown = image;
    if (shown && ours) { // ses textes suffisent
        *shown = QImage(1, 1, QImage::Format_RGB32);
        for (const QString& key : image.textKeys()) shown->setText(key, image.text(key));
    }
    const PngHead png = openedPng(data);
    const img::Density webp = isWebp(data) ? metadataDensity(data) : img::Density{};
    double dpi = png.type >= 0 ? png.dpi : webp.x; // celle d'un JPEG : readJpegExtras
    // Les autres formats : la densité que Qt a lue, sauf celle qu'il met quand le fichier n'en dit rien
    if (png.type < 0 && !jpeg && !webp && image.dotsPerMeterX() != QImage(1, 1, QImage::Format_RGB32).dotsPerMeterX()) dpi = perInch(image.dotsPerMeterX());
    const QByteArray icc = jpeg ? jpegIcc(data) : png.type < 0 ? image.colorSpace().iccProfile() : png.icc; // un PNG qui n'a que le bloc « sRGB » est sans profil

    // Palette : couleurs indexées, avec sa table (PhotoCraft)
    std::shared_ptr<img::ColorTable> table;
    std::shared_ptr<const img::Mask> entries; // l'entrée de chaque pixel
    if (!image.colorTable().isEmpty() && png.type != 0 && !jpeg) {
        table = std::make_shared<img::ColorTable>();
        const QList<QRgb> colors = image.colorTable();
        for (qsizetype i = 0; i < colors.size(); ++i) {
            table->colors.push_back({static_cast<uint8_t>(qRed(colors[i])), static_cast<uint8_t>(qGreen(colors[i])), static_cast<uint8_t>(qBlue(colors[i]))});
            if (table->transparent < 0 && !qAlpha(colors[i])) table->transparent = static_cast<int>(i);
        }
        if (image.format() == QImage::Format_Indexed8) entries = std::make_shared<const img::Mask>(img::Mask::fromBytes(image.width(), image.height(), image.constBits(), image.bytesPerLine()));
    } else if (data.startsWith("GIF8")) {
        int w = 0, h = 0, clear = -1;
        std::vector<uint8_t> indices;
        std::vector<img::Rgba8> palette;
        if (img::decodeGif(bytesOf(data), w, h, indices, palette, clear) && !palette.empty()) {
            table = std::make_shared<img::ColorTable>();
            for (const img::Rgba8& c : palette) table->colors.push_back({c.r, c.g, c.b});
            table->transparent = clear;
            if (indices.size() == static_cast<size_t>(w) * static_cast<size_t>(h)) entries = std::make_shared<const img::Mask>(img::Mask::fromBytes(w, h, indices.data(), w));
        }
    }
    const bool gray = png.type == 0 || png.type == 4 || image.format() == QImage::Format_Grayscale8 || image.format() == QImage::Format_Grayscale16;
    const img::ColorMode mode = table ? img::ColorMode::Indexed : gray ? img::ColorMode::Grayscale : img::ColorMode::Rgb;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    const bool cmyk = image.format() == QImage::Format_CMYK8888;
#else
    const bool cmyk = false;
#endif
    if (image.depth() <= 32 && !gray && !cmyk && image.format() != QImage::Format_BGR30 && image.format() != QImage::Format_RGB30 && image.format() != QImage::Format_A2RGB30_Premultiplied && image.format() != QImage::Format_A2BGR30_Premultiplied) {
        doc = Session::documentFromImage(image, ours && image.isDetached()); // RVB 8 bits : le chemin de toujours
        doc.color.format.mode = mode;
        doc.color.table = table;
        if (entries && entries->extent() == doc.bounds()) doc.color.indices = std::move(entries);
        if (!icc.isEmpty())
            if (const img::IccProfilePtr p = img::IccProfile::parse(bytesOf(icc)); p && p->space() == img::IccSpace::Rgb) doc.color.setProfile(p);
        if (dpi > 0) doc.resolution = dpi;
        // Un GIF à couleur transparente, même inutilisée, ou de plusieurs images n'a pas d'arrière-plan (PhotoCraft #30999)
        if (data.startsWith("GIF8") && doc.layer(0).background) {
            QBuffer again;
            again.setData(data);
            again.open(QIODevice::ReadOnly);
            if ((table && table->transparent >= 0) || QImageReader(&again).imageCount() > 1) {
                doc.layer(0).background = false;
                doc.layer(0).name = layer;
            }
        }
    } else {
        if (!flatOf(image, mode, flat)) {
            error = tr("Image trop grande.");
            return false;
        }
        flat.icc = bytesOf(icc);
        flat.dpi = dpi;
        doc = img::documentFromFlat(flat, background, layer);
    }
    doc.pngStereo = png.stereo;
    if (isWebp(data)) doc.sourceWebpQuality = img::webpFileQuality({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
    if (jpeg) {
        doc.sourceJpegQuality = img::jpegFileQuality({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
        readJpegExtras(data, doc, warnings);
    } else if (const auto note = img::unequalResolution(dpi, png.type >= 0 ? png.dpiY : webp ? webp.y : image.dotsPerMeterY() * 0.0254); note && dpi > 0 && warnings) {
        *warnings << QString::fromStdString(*note);
    }
    noteFrames(data, warnings);
    return true;
}

namespace {
// Les petits formats de PhotoCraft : l'image préparée comme prepare_flat la prépare, puis core/rastercodecs.h
QByteArray writeRaster(const img::Document& doc, img::RasterFormat format, const img::RasterWriteOptions& options, QString& error, QStringList* notes)
{
    using F = img::RasterFormat;
    img::FileTraits t;
    t.alpha = format != F::Fits; // le fond blanc précède la conversion du profil
    t.deep16 = format == F::Fits || format == F::Dpx || format == F::Cineon || format == F::Netpbm;
    t.deep32 = format == F::Fits || format == F::Netpbm;
    t.cmyk = format == F::Netpbm; // PAM CMYK
    t.icc = doc.color.format.mode == img::ColorMode::Cmyk && t.cmyk; // le PAM garde les valeurs CMJN
    // Un PFM, le Netpbm à virgule flottante, porte la lumière linéaire sans transparence : une image en couleurs se pose
    // sur du blanc, un gris garde ses valeurs (PhotoCraft #30972, #30974)
    const bool pfm = format == F::Netpbm && doc.color.format.sample == img::SampleType::F32;
    if (pfm) {
        t.alpha = doc.color.format.mode == img::ColorMode::Grayscale;
        t.linear = !t.icc;
    }
    img::FlatImage flat = img::forFile(doc, t);
    flat.icc.clear();
    if (pfm && flat.format.mode == img::ColorMode::Grayscale)
        for (size_t i = 0; i < static_cast<size_t>(flat.width) * static_cast<size_t>(flat.height); ++i) img::writeSample(flat.at(i), img::SampleType::F32, 1, 1.f);
    if (flat.px.empty()) {
        error = tr("Image trop grande.");
        return {};
    }
    // Couches alpha seulement : les tons directs ne deviennent pas l'alpha d'un Targa ou d'une texture
    std::vector<img::FlatImage::Extra> alphas;
    size_t k = 0;
    for (const img::AlphaChannel& c : doc.channels) {
        if (c.quickMask) continue;
        if (!c.spot && k < flat.extras.size()) alphas.push_back(std::move(flat.extras[k]));
        ++k;
    }
    flat.extras = std::move(alphas);
    std::string why;
    std::vector<std::string> warnings = std::move(flat.warnings);
    const std::vector<uint8_t> bytes = img::encodeRasterFile(format, flat, why, &warnings, options);
    if (bytes.empty()) {
        error = why.empty() ? tr("Image trop grande.") : QString::fromStdString(why);
        return {};
    }
    if (notes)
        for (const std::string& w : warnings) *notes << QString::fromStdString(w);
    // Un PFM ne porte pas de profil : celui du document est perdu, sauf si le fichier se relit avec le même (PhotoCraft #30972)
    if (notes && t.linear && doc.color.profile) {
        const bool gray = flat.format.mode == img::ColorMode::Grayscale;
        const auto plain = [&](const char* id) { return img::sameColors(doc.color.profile, img::IccProfile::builtin(id)); };
        if (!plain(gray ? "linear-gray" : "linear-srgb") && !plain(gray ? "sgray" : "srgb"))
            *notes << tr("Couleurs converties en lumière linéaire car ce format ne conserve pas le profil du document.");
    }
    return arrayOf(bytes);
}
} // namespace

bool tiffCanKeepLayers(const img::Document& doc)
{
    const auto f = doc.color.format;
    if (f.mode != img::ColorMode::Rgb && f.mode != img::ColorMode::Grayscale && f.mode != img::ColorMode::Cmyk && f.mode != img::ColorMode::Lab) return false;
    if (f.sample == img::SampleType::F32 && f.mode == img::ColorMode::Lab) return false;
    return doc.layerCount() > 1 || (doc.layerCount() == 1 && !doc.layer(0).background);
}

QByteArray write(const img::Document& doc, const QString& suffix, const WriteOptions& options, QString& error, QStringList* notes)
{
    QByteArray out;
    if (!writeTo(filebands::memorySink(out), doc, suffix, options, error, notes)) return {};
    return out;
}

bool writeTo(const img::FileSink& to, const img::Document& doc, const QString& suffix, const WriteOptions& options, QString& error, QStringList* notes)
{
    // Un refus du puits garde le message de celui-ci, même vide
    std::optional<QString> refused;
    const img::FileSink sink{[&](uint64_t at, std::span<const uint8_t> v) {
                                 if (refused) return false;
                                 if (to.write(at, v)) return true;
                                 refused = error;
                                 return false;
                             },
                             to.resize};
    const auto put = [&](const auto& bytes) { return bytes.size() > 0 && sink.write(0, {reinterpret_cast<const uint8_t*>(bytes.data()), static_cast<size_t>(bytes.size())}); };
    const auto fail = [&](const QString& why) {
        error = refused.value_or(why);
        return false;
    };
    if (const img::RasterFormat raster = img::rasterFormatForSuffix(suffix.toStdString()); img::rasterWritable(raster)) return put(writeRaster(doc, raster, options.raster, error, notes));
    img::FileTraits t;
    const bool tiff = suffix == QLatin1String("tif") || suffix == QLatin1String("tiff"), exr = suffix == QLatin1String("exr"), hdr = suffix == QLatin1String("hdr");
    const bool png = suffix == QLatin1String("png"), jpeg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg"), bmp = suffix == QLatin1String("bmp"), gif = suffix == QLatin1String("gif");
    if (tiff) t.cmyk = t.lab = t.deep16 = t.deep32 = true;
    if (exr || hdr) t.linear = true;
    if (hdr || jpeg || bmp) t.alpha = false;
    if (jpeg) t.matte = options.jpegMatte;
    if (png) t.clear = options.pngClear;
    if (png && options.pngMatte) {
        t.alpha = false;
        t.matte = *options.pngMatte;
    }
    if (tiff && options.tiffTransparency == false) t.alpha = false; // Enregistrer la transparence décoché : posée sur du blanc
    const bool avif = suffix == QLatin1String("avif");
    if (png || avif) t.deep16 = true;
    const bool jxl = suffix == QLatin1String("jxl"), jp2 = suffix == QLatin1String("jp2");
    if (jxl || jp2) {
        t.deep16 = true;
        t.deep32 = jxl;
        t.icc = options.embed;
        t.linear = jxl && !options.embed && doc.color.format.sample == img::SampleType::F32;
    }
    if (png || bmp || gif) t.palette = true;
    const bool ico = suffix == QLatin1String("ico");
    if (ico && (doc.width() > 256 || doc.height() > 256)) return fail(tr("Le format ICO est limité à 256 × 256 pixels ; réduisez la taille de l'image.")); // Qt la réduirait sans le dire
    // Ce que Qt refuserait de relire
    const auto pixels = static_cast<int64_t>(doc.width()) * doc.height();
    if ((suffix == QLatin1String("xbm") || suffix == QLatin1String("xpm")) && std::max(doc.width(), doc.height()) > 32767)
        return fail(tr("%1 : %2 × %2 pixels au plus.").arg(suffix.toUpper()).arg(32767));
    if (gif && std::max(doc.width(), doc.height()) > 65535) return fail(tr("%1 : %2 × %2 pixels au plus.").arg(suffix.toUpper()).arg(65535));
    if ((bmp && pixels > (1 << 28)) || (gif && pixels >= (1 << 28))) return fail(tr("%1 : 268 millions de pixels au plus.").arg(suffix.toUpper()));
    if (bmp || gif || ico) t.icc = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (jpeg) t.cmyk = true;
#endif
    if (tiff || png || jpeg) { // par bandes, du document au fichier
        img::FlatBands bands = img::fileBands(doc, t);
        img::FlatImage& head = bands.head;
        if (head.width <= 0) return fail(tr("Image trop grande."));
        if (!options.embed) head.icc.clear();
        const double split = tiff && options.tiffLayers && tiffCanKeepLayers(doc) ? 0.5 : 1; // un TIFF pose ses calques après l'image
        bands.rows = [rows = std::move(bands.rows), split, h = head.height](int y, int n, img::FlatImage& out) {
            const bool done = rows(y, n, out);
            img::progress(split * (y + n) / std::max(1, h));
            return done;
        };
        if (tiff) {
            if (options.tiff == img::TiffCompression::Jpeg &&
                (!img::supportsTiffJpeg(doc.color.format, doc.width()) || options.tiffLayout.planar || head.alpha || !head.extras.empty()))
                return fail(tr("La compression JPEG du TIFF exige une image entrelacée en gris, RVB ou CMJN 8 bits, sans transparence ni couche supplémentaire, de 65 500 pixels de large au maximum."));
            head.xmp = img::documentXmp(doc);
            head.scale = doc.scale;
            head.exif.assign(options.exif.begin(), options.exif.end());
            img::TiffLayers layers;
            const bool keep = options.tiffLayers && tiffCanKeepLayers(doc);
            std::string why;
            if (keep) {
                std::vector<std::string> messages;
                // L'ordre Intel se fait sur la pile entière
                const bool mac = options.tiffLayout.bigEndian(true);
                if (!img::tiffLayerData(doc, options.tiffLayerZip, head.alpha, options.embed, layers, why, messages, head.xmp, mac, false, !mac)) return fail(QString::fromStdString(why));
                if (layers.write)
                    layers.write = [write = std::move(layers.write)](const img::FileSink& s) {
                        const img::ProgressPart part(0.5, 1);
                        return write(s);
                    };
                if (notes) for (const auto& m : messages) *notes << QString::fromStdString(m);
            }
            if (img::encodeTiff(bands, sink, options.tiff, options.tiffPyramid, keep ? &layers : nullptr, options.tiffLayout, &why)) return true;
            return fail(why.empty() ? tr("Image trop grande.") : QString::fromStdString(why));
        }
        if (jpeg) {
            filebands::HeadEditor start(sink, 64, [icc = arrayOf(head.icc)](const QByteArray& b) { return jpegWithIcc(b, icc); });
            if (encodeJpeg(bands, start.sink(), options) && start.finish()) return true;
            return fail(tr("Impossible d’encoder cette image JPEG."));
        }
        if (head.format.colors() == 1 && head.alpha) return img::encodeGrayAlphaPng(bands, sink) || fail(tr("Image trop grande."));
        QString why;
        return writePng(bands, sink, options.comment, why) || fail(why);
    }
    const bool webp = suffix == QLatin1String("webp");
    if (avif || jxl || jp2 || webp) { // par bandes jusqu'à la bibliothèque du format
        img::FlatBands bands = img::fileBands(doc, t);
        if (bands.head.width <= 0) return fail(tr("Image trop grande."));
        // L'AVIF est toujours RVB. Les gris passent en sGray et les couleurs sans profil en sRVB.
        // Un WebP aussi, dont le profil de gris se perdrait (PhotoCraft #5875).
        img::FlatImage turned; // vit autant que bands
        if ((avif && (bands.head.format.colors() == 1 || !options.embed)) || (webp && bands.head.format.colors() == 1 && !bands.head.icc.empty())) {
            turned = bands.whole();
            if (turned.px.empty()) return fail(tr("Image trop grande."));
            img::convertFlatToSrgb(turned);
            // La conversion retire le profil source. Les gris sont ensuite répétés sur les trois composantes.
            if (options.embed) turned.icc = img::IccProfile::builtin("srgb")->bytes();
            bands = img::bandsOf(turned);
        }
        if (!options.embed) bands.head.icc.clear();
        if (webp) {
            // Un WebP n'a pas d'autre champ que l'EXIF pour sa résolution (PhotoCraft #8775)
            const bool density = std::isfinite(doc.resolution) && doc.resolution > 0 && doc.resolution != 72;
            const std::vector<uint8_t> exif = !options.exif.isEmpty() ? bytesOf(options.exif) : density ? img::densityExif(doc.resolution) : std::vector<uint8_t>{};
            const QByteArray bytes = encodeWebp(bands, options.quality, QByteArray::fromStdString(img::documentXmp(doc)), exif);
            img::cancellationPoint(); // l'encodeur s'est arrêté
            return put(bytes) || fail(tr("Impossible d’encoder cette image WebP."));
        }
        // La bibliothèque ne dit rien de son calcul : la lecture des rangées n'en est qu'une part. libjxl les demande au fur et
        // à mesure de son calcul, sauf en 32 bits
        const double part = jxl && bands.head.format.sample != img::SampleType::F32 ? 0.95 : 0.5;
        bands.rows = [rows = std::move(bands.rows), h = bands.head.height, part](int y, int n, img::FlatImage& out) {
            img::cancellationPoint();
            const bool done = rows(y, n, out);
            img::progress(part * (y + n) / std::max(1, h));
            return done;
        };
        bands.head.exif.assign(options.exif.begin(), options.exif.end());
        bands.head.xmp = img::documentXmp(doc);
        std::string why;
        const std::vector<uint8_t> bytes = jp2 ? img::encodeJp2Bands(bands, options.jp2Quality, why) : jxl ? img::encodeJxlBands(bands, options.jxlQuality, why) : img::encodeAvifBands(bands, options.quality, why);
        img::cancellationPoint(); // la bibliothèque ne s'arrête pas en route
        return put(bytes) || fail(QString::fromStdString(why));
    }
    img::FlatImage flat = img::forFile(doc, t);
    if (flat.px.empty()) return fail(tr("Image trop grande."));
    if (!options.embed) flat.icc.clear();
    if (exr) return put(img::encodeExr(flat)) || fail(tr("Image trop grande."));
    if (hdr) return put(img::encodeHdr(flat)) || fail(tr("Image trop grande."));
    QImage image = imageOf(img::bandsOf(flat));
    if (image.isNull()) return fail(tr("Image trop grande."));
    if (ico) image = image.convertToFormat(QImage::Format_ARGB32);
    if (gif) {
        if (image.format() != QImage::Format_Indexed8) image = image.convertToFormat(QImage::Format_ARGB32).convertToFormat(QImage::Format_Indexed8, Qt::DiffuseDither);
        std::vector<img::Rgba8> palette;
        int clear = -1;
        for (const QRgb c : image.colorTable()) {
            if (clear < 0 && qAlpha(c) < 128) clear = static_cast<int>(palette.size());
            palette.push_back({static_cast<uint8_t>(qRed(c)), static_cast<uint8_t>(qGreen(c)), static_cast<uint8_t>(qBlue(c)), 255});
        }
        std::vector<uint8_t> indices;
        for (int y = 0; y < image.height(); ++y) indices.insert(indices.end(), image.constScanLine(y), image.constScanLine(y) + image.width());
        return put(img::encodeGif(image.width(), image.height(), indices, palette, clear));
    }
    if (!flat.icc.empty()) tag(image, img::IccProfile::parse(flat.icc));
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, suffix.toLatin1());
    if (!options.comment.isEmpty()) writer.setText(QStringLiteral("Copyright"), options.comment);
    const bool written = [&] {
        img::progress(0.2); // l'image aplatie
        const img::ProgressPart part(0.2, 1);
        return writer.write(image);
    }();
    img::cancellationPoint();
    if (!written) return fail(writer.errorString());
    if (suffix == QLatin1String("bmp")) clearBmpPadding(out);
    return put(out);
}

void ImageRows::add(const QImage& rows, int y)
{
    const QImage rgba = rows.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    for (int i = 0; i < rgba.height() && opaque_; ++i) {
        const uchar* line = rgba.constScanLine(i);
        for (int x = 0; x < rgba.width(); ++x)
            if (line[x * 4 + 3] != 255) {
                opaque_ = false;
                break;
            }
    }
    img::TileBuffer& to = doc_.layer(0).pixels;
    to.writeRect({0, y, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    // Les tuiles d'une seule couleur n'en font qu'une
    for (int tx = 0; tx * img::kTile < rgba.width(); ++tx)
        if (const auto it = to.tiles().find(img::tileKey(tx, y / img::kTile)); it != to.tiles().end()) to.setTile(tx, y / img::kTile, plain_.shared(it->second));
}

img::Document ImageRows::finish(const std::string& background, const std::string& layer)
{
    doc_.layer(0).name = opaque_ ? background : layer;
    doc_.layer(0).background = opaque_;
    return std::move(doc_);
}

QByteArray jpegImage(const QImage& image, const img::IccProfilePtr& profile, double dpi, const WriteOptions& options)
{
    const bool gray = image.format() == QImage::Format_Grayscale8;
    const QImage source = gray ? image : image.convertToFormat(QImage::Format_RGB888);
    const size_t n = gray ? 1 : 3;
    img::FlatImage flat;
    if (!flat.allocate(source.width(), source.height(), {gray ? img::ColorMode::Grayscale : img::ColorMode::Rgb, img::SampleType::U8})) return {};
    flat.dpi = dpi;
    for (int y = 0; y < source.height(); ++y) {
        const uchar* p = source.constScanLine(y);
        uint8_t* o = flat.at(static_cast<size_t>(y) * static_cast<size_t>(flat.width));
        for (int x = 0; x < source.width(); ++x, p += n, o += n + 1) {
            std::memcpy(o, p, n);
            o[n] = 255;
        }
    }
    std::vector<uint8_t> file;
    if (!encodeJpeg(img::bandsOf(flat), img::memorySink(file), options)) return {};
    return jpegWithIcc(arrayOf(file), profile ? arrayOf(profile->bytes()) : QByteArray());
}

QByteArray writeImage(const QImage& image, const img::IccProfilePtr& profile, const QString& suffix, const WriteOptions& options, QString& error)
{
    img::Document doc = Session::documentFromImage(image);
    if (image.dotsPerMeterX() != QImage(1, 1, QImage::Format_RGB32).dotsPerMeterX()) doc.resolution = std::round(image.dotsPerMeterX() * 0.0254 * 1000) / 1000;
    if (profile && profile->space() == img::IccSpace::Rgb) doc.color.setProfile(profile);
    if (profile && profile->space() == img::IccSpace::Gray) { // nombres de gris : le fichier reste en gris
        doc.color.format.mode = img::ColorMode::Grayscale;
        doc.color.setProfile(profile);
        img::settle(doc, nullptr);
    }
    auto flat = options;
    flat.tiffLayers = false;
    return write(doc, suffix, flat, error);
}

ThumbnailSum::ThumbnailSum(int width, int height, int maxSide) : w_(width), h_(height)
{
    if (w_ <= 0 || h_ <= 0 || maxSide <= 0) return;
    scale_ = std::min(1.0, static_cast<double>(maxSide) / std::max(w_, h_));
    tw_ = std::max(1, static_cast<int>(std::lround(w_ * scale_))), th_ = std::max(1, static_cast<int>(std::lround(h_ * scale_)));
    acc_.assign(static_cast<size_t>(tw_) * static_cast<size_t>(th_) * 4, 0.0);
    count_.assign(static_cast<size_t>(tw_) * static_cast<size_t>(th_), 0);
}

void ThumbnailSum::add(const uint8_t* px, int y0, int rows)
{
    if (!tw_ || rows <= 0) return;
    const auto w = static_cast<size_t>(w_), tw = static_cast<size_t>(tw_);
    const int ty0 = std::min(th_ - 1, static_cast<int>(y0 * scale_)), ty1 = std::min(th_ - 1, static_cast<int>((y0 + rows - 1) * scale_));
    const size_t first = static_cast<size_t>(ty0) * tw, cells = static_cast<size_t>(ty1 - ty0 + 1) * tw;
    std::vector<double> a(cells * 4, 0.0);
    std::vector<int> n(cells, 0);
    for (int y = 0; y < rows; ++y) {
        const int ty = std::min(th_ - 1, static_cast<int>((y0 + y) * scale_));
        const uint8_t* src = px + static_cast<size_t>(y) * w * 4;
        for (int x = 0; x < w_; ++x) {
            const int tx = std::min(tw_ - 1, static_cast<int>(x * scale_));
            const size_t o = static_cast<size_t>(ty) * tw + static_cast<size_t>(tx) - first;
            for (size_t c = 0; c < 4; ++c) a[o * 4 + c] += src[static_cast<size_t>(x) * 4 + c];
            ++n[o];
        }
    }
    const std::lock_guard g(lock_);
    for (size_t o = 0; o < cells; ++o) {
        for (size_t c = 0; c < 4; ++c) acc_[(first + o) * 4 + c] += a[o * 4 + c];
        count_[first + o] += n[o];
    }
    rows_ += rows;
}

QImage ThumbnailSum::image() const
{
    if (!tw_) return {};
    QImage out(tw_, th_, QImage::Format_RGBA8888_Premultiplied);
    if (out.isNull()) return {};
    for (int y = 0; y < th_; ++y) {
        uchar* line = out.scanLine(y);
        for (int x = 0; x < tw_; ++x) {
            const size_t o = static_cast<size_t>(y) * static_cast<size_t>(tw_) + static_cast<size_t>(x);
            const int n = std::max(count_[o], 1);
            for (size_t c = 0; c < 4; ++c) line[static_cast<size_t>(x) * 4 + c] = static_cast<uchar>(std::lround(acc_[o * 4 + c] / n));
        }
    }
    return out;
}

QImage thumbnail(const img::Document& doc, int maxSide)
{
    const int w = doc.width(), h = doc.height();
    if (w <= 0 || h <= 0 || maxSide <= 0) return {};
    ThumbnailSum sum(w, h, maxSide);
    // Limiter la mémoire de chaque fil sur les documents très larges.
    const int band = std::clamp(262144 / w, 1, 64);
    img::parallelFor(static_cast<size_t>((h + band - 1) / band), [&](size_t k) {
        const int y0 = static_cast<int>(k) * band, bh = std::min(band, h - y0);
        std::vector<uint8_t> row(static_cast<size_t>(w) * static_cast<size_t>(bh) * 4);
        doc.composite({0, y0, w, bh}, row.data(), w * 4);
        sum.add(row.data(), y0, bh);
    });
    return sum.image();
}

QImage filePreview(const img::Document& doc, int maxSide)
{
    QImage out = thumbnail(doc, maxSide);
    convertToSrgb(out, shownProfile(doc));
    return out;
}

std::vector<img::RgbaF> rgbaFloats(const QImage& image)
{
    const QImage im = image.convertToFormat(QImage::Format_RGBA8888);
    std::vector<img::RgbaF> px(static_cast<size_t>(im.width()) * static_cast<size_t>(im.height()));
    for (int y = 0; y < im.height(); ++y) {
        const uchar* s = im.constScanLine(y);
        for (int x = 0; x < im.width(); ++x)
            px[static_cast<size_t>(y) * static_cast<size_t>(im.width()) + static_cast<size_t>(x)] = {s[x * 4] / 255.f, s[x * 4 + 1] / 255.f, s[x * 4 + 2] / 255.f,
                                                                                                        s[x * 4 + 3] / 255.f};
    }
    return px;
}

img::IccProfilePtr exrProfile()
{
    return img::IccProfile::builtin(QSettings().value(QStringLiteral("prefs/exrAcesCg")).toBool() ? "aces-cg" : "linear-srgb");
}

img::IccProfilePtr shownProfile(const img::Document& doc)
{
    using img::ColorMode;
    const ColorMode m = doc.color.format.mode;
    // CMJN, Lab et bichromie sont montrés en sRVB ; le 32 bits linéaire est déjà encodé comme lui
    if (m == ColorMode::Cmyk || m == ColorMode::Lab || m == ColorMode::Duotone || linearLight(doc.color.format)) return nullptr;
    if (!doc.color.profile) return nullptr;
    const img::IccSpace space = doc.color.profile->space();
    return space == (img::colorChannels(m) == 1 ? img::IccSpace::Gray : img::IccSpace::Rgb) ? doc.color.profile : nullptr;
}

void convertToSrgb(QImage& image, const img::IccProfilePtr& profile)
{
    const img::IccProfilePtr srgb = img::IccProfile::builtin("srgb");
    if (!profile || profile->hash() == srgb->hash()) return;
    const bool gray = profile->space() == img::IccSpace::Gray;
    const img::ColorTransformPtr t = gray ? img::ColorTransform::make(profile, srgb, img::RenderingIntent::RelativeColorimetric, false) : img::ColorTransform::make(profile, srgb, img::RenderingIntent::Perceptual, true);
    if (!t) return;
    const bool alpha = image.hasAlphaChannel();
    image = image.convertToFormat(QImage::Format_RGBA8888);
    uint32_t last = 0;
    uint8_t value[3] = {};
    bool have = false;
    for (int y = 0; y < image.height(); ++y)
        for (uchar *p = image.scanLine(y), *end = p + image.width() * 4; p < end; p += 4) {
            uint32_t v = 0;
            std::memcpy(&v, p, 3);
            if (!have || v != last) {
                const float in[4] = {p[0] / 255.f, p[1] / 255.f, p[2] / 255.f, 0};
                float out[4] = {};
                t->fast(in, out);
                for (int c = 0; c < 3; ++c) value[c] = static_cast<uint8_t>(std::clamp(out[c], 0.f, 1.f) * 255.f + 0.5f);
                last = v;
                have = true;
            }
            std::memcpy(p, value, 3);
        }
    if (!alpha) image.reinterpretAsFormat(QImage::Format_RGBX8888);
}

void tag(QImage& image, const img::IccProfilePtr& profile)
{
    if (!profile) return;
    const QColorSpace space = QColorSpace::fromIccProfile(arrayOf(profile->bytes()));
    image.setColorSpace(space);
}

} // namespace imageio
