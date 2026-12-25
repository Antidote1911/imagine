// Les images, les dégradés et les motifs de PostScript (porté de craft-libs, crates/ps/src/read/ops : image.rs, shading.rs,
// mesh.rs). Les fonctions des dégradés se calculent ici, dans leur espace de couleur : le PDF reçoit des couleurs toutes faites.
#include "postscriptgfx.h"

#include "translate.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace img::ps {

namespace {
constexpr size_t kMaxImageSamples = 400'000'000;
constexpr size_t kMaxConverted = 2'000'000; // pixels à plusieurs encres convertis un par un
constexpr size_t kAxisSamples = 256;
constexpr size_t kGridSamples = 48;
constexpr size_t kMaxFunctionSamples = size_t{1} << 22;
constexpr size_t kMaxMesh = 2'000'000; // sommets ou carreaux

// ---------- Images ----------

struct ImageParams {
    size_t w = 0, h = 0, bpc = 8;
    M matrix;
    std::vector<Obj> sources;
    std::vector<double> decode;
    bool interpolate = false;
};

size_t whole(double v) { return static_cast<size_t>(std::clamp(v, 0.0, 1e9)); }

bool isTrue(const Obj& o) { return o.t == Obj::T::Bool && o.i; }

ImageParams dictParams(Interp& ip, const Dict* d, size_t comps)
{
    ImageParams p;
    const auto w = numberOf(ip, d, "Width"), h = numberOf(ip, d, "Height");
    if (!w || !h) raise("typecheck");
    p.w = whole(*w);
    p.h = whole(*h);
    p.bpc = whole(numberOf(ip, d, "BitsPerComponent").value_or(8));
    p.matrix = matrixOf(ip.get(d, "ImageMatrix"));
    const Obj src = ip.get(d, "DataSource");
    if (src.isArr() && !src.x && isTrue(ip.get(d, "MultipleDataSources"))) {
        if (src.len < comps) raise("rangecheck");
        for (size_t i = 0; i < comps; ++i) p.sources.push_back(src.at(i));
    } else p.sources.push_back(src);
    p.decode = numbers(ip.get(d, "Decode"));
    if (p.decode.size() != 2 * comps) p.decode.clear();
    p.interpolate = isTrue(ip.get(d, "Interpolate"));
    return p;
}

// Les données d'une source : une chaîne (répétée), un fichier, ou une procédure (rappelée tant qu'il en manque)
std::string readSource(Interp& ip, const Obj& src, size_t need, bool& dct)
{
    std::string out;
    if (src.isStr()) {
        while (src.len && out.size() < need) out += src.bytes().substr(0, need - out.size());
    } else if (src.t == Obj::T::File) {
        if (const auto raw = ip.srcs.dct(src.id())) {
            dct = true;
            ip.alloc(raw->size());
            ip.srcs.settle(src.id());
            return *raw;
        }
        while (out.size() < need) {
            const int c = ip.srcs.read(src.id());
            if (c < 0) break;
            out.push_back(static_cast<char>(c));
        }
        ip.srcs.settle(src.id());
    } else if (src.isProc()) {
        for (int empty = 0; out.size() < need && empty < 2;) {
            ip.call(src);
            const Obj s = ip.popStr();
            if (s.len) out += s.bytes().substr(0, need - out.size());
            else if (++empty; out.empty()) break;
        }
    } else raise("typecheck");
    out.resize(need, '\0');
    return out;
}

// Tous les échantillons, les couches de chaque pixel à la suite, chaque ligne finie sur un octet
std::string readSamples(Interp& ip, const ImageParams& p, size_t comps, bool& dct)
{
    if (p.w > kMaxImageSamples || p.h > kMaxImageSamples || (p.w && p.h > kMaxImageSamples / p.w / comps)) raise("limitcheck");
    if (p.bpc != 1 && p.bpc != 2 && p.bpc != 4 && p.bpc != 8 && p.bpc != 12 && p.bpc != 16) raise("limitcheck");
    const size_t row = (p.w * comps * p.bpc + 7) / 8, total = row * p.h;
    ip.alloc(std::max(total, p.w * p.h * comps));
    ip.chargeBytes(total);
    if (p.sources.size() <= 1) return readSource(ip, p.sources.at(0), total, dct);
    // Une source par couche, lues tour à tour : chaque appel donne la suite de la sienne, souvent une ligne
    if (p.bpc != 8) raise("limitcheck");
    const size_t plane = p.w * p.h;
    std::vector<std::string> planes(comps);
    for (int stalled = 0; stalled < 2 && std::ranges::any_of(planes, [&](const auto& pl) { return pl.size() < plane; });) {
        bool progress = false;
        for (size_t i = 0; i < comps; ++i) {
            if (planes[i].size() >= plane) continue;
            const Obj& src = p.sources[i];
            const size_t before = planes[i].size();
            if (src.t == Obj::T::File) {
                for (size_t n = 0; n < p.w; ++n) {
                    const int c = ip.srcs.read(src.id());
                    if (c < 0) break;
                    planes[i].push_back(static_cast<char>(c));
                }
            } else {
                if (src.isProc()) ip.call(src);
                else if (!src.isStr()) raise("typecheck");
                const Obj s = src.isStr() ? src : ip.popStr();
                ip.charge(1);
                planes[i] += s.bytes().substr(0, plane - before);
            }
            progress = progress || planes[i].size() > before;
        }
        stalled = progress ? 0 : stalled + 1;
    }
    std::string out(plane * comps, '\0');
    for (size_t c = 0; c < comps; ++c)
        for (size_t i = 0; i < std::min(plane, planes[c].size()); ++i) out[i * comps + c] = planes[c][i];
    return out;
}

// Du carré unité à la page, pour une image de w × h échantillons
M placement(Interp& ip, const ImageParams& p)
{
    const auto inv = p.matrix.inv();
    if (!inv) raise("undefinedresult");
    const auto w = static_cast<double>(p.w), h = static_cast<double>(p.h);
    return M{{w, 0, 0, -h, 0, h}}.then(*inv).then(ip.gs.ctm);
}

// Les échantillons de 1 à 16 bits, un par octet : l'indice tel quel jusqu'à 8 bits, l'octet de poids fort au-delà
std::string unpacked(std::string_view data, const ImageParams& p, size_t comps)
{
    const size_t n = p.w * comps, row = (n * p.bpc + 7) / 8;
    std::string out;
    out.reserve(n * p.h);
    for (size_t y = 0; y < p.h; ++y)
        for (size_t i = 0; i < n; ++i) {
            const size_t bit = y * row * 8 + i * p.bpc, at = bit / 8;
            const uint32_t two = static_cast<uint32_t>(at < data.size() ? static_cast<uint8_t>(data[at]) : 0) << 8 |
                                 static_cast<uint32_t>(at + 1 < data.size() ? static_cast<uint8_t>(data[at + 1]) : 0);
            const size_t keep = std::min<size_t>(p.bpc, 8);
            out.push_back(static_cast<char>(two >> (16 - bit % 8 - keep) & ((1u << keep) - 1)));
        }
    return out;
}

void paintImage(Interp& ip, ImageParams p, const SpacePtr& space, std::shared_ptr<PdfImage> mask = nullptr, std::vector<int> maskColors = {})
{
    const size_t comps = space->comps();
    bool dct = false;
    std::string data = readSamples(ip, p, comps, dct);
    const M cm = placement(ip, p);
    if (ip.gs.nullDev || p.w == 0 || p.h == 0) return;
    ip.charge(ip.gs.clip ? ip.gs.clip->depth / 8 : 0);
    PdfImage img;
    img.w = static_cast<uint32_t>(p.w);
    img.h = static_cast<uint32_t>(p.h);
    img.interpolate = p.interpolate;
    img.mask = std::move(mask);
    const auto device = [](const Space& s) -> std::optional<PdfImage::Space> {
        if (s.k == Space::K::Gray) return PdfImage::Space::Gray;
        if (s.k == Space::K::Rgb) return PdfImage::Space::Rgb;
        if (s.k == Space::K::Cmyk) return PdfImage::Space::Cmyk;
        return std::nullopt;
    };
    img.indexed = space->k == Space::K::Indexed;
    if (const auto s = device(img.indexed ? *space->base : *space); s && (!img.indexed || p.bpc <= 8)) {
        img.space = *s;
        img.hival = std::min<size_t>(space->hival, 255);
        if (img.indexed) {
            img.lookup = space->lookup;
            img.lookup.resize((img.hival + 1) * space->base->comps(), '\0');
        }
        const bool deep = !dct && p.bpc > 8;
        img.bpc = deep || dct ? 8 : static_cast<int>(p.bpc);
        img.dct = dct;
        img.data = deep ? unpacked(data, p, comps) : std::move(data);
        img.decode = std::move(p.decode);
        if (deep)
            for (int& c : maskColors) c >>= p.bpc - 8;
        img.maskColors = std::move(maskColors);
        return ip.out->image(ip.gs.clip, cm, std::move(img), nullptr, ip.gs.overprint);
    }
    // Les autres espaces (tons directs, palettes de tons directs, Lab) : chaque pixel est converti
    if (dct) return ip.warn(translate("core", "Une image JPEG dans un espace de couleur particulier n'est pas dessinée."));
    if (comps > 1 && p.w * p.h > kMaxConverted) return ip.warn(translate("core", "Une image dans un espace de couleur particulier est trop grande : elle n'est pas dessinée."));
    if (p.bpc != 8) data = unpacked(data, p, comps);
    ip.charge(data.size() / 4 + 1);
    ip.alloc(data.size() + p.w * p.h * 4);
    const size_t keep = std::min<size_t>(p.bpc, 8);
    const double top = static_cast<double>((1u << keep) - 1);
    const auto value = [&](size_t c, uint8_t v) { // l'échantillon dans l'espace de l'image
        double lo = space->k == Space::K::Lab && c > 0 ? -100 : 0, hi = space->k == Space::K::Indexed ? top : space->k == Space::K::Lab ? 100 : 1;
        if (!p.decode.empty()) lo = p.decode[2 * c], hi = p.decode[2 * c + 1];
        return lo + v / top * (hi - lo);
    };
    std::vector<DevColor> colors;
    std::vector<uint32_t> pixels; // l'indice de la couleur de chaque pixel
    std::unordered_map<std::string, uint32_t> seen;
    pixels.reserve(p.w * p.h);
    std::vector<double> v(comps);
    for (size_t i = 0; i + comps <= data.size(); i += comps) {
        const std::string px = data.substr(i, comps);
        auto it = seen.find(px);
        if (it == seen.end()) {
            for (size_t c = 0; c < comps; ++c) v[c] = value(c, static_cast<uint8_t>(px[c]));
            ip.charge(8);
            colors.push_back(toDevice(ip, *space, v));
            it = seen.emplace(px, static_cast<uint32_t>(colors.size() - 1)).first;
        }
        pixels.push_back(it->second);
    }
    // En CMJN dès qu'une couleur l'est
    const bool cmyk = std::ranges::any_of(colors, [](const DevColor& c) { return c.n == 4; });
    if (cmyk)
        for (DevColor& c : colors) {
            if (c.n == 1) c = {4, {0, 0, 0, 1 - c.v[0]}};
            else if (c.n == 3) c = {4, {1 - c.v[0], 1 - c.v[1], 1 - c.v[2], 0}};
        }
    std::string table;
    const auto n = static_cast<size_t>(packColors(colors, table));
    img.space = n == 4 ? PdfImage::Space::Cmyk : n == 1 ? PdfImage::Space::Gray : PdfImage::Space::Rgb;
    img.indexed = false;
    if (!maskColors.empty()) {
        // Les couleurs masquées ne se lisent plus après la conversion : un masque les remplace
        img.mask = std::make_shared<PdfImage>();
        img.mask->w = img.w;
        img.mask->h = img.h;
        const size_t row = (p.w + 7) / 8;
        img.mask->data.assign(row * p.h, '\0');
        for (size_t i = 0; i < pixels.size(); ++i) {
            bool hidden = true;
            for (size_t c = 0; c < comps; ++c) {
                const int sample = static_cast<uint8_t>(data[i * comps + c]);
                hidden = hidden && sample >= maskColors[2 * c] >> (p.bpc - keep) && sample <= maskColors[2 * c + 1] >> (p.bpc - keep);
            }
            if (hidden) img.mask->data[i / p.w * row + i % p.w / 8] |= static_cast<char>(0x80u >> i % p.w % 8);
        }
    }
    img.data.reserve(pixels.size() * n);
    for (const uint32_t i : pixels) img.data.append(table, i * n, n);
    ip.out->image(ip.gs.clip, cm, std::move(img), nullptr, ip.gs.overprint);
}

// w h bits matrice source : les opérandes communs aux anciennes formes, la source déjà retirée
ImageParams oldParams(Interp& ip, std::vector<Obj> sources, bool mask, bool& polarity)
{
    ImageParams p;
    p.sources = std::move(sources);
    p.matrix = ip.popMatrix();
    if (mask) polarity = ip.popBool(), p.bpc = 1;
    else p.bpc = ip.popSize();
    p.h = ip.popSize();
    p.w = ip.popSize();
    return p;
}

void image(Interp& ip)
{
    const Obj top = ip.pop();
    if (top.isDict()) {
        const SpacePtr space = ip.gs.space;
        const size_t comps = space->comps();
        const int64_t kind = toInt(numberOf(ip, top.d, "ImageType").value_or(1));
        if (kind == 3 && toInt(numberOf(ip, top.d, "InterleaveType").value_or(0)) == 3) {
            // Une image et son masque, lus à part ; ils couvrent la même place
            const Obj pixels = ip.get(top.d, "DataDict"), cover = ip.get(top.d, "MaskDict");
            if (!pixels.isDict() || !cover.isDict()) raise("typecheck");
            ImageParams m = dictParams(ip, cover.d, 1);
            m.bpc = 1;
            bool dct = false;
            const auto mask = std::make_shared<PdfImage>();
            mask->data = readSamples(ip, m, 1, dct);
            mask->w = static_cast<uint32_t>(m.w);
            mask->h = static_cast<uint32_t>(m.h);
            if (!m.decode.empty() && m.decode[0] > 0.5) mask->decode = {1, 0};
            return paintImage(ip, dictParams(ip, pixels.d, comps), space, dct || !m.w || !m.h ? nullptr : mask);
        }
        ImageParams p = dictParams(ip, top.d, comps);
        std::vector<int> hidden;
        if (kind == 4) {
            // Une couleur, ou un intervalle par couche, qui ne se peint pas
            const std::vector<double> v = numbers(ip.get(top.d, "MaskColor"));
            if (v.size() != comps && v.size() != 2 * comps) raise("rangecheck");
            for (size_t i = 0; i < 2 * comps; ++i) hidden.push_back(static_cast<int>(std::clamp(v[v.size() == comps ? i / 2 : i], 0.0, 65535.0)));
        }
        return paintImage(ip, std::move(p), space, nullptr, std::move(hidden));
    }
    bool unused = false;
    paintImage(ip, oldParams(ip, {top}, false, unused), Space::gray());
}

void colorimage(Interp& ip)
{
    const size_t comps = ip.popSize();
    const bool multi = ip.popBool();
    if (comps != 1 && comps != 3 && comps != 4) raise("rangecheck");
    std::vector<Obj> sources(multi ? comps : 1);
    for (size_t i = sources.size(); i-- > 0;) sources[i] = ip.pop();
    bool unused = false;
    paintImage(ip, oldParams(ip, std::move(sources), false, unused), comps == 1 ? Space::gray() : comps == 3 ? Space::rgb() : Space::cmyk());
}

void imagemask(Interp& ip)
{
    const Obj top = ip.pop();
    ImageParams p;
    bool ones = false; // les bits à 1 se peignent
    if (top.isDict()) {
        p = dictParams(ip, top.d, 1);
        ones = !p.decode.empty() && p.decode[0] > 0.5;
        p.bpc = 1;
    } else p = oldParams(ip, {top}, true, ones);
    bool dct = false;
    PdfImage img;
    img.data = readSamples(ip, p, 1, dct);
    const M cm = placement(ip, p);
    if (ip.gs.nullDev || dct) return;
    ip.charge(ip.gs.clip ? ip.gs.clip->depth / 8 : 0);
    img.w = static_cast<uint32_t>(p.w);
    img.h = static_cast<uint32_t>(p.h);
    img.bpc = 1;
    img.space = PdfImage::Space::Mask;
    if (ones) img.decode = {1, 0};
    const Paint paint = currentPaint(ip);
    ip.out->image(ip.gs.clip, cm, std::move(img), &paint.ink, paint.overprint);
}

// ---------- Fonctions ----------

struct Function {
    enum class K : uint8_t { Exponential, Stitching, Sampled, Proc, Each };
    K k = K::Proc;
    std::vector<double> c0, c1, domain, encode, decode, bounds, samples;
    double n = 1;
    std::vector<Function> parts;
    std::vector<size_t> size;
    size_t outs = 0;
    Obj proc;
};

double at(const std::vector<double>& v, size_t i, double or_) { return i < v.size() ? v[i] : or_; }
double clampTo(double v, double a, double b) { return std::isnan(v) ? a : std::clamp(v, std::min(a, b), std::max(a, b)); }

Function parseFunction(Interp& ip, const Obj& o, int depth)
{
    if (depth > 8) raise("limitcheck");
    ip.charge(4);
    ip.alloc(sizeof(Function));
    Function f;
    if (o.isProc()) {
        f.proc = o;
        return f;
    }
    const auto parts = [&](const Obj& a) {
        if (!a.isArr()) raise("typecheck");
        for (size_t i = 0; i < a.len; ++i) f.parts.push_back(parseFunction(ip, a.at(i), depth + 1));
    };
    if (o.isArr()) {
        f.k = Function::K::Each;
        parts(o);
        return f;
    }
    if (!o.isDict()) raise("typecheck");
    const Dict* d = o.d;
    const auto list = [&](const char* key) { return numbers(ip.get(d, key)); };
    const auto orElse = [](std::vector<double> v, std::vector<double> or_) { return v.empty() ? or_ : v; };
    f.domain = orElse(list("Domain"), {0, 1});
    f.encode = list("Encode");
    switch (toInt(numberOf(ip, d, "FunctionType").value_or(-1))) {
    case 2:
        f.k = Function::K::Exponential;
        f.c0 = orElse(list("C0"), {0});
        f.c1 = orElse(list("C1"), {1});
        f.n = numberOf(ip, d, "N").value_or(1);
        return f;
    case 3:
        f.k = Function::K::Stitching;
        parts(ip.get(d, "Functions"));
        f.bounds = list("Bounds");
        return f;
    case 0: {
        f.k = Function::K::Sampled;
        const auto range = list("Range");
        f.outs = range.size() / 2;
        const size_t bps = whole(numberOf(ip, d, "BitsPerSample").value_or(8));
        size_t count = std::max<size_t>(f.outs, 1);
        for (const double s : list("Size")) {
            f.size.push_back(std::max<size_t>(whole(s), 1));
            if (f.size.back() > kMaxFunctionSamples / count) raise("limitcheck");
            count *= f.size.back();
        }
        // Quatre entrées au plus : l'interpolation visite les 2^n échantillons voisins
        if (f.size.empty() || f.size.size() > 4 || f.outs == 0 || (bps != 1 && bps != 2 && bps != 4 && bps != 8 && bps != 12 && bps != 16 && bps != 24 && bps != 32))
            raise("rangecheck");
        ip.charge(count);
        ip.alloc(count * sizeof(double));
        const size_t need = (count * bps + 7) / 8;
        const Obj src = ip.get(d, "DataSource");
        std::string data;
        if (src.isStr()) data = src.bytes().substr(0, need);
        else if (src.t == Obj::T::File) {
            for (int c = 0; data.size() < need && (c = ip.srcs.read(src.id())) >= 0;) data.push_back(static_cast<char>(c));
        } else raise("typecheck");
        data.resize(need, '\0');
        size_t bit = 0;
        const double max = static_cast<double>((uint64_t{1} << bps) - 1);
        f.samples.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            uint64_t v = 0;
            for (size_t b = 0; b < bps; ++b, ++bit) v = v << 1 | (static_cast<uint8_t>(data[bit / 8]) >> (7 - bit % 8) & 1);
            f.samples.push_back(static_cast<double>(v) / max);
        }
        if (f.encode.empty())
            for (const size_t s : f.size) f.encode.push_back(0), f.encode.push_back(static_cast<double>(s - 1));
        f.decode = orElse(list("Decode"), range);
        return f;
    }
    default: raise("rangecheck");
    }
}

