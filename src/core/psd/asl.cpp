#include "asl.h"

#include "../translate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace img::psd {
namespace {

std::string trim(std::string_view s)
{
    const auto blank = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v'; };
    while (!s.empty() && blank(s.front())) s.remove_prefix(1);
    while (!s.empty() && blank(s.back())) s.remove_suffix(1);
    return std::string(s);
}

std::string lower(std::string s)
{
    for (char& ch : s)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return s;
}

// Noms de styles pris dans un fichier (en minuscules ASCII), avec le prochain numéro à essayer pour chaque nom
// répété : un fichier de noms identiques reste linéaire (PhotoCraft)
struct Taken {
    std::unordered_set<std::string> names;
    std::unordered_map<std::string, size_t> next;

    std::string unique(const std::string& name)
    {
        const std::string key = lower(name);
        if (names.insert(key).second) return name;
        size_t i = next.count(key) ? next[key] : 2;
        while (names.count(key + " " + std::to_string(i))) ++i;
        names.insert(key + " " + std::to_string(i));
        next[key] = i + 1;
        return name + " " + std::to_string(i);
    }
};

// Clés d'un arbre d'effets qu'imagine lit (photocraft-io, is_known_effects_key)
bool knownEffectsKey(std::string_view k)
{
    static constexpr std::string_view kKnown[] = {"DrSh", "dropShadowMulti", "IrSh", "innerShadowMulti", "OrGl", "IrGl", "ebbl", "ChFX",
                                                  "SoFi", "solidFillMulti", "GrFl", "gradientFillMulti", "patternFill", "FrFX", "frameFXMulti",
                                                  "masterFXSwitch", "Scl ", "numModifyingFX"};
    return std::find(std::begin(kKnown), std::end(kKnown), k) != std::end(kKnown);
}

// Pourcentage d'un descripteur, ramené en 0..255
std::optional<uint8_t> percent255(const Descriptor& d, std::string_view key)
{
    const auto v = d.number(key);
    if (!v || !std::isfinite(*v)) return std::nullopt;
    return static_cast<uint8_t>(std::lround(std::clamp(*v / 100.0, 0.0, 1.0) * 255.0));
}

// Les motifs auxquels renvoient les effets : incrustation de motif, contour en motif, texture du biseau
template <class F> void eachPattern(const LayerStyle& s, F f)
{
    for (const Effect& e : s.items)
        if (e.kind == FxKind::PatternOverlay || (e.kind == FxKind::Stroke && e.fill == FxFill::Pattern) || (e.kind == FxKind::BevelEmboss && e.texture))
            f(e.pattern);
}

// Nombre d'enregistrements d'une section de motifs, d'après leurs longueurs ; un enregistrement qui déborde compte
size_t patternRecords(View section)
{
    size_t n = 0;
    Reader r(section);
    while (r.remaining() >= 4) {
        const uint32_t len = r.u32();
        if (!len) break;
        ++n;
        if (len > r.remaining()) break;
        r.skip(len);
        r.skip(std::min<size_t>((4 - len % 4) % 4, r.remaining()));
    }
    return n;
}

std::string joined(const std::vector<std::string>& v)
{
    std::string out;
    for (const std::string& s : v) out += (out.empty() ? "" : ", ") + s;
    return out;
}

} // namespace

std::string aslGroupName(std::string_view groupName)
{
    std::string group = trim(groupName);
    if (group.empty()) group = translate("core", "Styles importés");
    std::vector<std::string> builtin;
    for (const StyleGroup& g : builtinStyles()) builtin.push_back(g.name);
    const auto isBuiltin = [&](const std::string& n) { return std::find(builtin.begin(), builtin.end(), n) != builtin.end(); };
    if (!isBuiltin(group)) return group;
    for (size_t i = 2;; ++i)
        if (const std::string n = group + " " + std::to_string(i); !isBuiltin(n)) return n;
}

