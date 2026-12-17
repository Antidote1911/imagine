#include "grd.h"

#include "descriptor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <unordered_map>

namespace img::grd {

namespace {

using psd::Descriptor;
using psd::Value;

// Surcoût compté pour chaque nom de dossier, comme une String de 64 bits dans craft-psd
constexpr size_t kFolderNameOverhead = 24;

struct Failure {
    std::string why;
};

// Le seul passage d'un nombre vers un float : NaN n'a pas de valeur (nullopt), le reste est saturé à la plage du
// float, pour qu'une valeur plus grande ne donne jamais un résultat plus petit
std::optional<float> finite(double v)
{
    if (std::isnan(v)) return std::nullopt;
    return static_cast<float>(std::clamp(v, static_cast<double>(std::numeric_limits<float>::lowest()),
                                         static_cast<double>(std::numeric_limits<float>::max())));
}

float num(const Descriptor& d, std::string_view k)
{
    return finite(d.number(k, 0.0)).value_or(0.0f);
}

float clamp01(float v)
{
    return std::clamp(v, 0.0f, 1.0f);
}

// Teinte en degrés : une valeur de 0 à 360 (360 compris) reste telle quelle, les autres font le tour
float hue(float h)
{
    if (h >= 0.0f && h <= 360.0f) return h;
    const float r = std::fmod(h, 360.0f);
    return r < 0 ? r + 360.0f : r;
}

const std::vector<Value>& listOf(const Descriptor& d, std::string_view k)
{
    static const std::vector<Value> empty;
    const Value* v = d.get(k);
    return v && v->type == Value::Type::List ? v->list : empty;
}

const Descriptor* objectOf(const Value& v)
{
    return v.type == Value::Type::Object || v.type == Value::Type::GlobalObject ? v.desc() : nullptr;
}

bool enumIs(const Descriptor& d, std::string_view k, std::string_view v)
{
    const Value* e = d.get(k);
    return e && e->type == Value::Type::Enum && e->id == v;
}

std::optional<Color> colorOf(const Descriptor& c)
{
    using M = Color::Model;
    const std::string& id = c.classId;
    if (id == "RGBC") {
        auto channel = [&](std::string_view k) { return clamp01(finite(c.number(k, 0.0) / 255.0).value_or(0.0f)); };
        return Color{M::Rgb, {channel("Rd  "), channel("Grn "), channel("Bl  "), 0}};
    }
    if (id == "HSBC")
        return Color{M::Hsb, {hue(num(c, "H   ")), clamp01(num(c, "Strt") / 100.0f), clamp01(num(c, "Brgh") / 100.0f), 0}};
    if (id == "CMYC")
        return Color{M::Cmyk, {clamp01(num(c, "Cyn ") / 100.0f), clamp01(num(c, "Mgnt") / 100.0f), clamp01(num(c, "Ylw ") / 100.0f),
                               clamp01(num(c, "Blck") / 100.0f)}};
    if (id == "LbCl")
        return Color{M::Lab, {std::clamp(num(c, "Lmnc"), 0.0f, 100.0f), std::clamp(num(c, "A   "), -128.0f, 127.0f),
                              std::clamp(num(c, "B   "), -128.0f, 127.0f), 0}};
    if (id == "Grsc") return Color{M::Gray, {clamp01(num(c, "Gry ") / 100.0f), 0, 0, 0}};
    return std::nullopt;
}

float locationOf(const Descriptor& d)
{
    return std::clamp(num(d, "Lctn") / 4096.0f, 0.0f, 1.0f);
}

float midpointOf(const Descriptor& d)
{
    return clamp01(finite(d.number("Mdpn", 50.0) / 100.0).value_or(0.5f));
}

Gradient gradientOf(const Descriptor& g)
{
    Gradient out;
    if (const Value* n = g.get("Nm  "); n && n->type == Value::Type::Text) out.name = n->text;
    out.noise = enumIs(g, "GrdF", "ClNs");
    const auto& clrs = listOf(g, "Clrs");
    for (size_t i = 0; i < clrs.size() && i < kMaxStops; ++i) {
        const Descriptor* s = objectOf(clrs[i]);
        if (!s) continue;
        std::optional<Color> c;
        if (enumIs(*s, "Type", "FrgC")) c = Color{Color::Model::Foreground, {}};
        else if (enumIs(*s, "Type", "BckC")) c = Color{Color::Model::Background, {}};
        else if (const Descriptor* cd = s->obj("Clr ")) c = colorOf(*cd);
        if (c) out.stops.push_back({locationOf(*s), midpointOf(*s), *c});
    }
    const auto& trns = listOf(g, "Trns");
    for (size_t i = 0; i < trns.size() && i < kMaxStops; ++i) {
        const Descriptor* s = objectOf(trns[i]);
        if (!s) continue;
        out.opacity.push_back({locationOf(*s), clamp01(finite(s->number("Opct", 100.0) / 100.0).value_or(1.0f)), midpointOf(*s)});
    }
    return out;
}

std::optional<Gradient> presetItem(const Value& v)
{
    const Descriptor* item = objectOf(v);
    if (!item) return std::nullopt;
    const Descriptor* grad = item->obj("Grad");
    if (!grad) return std::nullopt;
    return gradientOf(*grad);
}

// En-tête et descripteur ; renvoie aussi ce qui suit le descripteur
Descriptor envelope(View data, View& tail)
{
    if (data.size() < 4) throw Failure{"fin de fichier inattendue"};
    if (!std::equal(data.begin(), data.begin() + 4, "8BGR")) throw Failure{"ce n'est pas un fichier de dégradés (.grd)"};
    if (data.size() < 6) throw Failure{"fin de fichier inattendue"};
    const unsigned version = (unsigned(data[4]) << 8) | data[5];
    if (version != 5)
        throw Failure{"fichier de dégradés en version " + std::to_string(version) + " (seule la version 5, Photoshop 6 et suivants, est lue)"};
    psd::Reader r(data.subspan(6));
    Descriptor d = psd::readVersioned(r);
    tail = r.rest();
    return d;
}

void requireGradients(const std::vector<Gradient>& g)
{
    if (g.empty()) throw Failure{"le fichier ne contient aucun dégradé"};
}

// Nombre de caractères d'un texte UTF-8
size_t utf8Length(const std::string& s)
{
    return static_cast<size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; }));
}

