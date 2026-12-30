#include "orafile.h"

#include "documentio.h"
#include "imageio.h"
#include "psdfiles.h"

#include "core/color.h"
#include "core/colormanage.h"
#include "core/memory.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "core/zip.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <mutex>
#include <new>
#include <optional>
#include <utility>

namespace orafile {

namespace {

using img::BlendMode;

QString tr(const char* text) { return QCoreApplication::translate("OpenRaster", text); }

constexpr const char* kMimetype = "image/openraster";
constexpr int kMaxSide = 300000;
constexpr int kMaxNodes = 8192;
constexpr uint64_t kMaxEntry = 0xffffffff; // une archive ZIP sans ZIP64
constexpr size_t kMaxStackXml = size_t(64) << 20;
constexpr int kMaxDepth = 64;
constexpr int kThumbnailSide = 256;
constexpr int kMaxPlace = 4 * kMaxSide; // position d'un calque

// Ce que Qt accepte de décoder pour une seule image. Le lecteur et l'écriture s'y tiennent tous les deux
uint64_t mostImage()
{
    const int megabytes = QImageReader::allocationLimit();
    return megabytes > 0 ? static_cast<uint64_t>(megabytes) << 20 : UINT64_MAX;
}
uint64_t pixelBytes(int64_t w, int64_t h, bool sixteen) { return static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * (sixteen ? 8 : 4); }

// Un nom qu'un fichier XML peut porter : sans les caractères de commande, qu'aucun lecteur n'accepte
QString xmlName(const std::string& name)
{
    QString out;
    const QString all = QString::fromStdString(name);
    for (qsizetype i = 0; i < all.size(); ++i) {
        const QChar c = all[i];
        if (c.isHighSurrogate() && i + 1 < all.size() && all[i + 1].isLowSurrogate()) {
            out += c;
            out += all[++i];
        } else if (!c.isSurrogate() && c.unicode() < 0xfffe && (c.unicode() >= 0x20 || c == u'\t' || c == u'\n' || c == u'\r')) {
            out += c;
        }
    }
    return out;
}

// Les modes de Krita (attribut compositeop d'un .kra, ou krita:<id> dans un ORA) ; approx : la formule de Krita diffère
struct KritaMode {
    const char* id;
    BlendMode mode;
    bool approx;
};
const KritaMode kKrita[] = {{"normal", BlendMode::Normal, false},
                            {"multiply", BlendMode::Multiply, false},
                            {"screen", BlendMode::Screen, false},
                            {"overlay", BlendMode::Overlay, false},
                            {"darken", BlendMode::Darken, false},
                            {"lighten", BlendMode::Lighten, false},
                            {"dodge", BlendMode::ColorDodge, false},
                            {"burn", BlendMode::ColorBurn, false},
                            {"hard_light", BlendMode::HardLight, false},
                            {"soft_light", BlendMode::SoftLight, true},
                            {"soft_light_svg", BlendMode::SoftLight, false},
                            {"diff", BlendMode::Difference, false},
                            {"exclusion", BlendMode::Exclusion, false},
                            {"linear_burn", BlendMode::LinearBurn, false},
                            {"linear_dodge", BlendMode::Add, false},
                            {"add", BlendMode::Add, false},
                            {"subtract", BlendMode::Subtract, false},
                            {"divide", BlendMode::Divide, false},
                            {"vivid_light", BlendMode::VividLight, false},
                            {"linear light", BlendMode::LinearLight, false},
                            {"pin_light", BlendMode::PinLight, false},
                            {"hard_mix_photoshop", BlendMode::HardMix, false},
                            {"hard mix", BlendMode::HardMix, true},
                            {"darker color", BlendMode::DarkerColor, false},
                            {"lighter color", BlendMode::LighterColor, false},
                            {"hue", BlendMode::Hue, false},
                            {"saturation", BlendMode::Saturation, false},
                            {"color", BlendMode::Color, false},
                            {"luminize", BlendMode::Luminosity, false},
                            {"reflect", BlendMode::Reflect, false},
                            {"glow", BlendMode::Glow, false},
                            {"negation", BlendMode::Negation, false},
                            {"xor", BlendMode::Xor, true},
                            {"dissolve", BlendMode::Dissolve, false}};

const std::pair<const char*, BlendMode> kSvg[] = {
    {"svg:src-over", BlendMode::Normal},       {"svg:multiply", BlendMode::Multiply},     {"svg:screen", BlendMode::Screen},
    {"svg:overlay", BlendMode::Overlay},       {"svg:darken", BlendMode::Darken},         {"svg:lighten", BlendMode::Lighten},
    {"svg:color-dodge", BlendMode::ColorDodge}, {"svg:color-burn", BlendMode::ColorBurn}, {"svg:hard-light", BlendMode::HardLight},
    {"svg:soft-light", BlendMode::SoftLight},  {"svg:difference", BlendMode::Difference}, {"svg:color", BlendMode::Color},
    {"svg:luminosity", BlendMode::Luminosity}, {"svg:hue", BlendMode::Hue},               {"svg:saturation", BlendMode::Saturation}};

} // namespace

bool kritaBlend(const QString& id, img::BlendMode& mode, bool& approx)
{
    for (const KritaMode& k : kKrita)
        if (id == QLatin1String(k.id)) {
            mode = k.mode;
            approx = k.approx;
            return true;
        }
    return false;
}

void Warnings::note(const QString& m)
{
    if (!general.contains(m)) general << m;
}

void Warnings::layer(const QString& name, const QString& m)
{
    for (auto& [message, layers] : perLayer)
        if (message == m) {
            if (!layers.contains(name)) layers << name;
            return;
        }
    perLayer.append({m, {name}});
}

QStringList Warnings::finish() const
{
    QStringList out = general;
    for (const auto& [message, layers] : perLayer) {
        QStringList shown;
        for (qsizetype i = 0; i < std::min<qsizetype>(layers.size(), 5); ++i) shown << QStringLiteral("« %1 »").arg(layers[i]);
        QString tail;
        if (layers.size() > 5) tail = tr(" et %1 autres").arg(layers.size() - 5);
        out << QStringLiteral("%1 (%2%3)").arg(message, shown.join(QStringLiteral(", ")), tail);
    }
    return out;
}

namespace {

BlendMode compositeOp(const QString& op, const QString& layer, Warnings& w)
{
    for (const auto& [name, mode] : kSvg)
        if (op == QLatin1String(name)) return mode;
    if (op == QLatin1String("svg:plus")) return BlendMode::Add;
    if (op == QLatin1String("svg:exclusion")) return BlendMode::Exclusion; // hors de la liste, mais écrit par plusieurs logiciels
    if (op.startsWith(QLatin1String("krita:"))) {
        BlendMode mode;
        bool approx = false;
        if (kritaBlend(op.mid(6), mode, approx)) {
            if (approx) w.note(tr("le mode %1 de Krita est rendu de façon approchée").arg(op));
            return mode;
        }
    }
    w.layer(layer, tr("le mode %1 n'est pas pris en charge ; le calque s'ouvre en mode Normal").arg(op));
    return BlendMode::Normal;
}

QString opName(BlendMode m)
{
    if (m == BlendMode::PassThrough) return QStringLiteral("svg:src-over");
    if (m == BlendMode::Add) return QStringLiteral("svg:plus");
    for (const auto& [name, mode] : kSvg)
        if (mode == m) return QLatin1String(name);
    for (const KritaMode& k : kKrita)
        if (k.mode == m && !k.approx && QLatin1String(k.id) != QLatin1String("add")) return QStringLiteral("krita:") + QLatin1String(k.id);
    return {};
}

// OpenRaster 0.0.6 isole les groupes par défaut et fait d'« auto » la passe-transmission ; avant, ou sans version,
// un groupe en mode Normal sans « isolate » passe (on compare les nombres, pas les chaînes)
bool explicitIsolation(const QString& version)
{
    const QString core = version.trimmed().split(QRegularExpression(QStringLiteral("[-+]"))).value(0);
    const QStringList parts = core.split(QLatin1Char('.'));
    if (parts.size() != 3) return false;
    int n[3];
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        n[i] = parts[i].toInt(&ok);
        if (!ok || n[i] < 0) return false;
    }
    return std::array<int, 3>{n[0], n[1], n[2]} >= std::array<int, 3>{0, 0, 6};
}

struct Node {
    bool group = false;
    img::Layer layer;
    int image = -1; // index dans images
    int x = 0, y = 0;
    std::vector<Node> children;
};

bool isSixteen(const QImage& im) { return im.depth() == 64 || im.format() == QImage::Format_Grayscale16; }

struct Reader {
    explicit Reader(const img::ZipReader& z) : zip(z) {}
    const img::ZipReader& zip;
    Warnings warnings;
    bool explicitIso = false;
    int nodes = 0;
    uint64_t most = psdfiles::readBudget(), budget = most; // les pixels de tous les calques, d'après la mémoire libre
    std::vector<QImage> images;
    QString error;