std::vector<double> eval(Interp& ip, const Function& f, const std::vector<double>& x, int depth = 0)
{
    if (depth > 16) raise("limitcheck");
    ip.charge(1);
    std::vector<double> out;
    const double t = clampTo(at(x, 0, 0), at(f.domain, 0, 0), at(f.domain, 1, 1));
    switch (f.k) {
    case Function::K::Exponential: {
        const double k = std::pow(t, f.n);
        for (size_t i = 0; i < std::max(f.c0.size(), f.c1.size()); ++i) out.push_back(at(f.c0, i, 0) + k * (at(f.c1, i, 1) - at(f.c0, i, 0)));
        return out;
    }
    case Function::K::Stitching: {
        if (f.parts.empty()) return {0};
        size_t i = 0;
        while (i < f.bounds.size() && i + 1 < f.parts.size() && t >= f.bounds[i]) ++i;
        const double lo = i ? f.bounds[i - 1] : at(f.domain, 0, 0), hi = at(f.bounds, i, at(f.domain, 1, 1));
        const double e0 = at(f.encode, 2 * i, 0), e1 = at(f.encode, 2 * i + 1, 1);
        return eval(ip, f.parts[i], {hi > lo ? e0 + (t - lo) / (hi - lo) * (e1 - e0) : e0}, depth + 1);
    }
    case Function::K::Sampled: {
        std::vector<std::pair<size_t, double>> corners{{0, 1.0}};
        size_t stride = f.outs;
        for (size_t k = 0; k < f.size.size(); ++k) {
            const double d0 = at(f.domain, 2 * k, 0), d1 = at(f.domain, 2 * k + 1, 1), last = static_cast<double>(f.size[k] - 1);
            const double xk = clampTo(at(x, k, 0), d0, d1), e0 = at(f.encode, 2 * k, 0), e1 = at(f.encode, 2 * k + 1, last);
            const double e = clampTo(d1 != d0 ? e0 + (xk - d0) / (d1 - d0) * (e1 - e0) : e0, 0, last);
            const auto i0 = static_cast<size_t>(e);
            const size_t i1 = std::min(i0 + 1, f.size[k] - 1);
            const double frac = e - static_cast<double>(i0);
            const size_t n = corners.size();
            for (size_t c = 0; c < n; ++c) {
                corners.emplace_back(corners[c].first + i1 * stride, corners[c].second * frac);
                corners[c] = {corners[c].first + i0 * stride, corners[c].second * (1 - frac)};
            }
            stride *= f.size[k];
        }
        for (size_t j = 0; j < f.outs; ++j) {
            double v = 0;
            for (const auto& [offset, w] : corners) v += f.samples[offset + j] * w;
            out.push_back(at(f.decode, 2 * j, 0) + v * (at(f.decode, 2 * j + 1, 1) - at(f.decode, 2 * j, 0)));
        }
        return out;
    }
    case Function::K::Proc: {
        const size_t before = ip.o.size();
        for (const double v : x) ip.pushNum(v);
        ip.call(f.proc);
        if (ip.o.size() < before) raise("stackunderflow");
        out.resize(ip.o.size() - before);
        if (out.size() > 64) raise("rangecheck");
        for (size_t i = out.size(); i-- > 0;) out[i] = ip.popNum();
        return out;
    }
    case Function::K::Each:
        for (const Function& part : f.parts) out.push_back(at(eval(ip, part, x, depth + 1), 0, 0));
        return out;
    }
    return out;
}