std::string trim(const std::string& s)
{
    const auto a = s.find_first_not_of(" \t\r\n\v\f");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n\v\f");
    return s.substr(a, b - a + 1);
}

// Les premiers n caractères d'un texte UTF-8
std::string utf8Prefix(const std::string& s, size_t n)
{
    size_t chars = 0;
    for (size_t i = 0; i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xc0) != 0x80 && chars++ == n) return s.substr(0, i);
    return s;
}

// Hiérarchie « phry » dans l'ordre des préréglages : chaque marqueur compte contre presets, retained chemins au
// plus sont gardés ; nullopt si elle est illisible ou si une remarque la rend douteuse
std::optional<std::vector<std::vector<std::string>>> readPhry(View data, size_t presets, size_t retained)
{
    Descriptor d;
    try {
        psd::Reader r(data);
        d = psd::readVersioned(r);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    const Value* h = d.get("hierarchy");
    if (!h || h->type != Value::Type::List) return std::nullopt;
    std::vector<std::string> stack;
    size_t overflow = 0, listed = 0, bytes = 0;
    bool warned = false, tooBig = false;
    retained = std::min(retained, presets);
    std::vector<std::vector<std::string>> out;
    for (const Value& v : h->list) {
        const Descriptor* e = objectOf(v);
        if (!e) continue;
        if (e->classId == "Grup") {
            if (stack.size() >= kMaxFolderDepth) {
                ++overflow;
                warned = true;
                continue;
            }
            std::string name;
            if (const Value* n = e->get("Nm  "); n && n->type == Value::Type::Text) name = n->text;
            name = utf8Prefix(trim(name), kMaxFolderName);
            stack.push_back(name.empty() ? "Group" : name);
        } else if (e->classId == "groupEnd") {
            if (overflow > 0) --overflow;
            else if (stack.empty()) warned = true;
            else stack.pop_back();
        } else if (e->classId == "preset") {
            ++listed;
            if (out.size() >= retained) continue;
            size_t size = 0;
            for (const auto& n : stack) size += n.size() + kFolderNameOverhead;
            if (!tooBig && bytes + size <= kMaxFolderBytes) {
                bytes += size;
                out.push_back(stack);
            } else {
                tooBig = true;
                out.emplace_back();
            }
        }
    }
    if (tooBig || listed != presets) warned = true;
    if (warned) return std::nullopt;
    return out;
}

// Identifiant de dossier (zuid) en forme d'UUID, tiré du chemin et du rang : FNV-1a à deux graines
std::string folderUuid(const std::vector<std::string>& path, size_t seq)
{
    auto hash = [&](uint64_t seed) {
        uint64_t h = 0xcbf29ce484222325ull ^ seed;
        auto mix = [&](uint8_t b) {
            h ^= b;
            h *= 0x00000100000001b3ull;
        };
        for (const auto& s : path) {
            for (char c : s) mix(static_cast<uint8_t>(c));
            mix(0);
        }
        const uint64_t s = seq;
        for (int i = 0; i < 8; ++i) mix(static_cast<uint8_t>(s >> (8 * i)));
        return h;
    };
    const uint64_t a = hash(1), b = hash(2);
    char buf[40];
    std::snprintf(buf, sizeof buf, "%08llx-%04llx-%04llx-%04llx-%012llx", static_cast<unsigned long long>(a >> 32),
                  static_cast<unsigned long long>((a >> 16) & 0xffff), static_cast<unsigned long long>(a & 0xffff),
                  static_cast<unsigned long long>(b >> 48), static_cast<unsigned long long>(b & 0xffffffffffffull));
    return buf;
}

// Descripteur « phry » : un chemin par préréglage, dans leur ordre ; un dossier dont les préréglages ne se suivent
// pas est rouvert (le lecteur les regroupe par chemin)
Descriptor hierarchyDescriptor(const std::vector<std::vector<std::string>>& folders)
{
    std::vector<Value> items;
    std::vector<std::string> open;
    size_t seq = 0;
    for (const auto& full : folders) {
        const std::vector<std::string> path(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(std::min(full.size(), kMaxFolderDepth)));
        size_t common = 0;
        while (common < open.size() && common < path.size() && open[common] == path[common]) ++common;
        while (open.size() > common) {
            open.pop_back();
            items.push_back(Value::obj(Descriptor("groupEnd")));
        }
        for (size_t i = common; i < path.size(); ++i) {
            open.push_back(path[i]);
            ++seq;
            items.push_back(Value::obj(Descriptor("Grup").with("Nm  ", Value::str(path[i])).with("zuid", Value::str(folderUuid(open, seq)))));
        }
        items.push_back(Value::obj(Descriptor("preset")));
    }
    for (size_t i = 0; i < open.size(); ++i) items.push_back(Value::obj(Descriptor("groupEnd")));
    return Descriptor("null").with("hierarchy", Value::listOf(std::move(items)));
}

Value stopColor(const Color& c, const char*& type)
{
    using M = Color::Model;
    auto percent = [](float v) { return Value::dbl(static_cast<double>(v) * 100.0); };
    auto byteRange = [](float v) { return Value::dbl(static_cast<double>(v) * 255.0); };
    type = "UsrS";
    switch (c.model) {
    case M::Foreground: type = "FrgC"; return {};
    case M::Background: type = "BckC"; return {};
    case M::Rgb: return Value::obj(Descriptor("RGBC").with("Rd  ", byteRange(c.v[0])).with("Grn ", byteRange(c.v[1])).with("Bl  ", byteRange(c.v[2])));
    case M::Hsb:
        return Value::obj(Descriptor("HSBC").with("H   ", Value::unit("#Ang", c.v[0])).with("Strt", percent(c.v[1])).with("Brgh", percent(c.v[2])));
    case M::Cmyk:
        return Value::obj(
            Descriptor("CMYC").with("Cyn ", percent(c.v[0])).with("Mgnt", percent(c.v[1])).with("Ylw ", percent(c.v[2])).with("Blck", percent(c.v[3])));
    case M::Lab:
        return Value::obj(Descriptor("LbCl").with("Lmnc", Value::dbl(c.v[0])).with("A   ", Value::dbl(c.v[1])).with("B   ", Value::dbl(c.v[2])));
    case M::Gray: return Value::obj(Descriptor("Grsc").with("Gry ", percent(c.v[0])));
    }
    return {};
}

int32_t rounded(float v)
{
    return static_cast<int32_t>(std::lround(v));
}

template<class F>
auto guarded(std::string* error, F&& f) -> std::optional<decltype(f())>
{
    try {
        return f();
    } catch (const Failure& e) {
        if (error) *error = e.why;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
    }
    return std::nullopt;
}

} // namespace

