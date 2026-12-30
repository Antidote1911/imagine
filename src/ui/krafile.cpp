#include "krafile.h"

#include "imageio.h"

#include "orafile.h"
#include "psdfiles.h"

#include "core/imagefile.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "core/zip.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <set>

namespace krafile {

namespace {

using img::BlendMode;

QString tr(const char* text) { return QCoreApplication::translate("Krita", text); }

constexpr const char* kMimetype = "application/x-krita";
constexpr int kMaxSide = 300000;
constexpr int kMaxNodes = 8192;
constexpr size_t kMaxMaindoc = size_t(32) << 20;
constexpr size_t kMaxIcc = size_t(16) << 20;
constexpr int kMaxDepth = 64;

std::vector<uint8_t> bytesOf(const QByteArray& b) { return {b.begin(), b.end()}; }

// Disposition des pixels d'un fichier de tuiles, d'après l'espace de couleurs de Krita (échantillons droits)
enum class Space { Rgba8, Rgba16, Gray8, Gray16, Alpha8 };

bool spaceFromName(const QString& name, Space& s)
{
    if (name == QLatin1String("RGBA")) s = Space::Rgba8;
    else if (name == QLatin1String("RGBA16")) s = Space::Rgba16;
    else if (name == QLatin1String("GRAYA")) s = Space::Gray8;
    else if (name == QLatin1String("GRAYAU16")) s = Space::Gray16;
    else return false;
    return true;
}

size_t pixelSize(Space s)
{
    switch (s) {
    case Space::Rgba8: return 4;
    case Space::Rgba16: return 8;
    case Space::Gray8: return 2;
    case Space::Gray16: return 4;
    case Space::Alpha8: return 1;
    }
    return 1;
}

// Un pixel de Krita en RVBA droit (0..1) : le RVB est rangé en B, V, R, A ; les mots de 16 bits en petit-boutiste
void rgba(Space s, const uint8_t* px, float* o)
{
    const auto b = [&](int i) { return px[i] / 255.f; };
    const auto w = [&](int i) { return static_cast<float>(px[i] | px[i + 1] << 8) / 65535.f; };
    switch (s) {
    case Space::Rgba8: o[0] = b(2), o[1] = b(1), o[2] = b(0), o[3] = b(3); break;
    case Space::Rgba16: o[0] = w(4), o[1] = w(2), o[2] = w(0), o[3] = w(6); break;
    case Space::Gray8: o[0] = o[1] = o[2] = b(0), o[3] = b(1); break;
    case Space::Gray16: o[0] = o[1] = o[2] = w(0), o[3] = w(2); break;
    case Space::Alpha8: o[0] = o[1] = o[2] = b(0), o[3] = 1; break;
    }
}

// Un fichier de tuiles (VERSION 2) : en-tête texte, puis par tuile une ligne « x,y,LZF,<octets> » et ces octets
struct TileFile {
    int width = 0, height = 0;
    size_t pixelSize = 0;
    struct Tile {
        int x, y;
        const uint8_t* data;
        size_t size;
    };
    std::vector<Tile> tiles;
};

bool line(const std::vector<uint8_t>& b, size_t& pos, std::string& out)
{
    const size_t end = std::min(b.size(), pos + 256);
    for (size_t i = pos; i < end; ++i)
        if (b[i] == '\n') {
            out.assign(reinterpret_cast<const char*>(&b[pos]), i - pos);
            pos = i + 1;
            return true;
        }
    return false;
}

bool parseTiles(const std::vector<uint8_t>& b, TileFile& f, QString& error)
{
    size_t pos = 0;
    std::string l;
    if (!line(b, pos, l)) {
        error = tr("en-tête de fichier de tuiles abîmé");
        return false;
    }
    if (QString::fromStdString(l).trimmed() != QLatin1String("VERSION 2")) {
        error = tr("fichier de tuiles Krita « %1 » (seule la VERSION 2, Krita 2.0 et après, est lue)").arg(QString::fromStdString(l).trimmed());
        return false;
    }
    const auto value = [&](const char* key, long max, long& v) {
        if (!line(b, pos, l) || l.rfind(key, 0) != 0) {
            error = tr("fichier de tuiles : %1 attendu").arg(QLatin1String(key));
            return false;
        }
        bool ok = false;
        v = QString::fromStdString(l.substr(std::strlen(key))).trimmed().toLong(&ok);
        if (!ok || v < 1 || v > max) {
            error = tr("fichier de tuiles : %1 invalide").arg(QLatin1String(key));
            return false;
        }
        return true;
    };
    long w = 0, h = 0, ps = 0, count = 0;
    if (!value("TILEWIDTH", 1024, w) || !value("TILEHEIGHT", 1024, h) || !value("PIXELSIZE", 64, ps)) return false;
    if (!line(b, pos, l) || l.rfind("DATA", 0) != 0) {
        error = tr("fichier de tuiles : ligne DATA invalide");
        return false;
    }
    bool ok = false;
    count = QString::fromStdString(l.substr(4)).trimmed().toLong(&ok);
    if (!ok || count < 0 || static_cast<size_t>(count) > b.size() / 8 + 1) {
        error = tr("fichier de tuiles : nombre de tuiles invalide");
        return false;
    }
    f.width = static_cast<int>(w);
    f.height = static_cast<int>(h);
    f.pixelSize = static_cast<size_t>(ps);
    for (long k = 0; k < count; ++k) {
        if (!line(b, pos, l)) {
            error = tr("fichier de tuiles tronqué");
            return false;
        }
        const QStringList parts = QString::fromStdString(l).split(QLatin1Char(','));
        bool okx = false, oky = false, okn = false;
        const int x = parts.value(0).trimmed().toInt(&okx), y = parts.value(1).trimmed().toInt(&oky);
        const qulonglong n = parts.value(3).trimmed().toULongLong(&okn);
        if (parts.size() != 4 || !okx || !oky || !okn || parts[2].trimmed() != QLatin1String("LZF") || std::abs(static_cast<long>(x)) > 4L * kMaxSide ||
            std::abs(static_cast<long>(y)) > 4L * kMaxSide) {
            error = tr("fichier de tuiles : en-tête de tuile abîmé");
            return false;
        }
        if (n > b.size() - pos) {
            error = tr("données de tuile tronquées");
            return false;
        }
        f.tiles.push_back({x, y, b.data() + pos, static_cast<size_t>(n)});
        pos += static_cast<size_t>(n);
    }
    return true;
}

// Une tuile en pixels entrelacés : LZF (octets par plans : l'octet k du pixel i en k × n + i) ou brute
bool decodeTile(const TileFile& f, const TileFile::Tile& t, std::vector<uint8_t>& out, std::vector<uint8_t>& planar)
{
    const size_t n = static_cast<size_t>(f.width) * static_cast<size_t>(f.height), expected = n * f.pixelSize;
    if (t.size < 1) return false;
    if (t.data[0] == 1) {
        if (!lzfDecompress(t.data + 1, t.size - 1, expected, planar)) return false;
        out.resize(expected);
        for (size_t k = 0; k < f.pixelSize; ++k)
            for (size_t i = 0; i < n; ++i) out[i * f.pixelSize + k] = planar[k * n + i];
        return true;
    }
    if (t.data[0] == 0 && t.size - 1 == expected) {
        out.assign(t.data + 1, t.data + t.size);
        return true;
    }
    return false;
}

struct Node {
    QString type, name, op, colorspace, filename, channelFlags, keyframes;
    bool visible = true, locked = false, inheritAlpha = false, passthrough = false, collapsed = false;
    double opacity = 255;
    int x = 0, y = 0;
    std::vector<Node> layers, masks; // le calque du haut d'abord
};

struct Reader {
    explicit Reader(const img::ZipReader& z) : zip(z) {}
    const img::ZipReader& zip;
    QString imageName;
    img::Document* doc = nullptr;
    orafile::Warnings warnings;
    int nodes = 0;
    uint64_t most = psdfiles::readBudget(), budget = most; // les pixels de tous les calques, d'après la mémoire libre
    QString error;