AslRead readAsl(View bytes, std::string_view groupName)
{
    AslRead out;
    struct Raw {
        std::string name;
        Descriptor style;
    };
    std::vector<Raw> raws;
    View section;
    try {
        Reader r(bytes);
        const uint16_t version = r.u16();
        if (r.tag() != "8BSL") throw PsdError(translate("core", "signature inconnue (8BSL attendu)"));
        const uint16_t sub = r.u16();
        if (version != 2 || sub != 3)
            throw PsdError(arg(arg(translate("core", "version %1.%2 de bibliothèque de styles (seule la 2.3, Photoshop 6 et suivants, se lit)"),
                                   std::to_string(version)),
                               std::to_string(sub)));
        section = r.bytes(r.u32());
        const uint32_t count = r.u32();
        // Chaque style a au moins son mot de longueur
        if (count > r.remaining() / 4) throw PsdError(translate("core", "nombre de styles impossible"));
        if (count > kMaxAslStyles) throw PsdError(translate("core", "trop de styles dans une même bibliothèque"));
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t len = r.u32();
            Reader body(r.bytes(len));
            const Descriptor identity = readVersioned(body);
            raws.push_back({identity.text("Nm  ").value_or(""), readVersioned(body)});
            r.seek(std::min(bytes.size(), r.pos() + (4 - len % 4) % 4));
        }
    } catch (const std::exception& e) {
        out.error = translate("core", "Ce fichier n'est pas une bibliothèque de styles lisible (.asl)") + " : " + e.what();
        return out;
    }
    if (raws.empty()) {
        out.error = translate("core", "Le fichier ne contient aucun style.");
        return out;
    }

    Context c; // les avertissements de findPattern sont regroupés ici, en un seul
    c.patterns = parsePatterns(section, c);
    out.patterns = c.patterns;
    if (const size_t records = patternRecords(section); records > out.patterns.size())
        out.warnings.push_back(arg(translate("core", "%1 motifs vides ou illisibles du fichier sont ignorés."), std::to_string(records - out.patterns.size())));

    out.group.name = aslGroupName(groupName);
    Taken taken;
    std::set<std::string> missing;
    for (size_t i = 0; i < raws.size(); ++i) {
        const Raw& raw = raws[i];
        const std::string base = trim(raw.name).empty() ? arg(translate("core", "Style %1"), std::to_string(i + 1)) : trim(raw.name);
        StylePreset p;
        p.name = taken.unique(base);
        std::vector<std::string> leftOut;
        if (const Descriptor* fx = raw.style.obj("Lefx")) {
            p.style = effectsFromDesc(*fx, c);
            // Effets du style éteints : chacun l'est (PhotoCraft)
            if (!p.style.enabled)
                for (Effect& e : p.style.items) e.enabled = false;
            p.style.enabled = true;
            for (const auto& [k, v] : fx->items)
                if (!knownEffectsKey(k)) leftOut.push_back(trim(k));
            if (const auto scale = fx->number("Scl "); scale && std::isfinite(*scale) && std::abs(*scale - 100) > 0.01) {
                char s[32];
                std::snprintf(s, sizeof s, "%.0f", *scale);
                leftOut.push_back(arg(translate("core", "l'échelle des effets à %1 %"), s));
            }
        }
        if (const Descriptor* b = raw.style.obj("blendOptions")) {
            p.blend = blendFromId(b->enumValue("Md  "));
            p.opacity = percent255(*b, "Opct");
            p.fill = percent255(*b, "fillOpacity");
            for (const auto& [k, v] : b->items)
                if (k != "Md  " && k != "Opct" && k != "fillOpacity") leftOut.push_back(arg(translate("core", "l'option de fusion %1"), trim(k)));
        }
        eachPattern(p.style, [&](const Pattern& pat) {
            if (!pat.valid()) missing.insert(pat.name.empty() ? std::string("?") : pat.name);
        });
        if (!leftOut.empty())
            out.warnings.push_back(arg(arg(translate("core", "« %1 » : laissé de côté : %2"), p.name), joined(leftOut)));
        out.group.items.push_back(std::move(p));
    }
    if (!missing.empty())
        out.warnings.push_back(arg(translate("core", "Motifs absents du fichier (ils doivent être dans la bibliothèque de motifs pour s'afficher) : %1"),
                                   joined({missing.begin(), missing.end()})));
    return out;
}

