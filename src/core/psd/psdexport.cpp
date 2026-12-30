#include "psdmap.h"
#include "psdpixels.h"
#include "psdplanes.h"
#include "vogk.h"

#include "../colormode.h"
#include "../displacelink.h"
#include "../dynamicmask.h"
#include "../propertylink.h"
#include "../geometry.h"
#include "../imagefile.h"
#include "../layermask.h"
#include "../parallel.h"
#include "../tifflayers.h"
#include "../paintnetblend.h"
#include "../smartobject.h"
#include "../translate.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <new>
#include <optional>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace img::psd {

void putBlock(std::vector<Block>& blocks, std::string_view key, Bytes data)
{
    for (Block& b : blocks)
        if (b.key == key) {
            b.data = share(std::move(data));
            return;
        }
    blocks.push_back({"8BIM", std::string(key), share(std::move(data))});
}

namespace {

constexpr uint64_t kMaxPsdSize = uint64_t{2} << 30, kSizeMargin = 1 << 20;

// Blocs qui donnaient au calque un contenu qu'il n'a plus : un calque de pixels qui les garderait se relirait comme avant.
constexpr std::string_view kContentKeys[] = {"SoCo", "GdFl", "PtFl", "SoLd", "PlLd", "SoLE", "TySh", "tySh", "vscg", "CgEd"};
constexpr std::string_view kEffectKeys[] = {"lmfx", "lfx2", "lfxs", "lrFX"};
constexpr std::string_view kFillKeys[] = {"SoCo", "GdFl", "PtFl"};

template <class List> bool holds(const List& list, std::string_view key) { return std::find(std::begin(list), std::end(list), key) != std::end(list); }

void dropBlocks(std::vector<Block>& raw, auto&& stale)
{
    std::erase_if(raw, [&](const Block& b) { return stale(std::string_view(b.key)); });
}

Bytes word(uint32_t v)
{
    Writer w;
    w.u32(v);
    return std::move(w.out);
}

Mode fileMode(ColorMode m)
{
    switch (m) {
    case ColorMode::Grayscale:
    case ColorMode::Bitmap: return Mode::Gray;
    case ColorMode::Duotone: return Mode::Duotone;
    case ColorMode::Cmyk: return Mode::Cmyk;
    case ColorMode::Lab: return Mode::Lab;
    case ColorMode::Multichannel: return Mode::Multichannel;
    default: return Mode::Rgb;
    }
}

// ---------------------------------------------------------------- image fusionnée

// Un seul calque ordinaire : l'image du document est faite de ses pixels
const Layer* soleLayer(const Document& doc)
{
    if (doc.layerCount() != 1) return nullptr;
    const Layer& l = doc.layer(0);
    return l.hasPixels() && l.visible && l.opacity == 255 && l.fillOpacity == 255 && l.blend == BlendMode::Normal && !l.mask && !l.vmask && !l.style &&
                   l.advanced.isDefault()
               ? &l
               : nullptr;
}

// Seul endroit qui compose : l'image du document entier, une rangée de tuiles à la fois, au format du document et aussi précise
// que le compositeur le permet. make(tuiles, zone) dans le fil qui a composé la rangée, plusieurs à la fois ; each(son résultat,
// zone) dans l'ordre et dans le fil appelant. Les tuiles sont à leur place dans le document
// seen(rangées, y, n) : les mêmes en RVBA 8 bits prémultiplié, d'un document RVB 8 bits seulement
template <class M, class F> void composeBands(const Document& doc, M make, F each, const std::function<void(const uint8_t*, int, int)>& seen = {})
{
    const ColorMode m = doc.color.format.mode;
    const bool exact = !doc.color.format.plainRgb8() && m != ColorMode::Indexed && m != ColorMode::Bitmap && m != ColorMode::Multichannel;
    const auto rowOf = [&](int k) { return Rect{0, k * kTile, doc.width(), std::min(kTile, doc.height() - k * kTile)}; };
    const auto compose = [&](const Rect& r) {
        TileBuffer out;
        if (exact) {
            std::vector<float> v(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * static_cast<size_t>(doc.color.format.channels()), 0.f);
            mergedNative(doc, r, v.data());
            writeNative(out, doc.color, r, v.data());
        } else {
            std::vector<uint8_t> band(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4, 0);
            doc.composite(r, band.data(), r.w * 4);
            if (seen && doc.color.format.plainRgb8()) seen(band.data(), r.y, r.h);
            out.writeRect(r, band.data(), r.w * 4);
        }
        return make(std::move(out), r);
    };
    // Autant de rangées à la fois que de cœurs, sans que leurs pixels en virgule flottante passent un demi-gigaoctet
    const int rows = (doc.height() + kTile - 1) / kTile;
    const size_t bytes = static_cast<size_t>(doc.width()) * kTile * 4 * sizeof(float);
    const int atOnce = static_cast<int>(std::clamp<size_t>((size_t{512} << 20) / bytes, 1, threadCount()));
    for (int from = 0; from < rows; from += atOnce) {
        cancellationPoint();
        const int n = std::min(atOnce, rows - from);
        std::vector<std::optional<decltype(compose(Rect{}))>> made(static_cast<size_t>(n));
        std::vector<std::exception_ptr> failed(static_cast<size_t>(n));
        onThreads(n, [&](int k) {
            const CancelScope none(nullptr); // rien ne sort d'un fil par une exception
            std::optional<SerialScope> alone;
            if (n > 1) alone.emplace();
            try {
                made[static_cast<size_t>(k)] = compose(rowOf(from + k));
            } catch (...) {
                failed[static_cast<size_t>(k)] = std::current_exception();
            }
        });
        for (const std::exception_ptr& e : failed)
            if (e) std::rethrow_exception(e);
        for (int k = 0; k < n; ++k) each(*made[static_cast<size_t>(k)], rowOf(from + k));
    }
}

// L'image du document entier, en tuiles, et la zone à y prendre. Un seul calque ordinaire : ses pixels, sans copie.
std::pair<TileBuffer, Rect> mergedImage(const Document& doc)
{
    if (const Layer* l = soleLayer(doc)) return {l->pixels, doc.bounds().translated(-l->x, -l->y)};
    TileBuffer out;
    composeBands(doc, [](TileBuffer band, const Rect&) { return band; }, [&](const TileBuffer& band, const Rect&) {
        for (const auto& [key, t] : band.tiles()) out.setTile(tileKeyX(key), tileKeyY(key), t);
    });
    return {std::move(out), doc.bounds()};
}

// Les couches posées sur du blanc, comme le fichier les range (encres à l'envers : le blanc y vaut aussi le maximum).
void matteOnWhite(uint8_t* plane, View alpha, const DocumentColor& color, int channel)
{
    const int depth = sampleDepth(color.format.sample);
    const size_t step = static_cast<size_t>(depth) / 8;
    const bool chroma = color.format.mode == ColorMode::Lab && channel > 0;
    for (size_t i = 0; i < alpha.size(); i += step) {
        uint8_t* p = plane + i;
        if (depth == 8) {
            const int a = alpha[i], white = chroma ? 128 : 255;
            if (a < 255) *p = static_cast<uint8_t>((*p * a + white * (255 - a) + 127) / 255);
        } else if (depth == 16) {
            const uint32_t a = static_cast<uint32_t>(alpha[i] << 8 | alpha[i + 1]), white = chroma ? 32768 : 65535;
            if (a == 65535) continue;
            const uint64_t v = (uint64_t{static_cast<uint32_t>(p[0] << 8 | p[1])} * a + uint64_t{white} * (65535 - a) + 32767) / 65535;
            p[0] = static_cast<uint8_t>(v >> 8), p[1] = static_cast<uint8_t>(v);
        } else {
            const auto get = [](const uint8_t* q) { return Reader(View(q, 4)).f32(); };
            const float a = get(alpha.data() + i);
            if (a >= 1) continue;
            Writer w;
            w.f32(get(p) * a + (chroma ? 128.f / 255 : 1.f) * (1 - a));
            std::copy(w.out.begin(), w.out.end(), p);
        }
    }
}

// Un plan d'un tampon de tuiles, lu au moment de l'écrire. Les tuiles sont partagées : le document peut changer entre-temps.
// white : posé sur du blanc
PlaneSource planeOf(std::shared_ptr<const TileBuffer> tiles, const DocumentColor& color, Rect area, int channel, bool white = false)
{
    return {area.w, area.h, sampleDepth(color.format.sample), [=](int y, int n, uint8_t* out) {
                const Rect r{area.x, area.y + y, area.w, n};
                takePlane(*tiles, color, r, channel, out);
                if (!white || channel == color.format.colors()) return;
                Bytes alpha(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * static_cast<size_t>(sampleBytes(color.format.sample)));
                takePlane(*tiles, color, r, color.format.colors(), alpha.data());
                matteOnWhite(out, alpha, color, channel);
            }};
}
PlaneSource maskPlane(const TileBuffer& tiles, Rect area, int depth, bool invert = false)
{
    return {area.w, area.h, depth, [=, shared = std::make_shared<const TileBuffer>(tiles)](int y, int n, uint8_t* out) {
                takeMask(*shared, {area.x, area.y + y, area.w, n}, depth, invert, out);
            }};
}
Channel laterChannel(int id, Compression c, PlaneSource plane)
{
    Channel out;
    out.id = id;
    out.compression = static_cast<uint16_t>(c);
    out.plane = std::make_shared<const PlaneSource>(std::move(plane));
    return out;
}

// ---------------------------------------------------------------- calques

class Writing {
public:
    explicit Writing(Export& out) : out_(out), doc_(out.doc) {}
    void run();
    void forTiff(bool zip, bool alpha) {
        tiff_ = true;
        zip_ = zip;
        merged_.alpha = alpha;
        run();
    }

private:
    void flat(); // couleurs indexées et bitmap : une image sans calque
    void inks(); // multicouche
    void ids();
    void layers();
    void divider();
    void record(const Layer& l);
    void frameRecords(const Layer& l, Bytes data);
    std::vector<Block> content(const Layer& l);
    void pixels(LayerRecord& r, const Layer& l);
    void mask(LayerRecord& r, const Layer& l);
    void emptyChannels(LayerRecord& r);
    void merged();
    bool reuseMerged(const MergedSource& source);
    void patterns();
    void dynamicNote(const Layer& l) { note(l, translate("core", "un PSD ne connaît pas les masques dynamiques : il garde leurs valeurs d'aujourd'hui. Conservez un fichier Imagine pour qu'ils suivent l'image").c_str()); }
    void linkNotes()
    {
        if (!sharesProperties(doc_.layers())) return;
        for (const Layer& l : doc_.layers())
            if (l.shared) note(l, translate("core", "un PSD ne connaît pas les calques liés par propriété : ce calque y a son propre contenu. Conservez un fichier Imagine pour garder le lien").c_str());
    }
    void note(const Layer& l, const char* message) { out_.warn(layerNote(l.name, message)); }
    std::pair<std::vector<const AlphaChannel*>, int> extraChannels(int room);