    std::optional<std::vector<uint8_t>> entry(const QString& name, size_t max)
    {
        std::string why;
        auto out = zip.read(name.toStdString(), max, &why);
        if (!out && !why.empty()) error = QString::fromStdString(why);
        return out;
    }

    bool spend(uint64_t bytes)
    {
        if (bytes > budget) {
            error = tr("les calques décodés dépassent les %1 qu'Imagine peut prendre en ce moment sur cet ordinateur").arg(QLocale().formattedDataSize(static_cast<qint64>(most)));
            return false;
        }
        budget -= bytes;
        return true;
    }

    // Pose un fichier de tuiles dans write(rect, rgba droit), qui en garde each octets par pixel ; faux si une erreur est notée ; rien si le fichier manque
    template<typename Write>
    bool tiles(const QString& file, Space space, int dx, int dy, size_t each, bool& found, Write write)
    {
        found = false;
        const auto bytes = entry(imageName + QStringLiteral("/layers/") + file, static_cast<size_t>(most));
        if (!bytes) return error.isEmpty();
        found = true;
        TileFile f;
        if (!parseTiles(*bytes, f, error)) return false;
        if (f.pixelSize != pixelSize(space)) {
            error = tr("%1 : taille de pixel %2 qui ne correspond pas à son espace de couleurs").arg(file).arg(f.pixelSize);
            return false;
        }
        // La mémoire des pixels décodés et des tuiles du document qu'ils occupent
        std::set<std::pair<int, int>> backing;
        for (const TileFile::Tile& t : f.tiles)
            for (int ty = img::floorDiv(t.y + dy, img::kTile); ty <= img::floorDiv(t.y + dy + f.height - 1, img::kTile); ++ty)
                for (int tx = img::floorDiv(t.x + dx, img::kTile); tx <= img::floorDiv(t.x + dx + f.width - 1, img::kTile); ++tx) backing.insert({tx, ty});
        if (!spend(std::max(f.tiles.size() * static_cast<uint64_t>(f.width) * static_cast<uint64_t>(f.height), backing.size() * static_cast<uint64_t>(img::kTile) * img::kTile) * each)) return false;
        std::vector<uint8_t> px, planar;
        std::vector<float> out(static_cast<size_t>(f.width) * static_cast<size_t>(f.height) * 4);
        for (const TileFile::Tile& t : f.tiles) {
            img::cancellationPoint();
            if (!decodeTile(f, t, px, planar)) {
                error = tr("%1 : tuile abîmée").arg(file);
                return false;
            }
            for (size_t i = 0; i < out.size() / 4; ++i) rgba(space, px.data() + i * f.pixelSize, &out[i * 4]);
            write(img::Rect{t.x + dx, t.y + dy, f.width, f.height}, out.data());
        }
        return true;
    }