// ---------- Dégradés ----------

struct Colors {
    SpacePtr space;
    std::optional<Function> function;
    DevColor of(Interp& ip, const std::vector<double>& x) const { return toDevice(ip, *space, function ? eval(ip, *function, x) : x); }
};

// Les nombres d'une maille : ceux d'un tableau, ou des bits à remettre à l'échelle de Decode
struct MeshReader {
    std::vector<double> nums, decode;
    std::string data;
    bool packed = false, ended = false;
    size_t pos = 0; // indice, ou bit
    size_t perCoord = 8, perComp = 8, perFlag = 8;

    double next(size_t bits, size_t range)
    {
        if (!packed) {
            if (pos >= nums.size()) ended = true;
            return ended ? 0 : nums[pos++];
        }
        const double v = static_cast<double>(raw(bits)), max = static_cast<double>((uint64_t{1} << bits) - 1), d0 = at(decode, 2 * range, 0);
        return d0 + v / max * (at(decode, 2 * range + 1, 1) - d0);
    }
    uint64_t raw(size_t bits)
    {
        if (pos + bits > data.size() * 8) ended = true;
        uint64_t v = 0;
        for (size_t b = 0; b < bits && !ended; ++b, ++pos) v = v << 1 | (static_cast<uint8_t>(data[pos / 8]) >> (7 - pos % 8) & 1);
        return v;
    }
    int flag() { return packed ? static_cast<int>(raw(perFlag) & 3) : static_cast<int>(clampTo(next(0, 0), 0, 3)); }
    Pt point()
    {
        const double x = next(perCoord, 0);
        return {x, next(perCoord, 1)};
    }
    std::vector<double> color(size_t n)
    {
        std::vector<double> v;
        for (size_t i = 0; i < n; ++i) v.push_back(next(perComp, 2 + i));
        return v;
    }
    void align() { if (packed) pos = (pos + 7) / 8 * 8; }
};