std::optional<std::vector<Gradient>> parse(View data, std::string* error)
{
    return guarded(error, [&] {
        View tail;
        const Descriptor d = envelope(data, tail);
        std::vector<Gradient> out;
        const auto& items = listOf(d, "GrdL");
        for (size_t i = 0; i < items.size() && i < kMaxGradients; ++i)
            if (auto g = presetItem(items[i])) out.push_back(std::move(*g));
        requireGradients(out);
        return out;
    });
}

std::optional<File> parseWithFolders(View data, std::string* error)
{
    return guarded(error, [&] {
        View tail;
        const Descriptor d = envelope(data, tail);
        const auto& items = listOf(d, "GrdL");
        const size_t slots = std::min(items.size(), kMaxGradients);
        File out;
        static constexpr std::string_view kPhry = "8BIMphry";
        if (tail.size() >= kPhry.size() && std::equal(kPhry.begin(), kPhry.end(), tail.begin())) {
            const View section = tail.subspan(kPhry.size());
            if (section.size() < 4) throw Failure{"longueur des dossiers de dégradés absente"};
            const size_t size = (size_t(section[0]) << 24) | (size_t(section[1]) << 16) | (size_t(section[2]) << 8) | section[3];
            if (section.size() - 4 < size) throw Failure{"dossiers de dégradés tronqués"};
            const auto paths = readPhry(section.subspan(4, size), items.size(), slots);
            if (!paths) throw Failure{"hiérarchie des dossiers de dégradés illisible"};
            for (size_t i = 0; i < paths->size(); ++i)
                if (auto g = presetItem(items[i])) {
                    out.gradients.push_back(std::move(*g));
                    out.folders.push_back((*paths)[i]);
                }
        } else {
            for (size_t i = 0; i < slots; ++i)
                if (auto g = presetItem(items[i])) out.gradients.push_back(std::move(*g));
        }
        requireGradients(out.gradients);
        return out;
    });
}