    // Le pixel par défaut (<fichier>.defaultpixel) : ce que montre le calque hors de ses tuiles
    std::optional<std::array<float, 4>> defaultPixel(const QString& file, Space space)
    {
        const auto bytes = entry(imageName + QStringLiteral("/layers/") + file + QStringLiteral(".defaultpixel"), pixelSize(space));
        if (!bytes || bytes->size() != pixelSize(space)) return std::nullopt;
        std::array<float, 4> c;
        rgba(space, bytes->data(), c.data());
        return c;
    }

    void props(const Node& n, img::Layer& l)
    {
        l.name = (n.name.isEmpty() ? tr("Calque %1").arg(nodes) : n.name).toStdString();
        const QString name = QString::fromStdString(l.name);
        l.visible = n.visible;
        l.opacity = static_cast<uint8_t>(std::lround(std::clamp(n.opacity / 255.0, 0.0, 1.0) * 255));
        if (n.locked) l.locks |= img::LockAll;
        const QString op = n.op.isEmpty() ? QStringLiteral("normal") : n.op;
        bool approx = false;
        if (orafile::kritaBlend(op, l.blend, approx)) {
            if (approx) warnings.note(tr("le mode %1 de Krita est rendu de façon approchée").arg(op));
        } else {
            l.blend = BlendMode::Normal;
            warnings.layer(name, tr("le mode %1 de Krita n'est pas pris en charge ; le calque s'ouvre en mode Normal").arg(op));
        }
        if (n.channelFlags.contains(QLatin1Char('0'))) warnings.layer(name, tr("les verrous de couches (fusion par couche de Krita) sont ignorés"));
        if (n.inheritAlpha) warnings.layer(name, tr("Hériter de l'alpha n'est pas pris en charge ; ces calques se fondent normalement"));
        if (!n.keyframes.isEmpty()) warnings.layer(name, tr("les calques animés s'ouvrent avec l'image que Krita a enregistrée dans le calque"));
    }