    bool tiff_ = false, zip_ = false;
    Compression layerCompression() const
    {
        if (tiff_) return zip_ ? Compression::Zip : Compression::Rle;
        return color_.format.sample == SampleType::F32 ? Compression::ZipPrediction : Compression::Rle;
    }
    Export& out_;
    const Document& doc_;
    DocumentColor color_; // format des pixels dans le fichier
    MergedInfo merged_;
    Writer links_;
};

void Writing::ids()
{
    std::unordered_set<uint32_t> used;
    for (const Layer& l : doc_.layers())
        if (l.psd && l.psd->id && used.insert(l.psd->id).second) out_.ids.emplace(l.uid, l.psd->id);
    uint32_t next = 1;
    for (const Layer& l : doc_.layers()) {
        if (out_.ids.contains(l.uid)) continue;
        while (used.contains(next)) ++next;
        used.insert(next);
        out_.ids.emplace(l.uid, next);
    }
    out_.nextId = used.empty() ? 0 : *std::max_element(used.begin(), used.end());
}

void Writing::emptyChannels(LayerRecord& r)
{
    r.rect = {};
    r.channels.clear();
    for (int c = -1; c < color_.format.colors(); ++c) r.channels.push_back(encodeChannel(c, Compression::Raw, {}, 0, 0, out_.file.header.depth, out_.file.header.big));
}

void Writing::pixels(LayerRecord& r, const Layer& l)
{
    Rect area = contentBounds(l);
    if (area.empty()) return emptyChannels(r);
    // Le cadre lu sert encore tant que les pixels y tiennent : ses marges vides ne sont pas rognées (PhotoCraft #10809)
    if (l.psd && !l.psd->rect.empty() && l.psd->rect.united(area) == l.psd->rect &&
        static_cast<int64_t>(l.psd->rect.w) * l.psd->rect.h <= int64_t{1} << 28) area = l.psd->rect;
    if (area.w > kMaxSide || area.h > kMaxSide) {
        note(l, translate("core", "trop grand pour un fichier PSD ; ses pixels ne sont pas enregistrés").c_str());
        return emptyChannels(r);
    }
    const auto tiles = std::make_shared<const TileBuffer>(l.pixels);
    const Rect in = area.translated(-l.x, -l.y);
    const Compression c = layerCompression();
    r.rect = area;
    const bool full = l.background && opaque(*tiles, color_, in);
    for (int id = full ? 0 : -1; id < color_.format.colors(); ++id)
        r.channels.push_back(laterChannel(id, c, planeOf(tiles, color_, in, id < 0 ? color_.format.colors() : id)));
}

void Writing::mask(LayerRecord& r, const Layer& l)
{
    // Un PSD n'a qu'un masque de fusion par calque : les masques composés y sont fondus en un seul, au même résultat
    if (l.mask && (l.mask->composed() || l.mask->inverted)) {
        if (hasDynamicMask(l)) dynamicNote(l);
        if (l.mask->composed()) note(l, translate("core", "un PSD n'a qu'un masque de fusion par calque : les masques composés sont fusionnés en un seul").c_str());
        Layer one;
        one.name = l.name;
        one.mask = mergedMask(*l.mask, doc_.bounds());
        one.vmask = l.vmask;
        return mask(r, one);
    }
    if (l.mask && l.mask->dynamic) dynamicNote(l);
    MaskRecord m;
    m.rect = {};
    const auto density = [](float d) -> std::optional<uint8_t> {
        if (d >= 1) return std::nullopt;
        return static_cast<uint8_t>(std::lround(std::max(d, 0.f) * 255));
    };
    const auto feather = [](float f) -> std::optional<double> {
        if (f <= 0) return std::nullopt;
        return f;
    };
    if (l.mask) {
        m.userDensity = density(l.mask->density);
        m.userFeather = feather(l.mask->feather);
    }
    if (l.vmask) {
        m.vectorDensity = density(l.vmask->density);
        m.vectorFeather = feather(l.vmask->feather);
    }
    const bool parameters = m.userDensity || m.userFeather || m.vectorDensity || m.vectorFeather;
    if (!l.mask && !parameters) return;
    if (parameters) m.flags |= maskflag::Parameters;
    if (l.mask) {
        const Rect area = maskBounds(l.mask->pixels);
        const Header& h = out_.file.header;
        m.background = l.mask->outside();
        if (!l.mask->linked) m.flags |= maskflag::NotLinked;
        if (!l.mask->enabled) m.flags |= maskflag::Disabled;
        if (area.w > kMaxSide || area.h > kMaxSide) {
            note(l, translate("core", "masque de fusion trop grand pour un fichier PSD ; il n'est pas enregistré").c_str());
            return;
        }
        const Compression c = area.empty() ? Compression::Raw : layerCompression();
        if (!area.empty()) m.rect = area.translated(l.mask->x, l.mask->y);
        if (area.empty()) r.channels.push_back(encodeChannel(-2, c, {}, 0, 0, h.depth, h.big));
        else r.channels.push_back(laterChannel(-2, c, maskPlane(l.mask->pixels, area, h.depth)));
    }
    r.mask = m;
}

// Les blocs qui disent ce qu'est le calque : ceux d'origine tant qu'ils disent la même chose, les nôtres sinon.
std::vector<Block> Writing::content(const Layer& l)
{
    std::vector<Block> raw = l.psd ? l.psd->blocks : std::vector<Block>();
    const bool photoCraftFrame = l.frame && (!findBlock(raw, "frgb") || findBlock(raw, "pcFr"));
    // Après conversion en groupe ordinaire, le bloc d'origine ne doit pas recréer le cadre.
    dropBlocks(raw, [](std::string_view k) { return k == "pcFr"; });
    std::vector<Block> made;
    const Context& ctx = out_.ctx;
    const bool untouched = originalPixels(l);
    const auto find = [&](std::string_view key) { return findBlock(raw, key); };

    const bool sameStyle = [&] {
        const Block* b = nullptr;
        for (const std::string_view k : {"lmfx", "lfx2", "lfxs"})
            if (!b) b = find(k);
        std::optional<LayerStyle> old = b ? parseEffects(*b->data, ctx) : std::nullopt;
        if (!b && !l.group)
            if (const Block* legacy = find("lrFX")) old = parseLegacyEffects(*legacy->data);
        const bool had = old && !old->items.empty(), has = l.style && !l.style->items.empty();
        return had == has && (!has || encodeStyle(*old) == encodeStyle(*l.style));
    }();
    if (!sameStyle) {
        dropBlocks(raw, [](std::string_view k) { return holds(kEffectKeys, k); });
        if (l.style && !l.style->items.empty()) made.push_back({"8BIM", l.group ? "lfxs" : "lfx2", share(writeEffects(*l.style, out_.ctx))});
    }

    const std::array<float, 2> phase = maskPhaseShift(l, doc_.bounds()); // la phase du fichier part de l'origine, pas du masque (PhotoCraft #19990)
    const auto fillUnchanged = [&](View data, std::string_view key) {
        auto old = parseFill(key, data, ctx);
        if (old) old->patternX -= phase[0], old->patternY -= phase[1];
        return old && encodeFill(*old) == encodeFill(*l.fill);
    };
    const auto fillBlock = [&] {
        for (const std::string_view k : kFillKeys)
            if (const Block* b = find(k); b && fillUnchanged(*b->data, k)) return;
        dropBlocks(raw, [](std::string_view k) { return holds(kFillKeys, k); });
        FillContent written = *l.fill;
        written.patternX += phase[0], written.patternY += phase[1];
        auto [key, desc] = fillToDesc(written, out_.ctx);
        Bytes data = versionedBytes(desc);
        while (data.size() % 4) data.push_back(0);
        made.push_back({"8BIM", key, share(std::move(data))});
    };
    const auto isAdjustment = [](std::string_view k) { return holds(kAdjustmentKeys, k) || k == "CgEd"; };

    const auto strokeBlock = [&](bool fillEnabled) {
        const Block* vstk = find("vstk");
        const auto old = vstk ? parseStroke(*vstk->data, ctx) : std::nullopt;
        const bool same = old ? old->fillEnabled == fillEnabled && (old->stroke == l.stroke ||
                                (old->stroke && l.stroke && encodeStroke(*old->stroke) == encodeStroke(*l.stroke))) : !l.stroke && fillEnabled;
        if (!same || (l.frame && !vstk)) putBlock(raw, "vstk", writeStroke(l.stroke ? &*l.stroke : nullptr, fillEnabled, out_.ctx));
    };
    if (l.group) {
        if (l.frame && l.vmask) {
            strokeBlock(true);
            if (photoCraftFrame) {
                Bytes data = writeFrame(l);
                if (!data.empty()) putBlock(raw, "pcFr", std::move(data));
            }
        } else if (const auto* tag = find("frgb"); tag && readPhotoshopFrame(*tag->data)) {
            dropBlocks(raw, [](std::string_view k) { return k == "frgb" || k == "vstk" || k == "vogk" || k == "vowv"; });
        }
    } else if (l.adjustment) {
        const Block* cged = find("CgEd");
        bool same = false;
        for (const std::string_view k : kAdjustmentKeys)
            if (const Block* b = find(k); b && !same) {
                const auto old = parseAdjustment(k, *b->data, cged ? cged->data.get() : nullptr, ctx);
                same = old && encodeAdjustment(*old) == encodeAdjustment(*l.adjustment);
                if (same && k == "clrL")
                    if (auto fixed = completeLookupProfile(*b->data, *l.adjustment)) putBlock(raw, k, std::move(*fixed));
            }
        if (!same) {
            dropBlocks(raw, isAdjustment);
            std::vector<Block> blocks = writeAdjustment(*l.adjustment, ctx);
            if (!blocks.empty() && blocks.front().key == "imAd")
                note(l, translate("core", "seul Imagine peut modifier ce réglage, son rendu figure dans l’image fusionnée").c_str());
            if (blocks.empty()) note(l, translate("core", "ce réglage ne s'enregistre pas en PSD ; le calque y sera sans effet").c_str());
            made.insert(made.end(), blocks.begin(), blocks.end());
        }
    } else if (l.fill && l.shape) {
        const Block* vscg = find("vscg");
        if (vscg && vscg->data->size() > 4) {
            const std::string key(vscg->data->begin(), vscg->data->begin() + 4);
            if (!fillUnchanged(View(*vscg->data).subspan(4), key)) {
                auto [fresh, desc] = fillToDesc(*l.fill, out_.ctx);
                Bytes data(fresh.begin(), fresh.end());
                const Bytes body = versionedBytes(desc);
                data.insert(data.end(), body.begin(), body.end());
                putBlock(raw, "vscg", std::move(data));
            }
            dropBlocks(raw, [](std::string_view k) { return holds(kFillKeys, k); });
        } else {
            fillBlock();
        }
        // sn2P est distinct de strokeAdjust dans vstk. Conserver un bloc déjà équivalent.
        const auto* aligned = find("sn2P");
        const bool wasAligned = aligned && aligned->data->size() == 4 && Reader(*aligned->data).u32() != 0;
        if (l.alignEdges != wasAligned) {
            if (l.alignEdges) putBlock(raw, "sn2P", Bytes{0, 0, 0, 1});
            else dropBlocks(raw, [](std::string_view k) { return k == "sn2P"; });
        }
        strokeBlock(!l.unfilled());
        // Origine de la forme dynamique : réécrite quand elle a changé, retirée d'un tracé devenu normal
        const Block* origin = find("vogk");
        const std::optional<LiveShape> current = origin ? liveFromVogk(*origin->data) : std::nullopt;
        const std::optional<LiveShape> want = l.vmask && liveShape(*l.vmask) ? std::optional(*liveShape(*l.vmask)) : std::nullopt;
        if (current != want || (!origin && want)) {
            if (auto bytes = want ? vogkBytes(*want, ctx.dpi) : std::nullopt) putBlock(raw, "vogk", std::move(*bytes));
            else dropBlocks(raw, [](std::string_view k) { return k == "vogk"; });
        }
    } else if (l.fill) {
        fillBlock();
    } else if (l.text) {
        if (!writeText(out_, l, raw)) {
            dropBlocks(raw, [](std::string_view k) { return k == "TySh" || k == "tySh"; });
            note(l, translate("core", "texte enregistré comme des pixels").c_str());
        }
    } else if (hasMockup(l)) {
        // PhotoCraft (psd_export) garde le rendu de la projection et de l'ombrage. Un objet dynamique
        // sans son filtre de maquette reprendrait l'illustration d'origine dès le prochain calcul.
        dropBlocks(raw, [](std::string_view k) { return holds(kContentKeys, k); });
        note(l, translate("core", "maquette enregistrée en pixels, car le format PSD ne conserve pas sa projection modifiable").c_str());
    } else if (l.smart) {
        if (!writeSmart(out_, l, raw)) {
            dropBlocks(raw, [](std::string_view k) { return k == "SoLd" || k == "SoLE" || k == "PlLd" || k == kMethodKey; });
            note(l, translate("core", "objet dynamique enregistré comme des pixels").c_str());
        } else {
            writeMethod(l.smart.get(), raw);
        }
    } else if (!untouched) {
        dropBlocks(raw, [&](std::string_view k) { return holds(kContentKeys, k) || k == kMethodKey || isAdjustment(k) || (k == "vstk" && l.vmask); });
    }

    // Couches exclues : celles que nous montrons ; les autres gardent leur valeur.
    const auto excluded = [](const Block* b) {
        uint32_t bits = 0;
        if (b)
            for (Reader r(*b->data); r.remaining() >= 4;)
                if (const uint32_t c = r.u32(); c < 32) bits |= 1u << c;
        return bits;
    };
    if (const uint32_t old = excluded(find("brst")); (old & 15) != l.advanced.excluded) {
        dropBlocks(raw, [](std::string_view k) { return k == "brst"; });
        Writer w;
        for (uint32_t c = 0; c < 32; ++c)
            if ((((old & ~15u) | l.advanced.excluded) >> c) & 1) w.u32(c);
        if (!w.out.empty()) raw.push_back({"8BIM", "brst", share(std::move(w.out))});
    }
    const AdvancedBlending normal;
    const auto flag = [&](const char* key, uint8_t value, uint8_t usual) {
        const Block* b = find(key);
        if (b ? b->data->empty() || b->data->front() != value : value != usual) putBlock(raw, key, Bytes{value, 0, 0, 0});
    };
    flag("infx", l.advanced.blendInterior, normal.blendInterior);
    flag("clbl", l.advanced.blendClipped, normal.blendClipped);
    flag("knko", l.advanced.knockout, normal.knockout);
    flag("tsly", l.advanced.transparencyShapes, normal.transparencyShapes);
    flag("lmgm", l.advanced.maskHidesEffects, normal.maskHidesEffects);
    flag("vmgm", l.advanced.vmaskHidesEffects, normal.vmaskHidesEffects);

    const char* vectorKey = find("vsms") || (l.frame && !find("vmsk")) ? "vsms" : "vmsk";
    if (l.vmask) {
        const Block* b = find(vectorKey);
        auto old = b ? parseVectorMask(*b->data, ctx.width, ctx.height) : std::nullopt;
        if (old) old->density = l.vmask->density, old->feather = l.vmask->feather, old->live = l.vmask->live, old->liveStamp = l.vmask->liveStamp; // rangés avec le masque de fusion
        if (!old || !(*old == *l.vmask)) putBlock(raw, vectorKey, writeVectorMask(*l.vmask, ctx.width, ctx.height));
    } else if (!untouched) {
        dropBlocks(raw, [](std::string_view k) { return k == "vmsk" || k == "vsms"; });
    }

    const auto artboardKey = [](std::string_view k) { return k == "artb" || k == "artd" || k == "abdd"; };
    const auto board = std::find_if(raw.begin(), raw.end(), [&](const Block& b) { return artboardKey(b.key); });
    if (!l.artboard) {
        dropBlocks(raw, artboardKey);
    } else if (board == raw.end() || readArtboard(*board->data, ctx) != l.artboard) {
        dropBlocks(raw, artboardKey);
        raw.push_back({"8BIM", "artb", share(writeArtboard(*l.artboard, doc_.guides))});
    }
    if (out_.freshComps) {
        Bytes meta = layerCompsBlock(out_, l, out_.ids.at(l.uid), find("shmd"));
        if (meta.empty()) dropBlocks(raw, [](std::string_view k) { return k == "shmd"; });
        else putBlock(raw, "shmd", std::move(meta));
    }
    if (out_.dropTimeline)
        if (const Block* shmd = find("shmd"))
            if (auto rest = withoutTimeline(*shmd->data)) {
                if (rest->empty()) dropBlocks(raw, [](std::string_view k) { return k == "shmd"; });
                else putBlock(raw, "shmd", std::move(*rest));
            }
    raw.insert(raw.begin(), made.begin(), made.end());
    return raw;
}

void Writing::divider()
{
    LayerRecord r;
    emptyChannels(r);
    r.name = toMacRoman("</Layer group>");
    Writer name;
    writeUnicode(name, "</Layer group>");
    r.blocks = {{"8BIM", "luni", share(std::move(name.out))}, {"8BIM", "lyid", share(word(++out_.nextId))}, {"8BIM", "lsct", share(word(3))}};
    r.ranges.resize((static_cast<size_t>(color_.format.colors()) + 1) * 8);
    for (size_t i = 0; i < r.ranges.size(); ++i) r.ranges[i] = i % 4 < 2 ? 0 : 255;
    out_.file.layers.push_back(std::move(r));
    links_.u16(0);
}

void Writing::record(const Layer& l)
{
    LayerRecord r;
    std::optional<std::vector<Block>> blocks;
    if (l.group || l.adjustment) {
        emptyChannels(r);
    } else if (l.fill) {
        Layer image = l;
        if (l.shape && !l.fillOpacity) {
            image.fill.reset();
            image.pixels = TileBuffer();
            image.pixels.setColor(l.pixels.color());
        } else rasterizeFill(image, doc_.bounds());
        if (l.shape) rasterizeShapeStroke(image, doc_.bounds());
        pixels(r, image);
    } else {
        // Avant les pixels : l'objet dynamique dit ceux qu'il faut
        blocks = content(l);
        Layer image;
        if (const TileBuffer* plain = l.smart ? smartPixels(out_, l, image.x, image.y) : nullptr) {
            image.pixels = *plain;
            pixels(r, image);
        } else {
            pixels(r, l);
        }
    }
    mask(r, l);
    const auto warnMode = [&](BlendMode mode, const Effect* effect = nullptr) {
        if (!isPaintNetBlend(mode)) return;
        const std::string warning = arg(translate("core", "Le mode « %1 » sera enregistré en Normal dans le PSD. Enregistrez au format .imagine pour le conserver."),
                                        paintNetBlendName(mode));
        note(l, (effect ? effectName(effect->kind) + " — " + warning : warning).c_str());
    };
    warnMode(l.blend);
    // La grille est écrite, pas ce qui distingue ses points d'angle : PhotoCraft ne l'enregistre pas non plus
    if (l.smart && std::ranges::any_of(l.smart->steps, [](const auto& step) {
            const auto* w = std::get_if<Warp>(&step);
            return w && !w->corners.empty();
        }))
        note(l, translate("core", "Les points d'angle de la déformation seront lisses à la réouverture du PSD. Enregistrez au format .imagine pour les conserver.").c_str());
    if (l.style)
        for (const Effect& effect : l.style->items) {
            warnMode(effect.blend, &effect);
            if (effect.kind == FxKind::BevelEmboss) warnMode(effect.shadowBlend, &effect);
        }
    r.blend = blendKey(l.blend);
    r.opacity = l.opacity;
    r.clipping = l.clipped;
    if (l.adjustment || (l.fill && l.shape)) r.flags |= layerflag::PixelsIrrelevant;
    if (!l.visible) r.flags |= layerflag::Hidden;
    // Le fichier à calques est en RVB : il n'écrit pas les verrous du calque d'index (PhotoCraft #29076)
    const uint8_t held = isIndexLayer(doc_, 0) ? uint8_t(0) : l.locks;
    if (held & LockTransparency || l.background) r.flags |= layerflag::TransparencyLocked;
    r.name = toMacRoman(l.name);

    Writer name;
    writeUnicode(name, l.name);
    r.blocks.push_back({"8BIM", "luni", share(std::move(name.out))});
    r.blocks.push_back({"8BIM", "lyid", share(word(out_.ids.at(l.uid)))});
    const uint32_t locks = (held & LockTransparency || l.background ? 1u : 0) | (held & LockPixels ? 2u : 0) | (held & LockPosition || l.background ? 4u : 0) |
                           (held & LockAutoNest ? 8u : 0) | (held & LockAll ? 0x80000000u : 0);
    if (locks) r.blocks.push_back({"8BIM", "lspf", share(word(locks))});
    if (l.color) {
        constexpr uint8_t kColors[] = {0, 1, 2, 3, 4, 8, 5, 9, 10, 11, 6, 7};
        Bytes b(8);
        b[1] = kColors[std::min<uint8_t>(l.color, 11)];
        r.blocks.push_back({"8BIM", "lclr", share(std::move(b))});
    }
    r.blocks.push_back({"8BIM", "iOpa", share(Bytes{l.unfilled() ? uint8_t(255) : l.fillOpacity, 0, 0, 0})});
    if (l.group) {
        Writer w;
        w.u32(l.expanded ? 1 : 2);
        w.tag("8BIM");
        w.tag(blendKey(l.blend));
        r.blocks.push_back({"8BIM", "lsct", share(std::move(w.out))});
    }
    if (!blocks) blocks = content(l);
    // Photoshop ne propose de modifier les effets que si ce repère, absent de la spécification, est mis (PhotoCraft, #16908)
    for (Block& b : *blocks) {
        if (b.key == "lfx2" || b.key == "lfxs" || b.key == "lmfx") r.flags |= layerflag::HasEffects;
        r.blocks.push_back(std::move(b));
    }

    // Fusion conditionnelle : gris puis chaque couche ; celles que nous ne montrons pas gardent leurs curseurs.
    const Bytes kept = l.psd ? l.psd->ranges : Bytes();
    const size_t pairs = std::max(kept.size() / 8, static_cast<size_t>(color_.format.colors()) + 1);
    r.ranges.resize(pairs * 8);
    for (size_t i = 0; i < pairs; ++i)
        for (size_t k = 0; k < 2; ++k) {
            uint8_t* p = r.ranges.data() + i * 8 + k * 4;
            if (i < l.advanced.blendIf.size()) {
                const BlendRange& b = l.advanced.blendIf[i][k];
                p[0] = b.black[0], p[1] = b.black[1], p[2] = b.white[0], p[3] = b.white[1];
            } else if (i * 8 + 8 <= kept.size()) {
                std::copy_n(kept.data() + i * 8 + k * 4, 4, p);
            } else {
                p[0] = p[1] = 0, p[2] = p[3] = 255;
            }
        }
    out_.file.layers.push_back(std::move(r));
}

// Deux groupes éditables. Celui de l'image porte les masques, puis vient le contour
// indépendant. Le groupe extérieur conserve les effets, les liens, l'opacité et le nom.
void Writing::frameRecords(const Layer& l, Bytes data)
{
    Layer clip;
    clip.group = true;
    clip.name = "Frame Image";
    clip.mask = l.mask;
    clip.vmask = l.vmask;
    clip.blend = BlendMode::Normal;
    out_.ids.emplace(clip.uid, ++out_.nextId);
    record(clip);
    putBlock(out_.file.layers.back().blocks, "pcFc", {1, 0});
    links_.u16(0);

    if (l.stroke) {
        Layer border;
        border.name = "Frame Stroke";
        border.shape = true;
        border.vmask.emplace().path = l.vmask->path;
        border.stroke = l.stroke;
        // Pixels de secours du seul contour, dans la profondeur du document. Le rendu
        // par bandes évite de construire une grande surface flottante autour du tracé.
        const auto b = *l.vmask->path.controlBounds();
        const double reach = strokeReach(*l.stroke);
        const int x = static_cast<int>(std::floor(b[0] - reach)), y = static_cast<int>(std::floor(b[1] - reach));
        const Rect area = Rect{x, y, static_cast<int>(std::ceil(b[2] + reach)) - x, static_cast<int>(std::ceil(b[3] + reach)) - y}.intersected(doc_.bounds());
        if (!area.empty() && l.vmask->enabled) {
            Document preview(area.w, area.h);
            preview.color = doc_.color;
            Layer outline;
            outline.group = outline.frame = true;
            outline.vmask = border.vmask;
            translatePath(outline.vmask->path, -area.x, -area.y);
            outline.stroke = l.stroke;
            preview.restore({std::move(outline)}, 0);
            border.pixels = mergedImage(preview).first;
            border.x = area.x;
            border.y = area.y;
        }
        border.visible = l.vmask->enabled;
        out_.ids.emplace(border.uid, ++out_.nextId);
        record(border);
        LayerRecord& r = out_.file.layers.back();
        r.flags |= layerflag::PixelsIrrelevant;
        putBlock(r.blocks, "pcFs", {1, 0});
        // Comme une forme sans fond : vscg décrit une couleur, vstk désactive le fond.
        auto [key, desc] = fillToDesc(FillContent{}, out_.ctx);
        Bytes fill(key.begin(), key.end());
        const Bytes body = versionedBytes(desc);
        fill.insert(fill.end(), body.begin(), body.end());
        if (fill.size() % 2) fill.push_back(0);
        putBlock(r.blocks, "vscg", std::move(fill));
        Bytes stroke = writeStroke(&*l.stroke, false, out_.ctx);
        if (stroke.size() % 2) stroke.push_back(0);
        putBlock(r.blocks, "vstk", std::move(stroke));
        links_.u16(0);
    }
    Layer outer = l;
    outer.mask.reset();
    outer.vmask.reset();
    outer.stroke.reset();
    record(outer);
    if (data.size() % 2) data.push_back(0);
    putBlock(out_.file.layers.back().blocks, "pcFr", std::move(data));
}

void Writing::layers()
{
    // Numéros de lien sur 16 bits : ceux du document, renumérotés
    std::unordered_map<uint32_t, uint16_t> links;
    for (const Layer& l : doc_.layers())
        if (l.link && links.size() < 65535) links.emplace(l.link, static_cast<uint16_t>(links.size() + 1));
    std::vector<int> opened(static_cast<size_t>(doc_.layerCount()) + 1, 0);
    std::unordered_map<int, Bytes> frames, native;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        if (!doc_.isGroup(i)) continue;
        const int start = doc_.subtreeStart(i);
        int& count = opened[static_cast<size_t>(start)];
        ++count;
        const Layer& l = doc_.layer(i);
        if (!l.frame) continue;
        // Un cadre Photoshop n'a pas le groupe de découpe auxiliaire de PhotoCraft.
        // Si un autre calque s'y est ajouté, conserver toute la pile dans les deux groupes.
        const bool imported = l.psd && findBlock(l.psd->blocks, "frgb");
        if (i == start || (i == start + 1 && (imported || doc_.layer(start).smart))) {
            if (auto data = writePhotoshopFrame(l, out_.ctx)) {
                if (!data->empty()) native.emplace(i, std::move(*data));
                continue;
            }
        }
        Bytes data = writeFrame(l);
        if (data.empty()) {
            note(doc_.layer(i), translate("core", "géométrie du cadre non prise en charge, enregistrée comme groupe").c_str());
            continue;
        }
        ++count;
        frames.emplace(i, std::move(data));
    }
    std::vector<bool> filterBase(opened.size());
    std::vector<uint32_t> selected;
    int target = -1;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        for (int k = opened[static_cast<size_t>(i)]; k > 0; --k) divider();
        const Layer& l = doc_.layer(i);
        const auto depth = static_cast<size_t>(l.depth);
        if (!l.clipped) filterBase[depth] = l.filterLayer != nullptr;
        if (l.filterLayer) {
            note(l, translate("core", "le format PSD ne prend pas en charge les calques de filtre. Ce calque est omis.").c_str());
            continue;
        }
        if (auto frame = frames.find(i); frame != frames.end()) frameRecords(l, std::move(frame->second));
        else {
            record(l);
            if (auto it = native.find(i); it != native.end()) {
                auto& blocks = out_.file.layers.back().blocks;
                dropBlocks(blocks, [](std::string_view k) { return k == "vogk"; });
                putBlock(blocks, "frgb", std::move(it->second));
            }
        }
        // 1024 compte les enregistrements (séparateurs et cadres compris) à partir du bas.
        // 1069 ne contient que les identifiants des calques réellement exportés.
        if (i == doc_.activeOrNone()) target = static_cast<int>(out_.file.layers.size()) - 1;
        if (doc_.isSelected(i)) selected.push_back(out_.ids.at(l.uid));
        if (l.clipped && filterBase[depth]) {
            out_.file.layers.back().clipping = false;
            note(l, translate("core", "le filtre de base est omis. Ce calque est enregistré sans écrêtage.").c_str());
        }
        const auto link = links.find(l.link);
        links_.u16(l.link && link != links.end() ? link->second : 0);
    }
    if (groupDepth(out_.file.layers) > kMaxGroupDepth) throw PsdError(translate("core", "groupes trop imbriqués")); // la lecture les refuserait
    out_.file.hasLayers = !out_.file.layers.empty();
    if (target >= 0 && target <= 65535) {
        Writer w;
        w.u16(static_cast<uint16_t>(target));
        out_.file.resources.push_back({1024, {}, share(std::move(w.out))});
    }
    if (out_.file.hasLayers && (!doc_.hasActive() || !selected.empty()) && selected.size() <= 65535) {
        Writer w;
        w.u16(static_cast<uint16_t>(selected.size()));
        for (const uint32_t id : selected) w.u32(id);
        out_.file.resources.push_back({1069, {}, share(std::move(w.out))});
    }
    merged_.links = std::move(links_.out);
}