// Triangles libres ou en grille, carreaux de Coons ou en produit tensoriel : chacun est écrit en entier
void buildMesh(Interp& ip, const Dict* d, int64_t kind, const Colors& colors, PdfShading& s)
{
    MeshReader r;
    const auto count = [&](const char* k, double lo, double hi) { return static_cast<size_t>(std::clamp(numberOf(ip, d, k).value_or(0), lo, hi)); };
    r.perCoord = count("BitsPerCoordinate", 1, 32);
    r.perComp = count("BitsPerComponent", 1, 16);
    r.perFlag = count("BitsPerFlag", 2, 8);
    r.decode = numbers(ip.get(d, "Decode"));
    const Obj src = ip.get(d, "DataSource");
    if (src.isArr()) {
        ip.alloc(src.len * sizeof(double));
        r.nums = numbers(src);
    } else {
        r.packed = true;
        if (src.isStr()) r.data = src.bytes();
        else if (src.t == Obj::T::File) {
            for (int c = 0; r.data.size() < 64u << 20 && (c = ip.srcs.read(src.id())) >= 0;) r.data.push_back(static_cast<char>(c));
        } else raise("typecheck");
        ip.alloc(r.data.size());
    }
    const size_t comps = colors.function ? 1 : colors.space->comps();
    std::vector<DevColor> out;
    if (kind <= 5) {
        s.k = PdfShading::K::Triangles;
        std::vector<Pt> verts;
        std::vector<DevColor> tones;
        std::vector<std::array<size_t, 3>> tris;
        std::vector<size_t> pending;
        while (verts.size() < kMaxMesh) {
            ip.charge(1);
            const int flag = kind == 4 ? r.flag() : 0;
            const Pt p = r.point();
            const auto c = r.color(comps);
            if (r.ended) break;
            if (kind == 4) r.align();
            verts.push_back(p);
            tones.push_back(colors.of(ip, c));
            const size_t n = verts.size() - 1;
            if (kind == 5) continue;
            // 0 : trois nouveaux sommets ; 1 et 2 : un côté du triangle précédent
            if (flag == 1 && !tris.empty()) tris.push_back({tris.back()[1], tris.back()[2], n});
            else if (flag == 2 && !tris.empty()) tris.push_back({tris.back()[0], tris.back()[2], n});
            else if (pending.push_back(n); pending.size() == 3) tris.push_back({pending[0], pending[1], pending[2]}), pending.clear();
        }
        if (kind == 5) {
            const size_t row = count("VerticesPerRow", 2, 1e9);
            for (size_t y = 0; (y + 2) * row <= verts.size(); ++y)
                for (size_t x = 0; x + 1 < row; ++x) {
                    const size_t a = y * row + x;
                    tris.push_back({a, a + 1, a + row});
                    tris.push_back({a + 1, a + row + 1, a + row});
                }
        }
        ip.alloc(tris.size() * 3 * (sizeof(Pt) + sizeof(DevColor)));
        for (const auto& t : tris)
            for (const size_t i : t) s.points.push_back(verts[i]), out.push_back(tones[i]);
    } else {
        s.k = kind == 6 ? PdfShading::K::Coons : PdfShading::K::Tensor;
        const size_t points = kind == 6 ? 12 : 16;
        std::vector<Pt> last;
        std::vector<DevColor> lastTones;
        for (size_t n = 0; n < kMaxMesh; ++n) {
            ip.charge(8);
            const int flag = r.flag();
            std::vector<Pt> pts;
            std::vector<DevColor> tones;
            if (flag && !last.empty()) { // un côté du carreau précédent, dans l'ordre de ses points
                const auto f = static_cast<size_t>(flag);
                for (size_t i = 0; i < 4; ++i) pts.push_back(last[(3 * f + i) % 12]);
                tones = {lastTones[f], lastTones[(f + 1) % 4]};
            }
            while (pts.size() < points) pts.push_back(r.point());
            while (tones.size() < 4) {
                const auto c = r.color(comps);
                if (r.ended) break;
                tones.push_back(colors.of(ip, c));
            }
            if (r.ended) break;
            r.align();
            ip.alloc(points * sizeof(Pt));
            s.points.insert(s.points.end(), pts.begin(), pts.end());
            out.insert(out.end(), tones.begin(), tones.end());
            last = std::move(pts);
            lastTones = std::move(tones);
        }
    }
    s.comps = packColors(out, s.colors);
}

