#include "xcf.h"

#include "nativepixels.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <map>
#include <new>
#include <stdexcept>

namespace img {

namespace {

// Limites de craft-xcf
constexpr uint32_t kMaxSide = 300000;              // côté du canevas et d'un élément
constexpr size_t kMaxPixelBytes = size_t(1) << 30; // canevas à 16 octets par pixel, et budget des pixels décodés
constexpr size_t kMaxLayers = 8192;
constexpr size_t kMaxChannels = 1024;
constexpr size_t kMaxDepth = 64;                    // imbrication des groupes
constexpr size_t kMaxMetadataBytes = size_t(32) << 20; // noms et chemins d'éléments recopiés
constexpr size_t kMaxString = size_t(1) << 20;
constexpr size_t kMaxPayload = size_t(64) << 20;
constexpr size_t kMaxInflated = size_t(1) << 30;
constexpr uint32_t kKnownVersion = 26; // dernière version lue ; les plus récentes s'ouvrent, l'inconnu sauté
constexpr uint32_t kXcfTile = 64;

struct XcfError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

[[noreturn]] void fail(const std::string& why) { throw XcfError(why); }
std::string tr(const char* text) { return translate("core", text); }
std::string num(uint64_t v) { return std::to_string(v); }
std::string decimal(double v) // deux décimales, avec la virgule
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.2f", v);
    std::string s(buf);
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

// Les avertissements, chacun une fois ; ceux d'un calque regroupés (PhotoCraft ora::Warnings)
struct Warnings {
    std::vector<std::string> general;
    std::vector<std::pair<std::string, std::vector<std::string>>> perLayer;
    void note(const std::string& m)
    {
        if (std::find(general.begin(), general.end(), m) == general.end()) general.push_back(m);
    }
    void layer(const std::string& name, const std::string& m)
    {
        for (auto& [message, layers] : perLayer)
            if (message == m) {
                if (std::find(layers.begin(), layers.end(), name) == layers.end()) layers.push_back(name);
                return;
            }
        perLayer.push_back({m, {name}});
    }
    std::vector<std::string> finish() const
    {
        std::vector<std::string> out = general;
        for (const auto& [message, layers] : perLayer) {
            std::string shown;
            for (size_t i = 0; i < std::min<size_t>(layers.size(), 5); ++i) shown += (i ? ", « " : "« ") + layers[i] + " »";
            if (layers.size() > 5) shown += arg(tr(" et %1 autres"), num(layers.size() - 5));
            out.push_back(message + " (" + shown + ")");
        }
        return out;
    }
};

// Comment les échantillons sont rangés
struct Precision {
    size_t bytes = 1; // 1, 2, 4 ou 8
    bool isFloat = false;
    bool linear = false; // lumière linéaire ; sinon la courbe du profil

    // Le code de l'en-tête dans un fichier de cette version (les codes ont changé deux fois)
    static Precision fromHeader(uint32_t version, uint32_t code)
    {
        const auto p = [](size_t b, bool f, bool l) { return Precision{b, f, l}; };
        if (version <= 3) return {};
        if (version == 4) {
            switch (code) {
            case 0: return p(1, false, false);
            case 1: return p(2, false, false);
            case 2: return p(4, false, true);
            case 3: return p(2, true, true);
            case 4: return p(4, true, true);
            }
            fail(arg(tr("précision %1 inconnue dans un fichier XCF de version 4"), num(code)));
        }
        if (version <= 6) {
            switch (code) {
            case 100: return p(1, false, true);
            case 150: return p(1, false, false);
            case 200: return p(2, false, true);
            case 250: return p(2, false, false);
            case 300: return p(4, false, true);
            case 350: return p(4, false, false);
            case 400: return p(2, true, true);
            case 450: return p(2, true, false);
            case 500: return p(4, true, true);
            case 550: return p(4, true, false);
            }
            fail(arg(arg(tr("précision %1 inconnue dans un fichier XCF de version %2"), num(code)), num(version)));
        }
        switch (code) {
        case 100: return p(1, false, true);
        case 150: return p(1, false, false);
        case 200: return p(2, false, true);
        case 250: return p(2, false, false);
        case 300: return p(4, false, true);
        case 350: return p(4, false, false);
        case 500: return p(2, true, true);
        case 550: return p(2, true, false);
        case 600: return p(4, true, true);
        case 650: return p(4, true, false);
        case 700: return p(8, true, true);
        case 750: return p(8, true, false);
        }
        fail(arg(tr("précision %1 inconnue"), num(code)));
    }