std::pair<std::vector<const AlphaChannel*>, int> Writing::extraChannels(int room)
{
    std::vector<const AlphaChannel*> out;
    int quick = -1;
    for (const AlphaChannel& c : doc_.channels) {
        if (!(c.spot ? out_.options.spotChannels : out_.options.alphaChannels)) continue;
        if (static_cast<int>(out.size()) == room) {
            out_.warn(arg(translate("core", "Un PSD ne tient que %1 couches alpha : les suivantes ne sont pas enregistrées."), std::to_string(room)));
            break;
        }
        if (c.quickMask) quick = static_cast<int>(out.size());
        out.push_back(&c);
    }
    return {std::move(out), quick};
}

// Les tuiles, styles et contenus partagés sont remplacés à l'édition. La sélection, le repli des
// groupes, les repères et les métadonnées n'interviennent pas dans l'image fusionnée.
bool samePlane(const Plane& a, const Plane& b)
{
    return a.x == b.x && a.y == b.y && a.pixels.fillValue() == b.pixels.fillValue() && a.pixels.sameTiles(b.pixels);
}

bool sameMask(const LayerMask& a, const LayerMask& b)
{
    return a.enabled == b.enabled && a.linked == b.linked && a.density == b.density && a.feather == b.feather && a.inverted == b.inverted && a.op == b.op &&
           std::equal(a.more.begin(), a.more.end(), b.more.begin(), b.more.end(), sameMask) && samePlane(a, b);
}