// Faux pour un dégradé qui ne se dessine pas
bool buildShading(Interp& ip, const Dict* d, PdfShading& s)
{
    const int64_t kind = toInt(numberOf(ip, d, "ShadingType").value_or(0));
    Colors colors;
    colors.space = parseSpace(ip, ip.get(d, "ColorSpace"));
    if (const Obj f = ip.get(d, "Function"); f.t != Obj::T::Null) colors.function = parseFunction(ip, f, 0);
    if (const auto b = numbers(ip.get(d, "BBox")); b.size() == 4) s.box = {b[0], b[1], b[2], b[3]};
    const Obj extend = ip.get(d, "Extend");
    s.extend[0] = isTrue(extend.at(0));
    s.extend[1] = isTrue(extend.at(1));
    std::vector<DevColor> out;
    if (kind == 2 || kind == 3) {
        s.k = kind == 2 ? PdfShading::K::Axial : PdfShading::K::Radial;
        s.coords = numbers(ip.get(d, "Coords"));
        if (s.coords.size() != (kind == 2 ? 4u : 6u)) raise("rangecheck");
        const auto domain = numbers(ip.get(d, "Domain"));
        const double a = at(domain, 0, 0), b = at(domain, 1, 1);
        s.samples = kAxisSamples;
        for (size_t i = 0; i < kAxisSamples; ++i) out.push_back(colors.of(ip, {a + (b - a) * static_cast<double>(i) / (kAxisSamples - 1)}));
    } else if (kind == 1) {
        s.k = PdfShading::K::Function;
        s.coords = numbers(ip.get(d, "Domain"));
        if (s.coords.empty()) s.coords = {0, 1, 0, 1};
        if (s.coords.size() != 4) raise("rangecheck");
        if (const Obj m = ip.get(d, "Matrix"); m.isArr()) s.matrix = matrixOf(m);
        s.samples = kGridSamples;
        const auto& c = s.coords;
        for (size_t j = 0; j < kGridSamples; ++j)
            for (size_t i = 0; i < kGridSamples; ++i)
                out.push_back(colors.of(ip, {c[0] + (c[1] - c[0]) * static_cast<double>(i) / (kGridSamples - 1), c[2] + (c[3] - c[2]) * static_cast<double>(j) / (kGridSamples - 1)}));
    } else if (kind >= 4 && kind <= 7) {
        buildMesh(ip, d, kind, colors, s);
        return !s.points.empty();
    } else {
        ip.warn(arg(translate("core", "Un dégradé de type %1 n'est pas dessiné."), std::to_string(kind)));
        return false;
    }
    s.comps = packColors(out, s.colors);
    return true;
}