Bytes write(const std::vector<Gradient>& gradients)
{
    std::vector<Value> items;
    for (const Gradient& g : gradients) {
        std::vector<Value> stops;
        for (const Stop& s : g.stops) {
            const char* type = "UsrS";
            Value color = stopColor(s.color, type);
            Descriptor d("Clrt");
            if (color.type == Value::Type::Object) d.with("Clr ", std::move(color));
            d.with("Type", Value::enumeration("Clry", type))
                .with("Lctn", Value::integer(rounded(s.location * 4096.0f)))
                .with("Mdpn", Value::integer(rounded(s.midpoint * 100.0f)));
            stops.push_back(Value::obj(std::move(d)));
        }
        // Un dégradé opaque a quand même deux arrêts d'opacité dans le fichier
        static const std::vector<std::array<float, 3>> kOpaque{{0.0f, 1.0f, 0.5f}, {1.0f, 1.0f, 0.5f}};
        std::vector<Value> trns;
        for (const auto& [l, o, m] : g.opacity.empty() ? kOpaque : g.opacity)
            trns.push_back(Value::obj(Descriptor("TrnS")
                                          .with("Opct", Value::unit("#Prc", static_cast<double>(o) * 100.0))
                                          .with("Lctn", Value::integer(rounded(l * 4096.0f)))
                                          .with("Mdpn", Value::integer(rounded(m * 100.0f)))));
        Descriptor grad = Descriptor("Grdn")
                              .with("Nm  ", Value::str(g.name))
                              .with("GrdF", Value::enumeration("GrdF", g.noise ? "ClNs" : "CstS"))
                              .with("Intr", Value::dbl(4096.0))
                              .with("Clrs", Value::listOf(std::move(stops)))
                              .with("Trns", Value::listOf(std::move(trns)));
        items.push_back(Value::obj(Descriptor("Grdn").with("Grad", Value::obj(std::move(grad)))));
    }
    psd::Writer w;
    w.tag("8BGR");
    w.u16(5);
    psd::writeVersioned(w, Descriptor("null").with("GrdL", Value::listOf(std::move(items))));
    return std::move(w.out);
}