    bool masks(const Node& n, img::Layer& l, int dx, int dy)
    {
        const QString name = QString::fromStdString(l.name);
        for (const Node& m : n.masks) {
            if (m.type == QLatin1String("selectionmask")) continue;
            if (m.type != QLatin1String("transparencymask")) {
                const QString what = m.type == QLatin1String("filtermask")      ? tr("les masques de filtre")
                                     : m.type == QLatin1String("transformmask") ? tr("les masques de transformation")
                                     : m.type == QLatin1String("colorizemask")  ? tr("les masques de colorisation")
                                                                                : tr("les masques inconnus");
                warnings.layer(name, tr("%1 ne sont pas pris en charge et ont été laissés de côté").arg(what));
                continue;
            }
            if (l.mask) {
                warnings.layer(name, tr("seul le premier masque de transparence d'un calque est gardé"));
                continue;
            }
            if (m.filename.isEmpty()) continue;
            img::LayerMask mask(0);
            mask.enabled = m.visible;
            const img::SampleType depth = doc->color.format.sample;
            bool found = false;
            std::vector<float> gray;
            if (!tiles(m.filename + QStringLiteral(".pixelselection"), Space::Alpha8, dx + m.x, dy + m.y, img::sampleBytes(depth), found, [&](img::Rect r, const float* px) {
                    gray.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
                    for (size_t i = 0; i < gray.size(); ++i) gray[i] = px[i * 4];
                    img::writeCoverage(mask.pixels, depth, r, gray.data());
                }))
                return false;
            if (found) l.mask = std::move(mask);
            else warnings.layer(name, tr("les pixels d'un masque de transparence manquent dans le fichier"));
        }
        return true;
    }