void shfill(Interp& ip)
{
    const Dict* d = ip.popDict();
    if (ip.gs.nullDev) return;
    PdfShading s;
    if (!buildShading(ip, d, s)) return;
    ip.charge(ip.gs.clip ? ip.gs.clip->depth / 8 : 0);
    ip.out->shade(ip.gs.clip, nullptr, false, ip.gs.ctm, std::move(s), ip.gs.overprint);
}

// ---------- Motifs ----------

M patternMatrix(Interp& ip, const Dict* d)
{
    const Obj m = ip.get(d, kPatternMatrix);
    return m.isArr() ? matrixOf(m) : M();
}

size_t paintCell(Interp& ip, Dict* d, bool uncolored)
{
    const auto box = numbers4(ip.get(d, "BBox"));
    const Pt step{numberOf(ip, d, "XStep").value_or(box[2] - box[0]), numberOf(ip, d, "YStep").value_or(box[3] - box[1])};
    if (step.x == 0 || step.y == 0 || !std::isfinite(step.x) || !std::isfinite(step.y)) raise("rangecheck");
    const Obj paint = ip.get(d, "PaintProc");
    if (paint.t == Obj::T::Null) raise("undefined");
    const M m = patternMatrix(ip, d);
    ip.out->beginCell();
    try {
        ip.runBody([&] {
            // Dans l'espace du motif, sans masque et avec un tracé vide
            GState& g = ip.gs;
            g.ctm = M();
            g.clip = nullptr;
            newPath(ip);
            g.nullDev = false;
            if (uncolored) {
                g.space = g.patternBase ? g.patternBase : g.color.size() == 3 ? Space::rgb() : g.color.size() == 4 ? Space::cmyk() : Space::gray();
                if (g.color.empty()) g.color = g.space->initial();
                g.colorLocked = true;
            } else {
                g.space = Space::gray();
                g.color = {0};
            }
            g.pattern = nullptr;
            ip.push(Obj::dict(d));
            ip.call(paint);
        });
    } catch (...) {
        ip.out->dropCell();
        throw;
    }
    return ip.out->endCell(box, step, m);
}
} // namespace