bool sameLayer(const Layer& a, const Layer& b)
{
    return sameLayerSettings(a, b) && samePlane(a, b) && a.mask.has_value() == b.mask.has_value() && (!a.mask || sameMask(*a.mask, *b.mask));
}

bool sameChannel(const AlphaChannel& a, const AlphaChannel& b)
{
    return a.name == b.name && a.color == b.color && a.opacity == b.opacity && a.selectedAreas == b.selectedAreas && a.quickMask == b.quickMask &&
           a.spot == b.spot && sameMask(a.plane, b.plane);
}

bool Writing::reuseMerged(const MergedSource& source)
{
    File& f = out_.file;
    Header& h = f.header;
    const Header& old = source.header;
    if (h.big != old.big || h.mode != old.mode || h.depth != old.depth || h.width != old.width || h.height != old.height ||
        (h.depth == 32 && source.compression != static_cast<uint16_t>(Compression::Raw)) || doc_.color != source.color ||
        doc_.light.angle != source.light.angle || doc_.light.altitude != source.light.altitude ||
        !std::equal(doc_.layers().begin(), doc_.layers().end(), source.layers.begin(), source.layers.end(), sameLayer) ||
        !std::equal(doc_.channels.begin(), doc_.channels.end(), source.channels.begin(), source.channels.end(), sameChannel))
        return false;

    // L'ouverture peut n'avoir lu que les calques. Vérifier le décodage et les plans supplémentaires
    // effectivement demandés à l'enregistrement avant de reprendre les octets et leur compression.
    const int first = h.colorChannels() + (source.alpha ? 1 : 0);
    if (first + static_cast<int>(doc_.channels.size()) != old.channels) return false;
    auto [extra, quick] = extraChannels(kMaxChannels - h.colorChannels());
    if (extra.size() != doc_.channels.size()) return false;
    try {
        PlaneReader planes(source.compression, Extent(View(source.data)), h.width, h.height, old.channels, h.depth, h.big);
        const auto height = static_cast<size_t>(h.height);
        Bytes was, now;
        for (size_t y = 0; y < height * static_cast<size_t>(old.channels);) {
            const size_t c = y / height, line = y % height, n = std::min<size_t>(kTile, height - line);
            was.resize(n * planes.rowBytes());
            planes.rows(y, n, was.data());
            y += n;
            if (c < static_cast<size_t>(first)) continue;
            const AlphaChannel& a = *extra[c - static_cast<size_t>(first)];
            now.resize(was.size());
            takeMask(a.plane.pixels, Rect{0, static_cast<int>(line), h.width, static_cast<int>(n)}.translated(-a.plane.x, -a.plane.y), h.depth, a.spot, now.data());
            if (now != was) return false;
        }
    } catch (const PsdError&) {
        return false;
    }
    h.channels = old.channels;
    f.mergedCompression = source.compression;
    f.merged = source.data;
    f.mergedAlpha = merged_.alpha = source.alpha;
    merged_.extra = std::move(extra);
    if (quick >= 0) merged_.quickMask = first + quick;
    return true;
}