    // Les calques de nodes (le haut d'abord) ajoutés à out du bas vers le haut, un groupe après ses enfants
    bool layers(const std::vector<Node>& list, int depth, int dx, int dy, std::vector<img::Layer>& out)
    {
        if (depth > kMaxDepth) {
            error = tr("groupes trop imbriqués");
            return false;
        }
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            const Node& n = *it;
            if (++nodes > kMaxNodes) {
                error = tr("plus de %1 calques").arg(kMaxNodes);
                return false;
            }
            const int x = dx + n.x, y = dy + n.y;
            img::Layer l;
            l.depth = depth;
            if (n.type == QLatin1String("paintlayer")) {
                props(n, l);
                const QString name = QString::fromStdString(l.name);
                Space space;
                if (!spaceFromName(n.colorspace, space)) {
                    warnings.layer(name, tr("les calques dans l'espace de couleurs %1 de Krita ne sont pas pris en charge et ont été laissés de côté")
                                             .arg(n.colorspace.isEmpty() ? QStringLiteral("?") : n.colorspace));
                    continue;
                }
                if (n.filename.isEmpty()) {
                    warnings.layer(name, tr("le calque ne nomme pas de fichier de pixels ; il s'ouvre vide"));
                } else {
                    const size_t each = 4 * img::sampleBytes(doc->color.format.sample);
                    const img::DocumentColor* c = doc->color.format.plainRgb8() ? nullptr : &doc->color;
                    if (const auto d = defaultPixel(n.filename, space); d && std::any_of(d->begin(), d->end(), [](float v) { return v != 0; })) {
                        const img::Rect all = doc->bounds();
                        if (!spend(static_cast<uint64_t>(all.w) * static_cast<uint64_t>(all.h) * each)) return false;
                        std::vector<float> fill(static_cast<size_t>(all.w) * static_cast<size_t>(std::min(all.h, img::kTile)) * 4);
                        for (size_t i = 0; i < fill.size(); i += 4) std::copy(d->begin(), d->end(), fill.begin() + static_cast<std::ptrdiff_t>(i));
                        for (int top = 0; top < all.h; top += img::kTile) {
                            img::cancellationPoint();
                            img::writeRgba(l.pixels, c, {0, top, all.w, std::min(img::kTile, all.h - top)}, fill.data());
                        }
                    }
                    bool found = false;
                    if (!tiles(n.filename, space, x, y, each, found, [&](img::Rect r, const float* px) { img::writeRgba(l.pixels, c, r, px); })) return false;
                    if (!found) warnings.layer(name, tr("les pixels du calque manquent dans le fichier ; il s'ouvre vide"));
                }
                if (!masks(n, l, x, y)) return false;
                out.push_back(std::move(l));
            } else if (n.type == QLatin1String("grouplayer")) {
                l.group = true;
                props(n, l);
                if (n.passthrough) {
                    if (l.blend != BlendMode::Normal) warnings.layer(QString::fromStdString(l.name), tr("le mode d'un groupe en passe-transmission est ignoré, comme dans Krita"));
                    l.blend = BlendMode::PassThrough;
                }
                l.expanded = !n.collapsed;
                // Le décalage d'un groupe ne s'applique pas à ses enfants : Krita déplace leurs pixels
                if (!layers(n.layers, depth + 1, dx, dy, out)) return false;
                if (!masks(n, l, x, y)) return false;
                out.push_back(std::move(l));
            } else {
                const QString name = n.name.isEmpty() ? n.type : n.name;
                const QString what = n.type == QLatin1String("shapelayer")        ? tr("les calques vectoriels")
                                     : n.type == QLatin1String("adjustmentlayer") ? tr("les calques de filtre")
                                     : n.type == QLatin1String("generatorlayer")  ? tr("les calques de remplissage")
                                     : n.type == QLatin1String("filelayer")       ? tr("les calques de fichier")
                                     : n.type == QLatin1String("clonelayer")      ? tr("les calques clones")
                                                                                  : tr("les calques de type inconnu");
                warnings.layer(name, tr("%1 de Krita ne sont pas encore pris en charge et ont été laissés de côté").arg(what));
            }
        }
        return true;
    }
};

bool truthy(const QXmlStreamAttributes& a, const char* name)
{
    const QStringView v = a.value(QLatin1String(name)).trimmed();
    return v == QLatin1String("1") || v == QLatin1String("true");
}

bool readNode(QXmlStreamReader& x, Node& n, bool mask, int depth, int& count, QString& error);

// Les <layer> d'un élément <layers>, ou les <mask> d'un élément <masks>
bool readList(QXmlStreamReader& x, std::vector<Node>& out, bool mask, int depth, int& count, QString& error)
{
    if (depth > kMaxDepth) { // chaque niveau prend de la pile (PhotoCraft #9419)
        error = tr("groupes trop imbriqués");
        return false;
    }
    while (x.readNextStartElement()) {
        if (x.name() == QLatin1String(mask ? "mask" : "layer")) {
            if (!mask && ++count > kMaxNodes) {
                error = tr("plus de %1 calques").arg(kMaxNodes);
                return false;
            }
            Node n;
            if (!readNode(x, n, mask, depth, count, error)) return false;
            out.push_back(std::move(n));
        } else {
            x.skipCurrentElement();
        }
    }
    return !x.hasError();
}

bool readNode(QXmlStreamReader& x, Node& n, bool mask, int depth, int& count, QString& error)
{
    const QXmlStreamAttributes a = x.attributes();
    const auto text = [&](const char* name) { return a.value(QLatin1String(name)).trimmed().toString(); };
    n.type = text("nodetype");
    n.name = a.value(QLatin1String("name")).toString().trimmed();
    n.visible = a.value(QLatin1String("visible")).trimmed() != QLatin1String("0");
    n.locked = truthy(a, "locked");
    n.op = text("compositeop");
    n.channelFlags = text("channelflags");
    n.inheritAlpha = truthy(a, "inheritalpha");
    n.keyframes = text("keyframes");
    n.colorspace = text("colorspacename");
    n.filename = text("filename");
    n.passthrough = truthy(a, "passthrough");
    n.collapsed = truthy(a, "collapsed");
    // Seuls les nœuds dont les pixels sont lus demandent des nombres justes
    const bool read = n.type == QLatin1String("paintlayer") || n.type == QLatin1String("grouplayer") || n.type == QLatin1String("transparencymask");
    const auto number = [&](const char* name, double fallback, double& v) {
        const QString s = text(name);
        if (s.isEmpty()) {
            v = fallback;
            return true;
        }
        bool ok = false;
        v = s.toDouble(&ok);
        if (ok && std::isfinite(v)) return true;
        v = fallback;
        if (!read) return true;
        error = tr("attribut %1 invalide « %2 »").arg(QLatin1String(name), s);
        return false;
    };
    double ox = 0, oy = 0;
    if (!number("opacity", 255, n.opacity) || !number("x", 0, ox) || !number("y", 0, oy)) return false;
    if (std::abs(ox) > 4.0 * kMaxSide || std::abs(oy) > 4.0 * kMaxSide) {
        if (read) {
            error = tr("décalage hors limites");
            return false;
        }
        ox = oy = 0;
    }
    n.x = static_cast<int>(std::lround(ox));
    n.y = static_cast<int>(std::lround(oy));
    while (x.readNextStartElement()) {
        if (!mask && x.name() == QLatin1String("layers")) {
            if (!readList(x, n.layers, false, depth + 1, count, error)) return false;
        } else if (!mask && x.name() == QLatin1String("masks")) {
            if (!readList(x, n.masks, true, depth, count, error)) return false;
        } else {
            x.skipCurrentElement();
        }
    }
    return !x.hasError();
}

// L'image fusionnée de Krita, seule, quand les calques ne peuvent pas être lus
bool preview(const img::ZipReader& zip, img::Document& doc, const QString& why, QString& error, QStringList* warnings)
{
    std::string err;
    const auto png = zip.read("mergedimage.png", static_cast<size_t>(psdfiles::readBudget()), &err);
    if (!png) {
        error = tr("document Krita invalide : %1, et l'image fusionnée manque").arg(why);
        return false;
    }
    const QByteArray bytes(reinterpret_cast<const char*>(png->data()), static_cast<qsizetype>(png->size()));
    QImage image;
    if (QBuffer buffer(const_cast<QByteArray*>(&bytes)); imageio::svgTrap(bytes).isEmpty() && !imageio::svgRefused(bytes) && buffer.open(QIODevice::ReadOnly)) {
        QString drawing;
        image = QImageReader::imageFormat(&buffer).startsWith("svg") ? imageio::svgImage(bytes, drawing) : QImage::fromData(bytes);
    }
    if (image.isNull()) {
        error = tr("document Krita invalide : %1, et l'image fusionnée est illisible").arg(why);
        return false;
    }
    const bool sixteen = image.depth() == 64 || image.format() == QImage::Format_Grayscale16;
    image = image.convertToFormat(sixteen ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
    img::FlatImage flat;
    if (!flat.allocate(image.width(), image.height(), {img::ColorMode::Rgb, sixteen ? img::SampleType::U16 : img::SampleType::U8})) {
        error = tr("image fusionnée trop grande");
        return false;
    }
    flat.alpha = image.hasAlphaChannel();
    for (int y = 0; y < image.height(); ++y) {
        const uchar* s = image.constScanLine(y);
        const auto row = static_cast<size_t>(y) * static_cast<size_t>(image.width());
        if (sixteen) std::memcpy(flat.at(row), s, static_cast<size_t>(image.width()) * 8);
        else std::memcpy(flat.at(row), s, static_cast<size_t>(image.width()) * 4);
    }
    doc = img::documentFromFlat(flat, tr("Arrière-plan").toStdString(), tr("Calque 0").toStdString());
    if (warnings) *warnings = {tr("%1 ; le fichier s'ouvre comme l'image fusionnée de Krita, sans ses calques").arg(why)};
    return true;
}

} // namespace

bool lzfDecompress(const uint8_t* src, size_t n, size_t expected, std::vector<uint8_t>& out)
{
    out.clear();
    out.reserve(expected);
    size_t ip = 0;
    while (ip < n) {
        const size_t ctrl = src[ip++];
        if (ctrl < 32) {
            const size_t len = ctrl + 1;
            if (ip + len > n || out.size() + len > expected) return false;
            out.insert(out.end(), src + ip, src + ip + len);
            ip += len;
        } else {
            size_t len = ctrl >> 5;
            if (len == 7) {
                if (ip >= n) return false;
                len += src[ip++];
            }
            len += 2;
            if (ip >= n) return false;
            const size_t back = ((ctrl & 0x1f) << 8) + src[ip++] + 1;
            if (back > out.size() || out.size() + len > expected) return false;
            const size_t start = out.size() - back;
            for (size_t i = start; i < start + len; ++i) out.push_back(out[i]); // les renvois peuvent chevaucher ce qu'ils produisent
        }
    }
    return out.size() == expected;
}

bool isSuffix(const QString& suffix) { return suffix == QLatin1String("kra") || suffix == QLatin1String("krz"); }

bool matches(const QByteArray& head)
{
    const auto m = img::zipMimetype(bytesOf(head.first(std::min<qsizetype>(head.size(), 512))));
    return m && QString::fromStdString(*m).trimmed() == QLatin1String(kMimetype);
}

bool decode(const QByteArray& bytes, img::Document& doc, QString& error, QStringList* warningsOut)
{
    const std::vector<uint8_t> data = bytesOf(bytes);
    const auto fail = [&](const QString& why) {
        error = tr("document Krita invalide : %1").arg(why);
        return false;
    };
    std::string why;
    const auto zip = img::ZipReader::open(data, &why);
    if (!zip) return fail(QString::fromStdString(why));
    const auto mime = zip->read("mimetype", 256, &why);
    if (!mime) return fail(tr("l'archive n'a pas d'entrée mimetype"));
    if (QString::fromLatin1(reinterpret_cast<const char*>(mime->data()), static_cast<qsizetype>(mime->size())).trimmed() != QLatin1String(kMimetype))
        return fail(tr("le mimetype de l'archive n'est pas application/x-krita"));
    const auto maindoc = zip->read("maindoc.xml", kMaxMaindoc, &why);
    if (!maindoc) return fail(why.empty() ? tr("l'archive n'a pas de maindoc.xml") : QString::fromStdString(why));
    const QByteArray xml(reinterpret_cast<const char*>(maindoc->data()), static_cast<qsizetype>(maindoc->size()));
    if (xml.contains("<!DOCTYPE") && xml.mid(xml.indexOf("<!DOCTYPE"), 512).contains('[')) return fail(tr("maindoc.xml : un type de document avec un sous-ensemble DTD interne n'est pas accepté"));
    QXmlStreamReader x(xml);
    if (!x.readNextStartElement()) return fail(tr("maindoc.xml : %1").arg(x.errorString()));
    // L'élément IMAGE, sous la racine DOC
    bool found = false;
    while (!found && x.readNextStartElement()) {
        if (x.name() == QLatin1String("IMAGE")) found = true;
        else x.skipCurrentElement();
    }
    if (!found) return fail(tr("maindoc.xml n'a pas d'élément IMAGE"));
    const QXmlStreamAttributes a = x.attributes();
    const auto side = [&](const char* name, int& v) {
        bool ok = false;
        const double d = a.value(QLatin1String(name)).trimmed().toDouble(&ok);
        if (!ok || d < 1 || d > kMaxSide || d != std::floor(d)) return false;
        v = static_cast<int>(d);
        return true;
    };
    int w = 0, h = 0;
    if (!side("width", w) || !side("height", h)) return fail(tr("la taille de l'image doit être un nombre entier de pixels de 1 à %1").arg(kMaxSide));
    const QString imageName = a.value(QLatin1String("name")).trimmed().toString();
    const QString colorspace = a.value(QLatin1String("colorspacename")).trimmed().toString();
    const auto res = [&](const char* name) {
        bool ok = false;
        const double v = a.value(QLatin1String(name)).trimmed().toDouble(&ok);
        return ok && std::isfinite(v) ? v : 72.0;
    };
    const double xres = res("x-res"), yres = res("y-res");
    std::vector<Node> top;
    bool assistants = false, references = false;
    int count = 0;
    QString err;
    while (x.readNextStartElement()) {
        if (x.name() == QLatin1String("layers")) {
            if (!readList(x, top, false, 0, count, err)) return fail(err.isEmpty() ? x.errorString() : err);
        } else {
            assistants = assistants || x.name() == QLatin1String("assistants");
            references = references || x.name() == QLatin1String("ReferenceImages");
            x.skipCurrentElement();
        }
    }
    if (x.hasError()) return fail(tr("maindoc.xml : %1").arg(x.errorString()));

    Space space;
    if (!spaceFromName(colorspace, space)) return preview(*zip, doc, tr("l'espace de couleurs %1 de Krita n'est pas encore pris en charge").arg(colorspace), error, warningsOut);
    img::Document out(w, h);
    const bool gray = space == Space::Gray8 || space == Space::Gray16;
    const bool sixteen = space == Space::Rgba16 || space == Space::Gray16;
    out.color.format = {gray ? img::ColorMode::Grayscale : img::ColorMode::Rgb, sixteen ? img::SampleType::U16 : img::SampleType::U8};
    Reader reader(*zip);
    reader.imageName = imageName;
    reader.doc = &out;
    if (const auto icc = reader.entry(imageName + QStringLiteral("/annotations/icc"), kMaxIcc); icc && !icc->empty())
        if (const img::IccProfilePtr p = img::IccProfile::parse(*icc); p && p->space() == (gray ? img::IccSpace::Gray : img::IccSpace::Rgb)) out.color.setProfile(p);
    std::vector<img::Layer> layers;
    if (!reader.layers(top, 0, 0, 0, layers)) return fail(reader.error);
    if (xres > 0 && xres < 1e6) {
        out.resolution = xres;
        if (std::abs(xres - yres) > 0.5) reader.warnings.note(tr("les résolutions horizontale et verticale diffèrent ; la résolution horizontale est gardée"));
    }
    if (layers.empty()) {
        reader.warnings.note(tr("aucun calque du document Krita n'a pu être importé"));
        out.addLayer(tr("Calque 1").toStdString());
    } else {
        const int active = static_cast<int>(layers.size()) - 1;
        out.restore(std::move(layers), active);
        out.refreshGroupLocks();
    }
    if (assistants || references) reader.warnings.note(tr("les assistants de dessin et les images de référence ont été laissés de côté"));
    doc = std::move(out);
    if (warningsOut) *warningsOut = reader.warnings.finish();
    return true;
}

bool read(const QString& path, img::Document& doc, QString& error, QStringList* warnings)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    return decode(file.readAll(), doc, error, warnings);
}

} // namespace krafile