    // Un échantillon gros-boutiste, normalisé (les entiers vont de 0 à 1)
    float sample(const uint8_t* b) const;
};

uint32_t beU32(const uint8_t* b) { return uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3]; }
uint64_t beU64(const uint8_t* b) { return uint64_t(beU32(b)) << 32 | beU32(b + 4); }

// Une valeur IEEE 754 sur 16 bits en float (exacte)
float halfToFloat(uint16_t h)
{
    const uint32_t sign = uint32_t(h >> 15) << 31, exp = (h >> 10) & 0x1f, frac = h & 0x3ff;
    uint32_t bits = 0;
    if (exp == 0 && frac == 0) bits = 0;
    else if (exp == 0) { // sous-normal : le premier bit à 1 remonte à la place du bit implicite
        uint32_t shift = 0;
        while (!((frac << shift) & 0x400)) ++shift;
        bits = ((113 - shift) << 23) | (((frac << shift) & 0x3ff) << 13);
    } else if (exp == 31) bits = 0x7f800000 | frac << 13;
    else bits = ((exp + 112) << 23) | frac << 13;
    bits |= sign;
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

float Precision::sample(const uint8_t* b) const
{
    if (!isFloat) {
        if (bytes == 1) return b[0] / 255.f;
        if (bytes == 2) return static_cast<float>(b[0] << 8 | b[1]) / 65535.f;
        if (bytes == 4) return static_cast<float>(static_cast<double>(beU32(b)) / 4294967295.0);
        return 0;
    }
    if (bytes == 2) return halfToFloat(static_cast<uint16_t>(b[0] << 8 | b[1]));
    if (bytes == 4) {
        const uint32_t v = beU32(b);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    if (bytes == 8) {
        const uint64_t v = beU64(b);
        double d;
        std::memcpy(&d, &v, 8);
        return static_cast<float>(d);
    }
    return 0;
}

enum class Compression { None, Rle, Zlib };
enum class BaseType { Rgb, Gray, Indexed };

// Lectures gros-boutistes bornées : un dépassement est une erreur
struct Cursor {
    const std::vector<uint8_t>* b = nullptr;
    size_t pos = 0;
    bool wide = false; // XCF 11 et après : pointeurs sur 64 bits

    Cursor at(size_t p) const { return {b, p, wide}; }
    const uint8_t* take(size_t n)
    {
        if (pos > b->size() || n > b->size() - pos)
            fail(arg(arg(tr("le fichier se termine trop tôt (%1 octets attendus en %2)"), num(n)), num(pos)));
        const uint8_t* s = b->data() + pos;
        pos += n;
        return s;
    }
    uint32_t u32() { return beU32(take(4)); }
    size_t ptr()
    {
        if (!wide) return u32();
        const uint64_t v = beU64(take(8));
        if (v > SIZE_MAX) fail(tr("pointeur hors de la mémoire"));
        return static_cast<size_t>(v);
    }
    // Une chaîne : n + 1, puis n octets et un NUL (0 pour la chaîne vide)
    std::pair<const uint8_t*, size_t> stringBytes()
    {
        const size_t n = u32();
        if (n > kMaxString) fail(arg(tr("une chaîne de %1 octets dépasse la limite"), num(n)));
        const uint8_t* s = take(n);
        return {s, n && s[n - 1] == 0 ? n - 1 : n};
    }
    std::string string()
    {
        const auto [s, n] = stringBytes();
        return {reinterpret_cast<const char*>(s), n};
    }
    void skip(size_t n) { take(n); }
};

struct Prop {
    uint32_t kind;
    const uint8_t* data;
    size_t size;
    uint32_t u32() const { return size >= 4 ? beU32(data) : 0; }
    int32_t i32(size_t at = 0) const { return size >= at + 4 ? static_cast<int32_t>(beU32(data + at)) : 0; }
    std::optional<float> f32(size_t at = 0) const
    {
        if (size < at + 4) return std::nullopt;
        const uint32_t v = beU32(data + at);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
};

// PROP_LINK_LAYER : drapeaux, un chemin, puis largeur et hauteur de la source (présentes aussi pour un lien d'image)
size_t linkLayerLength(const Cursor& c)
{
    Cursor p = c.at(c.pos);
    p.skip(4);
    p.stringBytes();
    p.skip(8);
    return p.pos - c.pos;
}

// La vraie taille de PROP_USER_UNIT : un flottant, un nombre et trois chaînes (XCF 21 et après) ou cinq ; mesurée
// sans avancer
size_t userUnitLength(const Cursor& c)
{
    Cursor p = c.at(c.pos);
    p.skip(8);
    for (int i = 0; i < 3; ++i) p.stringBytes();
    // Les deux formes de nom des anciens fichiers, quand elles y sont : une autre paire de chaînes avant la propriété
    // suivante. On en décide d'après la vraisemblance de l'en-tête qui suit.
    const size_t three = p.pos - c.pos;
    try {
        if (p.at(p.pos).u32() <= 64) return three;
    } catch (const XcfError&) {
    }
    p.stringBytes();
    p.stringBytes();
    return p.pos - c.pos;
}

// Une liste de propriétés, jusqu'à PROP_END (type 0). Les longueurs que GIMP écrit mal sont mesurées.
std::vector<Prop> props(Cursor& c)
{
    std::vector<Prop> out;
    for (;;) {
        const uint32_t kind = c.u32();
        size_t len = c.u32();
        if (kind == 0) return out;
        // La longueur de PROP_COLORMAP était fausse dans certaines versions (n + 4 pour 3n + 4 octets) : sa vraie taille
        // découle du nombre de couleurs. Celle de PROP_USER_UNIT est fausse partout ; celle de PROP_LINK_LAYER peut
        // manquer de quatre octets.
        if (kind == 1) len = 4 + static_cast<size_t>(c.at(c.pos).u32()) * 3;
        else if (kind == 24) len = userUnitLength(c);
        else if (kind == 48) len = linkLayerLength(c);
        if (len > kMaxPayload) fail(arg(arg(tr("la propriété %1 annonce %2 octets"), num(kind)), num(len)));
        const uint8_t* data = c.take(len);
        out.push_back({kind, data, len});
        if (out.size() > 4096) fail(tr("trop de propriétés"));
    }
}

// Les parasites d'un PROP_PARASITES (nom, données), dans l'ordre de première apparition ; un doublon plus loin
// l'emporte. Un enregistrement tronqué termine la liste.
std::vector<std::pair<std::string, std::pair<const uint8_t*, size_t>>> parasites(const Prop& p)
{
    std::vector<uint8_t> copy(p.data, p.data + p.size);
    std::vector<std::pair<std::string, std::pair<const uint8_t*, size_t>>> out;
    std::map<std::string, size_t> index;
    Cursor c{&copy, 0, false};
    while (c.pos < copy.size()) {
        try {
            std::string name = c.string();
            c.u32(); // drapeaux
            const size_t len = c.u32();
            const uint8_t* payload = c.take(len);
            const std::pair<const uint8_t*, size_t> data{p.data + (payload - copy.data()), len};
            if (const auto it = index.find(name); it != index.end()) out[it->second].second = data;
            else {
                index[name] = out.size();
                out.push_back({std::move(name), data});
            }
        } catch (const XcfError&) {
            break;
        }
    }
    return out;
}

struct XcfGuide {
    int32_t position;
    bool vertical;
};

// Un calque tel que GIMP l'a écrit
struct XcfLayer {
    uint32_t width = 0, height = 0;
    uint32_t type = 0; // 0 RVB, 1 RVBA, 2 gris, 3 gris + alpha, 4 indexé, 5 indexé + alpha
    std::string name;
    bool floating = false;
    float opacity = 1;
    uint32_t mode = 0;
    bool visible = true, lockAlpha = false, lockContent = false, lockPosition = false, applyMask = true;
    int32_t x = 0, y = 0;
    bool text = false, vector = false, link = false, group = false, expanded = true;
    std::vector<uint32_t> itemPath;
    uint32_t colorTag = 0;
    int32_t compositeMode = 0, compositeSpace = 0, blendSpace = 0;
    bool clipped = false;
    size_t effects = 0;
    size_t hierarchy = 0, mask = 0;
    bool hasAlpha() const { return type == 1 || type == 3 || type == 5; }
};

struct Pixels {
    uint32_t width = 0, height = 0;
    size_t channels = 0;
    std::vector<float> data;
};

struct TreeNode {
    size_t layer = 0;
    std::vector<TreeNode> children; // le plus haut d'abord
};

struct Tree {
    std::vector<TreeNode> roots;
    std::vector<size_t> tooDeep, misplaced;
};

struct Image {
    uint32_t version = 0, width = 0, height = 0;
    BaseType base = BaseType::Rgb;
    Precision precision;
    Compression compression = Compression::None;
    std::vector<std::array<uint8_t, 3>> colormap;
    std::optional<std::pair<float, float>> resolution;
    std::vector<XcfGuide> guides;
    std::vector<uint8_t> icc;
    std::optional<std::string> comment;
    size_t pathCount = 0;
    std::vector<XcfLayer> layers; // ordre du fichier : le plus haut d'abord
    std::vector<size_t> channels;

    // Les calques rangés d'après leurs chemins d'éléments, sans les sélections flottantes. Un calque sans chemin est au
    // niveau supérieur dans l'ordre du fichier ; un chemin qui ne mène à aucun groupe le met au niveau supérieur.
    Tree tree() const
    {
        Tree t;
        uint32_t position = 0;
        for (size_t index = 0; index < layers.size(); ++index) {
            const XcfLayer& l = layers[index];
            if (l.floating) continue;
            std::vector<uint32_t> path = l.itemPath.empty() ? std::vector<uint32_t>{position} : l.itemPath;
            ++position;
            if (path.size() > kMaxDepth) {
                t.tooDeep.push_back(index);
                path.resize(1);
            }
            const std::vector<uint32_t> parents(path.begin(), path.end() - 1);
            std::vector<TreeNode>* level = &t.roots;
            bool reachable = true;
            for (const uint32_t i : parents) {
                if (i >= level->size() || !layers[(*level)[i].layer].group) {
                    reachable = false;
                    break;
                }
                level = &(*level)[i].children;
            }
            if (!reachable) {
                t.misplaced.push_back(index);
                level = &t.roots;
            }
            level->push_back({index, {}});
        }
        return t;
    }
};

void imageProps(Cursor& c, Image& image)
{
    for (const Prop& p : props(c)) {
        switch (p.kind) {
        case 1: {
            const size_t n = std::min<size_t>(p.u32(), 256);
            for (size_t i = 0; i < n && 4 + i * 3 + 3 <= p.size; ++i) image.colormap.push_back({p.data[4 + i * 3], p.data[5 + i * 3], p.data[6 + i * 3]});
            break;
        }
        case 17:
            if (p.size == 0) fail(tr("propriété de compression vide"));
            if (p.data[0] > 2) fail(arg(tr("compression %1 inconnue"), num(p.data[0])));
            image.compression = p.data[0] == 0 ? Compression::None : p.data[0] == 1 ? Compression::Rle : Compression::Zlib;
            break;
        case 18:
            for (size_t i = 0; i + 5 <= p.size; i += 5) {
                const int32_t position = static_cast<int32_t>(beU32(p.data + i));
                const uint8_t o = p.data[i + 4];
                if (o != 1 && o != 2) continue;
                // Les fichiers d'avant la version 15 pouvaient garder des repères négatifs égarés
                if (position >= 0 || image.version >= 15) image.guides.push_back({position, o == 2});
            }
            break;
        case 19:
            if (const auto x = p.f32(0), y = p.f32(4); x && y) image.resolution = {{*x, *y}};
            break;
        case 21:
            for (const auto& [name, data] : parasites(p)) {
                if (name == "icc-profile" && data.second) image.icc.assign(data.first, data.first + data.second);
                else if (name == "gimp-comment") {
                    std::string s(reinterpret_cast<const char*>(data.first), data.second);
                    while (!s.empty() && s.back() == '\0') s.pop_back();
                    image.comment = s;
                }
            }
            break;
        case 23: image.pathCount += p.size >= 8 ? beU32(p.data + 4) : 0; break;
        case 25: image.pathCount += p.size >= 12 ? beU32(p.data + 8) : 0; break;
        default: break;
        }
    }
}

// La structure d'un calque en c
XcfLayer readLayer(Cursor c, const Image& image, size_t& metaBudget)
{
    XcfLayer l;
    l.width = c.u32();
    l.height = c.u32();
    l.type = c.u32();
    l.name = c.string();
    // Les noms recopiés comptent sur un budget de toute l'image : des pointeurs répétés vers un même grand nom ne
    // doivent pas en garder des copies sans fin
    if (l.name.size() > metaBudget) fail(tr("les métadonnées des calques dépassent la limite"));
    metaBudget -= l.name.size();
    const std::vector<Prop> lprops = props(c);
    l.hierarchy = c.ptr();
    l.mask = c.ptr();
    if (image.version >= 20)
        while (c.ptr() != 0)
            if (++l.effects > 1024) fail(tr("trop d'effets de calque"));
    if (l.type > 5) fail(arg(arg(tr("type de calque %1 inconnu pour « %2 »"), num(l.type)), l.name));
    const bool rgb = l.type <= 1;
    if (rgb != (image.base != BaseType::Gray) && image.base != BaseType::Indexed)
        fail(arg(tr("le calque « %1 » ne correspond pas au mode de couleur de l'image"), l.name));
    // PROP_FLOAT_OPACITY l'emporte sur PROP_OPACITY, quel que soit leur ordre
    std::optional<float> floatOpacity;
    for (const Prop& p : lprops) {
        const uint32_t v = p.u32();
        switch (p.kind) {
        case 5: l.floating = true; break;
        case 6: l.opacity = static_cast<float>(std::min<uint32_t>(v, 255)) / 255.f; break;
        case 33:
            if (const auto f = p.f32(); f && std::isfinite(*f)) floatOpacity = std::clamp(*f, 0.f, 1.f);
            break;
        case 7: l.mode = v; break;
        case 8: l.visible = v != 0; break;
        case 10: l.lockAlpha = v != 0; break;
        case 11: l.applyMask = v != 0; break;
        case 15:
            l.x = p.i32(0);
            l.y = p.i32(4);
            break;
        case 26: l.text = true; break;
        case 28: l.lockContent = v != 0; break;
        case 29: l.group = true; break;
        case 30:
            for (size_t i = 0; i + 4 <= p.size; i += 4) l.itemPath.push_back(beU32(p.data + i));
            if (l.itemPath.size() * 4 > metaBudget) fail(tr("les métadonnées des calques dépassent la limite"));
            metaBudget -= l.itemPath.size() * 4;
            break;
        case 31: l.expanded = (v & 1) != 0; break;
        case 32: l.lockPosition = v != 0; break;
        case 34: l.colorTag = v; break;
        case 35: l.compositeMode = p.i32(); break;
        case 36: l.compositeSpace = p.i32(); break;
        case 37: l.blendSpace = p.i32(); break;
        case 47: l.vector = true; break;
        case 48: l.link = true; break;
        case 21:
            for (const auto& [name, data] : parasites(p)) {
                if (name == "gimphoto-clipped") l.clipped = true;
                else if (name == "gimp-text-layer") l.text = true;
            }
            break;
        default: break;
        }
    }
    if (floatOpacity) l.opacity = *floatOpacity;
    return l;
}

// Une tuile RLE : un flux par octet du pixel, chacun de pixels octets
void rleDecode(const uint8_t* in, size_t n, size_t bpp, size_t pixels, std::vector<uint8_t>& out)
{
    out.assign(pixels * bpp, 0);
    size_t pos = 0;
    const auto byte = [&]() -> size_t {
        if (pos >= n) fail(tr("une tuile RLE est tronquée"));
        return in[pos++];
    };
    for (size_t b = 0; b < bpp; ++b) {
        size_t done = 0;
        while (done < pixels) {
            const size_t op = byte();
            size_t run = 0;
            bool verbatim = false;
            if (op <= 126) run = op + 1;
            else if (op == 127 || op == 128) {
                const size_t hi = byte(), lo = byte();
                run = hi * 256 + lo;
                verbatim = op == 128;
            } else {
                run = 256 - op;
                verbatim = true;
            }
            if (run > pixels - done) fail(tr("une suite RLE dépasse la fin de sa tuile"));
            // Une longue suite de longueur nulle consomme sans rien produire : travail que le budget ne compte pas
            if (run == 0) fail(tr("une suite RLE n'a pas de longueur"));
            if (verbatim) {
                if (run > n - pos) fail(tr("une tuile RLE est tronquée"));
                for (size_t i = 0; i < run; ++i) out[(done + i) * bpp + b] = in[pos + i];
                pos += run;
            } else {
                const uint8_t v = static_cast<uint8_t>(byte());
                for (size_t i = 0; i < run; ++i) out[(done + i) * bpp + b] = v;
            }
            done += run;
        }
    }
}

// Une tuile zlib : le premier flux complet (somme de contrôle vérifiée) doit donner exactement expected octets ; les
// octets qui suivent appartiennent à d'autres enregistrements
void zlibDecode(const uint8_t* in, size_t n, size_t expected, std::vector<uint8_t>& out)
{
    out.assign(expected + 1, 0);
    z_stream z{};
    if (inflateInit(&z) != Z_OK) fail(tr("zlib indisponible"));
    z.next_in = const_cast<Bytef*>(in);
    z.avail_in = static_cast<uInt>(std::min<size_t>(n, UINT32_MAX));
    z.next_out = out.data();
    z.avail_out = static_cast<uInt>(expected + 1);
    const int r = inflate(&z, Z_FINISH);
    const size_t produced = z.total_out;
    inflateEnd(&z);
    if (produced > expected) fail(tr("une tuile zlib dépasse sa taille décodée"));
    if (r != Z_STREAM_END) fail(r == Z_DATA_ERROR ? tr("tuile zlib abîmée") : tr("une tuile zlib est tronquée ou n'a pas de fin complète"));
    if (produced != expected) fail(tr("une tuile zlib est tronquée"));
    out.resize(expected);
}

void decodeTile(const uint8_t* in, size_t n, Compression c, size_t bpp, size_t pixels, std::vector<uint8_t>& out)
{
    const size_t expected = pixels * bpp;
    switch (c) {
    case Compression::None:
        if (n < expected) fail(tr("une tuile non compressée est tronquée"));
        out.assign(in, in + expected);
        return;
    case Compression::Zlib: zlibDecode(in, n, expected, out); return;
    case Compression::Rle: rleDecode(in, n, bpp, pixels, out); return;
    }
}

// Le premier niveau : un décalage croissant par tuile, puis un zéro. Vérifié avant toute allocation.
std::vector<size_t> tileOffsets(Cursor& level, size_t levelStart, size_t count)
{
    std::vector<size_t> tiles;
    tiles.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const size_t offset = level.ptr();
        if (offset == 0) fail(tr("la liste des tuiles s'arrête avant la dernière tuile"));
        if (offset >= level.b->size()) fail(tr("un pointeur de tuile sort du fichier"));
        if (!tiles.empty() && offset <= tiles.back()) fail(tr("les décalages des tuiles doivent croître"));
        tiles.push_back(offset);
    }
    if (level.ptr() != 0) fail(tr("la liste des tuiles n'a pas son zéro final"));
    for (const size_t o : tiles)
        if (o >= levelStart && o < level.pos) fail(tr("une tuile pointe dans sa propre table"));
    return tiles;
}

struct Xcf {
    const std::vector<uint8_t>* bytes = nullptr;
    bool wide = false;
    Image image;
    size_t metaBudget = kMaxMetadataBytes;

    Cursor at(size_t p) const { return {bytes, p, wide}; }

    // Une hiérarchie : les tuiles du premier niveau en flottants ; les pixels indexés deviennent du RVB
    Pixels hierarchy(size_t hptr, size_t sourceChannels, bool indexed, size_t& budget) const
    {
        const Precision precision = image.precision;
        Cursor c = at(hptr);
        const uint32_t w = c.u32(), h = c.u32();
        const size_t bpp = c.u32();
        if (w == 0 || h == 0 || w > kMaxSide || h > kMaxSide) fail(arg(arg(tr("taille d'élément %1 × %2 hors limites"), num(w)), num(h)));
        const size_t expectedBpp = sourceChannels * precision.bytes;
        if (bpp != expectedBpp) fail(arg(arg(tr("%1 octets par pixel au lieu de %2"), num(bpp)), num(expectedBpp)));
        const size_t channels = indexed ? sourceChannels + 2 : sourceChannels;
        const size_t count = static_cast<size_t>(w) * h * channels;
        if (count * 4 > budget) fail(tr("les calques dépassent la limite de pixels"));
        budget -= count * 4;
        const size_t lptr = c.ptr();
        if (lptr == hptr) fail(tr("une hiérarchie ne peut pas être son propre niveau"));
        Cursor l = at(lptr);
        if (l.u32() != w || l.u32() != h) fail(tr("le niveau ne correspond pas à sa hiérarchie"));
        const size_t across = (w + kXcfTile - 1) / kXcfTile, down = (h + kXcfTile - 1) / kXcfTile;
        const std::vector<size_t> tiles = tileOffsets(l, lptr, across * down);
        Pixels px{w, h, channels, std::vector<float>(count, 0.f)};
        const size_t stride = static_cast<size_t>(w) * channels;
        std::vector<uint8_t> raw;
        for (size_t i = 0; i < tiles.size(); ++i) {
            const size_t tx = i % across, ty = i / across;
            const size_t tw = std::min<size_t>(w - tx * kXcfTile, kXcfTile), th = std::min<size_t>(h - ty * kXcfTile, kXcfTile);
            const size_t end = i + 1 < tiles.size() ? tiles[i + 1] : bytes->size();
            decodeTile(bytes->data() + tiles[i], end - tiles[i], image.compression, bpp, tw * th, raw);
            for (size_t py = 0; py < th; ++py) {
                float* out = px.data.data() + (ty * kXcfTile + py) * stride + tx * kXcfTile * channels;
                for (size_t x = 0; x < tw; ++x) {
                    const uint8_t* pixel = raw.data() + (py * tw + x) * bpp;
                    float* dst = out + x * channels;
                    if (indexed) {
                        const uint8_t idx = pixel[0];
                        const std::array<uint8_t, 3> rgb = idx < image.colormap.size() ? image.colormap[idx] : std::array<uint8_t, 3>{idx, idx, idx};
                        for (int k = 0; k < 3; ++k) dst[k] = rgb[static_cast<size_t>(k)] / 255.f;
                        if (sourceChannels > 1) dst[3] = pixel[1] / 255.f;
                    } else {
                        for (size_t k = 0; k < channels; ++k) dst[k] = precision.sample(pixel + k * precision.bytes);
                    }
                }
            }
        }
        return px;
    }

    std::optional<Pixels> layerPixels(size_t index, size_t& budget) const
    {
        const XcfLayer& l = image.layers[index];
        if (l.hierarchy == 0) return std::nullopt;
        const size_t color = image.base == BaseType::Rgb ? 3 : 1;
        Pixels px = hierarchy(l.hierarchy, color + (l.hasAlpha() ? 1 : 0), image.base == BaseType::Indexed, budget);
        if (px.width != l.width || px.height != l.height)
            fail(arg(arg(arg(tr("les pixels du calque « %1 » font %2 au lieu de %3"), l.name), num(px.width) + " × " + num(px.height)),
                     num(l.width) + " × " + num(l.height)));
        return px;
    }

    // Une couche : le masque d'un calque, la sélection ou une couche alpha
    std::pair<std::pair<std::string, bool>, Pixels> channelAt(size_t ptr, size_t& budget)
    {
        Cursor c = at(ptr);
        c.u32();
        c.u32();
        std::string name = c.string();
        if (name.size() > metaBudget) fail(tr("les métadonnées des couches dépassent la limite"));
        metaBudget -= name.size();
        bool selection = false;
        for (const Prop& p : props(c)) selection = selection || p.kind == 4;
        const size_t hptr = c.ptr();
        // Une couche a toujours un échantillon par pixel, même dans une image indexée
        Pixels px = hierarchy(hptr, 1, false, budget);
        return {{std::move(name), selection}, std::move(px)};
    }

    void parse(const std::vector<uint8_t>& b)
    {
        bytes = &b;
        if (!isXcf(b)) fail(tr("ce n'est pas un fichier XCF"));
        Cursor c{&b, 9, false};
        const uint8_t* v = c.take(5);
        uint32_t version = 0;
        if (std::memcmp(v, "file\0", 5) == 0) version = 0;
        else if (v[0] == 'v' && std::isdigit(v[1]) && std::isdigit(v[2]) && std::isdigit(v[3]) && v[4] == 0)
            version = static_cast<uint32_t>((v[1] - '0') * 100 + (v[2] - '0') * 10 + (v[3] - '0'));
        else fail(tr("étiquette de version XCF inconnue"));
        wide = c.wide = version >= 11;
        image.version = version;
        image.width = c.u32();
        image.height = c.u32();
        const uint32_t base = c.u32();
        if (image.width == 0 || image.height == 0 || image.width > kMaxSide || image.height > kMaxSide)
            fail(arg(arg(arg(tr("le canevas de %1 × %2 doit faire de 1 à %3 pixels de côté"), num(image.width)), num(image.height)), num(kMaxSide)));
        if (static_cast<size_t>(image.width) * image.height * 16 > kMaxPixelBytes) fail(tr("le canevas dépasse la limite de 1 Gio"));
        if (version >= 4) image.precision = Precision::fromHeader(version, c.u32());
        if (base > 2) fail(arg(tr("type d'image %1 inconnu"), num(base)));
        image.base = base == 0 ? BaseType::Rgb : base == 1 ? BaseType::Gray : BaseType::Indexed;
        imageProps(c, image);
        const auto pointers = [&](size_t max, const std::string& what) {
            std::vector<size_t> out;
            for (;;) {
                const size_t p = c.ptr();
                if (p == 0) return out;
                out.push_back(p);
                if (out.size() > max) fail(arg(arg(tr("plus de %1 %2"), num(max)), what));
            }
        };
        const std::vector<size_t> layerPtrs = pointers(kMaxLayers, tr("calques"));
        image.channels = pointers(kMaxChannels, tr("couches"));
        if (version >= 18) {
            size_t n = 0;
            for (;;) {
                size_t p = 0;
                try {
                    p = c.ptr();
                } catch (const XcfError&) {
                    break;
                }
                if (p == 0 || ++n > kMaxChannels) break;
            }
            image.pathCount += n;
        }
        for (const size_t p : layerPtrs) image.layers.push_back(readLayer(at(p), image, metaBudget));
    }
};

// Les modes de GIMP (0 à 22 anciens, 23 et après depuis 2.10 ; 61 passe-transmission) ; note : le mode de GIMP qui
// s'ouvre autrement
struct GimpMode {
    BlendMode mode;
    const char* note;
};

GimpMode gimpMode(uint32_t m)
{
    using B = BlendMode;
    switch (m) {
    case 0: case 28: return {B::Normal, nullptr};
    case 1: return {B::Dissolve, nullptr};
    case 2: case 29: return {B::Normal, "Derrière"};
    case 3: case 30: return {B::Multiply, nullptr};
    case 4: case 31: return {B::Screen, nullptr};
    case 5: case 19: return {B::SoftLight, "Lumière douce (ancien)"};
    case 45: return {B::SoftLight, "Lumière douce"};
    case 23: return {B::Overlay, nullptr};
    case 6: case 32: return {B::Difference, nullptr};
    case 7: case 33: return {B::Add, nullptr};
    case 8: case 34: return {B::Subtract, nullptr};
    case 9: case 35: return {B::Darken, nullptr};
    case 10: case 36: return {B::Lighten, nullptr};
    case 11: case 37: return {B::Hue, "Teinte TSV"};
    case 12: case 38: return {B::Saturation, "Saturation TSV"};
    case 13: case 39: return {B::Color, "Couleur TSL"};
    case 14: case 40: return {B::Luminosity, "Valeur TSV"};
    case 15: case 41: return {B::Divide, nullptr};
    case 16: case 42: return {B::ColorDodge, nullptr};
    case 17: case 43: return {B::ColorBurn, nullptr};
    case 18: case 44: return {B::HardLight, nullptr};
    case 20: case 46: return {B::Normal, "Extraction de grain"};
    case 21: case 47: return {B::Normal, "Fusion de grain"};
    case 22: case 57: return {B::Normal, "Effacement de couleur"};
    case 24: return {B::Hue, "Teinte LCh"};
    case 25: return {B::Saturation, "Chroma LCh"};
    case 26: return {B::Color, "Couleur LCh"};
    case 27: return {B::Luminosity, "Luminosité LCh"};
    case 48: return {B::VividLight, nullptr};
    case 49: return {B::PinLight, nullptr};
    case 50: return {B::LinearLight, nullptr};
    case 51: return {B::HardMix, nullptr};
    case 52: return {B::Exclusion, nullptr};
    case 53: return {B::LinearBurn, nullptr};
    case 54: return {B::DarkerColor, "Assombrir la luma seulement"};
    case 55: return {B::LighterColor, "Éclaircir la luma seulement"};
    case 56: return {B::Luminosity, "Luminance"};
    case 58: return {B::Normal, "Effacer"};
    case 59: return {B::Normal, "Fusionner"};
    case 60: return {B::Normal, "Scinder"};
    case 61: return {B::PassThrough, nullptr};
    default: return {B::Normal, "inconnu"};
    }
}

const char* modeName(BlendMode m)
{
    switch (m) {
    case BlendMode::SoftLight: return "Lumière tamisée";
    case BlendMode::Hue: return "Teinte";
    case BlendMode::Saturation: return "Saturation";
    case BlendMode::Color: return "Couleur";
    case BlendMode::Luminosity: return "Luminosité";
    case BlendMode::DarkerColor: return "Couleur plus foncée";
    case BlendMode::LighterColor: return "Couleur plus claire";
    default: return "Normal";
    }
}

// Étiquette de GIMP (0 aucune, 1 bleu, 2 vert, 3 jaune, 4 orange, 5 brun, 6 rouge, 7 violet, 8 gris) vers la couleur
// du panneau Calques (1 Rouge, 2 Orange, 3 Jaune, 4 Vert, 6 Bleu, 10 Violet, 11 Gris) ; le brun n'a pas d'équivalent
uint8_t labelColor(uint32_t tag)
{
    switch (tag) {
    case 1: return 6;
    case 2: return 4;
    case 3: return 3;
    case 4: return 2;
    case 6: return 1;
    case 7: return 10;
    case 8: return 11;
    default: return 0;
    }
}

struct Mapper {
    Xcf& xcf;
    Document& doc;
    size_t budget = kMaxPixelBytes;
    size_t clippedToBackdrop = 0;
    bool linearCompositing = false;
    bool toLinear = false; // flottants en gamma : ramenés en lumière linéaire, celle des documents 32 bits
    Warnings warnings;

    // Pose des pixels (gris, gris + alpha, RVB ou RVBA) en (x, y) ; les tuiles gardées sont retirées du budget
    void writePixels(TileBuffer& b, const Pixels& px, int x, int y, bool coverage)
    {
        const int64_t right = int64_t(x) + px.width, bottom = int64_t(y) + px.height;
        if (right > INT32_MAX || bottom > INT32_MAX) fail(tr("décalage hors limites"));
        const PixelFormat f = doc.color.format;
        const size_t perTile = static_cast<size_t>(kTile) * kTile * (coverage ? 4 + (f.sample == SampleType::U8 ? 0 : 2 * sampleBytes(f.sample))
                                                                              : 4 + (f.plainRgb8() ? 0 : static_cast<size_t>(f.pixelBytes())));
        const int64_t tx0 = floorDiv(x, kTile), ty0 = floorDiv(y, kTile), tx1 = floorDiv(static_cast<int>(right - 1), kTile),
                      ty1 = floorDiv(static_cast<int>(bottom - 1), kTile);
        if (static_cast<size_t>((tx1 - tx0 + 1) * (ty1 - ty0 + 1)) * perTile > budget) fail(tr("les calques dépassent la limite de pixels de 1 Gio"));
        const size_t before = b.allocatedTiles();
        const size_t n = px.channels;
        const int w = static_cast<int>(px.width);
        constexpr int kBand = 256;
        std::vector<float> band;
        for (int y0 = 0; y0 < static_cast<int>(px.height); y0 += kBand) {
            const int h = std::min<int>(kBand, static_cast<int>(px.height) - y0);
            const Rect r{x, y + y0, w, h};
            const float* src = px.data.data() + static_cast<size_t>(y0) * px.width * n;
            const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
            if (coverage) {
                band.assign(src, src + count);
                writeCoverage(b, f.sample, r, band.data());
                continue;
            }
            band.resize(count * 4);
            for (size_t i = 0; i < count; ++i) {
                const float* s = src + i * n;
                float* d = band.data() + i * 4;
                if (n <= 2) d[0] = d[1] = d[2] = s[0];
                else d[0] = s[0], d[1] = s[1], d[2] = s[2];
                d[3] = n == 2 || n == 4 ? s[n - 1] : 1.f;
                if (toLinear)
                    for (int k = 0; k < 3; ++k) d[k] = d[k] < 0 ? -srgbToLinear(-d[k]) : srgbToLinear(d[k]);
            }
            writeRgba(b, f.plainRgb8() ? nullptr : &doc.color, r, band.data());
        }
        b.pruneEmpty();
        const size_t added = b.allocatedTiles() > before ? b.allocatedTiles() - before : 0;
        budget = added * perTile > budget ? 0 : budget - added * perTile;
    }

    Layer layer(size_t index, int depth)
    {
        const XcfLayer& s = xcf.image.layers[index];
        const std::string& name = s.name;
        const GimpMode gm = gimpMode(s.mode);
        if (gm.note)
            warnings.layer(name, arg(arg(tr("utilise le mode %1 de GIMP, qui s'ouvre en mode %2"), "« " + tr(gm.note) + " »"), tr(modeName(gm.mode))));
        switch (std::abs(s.compositeMode)) {
        case 2: ++clippedToBackdrop; break;
        case 3: warnings.layer(name, tr("se compose en « Découper vers le calque », ce qui n'est pas reproduit")); break;
        case 4: warnings.layer(name, tr("se compose en « Intersection », ce qui n'est pas reproduit")); break;
        default: break;
        }
        if (s.text) warnings.layer(name, tr("est un calque de texte et s'ouvre en pixels"));
        if (s.vector) warnings.layer(name, tr("est un calque vectoriel et s'ouvre en pixels"));
        if (s.link) warnings.layer(name, tr("est un calque lié et s'ouvre en pixels"));
        if (s.effects > 0) warnings.layer(name, arg(tr("a %1 effet(s) de calque (filtres non destructifs) qui ne sont pas appliqués"), num(s.effects)));

        Layer l;
        l.name = name;
        l.depth = depth;
        if (s.group) {
            l.group = true;
            l.expanded = s.expanded;
            l.blend = gm.mode;
        } else {
            l.blend = gm.mode == BlendMode::PassThrough ? BlendMode::Normal : gm.mode;
        }
        l.opacity = static_cast<uint8_t>(std::lround(std::clamp(s.opacity, 0.f, 1.f) * 255));
        l.visible = s.visible;
        if (s.lockAlpha) l.locks |= LockTransparency;
        if (s.lockContent) l.locks |= LockPixels;
        if (s.lockPosition) l.locks |= LockPosition;
        l.color = labelColor(s.colorTag);
        l.clipped = s.clipped;
        if (!s.group && s.hierarchy != 0) {
            const std::optional<Pixels> px = xcf.layerPixels(index, budget);
            if (!px) fail(tr("les pixels du calque manquent"));
            // Sans couche alpha dans le fichier, le calque est opaque : ses pixels transparents sont verrouillés
            if (!s.hasAlpha()) l.locks |= LockTransparency;
            writePixels(l.pixels, *px, s.x, s.y, false);
        }
        if (s.mask != 0) {
            auto [info, px] = xcf.channelAt(s.mask, budget);
            LayerMask mask(0);
            mask.enabled = s.applyMask;
            writePixels(mask.pixels, px, s.x, s.y, true);
            l.mask = std::move(mask);
        }
        const bool linear = std::abs(s.compositeSpace) == 1 || std::abs(s.blendSpace) == 1;
        linearCompositing = linearCompositing || linear;
        return l;
    }

    // Les nœuds (le plus haut d'abord) ajoutés à out du bas vers le haut, un groupe juste après ses enfants
    void build(const std::vector<TreeNode>& nodes, int depth, std::vector<Layer>& out)
    {
        for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
            Layer l = layer(it->layer, depth);
            if (l.group) build(it->children, depth + 1, out);
            out.push_back(std::move(l));
        }
    }
};

// Un calque écrêté doit avoir un frère sous lui (sinon il est libéré)
void settleClipping(std::vector<Layer>& layers)
{
    for (size_t i = 0; i < layers.size(); ++i) {
        if (!layers[i].clipped) continue;
        bool below = false;
        for (size_t j = i; j-- > 0;) {
            if (layers[j].depth < layers[i].depth) break;
            if (layers[j].depth == layers[i].depth) {
                below = true;
                break;
            }
        }
        if (!below) layers[i].clipped = false;
    }
}

} // namespace

bool isXcf(const std::vector<uint8_t>& bytes) { return bytes.size() >= 9 && std::memcmp(bytes.data(), "gimp xcf ", 9) == 0; }

bool isGzippedXcf(const std::string& name, const std::vector<uint8_t>& bytes)
{
    std::string lower = name.substr(name.find_last_of("/\\") == std::string::npos ? 0 : name.find_last_of("/\\") + 1);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto ends = [&](const std::string& s) { return lower.size() >= s.size() && lower.compare(lower.size() - s.size(), s.size(), s) == 0; };
    return bytes.size() >= 2 && bytes[0] == 0x1f && bytes[1] == 0x8b && (ends(".xcf.gz") || ends(".xcfgz"));
}

bool gunzipXcf(const std::vector<uint8_t>& bytes, std::vector<uint8_t>& out, std::string& error)
{
    out.clear();
    z_stream z{};
    if (inflateInit2(&z, 15 + 16) != Z_OK) {
        error = tr("zlib indisponible");
        return false;
    }
    z.next_in = const_cast<Bytef*>(bytes.data());
    z.avail_in = static_cast<uInt>(std::min<size_t>(bytes.size(), UINT32_MAX));
    int r = Z_OK;
    try {
        while (r != Z_STREAM_END) {
            const size_t have = out.size();
            if (have > kMaxInflated) break;
            out.resize(have + (size_t(1) << 20));
            z.next_out = out.data() + have;
            z.avail_out = static_cast<uInt>(out.size() - have);
            r = inflate(&z, Z_NO_FLUSH);
            out.resize(out.size() - z.avail_out);
            if (r != Z_OK && r != Z_STREAM_END) break;
            if (r == Z_OK && z.avail_in == 0 && z.avail_out != 0) {
                r = Z_BUF_ERROR;
                break;
            }
        }
    } catch (const std::bad_alloc&) {
        inflateEnd(&z);
        error = tr("mémoire insuffisante");
        return false;
    }
    inflateEnd(&z);
    if (out.size() > kMaxInflated) {
        error = tr("le fichier compressé dépasse 1 Gio une fois décompressé");
        out.clear();
        return false;
    }
    if (r != Z_STREAM_END) {
        error = tr("flux gzip abîmé ou tronqué");
        out.clear();
        return false;
    }
    return true;
}

bool readXcf(const std::vector<uint8_t>& input, Document& doc, std::string& error, std::vector<std::string>* warningsOut)
{
    std::vector<uint8_t> inflated;
    const std::vector<uint8_t>* bytes = &input;
    if (input.size() >= 2 && input[0] == 0x1f && input[1] == 0x8b) {
        std::string why;
        if (!gunzipXcf(input, inflated, why)) {
            error = arg(tr("fichier XCF invalide : %1"), why);
            return false;
        }
        bytes = &inflated;
    }
    try {
        Xcf xcf;
        xcf.parse(*bytes);
        const Image& image = xcf.image;
        const bool gray = image.base == BaseType::Gray;
        const Precision p = image.precision;
        const SampleType depth = p.isFloat ? SampleType::F32 : p.bytes == 1 ? SampleType::U8 : SampleType::U16;
        Document out(static_cast<int>(image.width), static_cast<int>(image.height));
        out.color.format = {gray ? ColorMode::Grayscale : ColorMode::Rgb, depth};
        Mapper m{xcf, out, kMaxPixelBytes, 0, false, false, {}};
        if (image.version > kKnownVersion)
            m.warnings.note(arg(arg(tr("la version %1 du XCF est plus récente que ce lecteur (version %2) ; les parties inconnues ont été sautées"), num(image.version)),
                                num(kKnownVersion)));
        if (image.base == BaseType::Indexed) m.warnings.note(tr("l'image en couleurs indexées s'ouvre en RVB"));
        if (!p.isFloat && p.bytes == 4) m.warnings.note(tr("les échantillons entiers de 32 bits s'ouvrent en 16 bits"));
        for (const XcfLayer& l : image.layers)
            if (l.floating) m.warnings.layer(l.name, tr("est une sélection flottante et n'a pas été importée (ancrez-la d'abord dans GIMP)"));

        // Profil : la lumière linéaire prend le sRVB ou le gris linéaire ; les flottants en gamma passent en lumière
        // linéaire, celle des documents 32 bits, avec la version linéaire du profil du fichier
        IccProfilePtr icc;
        if (!image.icc.empty()) {
            icc = IccProfile::parse(image.icc);
            if (!icc || icc->space() != (gray ? IccSpace::Gray : IccSpace::Rgb)) {
                m.warnings.note(tr("le profil ICC du fichier est illisible ou ne correspond pas au mode de l'image ; il est ignoré"));
                icc = nullptr;
            }
        }
        if (p.linear) {
            if (icc) m.warnings.note(gray ? tr("le profil de l'image en lumière linéaire a été remplacé par le gris linéaire")
                                          : tr("le profil de l'image en lumière linéaire a été remplacé par le sRVB linéaire"));
            out.color.setProfile(gray ? linearGray() : IccProfile::builtin("linear-srgb"));
        } else if (p.isFloat) {
            m.toLinear = true;
            if (icc) out.color.setProfile(withCurve(icc, true, icc->description() + " (Linear)"));
        } else if (icc) {
            out.color.setProfile(icc);
        }

        const Tree tree = image.tree();
        for (const size_t i : tree.tooDeep)
            m.warnings.layer(image.layers[i].name, tr("est imbriqué plus profondément que le lecteur ne l'accepte et a été placé au niveau supérieur"));
        for (const size_t i : tree.misplaced)
            m.warnings.layer(image.layers[i].name, tr("a un chemin d'élément qui ne mène à aucun groupe ; il s'ouvre au niveau supérieur"));
        std::vector<Layer> layers;
        m.build(tree.roots, 0, layers);
        settleClipping(layers);

        Mask selection;
        for (size_t i = 0; i < image.channels.size(); ++i) {
            auto [info, px] = xcf.channelAt(image.channels[i], m.budget);
            if (info.second) {
                std::vector<uint8_t> v(static_cast<size_t>(out.width()) * static_cast<size_t>(out.height()), 0);
                for (uint32_t y = 0; y < std::min<uint32_t>(px.height, image.height); ++y)
                    for (uint32_t x = 0; x < std::min<uint32_t>(px.width, image.width); ++x)
                        v[static_cast<size_t>(y) * image.width + x] =
                            static_cast<uint8_t>(std::lround(std::clamp(px.data[static_cast<size_t>(y) * px.width + x], 0.f, 1.f) * 255));
                selection = Mask::fromBytes(out.width(), out.height(), v.data(), out.width());
            } else {
                AlphaChannel ch;
                ch.name = info.first;
                m.writePixels(ch.plane.pixels, px, 0, 0, true);
                out.channels.push_back(std::move(ch));
            }
        }

        if (image.resolution && image.resolution->first > 0 && image.resolution->first < 1e6f) {
            const double x = image.resolution->first, y = image.resolution->second;
            out.resolution = x;
            if (std::abs(x - y) >= 0.01)
                m.warnings.note(arg(arg(tr("la résolution verticale (%1 ppp) diffère de l'horizontale (%2 ppp) ; le document garde %2 ppp dans les deux sens"),
                                        decimal(y)),
                                    decimal(x)));
        }
        for (const XcfGuide& g : image.guides) out.guides.push_back({g.vertical, static_cast<double>(g.position), std::nullopt});
        if (image.comment && !image.comment->empty()) out.info.description = *image.comment;
        if (image.pathCount > 0) m.warnings.note(arg(tr("%1 tracé(s) n'ont pas été importés"), num(image.pathCount)));
        const auto bottom = std::find_if(layers.begin(), layers.end(), [](const Layer& l) { return l.depth == 0; });
        if (m.clippedToBackdrop > 0 && bottom != layers.end() && (!(bottom->locks & LockTransparency) || bottom->group))
            m.warnings.note(arg(tr("%1 calque(s) utilisent un mode que GIMP découpe sur les calques du dessous ; là où ils sont transparents, GIMP ne "
                                   "montre rien et Imagine montre le calque"),
                                num(m.clippedToBackdrop)));
        if (!p.linear && m.linearCompositing)
            m.warnings.note(tr("GIMP compose cette image en lumière linéaire ; Imagine la compose en RVB encodé en gamma, les fusions et les bords "
                               "adoucis diffèrent un peu"));
        if (layers.empty()) {
            m.warnings.note(tr("le fichier XCF n'a pas de calque"));
            out.addLayer(tr("Calque 1"));
            out.setSelection(std::move(selection));
        } else {
            const int active = static_cast<int>(layers.size()) - 1;
            out.restore(std::move(layers), active, std::move(selection));
            out.refreshGroupLocks();
        }
        doc = std::move(out);
        if (warningsOut) *warningsOut = m.warnings.finish();
        return true;
    } catch (const XcfError& e) {
        error = arg(tr("fichier XCF invalide : %1"), e.what());
    } catch (const std::bad_alloc&) {
        error = tr("fichier XCF invalide : mémoire insuffisante");
    } catch (const std::length_error&) {
        error = tr("fichier XCF invalide : mémoire insuffisante");
    }
    return false;
}

} // namespace img