void Writing::merged()
{
    File& f = out_.file;
    Header& h = f.header;
    const int colors = color_.format.colors();
    const Document& shown = out_.shown ? *out_.shown : doc_;
    merged_.real = out_.options.maximizeCompatibility || f.layers.empty();
    if (merged_.real && !f.layers.empty() && doc_.psd && doc_.psd->merged && reuseMerged(*doc_.psd->merged)) return;
    const Compression c = h.depth == 32 ? Compression::Raw : Compression::Rle;
    std::vector<MergedPlane>& planes = f.mergedPlanes;
    const bool white = out_.options.mergedOnWhite;
    if (!merged_.real) {
        // Image blanche : les lecteurs qui n'ont pas les calques le disent, comme ceux de Photoshop.
        const auto none = std::make_shared<const TileBuffer>();
        for (int k = 0; k < colors; ++k) planes.push_back({planeOf(none, color_, doc_.bounds(), k, true), {}});
    } else if (const Layer* l = soleLayer(shown)) {
        const auto tiles = std::make_shared<const TileBuffer>(l->pixels);
        const Rect area = doc_.bounds().translated(-l->x, -l->y);
        merged_.alpha = !opaque(*tiles, color_, area);
        for (int k = 0; k < colors + (merged_.alpha ? 1 : 0); ++k) planes.push_back({planeOf(tiles, color_, area, k, merged_.alpha && white), {}});
    } else {
        // Composée une seule fois : chaque bande est compressée tout de suite. Là où elle est opaque, le blanc n'y change rien
        planes.resize(static_cast<size_t>(colors) + 1);
        if (out_.options.later.begin) out_.options.later.begin();
        composeBands(shown, [&](const TileBuffer& band, const Rect& r) { return takePlanes(band, color_, r); }, [&](std::vector<Bytes>& raw, const Rect&) {
            merged_.alpha |= !opaquePlane(raw.back(), color_.format.sample);
            for (int k = 0; k < colors && white; ++k) matteOnWhite(raw[static_cast<size_t>(k)].data(), raw.back(), color_, k);
            for (size_t k = 0; k < raw.size(); ++k) packBand(planes[k].packed, c, raw[k], h.rowBytes(h.width), h.big);
        }, out_.options.later.add);
        if (!merged_.alpha) planes.pop_back();
    }
    // La transparence de l'image fusionnée s'ajoute aux couches du document sans prendre leur place (PhotoCraft #29077)
    auto [extra, quick] = extraChannels(kMaxChannels - colors);
    merged_.extra = std::move(extra);
    if (quick >= 0) merged_.quickMask = static_cast<int>(planes.size()) + quick;
    for (const AlphaChannel* a : merged_.extra)
        planes.push_back({maskPlane(a->plane.pixels, doc_.bounds().translated(-a->plane.x, -a->plane.y), h.depth, a->spot), {}});
    h.channels = static_cast<int>(planes.size());
    f.mergedCompression = static_cast<uint16_t>(c);
    f.mergedAlpha = merged_.alpha;
}