std::optional<Bytes> writeWithFolders(const std::vector<Gradient>& gradients, const std::vector<std::vector<std::string>>& folders,
                                      std::string* error)
{
    return guarded(error, [&] {
        requireGradients(gradients);
        if (gradients.size() > kMaxGradients ||
            std::any_of(gradients.begin(), gradients.end(), [](const Gradient& g) { return g.stops.size() > kMaxStops || g.opacity.size() > kMaxStops; }))
            throw Failure{"trop de dégradés ou d'arrêts"};
        if (!folders.empty() && folders.size() != gradients.size()) throw Failure{"les chemins de dossiers ne correspondent pas aux dégradés"};
        size_t folderBytes = 0;
        for (const auto& path : folders) {
            if (path.size() > kMaxFolderDepth) throw Failure{"dossiers de dégradés trop imbriqués"};
            for (const auto& name : path) {
                if (trim(name).empty() || trim(name) != name || name.back() == '\0' || utf8Length(name) > kMaxFolderName)
                    throw Failure{"nom de dossier de dégradés invalide"};
                folderBytes += name.size() + kFolderNameOverhead;
                if (folderBytes > kMaxFolderBytes) throw Failure{"chemins de dossiers de dégradés trop grands"};
            }
        }
        Bytes out = write(gradients);
        if (folderBytes > 0) {
            psd::Writer h;
            psd::writeVersioned(h, hierarchyDescriptor(folders));
            if (h.out.size() > 0xffffffffu) throw Failure{"dossiers de dégradés trop grands"};
            // Le .grd range la longueur du descripteur telle quelle, sans l'alignement sur 4 octets des .abr
            psd::Writer w;
            w.tag("8BIMphry");
            w.u32(static_cast<uint32_t>(h.out.size()));
            out.insert(out.end(), w.out.begin(), w.out.end());
            out.insert(out.end(), h.out.begin(), h.out.end());
        }
        return out;
    });
}

namespace {

std::array<float, 3> hsbToRgb(std::array<float, 3> c)
{
    float h = std::fmod(c[0], 360.0f);
    if (h < 0) h += 360.0f;
    h /= 60.0f;
    const float s = c[1], v = c[2];
    const float ch = v * s;
    const float x = ch * (1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f));
    float r, g, b;
    switch (static_cast<unsigned>(h)) {
    case 0: r = ch, g = x, b = 0; break;
    case 1: r = x, g = ch, b = 0; break;
    case 2: r = 0, g = ch, b = x; break;
    case 3: r = 0, g = x, b = ch; break;
    case 4: r = x, g = 0, b = ch; break;
    default: r = ch, g = 0, b = x; break;
    }
    const float m = v - ch;
    return {r + m, g + m, b + m};
}

// Lab (D50, comme Photoshop le range) vers sRVB, par XYZ et l'adaptation de Bradford vers D65
std::array<float, 3> labToRgb(std::array<float, 3> lab)
{
    const float fy = (lab[0] + 16.0f) / 116.0f;
    const float fx = fy + lab[1] / 500.0f, fz = fy - lab[2] / 200.0f;
    auto inv = [](float t) { return t > 6.0f / 29.0f ? t * t * t : 3.0f * (6.0f / 29.0f) * (6.0f / 29.0f) * (t - 4.0f / 29.0f); };
    const float x = 0.9642f * inv(fx), y = inv(fy), z = 0.8249f * inv(fz);
    const float r = 3.1339f * x - 1.6169f * y - 0.4906f * z;
    const float g = -0.9788f * x + 1.9161f * y + 0.0335f * z;
    const float b = 0.0719f * x - 0.2290f * y + 1.4052f * z;
    auto gamma = [](float c) {
        c = std::clamp(c, 0.0f, 1.0f);
        return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    };
    return {gamma(r), gamma(g), gamma(b)};
}

std::vector<float> retainedMidpoints(std::vector<float> v)
{
    if (std::all_of(v.begin(), v.end(), [](float m) { return m == 0.5f; })) return {};
    return v;
}

} // namespace

GradientPreset::ColorStop presetColor(const Color& c, float location)
{
    using M = Color::Model;
    GradientPreset::ColorStop s;
    s.location = location;
    std::array<float, 3> rgb{};
    switch (c.model) {
    case M::Foreground: s.source = GradientPreset::Source::Foreground; return s;
    case M::Background: s.source = GradientPreset::Source::Background; return s;
    case M::Rgb: rgb = {c.v[0], c.v[1], c.v[2]}; break;
    case M::Hsb: rgb = hsbToRgb({c.v[0], c.v[1], c.v[2]}); break;
    // Encres vers RVB sans profil, comme un aperçu non étalonné
    case M::Cmyk: rgb = {(1 - c.v[0]) * (1 - c.v[3]), (1 - c.v[1]) * (1 - c.v[3]), (1 - c.v[2]) * (1 - c.v[3])}; break;
    case M::Lab: rgb = labToRgb({c.v[0], c.v[1], c.v[2]}); break;
    case M::Gray: rgb = {1 - c.v[0], 1 - c.v[0], 1 - c.v[0]}; break;
    }
    for (float& v : rgb) v = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
    s.source = GradientPreset::Source::Rgb;
    s.rgb = rgb;
    return s;
}