    int png(const QString& src, const QString& layer)
    {
        img::cancellationPoint();
        std::string why;
        const auto data = zip.read(src.toStdString(), static_cast<size_t>(std::min(kMaxEntry, most)), &why);
        if (!data) {
            if (!why.empty()) {
                error = QString::fromStdString(why);
                return -2;
            }
            warnings.layer(layer, tr("l'image du calque manque dans l'archive ; le calque s'ouvre vide"));
            return -1;
        }
        QByteArray bytes = QByteArray::fromRawData(reinterpret_cast<const char*>(data->data()), static_cast<qsizetype>(data->size()));
        if (const QString trap = imageio::svgTrap(bytes); !trap.isEmpty()) {
            error = QStringLiteral("%1 : %2").arg(src, trap);
            return -2;
        }
        if (imageio::svgRefused(bytes)) {
            error = tr("%1 : image refusée, elle montre un autre fichier").arg(src);
            return -2;
        }
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        const QSize size = reader.size();
        if (size.isValid() && (size.width() > kMaxSide || size.height() > kMaxSide)) {
            error = tr("%1 : image trop grande").arg(src);
            return -2;
        }
        // Ce qui dépasse la mémoire est refusé avant d'être décodé ; à 4 ou 8 octets par pixel, comme les tuiles
        const auto fits = [&](const QSize& s, bool sixteen) {
            if (pixelBytes(s.width(), s.height(), sixteen) <= budget) return true;
            error = tr("les calques décodés dépassent les %1 qu'Imagine peut prendre en ce moment sur cet ordinateur").arg(QLocale().formattedDataSize(static_cast<qint64>(most)));
            return false;
        };
        if (size.isValid() && !fits(size, false)) return -2;
        const QByteArray format = reader.format();
        QString drawing;
        QImage image = format.startsWith("svg") ? imageio::svgImage(bytes, drawing) : reader.read();
        if (image.isNull()) {
            error = QStringLiteral("%1 : %2").arg(src, drawing.isEmpty() ? reader.errorString() : drawing);
            return -2;
        }
        const bool sixteen = isSixteen(image);
        if (!fits(image.size(), sixteen)) return -2;
        budget -= pixelBytes(image.width(), image.height(), sixteen);
        if (format != "png") warnings.note(tr("des images de calque ne sont pas en PNG comme le veut OpenRaster ; elles ont été lues quand même"));
        images.push_back(std::move(image));
        return static_cast<int>(images.size()) - 1;
    }