// L'image seule garde tout : un calque de pixels visible, sans rien qu'aplatir fasse perdre (PhotoCraft #4816)
static bool flattensLosslessly(const Document& doc)
{
    if (doc.layerCount() != 1) return doc.layerCount() == 0;
    const Layer& l = doc.layer(0);
    return l.hasPixels() && !l.group && !l.text && !l.smart && !l.video && l.visible && l.opacity == 255 && l.fillOpacity == 255 && !l.mask && !l.vmask && !l.clipped &&
           l.blend == BlendMode::Normal && !(l.style && l.style->enabled && std::ranges::any_of(l.style->items, &Effect::enabled));
}

// Les couleurs indexées et le bitmap n'ont ni calque ni couche : l'image seule, dans la palette du document.
void Writing::flat()
{
    File& f = out_.file;
    Header& h = f.header;
    if (!flattensLosslessly(doc_)) out_.warn(translate("core", "Ce mode de couleur n'a pas de calques en PSD : l'image est aplatie."));
    const auto [image, area] = mergedImage(doc_);
    const size_t w = static_cast<size_t>(h.width), n = w * static_cast<size_t>(h.height);
    Bytes out;
    h.channels = 1;
    std::vector<uint8_t> row(w * 4);
    if (doc_.color.format.mode == ColorMode::Bitmap) {
        h.mode = Mode::Bitmap;
        h.depth = 1;
        const size_t rowBytes = h.rowBytes(h.width);
        out.assign(rowBytes * static_cast<size_t>(h.height), 0);
        for (int y = 0; y < h.height; ++y) {
            image.readRect({area.x, area.y + y, area.w, 1}, row.data(), area.w * 4);
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* p = row.data() + x * 4; // prémultiplié : le blanc du papier s'ajoute
                if ((p[0] + p[1] + p[2]) + 3 * (255 - p[3]) < 383) out[static_cast<size_t>(y) * rowBytes + x / 8] |= static_cast<uint8_t>(0x80 >> x % 8);
            }
        }
    } else {
        h.mode = Mode::Indexed;
        const ColorTable& t = *doc_.color.table;
        f.colorModeData.assign(768, 0);
        for (size_t i = 0; i < t.colors.size(); ++i)
            for (size_t c = 0; c < 3; ++c) f.colorModeData[c * 256 + i] = t.colors[i][c];
        std::unordered_map<uint32_t, uint8_t> found; // une image indexée a peu de couleurs différentes
        out.resize(n);
        for (int y = 0; y < h.height; ++y) {
            image.readRect({area.x, area.y + y, area.w, 1}, row.data(), area.w * 4);
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* p = row.data() + x * 4;
                uint8_t& to = out[static_cast<size_t>(y) * w + x];
                if (t.transparent >= 0 && p[3] < 128) {
                    to = static_cast<uint8_t>(t.transparent);
                    continue;
                }
                const int a = p[3];
                const std::array<int, 3> c = t.transparent >= 0 && a ? std::array<int, 3>{(p[0] * 255 + a / 2) / a, (p[1] * 255 + a / 2) / a, (p[2] * 255 + a / 2) / a}
                                                                     : std::array<int, 3>{p[0] + 255 - a, p[1] + 255 - a, p[2] + 255 - a};
                // L'entrée connue du pixel d'abord : deux entrées de même couleur restent distinctes
                const Rgb8 opaque{static_cast<uint8_t>(c[0]), static_cast<uint8_t>(c[1]), static_cast<uint8_t>(c[2])};
                if (const auto known = a ? knownEntry(doc_.color, area.x + static_cast<int>(x), area.y + y, opaque) : std::nullopt; known && *known != t.transparent) {
                    to = static_cast<uint8_t>(*known);
                    continue;
                }
                const uint32_t key = static_cast<uint32_t>(c[0] << 16 | c[1] << 8 | c[2]);
                auto it = found.find(key);
                if (it == found.end()) {
                    int best = 0, distance = INT32_MAX;
                    for (size_t i = 0; i < t.colors.size(); ++i) {
                        if (static_cast<int>(i) == t.transparent) continue;
                        int d = 0;
                        for (size_t k = 0; k < 3; ++k) d += (t.colors[i][k] - c[k]) * (t.colors[i][k] - c[k]);
                        if (d < distance) distance = d, best = static_cast<int>(i);
                    }
                    it = found.emplace(key, static_cast<uint8_t>(best)).first;
                }
                to = it->second;
            }
        }
        Writer count;
        count.u16(static_cast<uint16_t>(t.colors.size()));
        f.resources.push_back({1046, {}, share(std::move(count.out))});
        if (t.transparent >= 0) {
            Writer index;
            index.u16(static_cast<uint16_t>(t.transparent));
            f.resources.push_back({1047, {}, share(std::move(index.out))});
        }
    }
    f.mergedCompression = static_cast<uint16_t>(Compression::Rle);
    f.mergedOwn = encodePlanes(Compression::Rle, out, h.width, h.height, 1, h.depth, h.big);
    f.merged = f.mergedOwn;
    writeDocumentExtras(out_, merged_);
    f.blocks = std::move(out_.globals);
}