std::string aslStyleId(size_t index, std::string_view name)
{
    unsigned __int128 h = (static_cast<unsigned __int128>(0x6c62272e07bb0142ull) << 64) | 0x62b821756295c58dull;
    const unsigned __int128 prime = (static_cast<unsigned __int128>(0x0000000001000000ull) << 64) | 0x000000000000013bull;
    const auto mix = [&](uint8_t b) {
        h ^= b;
        h *= prime;
    };
    for (const char ch : name) mix(static_cast<uint8_t>(ch));
    const uint64_t i = index;
    for (int k = 0; k < 8; ++k) mix(static_cast<uint8_t>(i >> (8 * k)));
    char x[33];
    std::snprintf(x, sizeof x, "%016llx%016llx", static_cast<unsigned long long>(h >> 64), static_cast<unsigned long long>(h));
    const std::string s(x);
    return s.substr(0, 8) + "-" + s.substr(8, 4) + "-" + s.substr(12, 4) + "-" + s.substr(16, 4) + "-" + s.substr(20, 12);
}

AslWrite writeAsl(std::span<const StylePreset> styles)
{
    AslWrite out;
    Context c;
    std::vector<Bytes> bodies;
    std::set<std::string> notFound;
    for (size_t i = 0; i < styles.size(); ++i) {
        const StylePreset& p = styles[i];
        LayerStyle s = p.style;
        if (!s.enabled)
            for (Effect& e : s.items) e.enabled = false;
        s.enabled = true;
        eachPattern(s, [&](const Pattern& pat) {
            if (!pat.valid()) notFound.insert(pat.name.empty() ? std::string("?") : pat.name);
        });
        // L'arbre d'effets d'une bibliothèque a la classe Lefx (celui d'un calque, null)
        Descriptor lefx = effectsToDesc(s, c);
        lefx.classId = "Lefx";
        Descriptor d("Styl");
        d.with("documentMode", Value::obj(Descriptor("documentMode"))).with("Lefx", Value::obj(std::move(lefx)));
        if (p.blend || p.opacity || p.fill)
            d.with("blendOptions", Value::obj(Descriptor("blendOptions")
                                                  .with("Md  ", blendValue(p.blend.value_or(BlendMode::Normal)))
                                                  .with("Opct", Value::unit("#Prc", p.opacity.value_or(255) / 255.0 * 100))
                                                  .with("fillOpacity", Value::unit("#Prc", p.fill.value_or(255) / 255.0 * 100))));
        Writer w;
        writeVersioned(w, Descriptor().with("Nm  ", Value::str(p.name)).with("Idnt", Value::str(aslStyleId(i, p.name))));
        writeVersioned(w, d);
        w.pad(4);
        bodies.push_back(std::move(w.out));
    }
    for (const std::string& n : notFound)
        out.warnings.push_back(arg(translate("core", "Le motif « %1 » est introuvable et n'est pas inclus."), n));
    try {
        Writer w;
        w.u16(2);
        w.tag("8BSL");
        w.u16(3);
        const size_t patterns = w.begin();
        w.bytes(writePatterns(c.patterns));
        w.end(patterns);
        w.u32(static_cast<uint32_t>(bodies.size()));
        for (const Bytes& b : bodies) {
            const size_t start = w.begin();
            w.bytes(b);
            w.end(start);
        }
        out.bytes = std::move(w.out);
    } catch (const std::exception& e) {
        out.error = e.what();
        out.warnings.clear();
    }
    return out;
}

} // namespace img::psd