    // Les attributs communs d'un <layer> et d'un <stack>
    void props(const QXmlStreamAttributes& a, img::Layer& l, int index)
    {
        const QString name = a.value(QLatin1String("name")).toString();
        l.name = (name.trimmed().isEmpty() ? tr("Calque %1").arg(index) : name).toStdString();
        l.visible = a.value(QLatin1String("visibility")) != QLatin1String("hidden");
        const QStringView opacity = a.value(QLatin1String("opacity"));
        float o = 1;
        if (!opacity.isEmpty()) {
            bool ok = false;
            o = opacity.trimmed().toFloat(&ok);
            if (!ok || !std::isfinite(o)) o = 1;
        }
        l.opacity = static_cast<uint8_t>(std::lround(std::clamp(o, 0.f, 1.f) * 255));
        const QString op = a.value(QLatin1String("composite-op")).trimmed().toString();
        l.blend = compositeOp(op.isEmpty() ? QStringLiteral("svg:src-over") : op, QString::fromStdString(l.name), warnings);
        if (a.value(QLatin1String("edit-locked")) == QLatin1String("true")) l.locks |= img::LockAll;
        if (a.value(QLatin1String("alpha-preserve")) == QLatin1String("true")) l.locks |= img::LockTransparency;
    }

    // Lit les enfants de l'élément courant (une pile), le premier étant le calque du haut
    bool stack(QXmlStreamReader& x, std::vector<Node>& out, int depth)
    {
        if (depth > kMaxDepth) {
            error = tr("groupes trop imbriqués");
            return false;
        }
        while (x.readNextStartElement()) {
            if (++nodes > kMaxNodes) {
                error = tr("plus de %1 calques").arg(kMaxNodes);
                return false;
            }
            const int index = nodes;
            const QXmlStreamAttributes a = x.attributes();
            if (x.name() == QLatin1String("layer")) {
                Node n;
                props(a, n.layer, index);
                n.x = static_cast<int>(std::lround(a.value(QLatin1String("x")).toDouble()));
                n.y = static_cast<int>(std::lround(a.value(QLatin1String("y")).toDouble()));
                if (std::abs(n.x) > kMaxPlace || std::abs(n.y) > kMaxPlace) {
                    error = tr("position de calque hors limites");
                    return false;
                }
                const QString src = a.value(QLatin1String("src")).toString();
                const QString name = QString::fromStdString(n.layer.name);
                if (src.isEmpty()) {
                    warnings.layer(name, tr("le calque n'a pas d'image ; il s'ouvre vide"));
                } else {
                    n.image = png(src, name);
                    if (n.image == -2) return false;
                }
                x.skipCurrentElement();
                out.push_back(std::move(n));
            } else if (x.name() == QLatin1String("stack")) {
                Node n;
                n.group = true;
                n.layer.group = true;
                props(a, n.layer, index);
                const QStringView isolation = a.value(QLatin1String("isolation"));
                const bool pass = explicitIso ? isolation == QLatin1String("auto") : isolation != QLatin1String("isolate") && n.layer.blend == BlendMode::Normal;
                if (pass) n.layer.blend = BlendMode::PassThrough;
                if (!stack(x, n.children, depth + 1)) return false;
                out.push_back(std::move(n));
            } else {
                const QString tag = x.name().toString();
                const QString name = a.hasAttribute(QLatin1String("name")) ? a.value(QLatin1String("name")).toString() : tag;
                warnings.layer(name, tr("les éléments OpenRaster <%1> ne sont pas pris en charge et ont été passés").arg(tag));
                x.skipCurrentElement();
            }
        }
        return !x.hasError();
    }
};

// La pile du document, du bas vers le haut (stack.xml donne le haut d'abord) ; un groupe vient après ses enfants
void flatten(std::vector<Node>& nodes, int depth, std::vector<Node*>& out)
{
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
        if (it->group) flatten(it->children, depth + 1, out);
        it->layer.depth = depth;
        out.push_back(&*it);
    }
}

// Une rangée de RVBA droit 0..1 dans l'image, en 8 ou 16 bits
void putRow(const float* s, int w, uchar* line, bool sixteen)
{
    if (sixteen) {
        auto* o = reinterpret_cast<quint16*>(line);
        for (int i = 0; i < w * 4; ++i) o[i] = static_cast<quint16>(std::clamp(s[i], 0.f, 1.f) * 65535.f + 0.5f);
    } else {
        for (int i = 0; i < w * 4; ++i) line[i] = static_cast<uchar>(std::clamp(s[i], 0.f, 1.f) * 255.f + 0.5f);
    }
}