// Un document multicouche n'a que des encres : pas de calque, ni de 32 bits (PhotoCraft, multichannel_map.rs).
void Writing::inks()
{
    File& f = out_.file;
    Header& h = f.header;
    if (h.depth == 32) {
        out_.warn(translate("core", "Un PSD multicouche n'a pas de version 32 bits : il est enregistré en 16 bits."));
        h.depth = 16;
        f.colorModeData.clear();
    }
    if (doc_.layerCount() > 1 || std::any_of(doc_.layers().begin(), doc_.layers().end(), [](const Layer& l) { return !l.pixels.tiles().empty(); }))
        out_.warn(translate("core", "Un document multicouche n'a pas de calques : seules ses couches sont enregistrées."));
    for (const AlphaChannel& c : doc_.channels) {
        if (static_cast<int>(merged_.extra.size()) == kMaxChannels) {
            out_.warn(arg(translate("core", "Un PSD ne tient que %1 couches alpha : les suivantes ne sont pas enregistrées."), std::to_string(kMaxChannels)));
            break;
        }
        if (c.quickMask) merged_.quickMask = static_cast<int>(merged_.extra.size());
        merged_.extra.push_back(&c);
        f.mergedPlanes.push_back({maskPlane(c.plane.pixels, doc_.bounds().translated(-c.plane.x, -c.plane.y), h.depth, c.spot), {}});
    }
    if (merged_.extra.empty()) // du papier
        f.mergedPlanes.push_back({{h.width, h.height, h.depth, [row = h.rowBytes(h.width)](int, int n, uint8_t* out) { std::memset(out, 255, row * static_cast<size_t>(n)); }}, {}});
    h.channels = static_cast<int>(f.mergedPlanes.size());
    f.mergedCompression = static_cast<uint16_t>(Compression::Rle);
    writeDocumentExtras(out_, merged_);
    f.blocks = std::move(out_.globals);
}

// Les motifs du fichier d'origine sont déjà dans les blocs gardés : un bloc de plus pour les nouveaux.
void Writing::patterns()
{
    const Context& c = out_.ctx;
    if (c.patterns.size() <= c.patternsInFile) return;
    const SampleType depth = doc_.color.format.sample;
    const char* key = depth == SampleType::U8 ? "Patt" : depth == SampleType::U16 ? "Pat2" : "Pat3";
    out_.globals.push_back({"8BIM", key, share(writePatterns(std::span(c.patterns).subspan(c.patternsInFile)))});
}

void Writing::run()
{
    File& f = out_.file;
    Header& h = f.header;
    h.width = doc_.width();
    h.height = doc_.height();
    h.big = out_.options.big;
    if (h.width > kMaxPsdSide || h.height > kMaxPsdSide) {
        if (!h.big) out_.warn(translate("core", "Le document dépasse 30 000 pixels : il est enregistré en PSB."));
        h.big = true;
    }
    if (h.width > kMaxSide || h.height > kMaxSide || h.width < 1 || h.height < 1) throw PsdError(translate("core", "document trop grand"));

    color_ = doc_.color;
    const ColorMode mode = color_.format.mode;
    const bool flatMode = mode == ColorMode::Bitmap || (mode == ColorMode::Indexed && color_.table && !color_.table->colors.empty() && color_.table->colors.size() <= 256);
    if (mode == ColorMode::Indexed) color_.format.mode = ColorMode::Rgb;
    if (mode == ColorMode::Bitmap) color_.format.mode = ColorMode::Grayscale;
    if (mode == ColorMode::Duotone && (!color_.duotone || color_.duotone->inks.empty() || color_.format.sample != SampleType::U8)) color_.format.mode = ColorMode::Grayscale;
    h.mode = fileMode(color_.format.mode);
    h.depth = sampleDepth(color_.format.sample);
    if (h.mode == Mode::Duotone) f.colorModeData = writeDuotone(doc_);
    if (h.depth == 32) f.colorModeData = hdrToning();

    out_.ctx.width = h.width;
    out_.ctx.height = h.height;
    out_.ctx.dpi = doc_.resolution;
    out_.ctx.mode = doc_.color.format.mode;
    out_.ctx.cmyk = doc_.color.cmyk;
    out_.ctx.profile = doc_.color.profile;
    out_.ctx.warnings = &out_.warnings;
    // Une seule image d'un calque vidéo, dans son calque ou dans l'image à plat (PhotoCraft #30080). Le contenu d'un objet
    // dynamique converti le dit lui-même ; sans section de calques, il n'est pas converti
    if (holdsVideo(doc_)) out_.warn(translate("core", "Les calques vidéo n'enregistrent que leur image affichée. Enregistrez au format .imagine pour garder toutes les images."));
    else if ((flatMode || mode == ColorMode::Multichannel) && contentsHoldVideo(doc_))
        out_.warn(translate("core", "Les calques vidéo des objets dynamiques n'enregistrent que leur image affichée. Enregistrez au format .imagine pour garder toutes les images."));
    // Les styles nommés s'écrivent dans les données des calques de texte : sans eux, ils n'ont pas de place (PhotoCraft #27569)
    const bool typed = !flatMode && mode != ColorMode::Multichannel && std::any_of(doc_.layers().begin(), doc_.layers().end(), [](const Layer& l) { return l.text != nullptr; });
    if (!typed && !doc_.textStyles.character.empty())
        out_.warn(translate("core", "Les styles de caractères ne sont pas enregistrés : un PSD les garde dans ses calques de texte, et ce document n'en a pas."));
    if (!typed && (!doc_.textStyles.paragraph.empty() || doc_.textStyles.basic != TextStyle{})) // celui de base compte aussi (PhotoCraft #31482)
        out_.warn(translate("core", "Les styles de paragraphes ne sont pas enregistrés : un PSD les garde dans ses calques de texte, et ce document n'en a pas."));
    if (doc_.psd) out_.globals = doc_.psd->blocks;
    for (const Block& b : out_.globals)
        if (b.key == "Patt" || b.key == "Pat2" || b.key == "Pat3")
            for (NamedPattern& p : parsePatterns(*b.data, out_.ctx)) out_.ctx.patterns.push_back(std::move(p));
    out_.ctx.patternsInFile = out_.ctx.patterns.size();
    ids();
    linkNotes();
    if (flatMode && doc_.channels.empty()) return flat();
    if (mode == ColorMode::Multichannel) return inks();
    out_.freshComps = compsChanged(doc_);
    out_.dropTimeline = timelineDeleted(doc_);
    if (out_.options.layers) layers();
    finishText(out_);
    finishSmart(out_);
    patterns();
    if (tiff_) {
        f.mergedAlpha = merged_.alpha;
        h.channels = h.colorChannels() + int(merged_.alpha);
    } else merged();
    writeDocumentExtras(out_, merged_);
    // Le repère « l'image fusionnée a une transparence » ne reste que s'il est vrai.
    if (!merged_.alpha)
        dropBlocks(out_.globals, [](std::string_view k) { return k == "Mtrn" || k == "MTrn" || k == "Mt16" || k == "Mt32"; });
    f.blocks = std::move(out_.globals);
}

} // namespace