GradientPreset presetOf(const Gradient& g)
{
    std::vector<Stop> colors = g.stops;
    std::stable_sort(colors.begin(), colors.end(), [](const Stop& a, const Stop& b) { return a.location < b.location; });
    auto opacity = g.opacity;
    std::stable_sort(opacity.begin(), opacity.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
    GradientPreset p;
    p.name = g.name;
    std::vector<float> cm, om;
    for (const Stop& s : colors) {
        p.colors.push_back(presetColor(s.color, s.location));
        cm.push_back(s.midpoint);
    }
    for (const auto& o : opacity) om.push_back(o[2]);
    p.colorMidpoints = retainedMidpoints(cm);
    p.opacityMidpoints = retainedMidpoints(om);
    if (!p.opacityMidpoints.empty() || std::any_of(opacity.begin(), opacity.end(), [](const auto& o) { return o[1] < 1.0f; }))
        for (const auto& o : opacity) p.opacity.emplace_back(o[0], o[1]);
    return p;
}

std::optional<Import> importGradients(View data, const std::string& group, const std::vector<std::string>& takenNames, std::string* error)
{
    Import out;
    std::vector<Gradient> grads;
    std::vector<std::vector<std::string>> folders;
    std::string why;
    if (auto file = parseWithFolders(data, &why)) {
        grads = std::move(file->gradients);
        folders = std::move(file->folders);
    } else if (auto flat = parse(data, &why)) {
        // Des dossiers illisibles n'empêchent pas d'ouvrir les préréglages
        grads = std::move(*flat);
        out.warnings.push_back("Les dossiers de dégradés n'ont pas pu être lus. Les préréglages sont importés à la racine.");
    } else {
        if (error) *error = "fichier de dégradés (.grd) illisible : " + why;
        return std::nullopt;
    }
    // Noms : ceux de la bibliothèque sont pris ; un doublon est numéroté en évitant aussi les noms du fichier
    std::set<std::string> taken(takenNames.begin(), takenNames.end());
    std::vector<std::string> original;
    for (size_t i = 0; i < grads.size(); ++i) {
        const std::string n = trim(grads[i].name);
        original.push_back(n.empty() ? "Dégradé " + std::to_string(i + 1) : n);
    }
    std::set<std::string> reserved = taken;
    reserved.insert(original.begin(), original.end());
    std::unordered_map<std::string, int> next;
    int noise = 0;
    bool midpoints = false;
    std::vector<GradientPreset> items;
    for (size_t i = 0; i < grads.size(); ++i) {
        const Gradient& g = grads[i];
        if (g.noise || g.stops.size() < 2) {
            ++noise;
            continue;
        }
        GradientPreset p = presetOf(g);
        midpoints |= !p.colorMidpoints.empty() || !p.opacityMidpoints.empty();
        std::string name = original[i];
        if (!taken.insert(name).second) {
            int k = next.count(name) ? next[name] : 2;
            while (reserved.count(name + " " + std::to_string(k))) ++k;
            reserved.insert(name + " " + std::to_string(k));
            next[name] = k + 1;
            name += " " + std::to_string(k);
            taken.insert(name);
        }
        p.name = name;
        if (i < folders.size()) p.folder = folders[i];
        items.push_back(std::move(p));
    }
    if (noise > 0) out.warnings.push_back(std::to_string(noise) + " dégradés de bruit ne sont pas pris en charge et ont été ignorés");
    if (midpoints)
        out.warnings.push_back("les milieux de couleur et d'opacité autres que 50 % sont gardés pour l'export et dessinés à 50 %");
    if (items.empty()) {
        if (error) *error = "le fichier ne contient aucun dégradé utilisable (seulement des dégradés de bruit)";
        return std::nullopt;
    }
    // Les dossiers du premier niveau deviennent des sous-groupes du groupe du fichier ; les plus profonds restent sur
    // chaque préréglage, et un export réécrit tout le chemin
    out.group.name = group;
    bool deeper = false;
    for (GradientPreset& item : items) {
        out.names.push_back(item.name);
        if (item.folder.empty()) {
            out.group.items.push_back(std::move(item));
            continue;
        }
        const std::string top = item.folder.front();
        item.folder.erase(item.folder.begin());
        deeper |= !item.folder.empty();
        auto sub = std::find_if(out.group.subgroups.begin(), out.group.subgroups.end(), [&](const GradientGroup& s) { return s.name == top; });
        if (sub == out.group.subgroups.end()) out.group.subgroups.push_back({top, {}, {}}), sub = std::prev(out.group.subgroups.end());
        sub->items.push_back(std::move(item));
    }
    if (deeper) out.warnings.push_back("les dossiers de dégradés dans des dossiers sont montrés dans leur dossier extérieur (un export les garde)");
    return out;
}

std::optional<Bytes> exportGradients(const std::vector<ExportItem>& items, std::string* error)
{
    std::vector<Gradient> gradients;
    std::vector<std::vector<std::string>> folders;
    for (const ExportItem& it : items) {
        if (!it.preset) continue;
        const GradientPreset& p = *it.preset;
        Gradient g;
        g.name = p.name;
        for (size_t i = 0; i < p.colors.size(); ++i) {
            const auto& c = p.colors[i];
            Color color;
            if (c.source == GradientPreset::Source::Foreground) color.model = Color::Model::Foreground;
            else if (c.source == GradientPreset::Source::Background) color.model = Color::Model::Background;
            else color = {Color::Model::Rgb, {c.rgb[0], c.rgb[1], c.rgb[2], 0}};
            g.stops.push_back({c.location, i < p.colorMidpoints.size() ? p.colorMidpoints[i] : 0.5f, color});
        }
        for (size_t i = 0; i < p.opacity.size(); ++i)
            g.opacity.push_back({p.opacity[i].first, p.opacity[i].second, i < p.opacityMidpoints.size() ? p.opacityMidpoints[i] : 0.5f});
        gradients.push_back(std::move(g));
        std::vector<std::string> path = it.path;
        path.insert(path.end(), p.folder.begin(), p.folder.end());
        folders.push_back(std::move(path));
    }
    if (gradients.empty()) {
        if (error) *error = "aucun dégradé à exporter";
        return std::nullopt;
    }
    return writeWithFolders(gradients, folders, error);
}

namespace {
void collect(const GradientGroup& g, std::vector<std::string> path, std::vector<ExportItem>& out)
{
    path.push_back(g.name);
    for (const GradientGroup& sub : g.subgroups) collect(sub, path, out);
    for (const GradientPreset& p : g.items) out.push_back({&p, path});
}
} // namespace

std::optional<Bytes> writeLibrary(const std::vector<GradientGroup>& groups, std::string* error)
{
    std::vector<ExportItem> items;
    for (const GradientGroup& g : groups) collect(g, {}, items);
    return exportGradients(items, error);
}

std::vector<GradientGroup> readLibrary(View data)
{
    std::vector<GradientGroup> out;
    auto file = parseWithFolders(data);
    if (!file) return out;
    for (size_t i = 0; i < file->gradients.size(); ++i) {
        const Gradient& g = file->gradients[i];
        if (g.noise || g.stops.size() < 2) continue;
        GradientPreset p = presetOf(g);
        std::vector<std::string> path = i < file->folders.size() ? file->folders[i] : std::vector<std::string>{};
        if (path.empty()) path.push_back("Dégradés");
        auto group = std::find_if(out.begin(), out.end(), [&](const GradientGroup& x) { return x.name == path[0]; });
        if (group == out.end()) out.push_back({path[0], {}, {}}), group = std::prev(out.end());
        GradientGroup* into = &*group;
        if (path.size() > 1) {
            auto sub = std::find_if(into->subgroups.begin(), into->subgroups.end(), [&](const GradientGroup& x) { return x.name == path[1]; });
            if (sub == into->subgroups.end()) into->subgroups.push_back({path[1], {}, {}}), sub = std::prev(into->subgroups.end());
            into = &*sub;
            p.folder.assign(path.begin() + 2, path.end());
        }
        into->items.push_back(std::move(p));
    }
    return out;
}

} // namespace img::grd