bool fillPattern(Interp& ip, const SegPath& path, bool eo)
{
    Dict* d = ip.gs.pattern;
    if (!d) return false;
    const auto type = numberOf(ip, d, "PatternType");
    if (type == 2.0) {
        const Obj sh = ip.get(d, "Shading");
        if (!sh.isDict()) return false;
        PdfShading s;
        if (buildShading(ip, sh.d, s)) ip.out->shade(ip.gs.clip, &path, eo, patternMatrix(ip, d), std::move(s), ip.gs.overprint);
        return true;
    }
    if (type != 1.0) return false;
    // La cellule se peint une fois, et une fois par couleur quand elle n'a pas la sienne
    const bool uncolored = numberOf(ip, d, "PaintType") == 2.0;
    std::vector<uint64_t> tints;
    if (uncolored)
        for (const double v : ip.gs.color) tints.push_back(ip.key(Obj::real(v)).v);
    const std::tuple key{ip.key(Obj::dict(d)), tints, uncolored && ip.gs.patternBase ? ip.gs.patternBase->id + 1 + (static_cast<uint64_t>(ip.gs.patternBase->k) << 60) : 0, ip.gs.overprint};
    size_t n = 0;
    if (const auto it = ip.cells.find(key); it != ip.cells.end()) n = it->second;
    else {
        n = paintCell(ip, d, uncolored);
        if (ip.cells.size() < 10000) ip.cells.emplace(key, n);
    }
    ip.out->fillTiling(ip.gs.clip, path, eo, n, ip.gs.overprint);
    return true;
}

void imageOps(std::vector<Op>& t)
{
    const std::initializer_list<Op> ops = {{"image", image}, {"colorimage", colorimage}, {"imagemask", imagemask}};
    t.insert(t.end(), ops);
}

void shadingOps(std::vector<Op>& t) { t.push_back({"shfill", shfill}); }

} // namespace img::ps