// Réglage de conversion HDR par défaut : Photoshop le range avec tout document de 32 bits.
Bytes hdrToning()
{
    Writer w;
    w.tag("hdrt");
    w.u32(3);
    w.f32(0.23f);
    w.u32(2);
    writeUnicode(w, "Linear", true);
    for (const int v : {2, 2, 0, 0, 255, 255}) w.u16(static_cast<uint16_t>(v));
    w.u16(0x0101);
    w.u64(0);
    w.f32(16);
    w.u32(1);
    w.u32(0);
    w.f32(1);
    w.tag("hdra");
    w.u32(6);
    w.u32(0);
    w.f32(20);
    w.f32(30);
    w.u64(0);
    w.f32(1);
    w.u32(0);
    w.u16(0);
    return std::move(w.out);
}

} // namespace img::psd

namespace img {

// Un PSD ne connaît que la carte de Dispersion incorporée au filtre : l'objet y garde celle d'aujourd'hui
static std::vector<std::string> embedLinkedMaps(Document& doc)
{
    std::vector<std::string> notes;
    for (const int i : embedDisplaceMaps(doc))
        notes.push_back(psd::layerNote(doc.layer(i).name, translate("core", "la carte de Dispersion prise dans le document est figée. Conservez un fichier Imagine pour qu'elle suive ses calques")));
    return notes;
}

// La copie qu'un PSD ou un TIFF peut porter, si le document a des réglages qu'ils n'ont pas ; nulle sinon
static std::shared_ptr<Document> foldedCopy(const Document& doc, std::vector<std::string>& notes)
{
    const bool maps = hasDisplaceLinks(doc), curves = hasBlendCurves(doc);
    if (!maps && !curves) return nullptr;
    auto copy = std::make_shared<Document>(doc);
    if (maps)
        for (std::string& said : embedLinkedMaps(*copy)) notes.push_back(std::move(said));
    if (curves)
        for (const auto& [layer, text] : foldBlendCurves(*copy)) notes.push_back(psd::layerNote(layer, text));
    return copy;
}

bool tiffLayerData(const Document& doc, bool zip, bool alpha, bool embed, TiffLayers& data, std::string& error, std::vector<std::string>& notes, const std::string& xmp, bool stream, bool big, bool intel)
{
    using namespace psd;
    if (const auto copy = foldedCopy(doc, notes)) {
        const bool done = tiffLayerData(*copy, zip, alpha, embed, data, error, notes, xmp, stream, big, intel);
        data.embedded = copy; // sa pile s'écrit peut-être plus tard
        return done;
    }
    const auto again = [&doc, zip, alpha, embed, xmp, stream, intel](TiffLayers& to) {
        std::string why;
        std::vector<std::string> said; // déjà dits la première fois
        return tiffLayerData(doc, zip, alpha, embed, to, why, said, xmp, stream, true, intel);
    };
    try {
        // Ce que l'écriture au fur et à mesure relit plus tard
        struct Pile {
            PsdWriteOptions options;
            std::vector<std::string> notes;
            std::optional<Export> out;
            bool written = false;
        };
        const auto pile = std::make_shared<Pile>();
        PsdWriteOptions& options = pile->options;
        options.embedProfile = embed;
        options.xmp = xmp;
        options.big = big || doc.width() > kMaxPsdSide || doc.height() > kMaxPsdSide;
        Export& out = pile->out.emplace(Export{doc, options, {}, pile->notes, {}, {}, 0, {}, false, {}, {}});
        Writing(out).forTiff(zip, alpha);
        notes.insert(notes.end(), pile->notes.begin(), pile->notes.end());
        if (!out.file.hasLayers) throw PsdError(translate("core", "Mode de couleur incompatible avec les calques TIFF."));
        if (intel)
            for (std::string& gone : dropIntelUnknown(out.file)) notes.push_back(std::move(gone));
        if (stream)
            data.write = [pile, intel](const FileSink& sink) -> std::optional<uint64_t> {
                if (std::exchange(pile->written, true)) return std::nullopt; // les plans se libèrent en partant : une seule fois
                try {
                    Output to(sink, UINT64_MAX);
                    const IntelOrder order = intelOrder(pile->out->file.header.big);
                    imageSourceData(to, pile->out->file, intel ? &order : nullptr);
                    return to.pos();
                } catch (const SinkError&) {
                } catch (const PsdError&) {
                }
                return std::nullopt;
            };
        else {
            try {
                data.layers = imageSourceData(out.file);
            } catch (const PsdError&) {
                if (options.big) throw;
                data = {};
                return again(data) || (error = translate("core", "Pas assez de mémoire pour enregistrer les calques TIFF."), false);
            }
        }
        data.again = again;
        data.big = options.big;
        data.intel = intel;
        Writer resources;
        writeResources(resources, out.file);
        data.resources = std::move(resources.out);
        return true;
    } catch (const PsdError& e) {
        error = e.what();
    } catch (const std::bad_alloc&) {
        error = translate("core", "Pas assez de mémoire pour enregistrer les calques TIFF.");
    }
    return false;
}

std::vector<uint8_t> writePsd(const Document& doc, std::string& error, std::vector<std::string>* warnings, const PsdWriteOptions& options)
{
    std::vector<uint8_t> bytes;
    if (!writePsd(doc, psd::memorySink(bytes), error, warnings, options)) bytes = {};
    return bytes;
}

bool writePsd(const Document& source, const PsdSink& sink, std::string& error, std::vector<std::string>* warnings, const PsdWriteOptions& options)
{
    using namespace psd;
    std::vector<std::string> embeddedNotes;
    const std::shared_ptr<const Document> folded = foldedCopy(source, embeddedNotes);
    const Document& doc = folded ? *folded : source;
    std::vector<std::string> notes;
    const auto finish = [&] {
        if (warnings)
            for (std::string& s : notes)
                if (std::find(warnings->begin(), warnings->end(), s) == warnings->end()) warnings->push_back(std::move(s));
        return true;
    };
    // Écrit le fichier entier ; faux s'il ne tient pas dans un PSD
    const auto attempt = [&](bool big) {
        notes = embeddedNotes;
        PsdWriteOptions o = options;
        o.big = big;
        Export out{doc, o, {}, notes, {}, {}, 0, {}, false, {}, {}};
        if (hasBlendCurves(source)) out.shown = &source; // les masques n'en approchent que l'arrondi
        try {
            Writing(out).run();
            big = out.file.header.big;
            Output file(sink, big ? UINT64_MAX : kMaxPsdSize - kSizeMargin);
            writeFile(file, out.file);
            if (options.reopening) *options.reopening = pixelMemory(out.file);
            return true;
        } catch (const PsdError&) {
            if (big) throw; // une section de plus de 4 Go : seul le PSB la tient
        }
        return false;
    };
    try {
        if (!attempt(options.big)) {
            if (!sink.resize(0)) throw SinkError{};
            attempt(true);
            notes.push_back(translate("core", "Le fichier dépasse 2 Go : il est enregistré en PSB."));
        }
        return finish();
    } catch (const SinkError&) {
        error.clear();
    } catch (const PsdError& e) {
        error = arg(translate("core", "Enregistrement en PSD impossible : %1."), translate("core", e.what()));
    } catch (const std::bad_alloc&) {
        error = translate("core", "Pas assez de mémoire pour enregistrer ce fichier PSD.");
    } catch (const std::length_error&) {
        error = translate("core", "Pas assez de mémoire pour enregistrer ce fichier PSD.");
    }
    return false;
}

void dropPsdStyle(Layer& layer)
{
    if (!layer.psd || layer.group) return;
    auto data = std::make_shared<psd::LayerData>(*layer.psd);
    if (std::erase_if(data->blocks, [](const auto& b) { return std::ranges::find(psd::kEffectKeys, std::string_view(b.key)) != std::end(psd::kEffectKeys); }))
        layer.psd = std::move(data);
}

} // namespace img