QImage emptyImage(int w, int h, bool sixteen)
{
    QImage image(w, h, sixteen ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
    if (image.isNull()) throw std::bad_alloc();
    return image;
}

// fn(zone) pour les bandes de r, à la fois sur plusieurs fils : au plus 256 rangées, un million de pixels
template <class F> void byBands(const img::Rect& r, F fn)
{
    const int rows = std::clamp((1 << 20) / std::max(r.w, 1), 1, img::kTile);
    std::atomic<bool> full{false};
    img::parallelFor(static_cast<size_t>((r.h + rows - 1) / rows), [&](size_t k) {
        const int y = static_cast<int>(k) * rows;
        try {
            if (!full) fn(img::Rect{r.x, r.y + y, r.w, std::min(rows, r.h - y)});
        } catch (const std::bad_alloc&) {
            full = true;
        }
    });
    if (full) throw std::bad_alloc();
}

QByteArray pngOf(const QImage& image)
{
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return out;
}

std::vector<uint8_t> bytesOf(const QByteArray& b) { return {b.begin(), b.end()}; }

struct Writer {
    explicit Writer(const img::Document& d) : doc(d) {}
    const img::Document& doc;
    img::ZipWriter zip;
    Warnings warnings;
    bool sixteen = false, linear = false;
    bool dry = false; // les avertissements seulement
    int nodes = 0;
    uint64_t reopening = 0; // octets de pixels que la relecture demandera
    QString error;

    // Un calque à écrire : son image, réduite aux pixels non transparents
    struct Picture {
        int layer;
        int maskUse;
        img::Rect box;
        std::string src;
    };
    std::vector<Picture> pictures;

    // Ses pixels dans r, masques et opacité du fond compris ; fn(rangée, y) pour chacune, les transparents mis à zéro
    template <class F> void rowsOf(const Picture& p, const img::Rect& r, F fn) const
    {
        std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
        doc.layerNative(p.layer, r, px.data(), p.maskUse);
        const float fill = doc.layer(p.layer).fillOpacity / 255.f;
        for (int y = 0; y < r.h; ++y) {
            float* row = px.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w) * 4;
            for (float* q = row; q != row + static_cast<size_t>(r.w) * 4; q += 4) {
                q[3] *= fill;
                if (!(q[3] > 0)) std::fill(q, q + 4, 0.f);
            }
            fn(row, r.y + y);
        }
    }

    // Le cadre réduit aux pixels non transparents de r ; un pixel du coin du document s'il n'y en a pas
    img::Rect tight(const Picture& p, const img::Rect& r) const
    {
        std::mutex lock;
        int x0 = r.right(), y0 = r.bottom(), x1 = r.x, y1 = r.y;
        byBands(r, [&](const img::Rect& band) {
            int a = band.right(), b = band.bottom(), c = band.x, d = band.y;
            rowsOf(p, band, [&](const float* row, int y) {
                int from = 0, to = band.w;
                while (from < to && !(row[from * 4 + 3] > 0)) ++from;
                if (from == to) return;
                while (!(row[(to - 1) * 4 + 3] > 0)) --to;
                a = std::min(a, band.x + from), b = std::min(b, y), c = std::max(c, band.x + to), d = std::max(d, y + 1);
            });
            if (a >= c) return; // une bande vide
            const std::lock_guard hold(lock);
            x0 = std::min(x0, a), y0 = std::min(y0, b), x1 = std::max(x1, c), y1 = std::max(y1, d);
        });
        return x0 < x1 ? img::Rect{x0, y0, x1 - x0, y1 - y0} : img::Rect{0, 0, 1, 1};
    }

    QImage imageOf(const Picture& p) const
    {
        QImage image = emptyImage(p.box.w, p.box.h, sixteen);
        uchar* const bits = image.bits();
        byBands(p.box, [&](const img::Rect& band) {
            std::vector<float> light;
            rowsOf(p, band, [&](const float* row, int y) {
                if (linear) {
                    light.assign(row, row + static_cast<size_t>(band.w) * 4);
                    for (size_t i = 0; i < light.size(); i += 4)
                        if (light[i + 3] > 0)
                            for (size_t c = 0; c < 3; ++c) light[i + c] = img::linearToSrgb(light[i + c]);
                    row = light.data();
                }
                putRow(row, band.w, bits + image.bytesPerLine() * (y - p.box.y), sixteen);
            });
        });
        return image;
    }

    // Les PNG des calques puis merged, celui de l'image fusionnée : plusieurs à la fois, tant que la mémoire libre suffit, et
    // rangés dans l'archive dans l'ordre des calques. Rend le PNG de merged
    QByteArray writePictures(QImage merged)
    {
        const size_t n = pictures.size() + 1; // le travail 0 : l'image fusionnée, la plus longue
        double most = 1;
        for (const Picture& p : pictures) most = std::max(most, static_cast<double>(p.box.w) * p.box.h * (sixteen ? 8 : 4) * 2);
        const uint64_t free = img::measureMemory().available;
        const auto room = static_cast<size_t>(std::clamp(static_cast<double>(free ? free : uint64_t{1} << 30) / 4 / most, 1., 1024.));
        const int threads = static_cast<int>(std::min({n, img::threadCount(), room}));
        const std::atomic<bool>* const cancel = img::detail::cancelFlag;
        const img::detail::Progress told = img::detail::progressNow; // chaque fil y dit l'avancement, un seul à la fois
        std::atomic<bool> stop{false};
        std::atomic<size_t> next{0};
        size_t done = 0;
        std::mutex lock;
        std::vector<QByteArray> ready(pictures.size());
        size_t written = 0;
        QByteArray last;
        std::exception_ptr failed;
        img::onThreads(threads, [&](int) {
            const img::CancelScope none(nullptr); // rien ne sort d'un fil par une exception
            std::optional<img::SerialScope> alone;
            if (threads > 1) alone.emplace();
            try {
                for (size_t k = next++; k < n && !stop && !(cancel && *cancel); k = next++) {
                    if (k == 0) {
                        last = pngOf(std::exchange(merged, {}));
                    } else {
                        QByteArray png = pngOf(imageOf(pictures[k - 1]));
                        const std::lock_guard hold(lock);
                        ready[k - 1] = std::move(png);
                        for (; written < ready.size() && !ready[written].isNull(); ++written) zip.add(pictures[written].src, bytesOf(std::exchange(ready[written], {})), true);
                    }
                    const std::lock_guard hold(lock);
                    const img::detail::Progress was = std::exchange(img::detail::progressNow, told);
                    img::progress(0.1 + 0.85 * static_cast<double>(++done) / static_cast<double>(n));
                    img::detail::progressNow = was;
                }
            } catch (...) {
                stop = true;
                const std::lock_guard hold(lock);
                failed = std::current_exception();
            }
        });
        if (failed) std::rethrow_exception(failed);
        img::cancellationPoint();
        return last;
    }

    void documentNotes()
    {
        if (doc.color.format.sample == img::SampleType::F32) warnings.note(tr("les calques en 32 bits sont enregistrés en PNG 16 bits"));
        if (!doc.channels.empty()) warnings.note(tr("les couches alpha ne sont pas enregistrées en OpenRaster"));
        if (doc.color.profile && doc.color.profile->space() == img::IccSpace::Rgb && !img::sameColors(doc.color.profile, img::resolveProfile("srgb"))) warnings.note(tr("le profil de couleur n'est pas enregistré en OpenRaster ; les lecteurs supposent sRVB"));
        if (doc.color.format.mode == img::ColorMode::Grayscale) warnings.note(tr("les calques en niveaux de gris sont enregistrés en RVB"));
        if (!doc.guides.empty()) warnings.note(tr("les repères ne sont pas enregistrés en OpenRaster"));
        if (!doc.slices.empty()) warnings.note(tr("les tranches ne sont pas enregistrées en OpenRaster"));
        if (!doc.notes.empty()) warnings.note(tr("les annotations ne sont pas enregistrées en OpenRaster"));
    }

    void common(const img::Layer& l, QXmlStreamWriter& x)
    {
        const QString name = QString::fromStdString(l.name);
        QString op = opName(l.blend);
        if (op.isEmpty()) {
            warnings.layer(name, tr("ce mode de fusion n'a pas d'équivalent OpenRaster ; il est enregistré en Normal"));
            op = QStringLiteral("svg:src-over");
        }
        if ((l.locks & img::LockPixels) && !(l.locks & img::LockAll))
            warnings.layer(name, tr("Verrouiller les pixels de l'image est enregistré comme le verrou d'OpenRaster ; il se rouvre en Tout verrouiller"));
        if ((l.locks & img::LockPosition) && !(l.locks & img::LockAll) && !l.background) warnings.layer(name, tr("Verrouiller la position n'est pas enregistré en OpenRaster"));
        if (l.clipped) warnings.layer(name, tr("OpenRaster n'a pas de masque d'écrêtage ; ces calques sont enregistrés sans"));
        if (l.advanced.excluded) warnings.layer(name, tr("OpenRaster ne garde pas les couches exclues de la fusion"));
        if (l.advanced.blendIfActive()) warnings.layer(name, tr("OpenRaster ne garde pas la fusion conditionnelle"));
        if (l.advanced.curves) warnings.layer(name, tr("OpenRaster ne garde pas les courbes de fusion"));
        if (img::isVideo(l)) warnings.layer(name, tr("les calques vidéo sont enregistrés en OpenRaster avec leur image actuelle"));
        if (l.style) warnings.layer(name, tr("les styles de calque ne sont pas enregistrés en OpenRaster"));
        if (l.color) warnings.layer(name, tr("les couleurs des calques ne sont pas enregistrées en OpenRaster"));
        if (l.link || l.shared) warnings.layer(name, tr("les liens entre calques ne sont pas enregistrés en OpenRaster"));
        if (l.fillOpacity < 255)
            warnings.layer(name, l.group ? tr("l'opacité du fond est combinée à l'opacité du calque") : tr("l'opacité du fond est appliquée aux pixels enregistrés"));
        const float opacity = l.group ? l.opacity / 255.f * l.fillOpacity / 255.f : l.opacity / 255.f;
        x.writeAttribute(QStringLiteral("name"), xmlName(l.name));
        x.writeAttribute(QStringLiteral("visibility"), l.visible ? QStringLiteral("visible") : QStringLiteral("hidden"));
        x.writeAttribute(QStringLiteral("opacity"), QString::number(opacity, 'g', 6));
        x.writeAttribute(QStringLiteral("composite-op"), op);
        if (l.locks & (img::LockAll | img::LockPixels)) x.writeAttribute(QStringLiteral("edit-locked"), QStringLiteral("true"));
        if (l.locks & img::LockTransparency) x.writeAttribute(QStringLiteral("alpha-preserve"), QStringLiteral("true"));
    }

    bool layers(int parent, QXmlStreamWriter& x, int depth)
    {
        if (depth > kMaxDepth) {
            error = tr("groupes trop imbriqués");
            return false;
        }
        const std::vector<int> children = doc.childrenOf(parent);
        for (auto it = children.rbegin(); it != children.rend(); ++it) { // le calque du haut d'abord
            const int i = *it;
            img::cancellationPoint();
            const img::Layer& l = doc.layer(i);
            const QString name = QString::fromStdString(l.name);
            if ((l.group || (!l.filterLayer && !l.isAdjustment())) && ++nodes > kMaxNodes) {
                error = tr("plus de %1 calques").arg(kMaxNodes);
                return false;
            }
            if (l.group) {
                x.writeStartElement(QStringLiteral("stack"));
                common(l, x);
                x.writeAttribute(QStringLiteral("isolation"), l.blend == BlendMode::PassThrough ? QStringLiteral("auto") : QStringLiteral("isolate"));
                if (l.mask || l.vmask) warnings.layer(name, tr("les masques des groupes ne sont pas enregistrés en OpenRaster"));
                if (!layers(i, x, depth + 1)) return false;
                x.writeEndElement();
                continue;
            }
            if (l.filterLayer) {
                warnings.layer(name, tr("OpenRaster ignore ce calque de filtre. L'image fusionnée garde son effet."));
                continue;
            }
            if (l.isAdjustment()) {
                warnings.layer(name, tr("les calques de réglage ne s'enregistrent pas en OpenRaster et ont été laissés de côté (l'image fusionnée garde leur effet)"));
                continue;
            }
            x.writeStartElement(QStringLiteral("layer"));
            common(l, x);
            if (l.fill || l.text || l.smart || l.shape)
                warnings.layer(name, tr("les calques de texte, de forme, de remplissage et les objets dynamiques sont enregistrés comme leurs pixels"));
            if (l.mask) warnings.layer(name, l.mask->shown() ? tr("les masques de fusion sont appliqués aux pixels du calque") : tr("les masques de fusion désactivés ne sont pas enregistrés en OpenRaster"));
            if (l.vmask && !l.shape)
                warnings.layer(name, l.vmask->enabled ? tr("les masques vectoriels sont appliqués aux pixels du calque") : tr("les masques vectoriels désactivés ne sont pas enregistrés en OpenRaster"));
            if (dry) {
                x.writeEndElement();
                continue;
            }
            // Les pixels du calque, masques compris, sur leur cadre (le document pour un calque sans pixels)
            img::Rect r = l.hasPixels() ? l.pixels.bounds().translated(l.x, l.y) : doc.bounds();
            if (!l.hasPixels() || l.pixels.fillValue().a != 0) r = r.united(doc.bounds());
            Picture p{i, l.mask && l.mask->shown() ? 3 : 2, {0, 0, 1, 1}, "data/layer" + std::to_string(pictures.size()) + ".png"};
            // Ce que le lecteur accepte pour une image (PhotoCraft admit_streamed_layer)
            const auto tooLarge = [&](const img::Rect& b, double times) {
                return b.w > kMaxSide * times || b.h > kMaxSide * times || static_cast<double>(pixelBytes(b.w, b.h, sixteen)) > static_cast<double>(mostImage()) * times;
            };
            if (tooLarge(r, 16)) p.box = r; // des pixels très loin les uns des autres : inutile de tout parcourir
            else if (!r.empty()) p.box = tight(p, r);
            if (tooLarge(p.box, 1)) {
                error = tr("un calque de %1 × %2 est trop grand pour OpenRaster").arg(p.box.w).arg(p.box.h);
                return false;
            }
            if (std::abs(p.box.x) > kMaxPlace || std::abs(p.box.y) > kMaxPlace) {
                error = tr("le calque « %1 » est trop loin de l'image pour OpenRaster").arg(name);
                return false;
            }
            reopening += pixelBytes(p.box.w, p.box.h, sixteen);
            x.writeAttribute(QStringLiteral("x"), QString::number(p.box.x));
            x.writeAttribute(QStringLiteral("y"), QString::number(p.box.y));
            x.writeAttribute(QStringLiteral("src"), QString::fromStdString(p.src));
            pictures.push_back(std::move(p));
            img::progress(0.1 * static_cast<double>(pictures.size()) / std::max(1, doc.layerCount()));
            x.writeEndElement();
        }
        return true;
    }
};

} // namespace

bool isSuffix(const QString& suffix) { return suffix == QLatin1String("ora"); }

bool matches(const QByteArray& head)
{
    const auto m = img::zipMimetype(bytesOf(head.first(std::min<qsizetype>(head.size(), 512))));
    return m && *m == kMimetype;
}

bool decode(const QByteArray& bytes, img::Document& doc, QString& error, QStringList* warnings) { return decode(bytesOf(bytes), doc, error, warnings); }

bool decode(const std::vector<uint8_t>& data, img::Document& doc, QString& error, QStringList* warningsOut)
{
    const auto fail = [&](const QString& why) {
        error = tr("document OpenRaster invalide : %1").arg(why);
        return false;
    };
    const auto mime = img::zipMimetype(data);
    if (!mime || *mime != kMimetype) return fail(tr("l'entrée mimetype manque ou n'est pas image/openraster"));
    std::string why;
    const auto zip = img::ZipReader::open(data, &why);
    if (!zip) return fail(QString::fromStdString(why));
    const auto stackXml = zip->read("stack.xml", kMaxStackXml, &why);
    if (!stackXml) return fail(why.empty() ? tr("stack.xml manque") : QString::fromStdString(why));
    QXmlStreamReader x(QByteArray(reinterpret_cast<const char*>(stackXml->data()), static_cast<qsizetype>(stackXml->size())));
    if (!x.readNextStartElement() || x.name() != QLatin1String("image")) return fail(tr("stack.xml n'a pas d'élément <image>"));
    const QXmlStreamAttributes a = x.attributes();
    const int w = a.value(QLatin1String("w")).toInt(), h = a.value(QLatin1String("h")).toInt();
    if (w <= 0 || h <= 0) return fail(tr("taille d'image invalide"));
    if (w > kMaxSide || h > kMaxSide) return fail(tr("la taille %1 × %2 dépasse %3 pixels de côté").arg(w).arg(h).arg(kMaxSide));
    const double xres = a.value(QLatin1String("xres")).toDouble(), yres = a.value(QLatin1String("yres")).toDouble();
    Reader reader{*zip};
    reader.explicitIso = explicitIsolation(a.value(QLatin1String("version")).toString());
    // L'élément <image> contient une seule <stack>, la racine
    std::vector<Node> nodes;
    while (x.readNextStartElement()) {
        if (x.name() == QLatin1String("stack")) {
            if (!reader.stack(x, nodes, 1)) return fail(reader.error.isEmpty() ? x.errorString() : reader.error);
        } else {
            x.skipCurrentElement();
        }
    }
    if (x.hasError()) return fail(x.errorString());

    bool sixteen = false;
    for (const QImage& im : reader.images) sixteen = sixteen || isSixteen(im);
    img::Document out(w, h);
    out.color.format = {img::ColorMode::Rgb, sixteen ? img::SampleType::U16 : img::SampleType::U8};
    if (xres > 0 && xres < 1e6) {
        out.resolution = xres;
        if (std::abs(xres - yres) > 0.5 && yres > 0) reader.warnings.note(tr("les résolutions horizontale et verticale diffèrent ; la résolution horizontale est gardée"));
    }
    std::vector<Node*> stackFlat;
    flatten(nodes, 0, stackFlat);
    std::vector<img::Layer> layers;
    layers.reserve(stackFlat.size());
    const img::DocumentColor* c = out.color.format.plainRgb8() ? nullptr : &out.color;
    for (Node* n : stackFlat) {
        img::cancellationPoint();
        img::Layer l = std::move(n->layer);
        if (!n->group && n->image >= 0) {
            QImage& im = reader.images[static_cast<size_t>(n->image)];
            const img::Rect r{n->x, n->y, im.width(), im.height()};
            const bool wide = isSixteen(im);
            im = std::move(im).convertToFormat(wide ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
            if (im.isNull()) throw std::bad_alloc();
            std::vector<float> px;
            for (int top = r.y; top < r.bottom();) { // une rangée de tuiles à la fois : l'image entière en 32 bits prendrait quatre fois sa place
                const int rows = std::min(img::kTile - ((top % img::kTile) + img::kTile) % img::kTile, r.bottom() - top);
                const size_t n = static_cast<size_t>(r.w) * 4;
                px.resize(n * static_cast<size_t>(rows));
                for (int y = 0; y < rows; ++y) {
                    const uchar* line = im.constScanLine(top - r.y + y);
                    float* to = px.data() + n * static_cast<size_t>(y);
                    if (wide)
                        for (size_t i = 0; i < n; ++i) to[i] = reinterpret_cast<const quint16*>(line)[i] / 65535.f;
                    else
                        for (size_t i = 0; i < n; ++i) to[i] = line[i] / 255.f;
                }
                img::writeRgba(l.pixels, c, {r.x, top, r.w, rows}, px.data());
                top += rows;
            }
            im = QImage();
        }
        layers.push_back(std::move(l));
    }
    if (layers.empty()) {
        reader.warnings.note(tr("le fichier OpenRaster n'a pas de calque"));
        out.addLayer(tr("Calque 1").toStdString());
    } else {
        const int active = static_cast<int>(layers.size()) - 1;
        out.restore(std::move(layers), active);
        out.refreshGroupLocks();
    }
    doc = std::move(out);
    if (warningsOut) *warningsOut = reader.warnings.finish();
    return true;
}

QByteArray encode(const img::Document& doc, QString& error, QStringList* warningsOut)
{
    using img::ColorMode;
    const ColorMode mode = doc.color.format.mode;
    if (mode != ColorMode::Rgb && mode != ColorMode::Grayscale) {
        error = tr("OpenRaster ne contient que des calques RVB ; convertissez d'abord le document en RVB ou en niveaux de gris");
        return {};
    }
    Writer w{doc};
    w.sixteen = doc.color.format.sample != img::SampleType::U8;
    w.linear = img::linearLight(doc.color.format);
    w.documentNotes();

    w.zip.add("mimetype", {kMimetype, kMimetype + std::strlen(kMimetype)}, true);
    QByteArray xml;
    QXmlStreamWriter x(&xml);
    x.setAutoFormatting(true);
    x.writeStartDocument();
    x.writeStartElement(QStringLiteral("image"));
    x.writeAttribute(QStringLiteral("version"), QStringLiteral("0.0.6"));
    x.writeAttribute(QStringLiteral("w"), QString::number(doc.width()));
    x.writeAttribute(QStringLiteral("h"), QString::number(doc.height()));
    const QString dpi = QString::number(std::max(1.0, std::round(doc.resolution)));
    x.writeAttribute(QStringLiteral("xres"), dpi);
    x.writeAttribute(QStringLiteral("yres"), dpi);
    x.writeStartElement(QStringLiteral("stack"));
    if (!w.layers(-1, x, 1)) {
        error = w.error;
        return {};
    }
    x.writeEndElement();
    x.writeEndElement();
    x.writeEndDocument();
    // Ce que ce lecteur-ci refuserait : le dire avant d'écrire
    if (static_cast<size_t>(xml.size()) > kMaxStackXml) {
        error = tr("la description des calques est trop longue pour OpenRaster");
        return {};
    }
    if (const uint64_t most = psdfiles::readCeiling(); w.reopening > most) {
        error = tr("Rouvrir ce fichier demanderait environ %1 de mémoire pour ses calques, plus que les %2 qu'Imagine peut prendre sur cet ordinateur. Enregistrez au format .imagine, ou réduisez ou fusionnez des calques")
                    .arg(QLocale().formattedDataSize(static_cast<qint64>(w.reopening)), QLocale().formattedDataSize(static_cast<qint64>(most)));
        return {};
    }
    if (const QString note = psdfiles::reopeningNote(w.reopening); !note.isEmpty()) w.warnings.note(note);

    // L'image fusionnée, et sa vignette de 256 pixels au plus
    const img::Rect all = doc.bounds();
    QImage merged = emptyImage(all.w, all.h, w.sixteen), full = w.sixteen ? emptyImage(all.w, all.h, false) : QImage();
    uchar* const bits = merged.bits();
    uchar* const eight = w.sixteen ? full.bits() : nullptr;
    byBands(all, [&](const img::Rect& band) {
        std::vector<float> px(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * 4);
        doc.compositeNative(band, px.data());
        if (w.linear)
            for (size_t i = 0; i < px.size(); i += 4)
                for (size_t c = 0; c < 3; ++c) px[i + c] = img::linearToSrgb(px[i + c]);
        for (int y = 0; y < band.h; ++y) {
            const float* s = px.data() + static_cast<size_t>(y) * static_cast<size_t>(band.w) * 4;
            putRow(s, band.w, bits + merged.bytesPerLine() * (band.y + y), w.sixteen);
            if (eight) putRow(s, band.w, eight + full.bytesPerLine() * (band.y + y), false);
        }
    });
    if (!w.sixteen) full = merged;
    const QImage thumb = all.w > kThumbnailSide || all.h > kThumbnailSide ? full.scaled(kThumbnailSide, kThumbnailSide, Qt::KeepAspectRatio, Qt::SmoothTransformation) : full;
    QByteArray thumbPng;
    QBuffer tb(&thumbPng);
    tb.open(QIODevice::WriteOnly);
    thumb.save(&tb, "PNG");
    full = {};
    const QByteArray mergedPng = w.writePictures(std::exchange(merged, {}));
    w.zip.add("stack.xml", bytesOf(xml));
    w.zip.add("mergedimage.png", bytesOf(mergedPng), true);
    w.zip.add("Thumbnails/thumbnail.png", bytesOf(thumbPng), true);
    const std::vector<uint8_t> bytes = w.zip.finish();
    if (bytes.empty()) {
        error = tr("le fichier OpenRaster dépasserait 4 Go");
        return {};
    }
    if (warningsOut) *warningsOut = w.warnings.finish();
    return QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
}

QStringList losses(const img::Document& doc)
{
    using img::ColorMode;
    if (doc.color.format.mode != ColorMode::Rgb && doc.color.format.mode != ColorMode::Grayscale) return {tr("OpenRaster ne contient que des calques RVB ; convertissez d'abord le document en RVB ou en niveaux de gris")};
    Writer w{doc};
    w.dry = true;
    w.documentNotes();
    QByteArray xml;
    QXmlStreamWriter x(&xml);
    x.writeStartElement(QStringLiteral("stack"));
    if (!w.layers(-1, x, 1)) return {w.error};
    return w.warnings.finish();
}

bool read(const QString& path, img::Document& doc, QString& error, QStringList* warnings)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    std::vector<uint8_t> data(static_cast<size_t>(std::max<qint64>(0, file.size())));
    const qint64 got = data.empty() ? 0 : file.read(reinterpret_cast<char*>(data.data()), static_cast<qint64>(data.size()));
    if (got < 0) {
        error = file.errorString();
        return false;
    }
    data.resize(static_cast<size_t>(got));
    return decode(data, doc, error, warnings);
}

bool write(const QString& path, const img::Document& doc, QString& error, QStringList* warnings)
{
    const QByteArray bytes = encode(doc, error, warnings);
    if (bytes.isEmpty()) return false;
    return documentio::writeBytes(path, bytes, error);
}

} // namespace orafile
