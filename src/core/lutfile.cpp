#include "lutfile.h"

#include "color.h"
#include "translate.h"

#include <lcms2.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <numeric>
#include <span>

namespace img {

namespace {

bool fail(std::string* error, std::string why)
{
    if (error) *error = std::move(why);
    return false;
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

std::string_view trimStart(std::string_view s)
{
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    return s;
}

std::string_view trim(std::string_view s)
{
    s = trimStart(s);
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return s;
}

// Les lignes, comme str::lines de Rust : coupées sur \n, sans le \r final
std::vector<std::string_view> splitLines(std::string_view text)
{
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.push_back(line);
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
    return out;
}

std::vector<std::string_view> words(std::string_view s)
{
    std::vector<std::string_view> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && isSpace(s[i])) ++i;
        const size_t start = i;
        while (i < s.size() && !isSpace(s[i])) ++i;
        if (i > start) out.push_back(s.substr(start, i - start));
    }
    return out;
}

std::string_view beforeHash(std::string_view s) { return s.substr(0, s.find('#')); }

// Un nombre écrit en entier (pas d'espace ni de reste), comme le lit Rust : signe + accepté, inf et NaN aussi
bool parseDouble(std::string_view s, double& out)
{
    if (s.size() > 1 && s[0] == '+' && s[1] != '+' && s[1] != '-') s.remove_prefix(1);
    if (s.empty()) return false;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    if (r.ptr != s.data() + s.size()) return false;
    if (r.ec == std::errc::result_out_of_range) {
        // Trop grand : infini ; trop petit : zéro (ce que donne Rust)
        const bool neg = s[0] == '-';
        size_t e = s.find_first_of("eE");
        const bool big = e != std::string_view::npos && s.substr(e + 1).find('-') == std::string_view::npos;
        out = big ? (neg ? -HUGE_VAL : HUGE_VAL) : (neg ? -0.0 : 0.0);
        return true;
    }
    return r.ec == std::errc();
}

bool parseFloat(std::string_view s, float& out)
{
    double d = 0;
    if (!parseDouble(s, d)) return false;
    out = static_cast<float>(d);
    return true;
}

bool parseUnsigned(std::string_view s, uint64_t& out)
{
    if (s.size() > 1 && s[0] == '+') s.remove_prefix(1);
    if (s.empty()) return false;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}

bool startsAlpha(std::string_view s)
{
    if (s.empty()) return false;
    const auto c = static_cast<unsigned char>(s[0]);
    return std::isalpha(c) || c >= 0x80; // une lettre accentuée (UTF-8) compte comme une lettre
}

std::string num(float v)
{
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, v);
    return std::string(buf, r.ptr);
}

std::string triple(const std::array<float, 3>& v) { return "[" + num(v[0]) + ", " + num(v[1]) + ", " + num(v[2]) + "]"; }

bool checkedSize(int size, std::string* error)
{
    if (size < 2 || size > kLutMaxSize) return fail(error, arg(translate("core", "taille de table %1 non prise en charge"), std::to_string(size)));
    return true;
}

std::optional<LutFile> checked(LutFile lut, std::string* error)
{
    if (!checkedSize(lut.size, error)) return std::nullopt;
    const size_t entries = static_cast<size_t>(lut.size) * lut.size * lut.size;
    if (lut.data.size() != entries * 3) {
        fail(error, arg(arg(translate("core", "%1 entrées attendues, %2 trouvées"), std::to_string(entries)), std::to_string(lut.data.size() / 3)));
        return std::nullopt;
    }
    if (std::any_of(lut.data.begin(), lut.data.end(), [](float v) { return !std::isfinite(v); })) {
        fail(error, translate("core", "valeur non finie dans la table"));
        return std::nullopt;
    }
    return lut;
}

// Trois nombres finis, ni plus ni moins
bool cubeTriplet(std::string_view text, std::array<float, 3>& row)
{
    const auto w = words(text);
    if (w.size() != 3) return false;
    for (size_t k = 0; k < 3; ++k)
        if (!parseFloat(w[k], row[k]) || !std::isfinite(row[k])) return false;
    return true;
}

float smooth(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float luma(const std::array<float, 3>& c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }

// Plage de codes d'un .3dl sans profondeur de sortie déclarée : la plus petite profondeur entière courante qui couvre
// le maximum ; une table de flottants 0..1 passe telle quelle. Sans en-tête, pas de lecture 10 bits : 255 et 1023 sont
// sur l'échelle 12 bits, comme les lit Photoshop 27.11 (#9121).
double inferred3dlScale(double max, bool header)
{
    if (max <= 1.0) return 1.0;
    static constexpr double withHeader[] = {1023.0, 4095.0, 16383.0, 65535.0};
    static constexpr double without[] = {4095.0, 16383.0, 65535.0};
    for (const double s : header ? std::span<const double>(withHeader) : std::span<const double>(without))
        if (max <= s) return s;
    return max;
}

// Cuit la mise en forme d'un .3dl dans la table. Photoshop l'applique comme une courbe 1D sur chaque entrée avant la
// table 3D (lue à intervalles réguliers sur 0..1, interpolée linéairement). Une rampe régulière ne change rien. La
// table est recuite sur une grille qui garde ses nœuds et ceux de la courbe (exacte pour une table identité) ; une
// grille de plus de kLutMaxSize points, ou une valeur non finie, est refusée.
std::optional<LutFile> applyShaper(LutFile lut, const std::vector<double>& shaper, std::string* error)
{
    const size_t m = shaper.size();
    if (m < 2) return lut;
    if (std::any_of(shaper.begin(), shaper.end(), [](double v) { return !std::isfinite(v); })) {
        fail(error, translate("core", "la mise en forme du .3dl contient une valeur non finie"));
        return std::nullopt;
    }
    // Sa propre profondeur, à partir de 10 bits : une rampe 0..1023 est régulière avec ou sans en-tête
    const double scale = inferred3dlScale(std::max(0.0, *std::max_element(shaper.begin(), shaper.end())), true);
    const auto even = [&](size_t k) { return scale * static_cast<double>(k) / static_cast<double>(m - 1); };
    // À un code près, c'est encore la rampe régulière (un code entier, ou un pas de 10 bits pour des flottants)
    const double code = scale > 1.0 ? 1.0 : 1.0 / 1023.0;
    bool isEven = true;
    for (size_t k = 0; k < m && isEven; ++k) isEven = std::abs(shaper[k] - even(k)) <= code;
    if (isEven) return lut;
    std::vector<double> shaped(m);
    for (size_t k = 0; k < m; ++k) shaped[k] = shaper[k] / scale;
    const auto curve = [&](double x) -> float {
        const double p = std::clamp(x, 0.0, 1.0) * static_cast<double>(m - 1);
        const size_t i = std::min(static_cast<size_t>(std::floor(p)), m - 2);
        const double f = p - static_cast<double>(i);
        const double a = shaped[i], b = shaped[i + 1];
        return static_cast<float>(std::clamp(a + (b - a) * f, 0.0, 1.0));
    };
    const size_t a = static_cast<size_t>(lut.size) - 1, k = m - 1;
    const size_t l = a / std::gcd(a, k) * k + 1;
    if (l > static_cast<size_t>(kLutMaxSize)) {
        fail(error, arg(arg(translate("core", "les %1 points de la mise en forme du .3dl ne tiennent pas dans une table d'au plus %2 nœuds"), std::to_string(m)),
                        std::to_string(kLutMaxSize)));
        return std::nullopt;
    }
    const int n = static_cast<int>(l);
    const double step = n - 1;
    LutFile out = lut;
    out.size = n;
    out.data.assign(static_cast<size_t>(n) * n * n * 3, 0.0f);
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const size_t at = ((static_cast<size_t>(b) * n + g) * n + r) * 3;
                const auto v = lutSampleTrilinear(lut, {curve(r / step), curve(g / step), curve(b / step)});
                std::copy(v.begin(), v.end(), out.data.begin() + static_cast<std::ptrdiff_t>(at));
            }
    return checked(std::move(out), error);
}

} // namespace

bool LutFile::domainIsDefault() const { return domainMin == std::array<float, 3>{0, 0, 0} && domainMax == std::array<float, 3>{1, 1, 1}; }

LutFormat detectLutFormat(std::string_view fileName, std::string_view bytes)
{
    std::string lower(fileName);
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (bytes.size() >= 40 && bytes.substr(36, 4) == "acsp") {
        if (bytes.substr(12, 4) == "abst") return LutFormat::Abstract;
        if (bytes.substr(12, 4) == "link") return LutFormat::DeviceLink;
    }
    if (lower.ends_with(".3dl")) return LutFormat::ThreeDl;
    if (lower.ends_with(".look") || trimStart(decodeLutText(bytes)).starts_with('<')) return LutFormat::Look;
    return LutFormat::Cube;
}

bool is3dCube(std::string_view bytes)
{
    // Une courbe 1D étalée sur une grille 33³ ne propose pas les deux ordres.
    // Le mot-clé doit commencer une ligne, hors titre et hors commentaire.
    std::string decoded;
    if (bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF")) {
        decoded = decodeLutText(bytes);
        bytes = decoded;
    } else if (bytes.starts_with("\xEF\xBB\xBF")) {
        bytes.remove_prefix(3);
    }
    while (!bytes.empty()) {
        const size_t end = bytes.find_first_of("\r\n");
        const auto line = trimStart(beforeHash(bytes.substr(0, end)));
        constexpr std::string_view key = "LUT_3D_SIZE";
        if (line.starts_with(key) && line.size() > key.size() && isSpace(line[key.size()])) return true;
        if (end == std::string_view::npos) break;
        bytes.remove_prefix(end + 1);
    }
    return false;
}

const char* lutFormatExtension(LutFormat format)
{
    switch (format) {
    case LutFormat::ThreeDl: return "3dl";
    case LutFormat::Look: return "look";
    case LutFormat::Abstract:
    case LutFormat::DeviceLink: return "icc";
    case LutFormat::Cube: break;
    }
    return "cube";
}

std::string decodeLutText(std::string_view bytes)
{
    const auto at = [&](size_t i) { return static_cast<unsigned char>(bytes[i]); };
    if (bytes.size() >= 2 && ((at(0) == 0xFF && at(1) == 0xFE) || (at(0) == 0xFE && at(1) == 0xFF))) {
        const bool le = at(0) == 0xFF;
        std::string out;
        const auto put = [&out](uint32_t cp) {
            if (cp < 0x80) out += static_cast<char>(cp);
            else if (cp < 0x800) {
                out += static_cast<char>(0xC0 | cp >> 6);
                out += static_cast<char>(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += static_cast<char>(0xE0 | cp >> 12);
                out += static_cast<char>(0x80 | (cp >> 6 & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            } else {
                out += static_cast<char>(0xF0 | cp >> 18);
                out += static_cast<char>(0x80 | (cp >> 12 & 0x3F));
                out += static_cast<char>(0x80 | (cp >> 6 & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
        };
        std::vector<uint16_t> units;
        for (size_t i = 2; i + 1 < bytes.size(); i += 2) units.push_back(le ? static_cast<uint16_t>(at(i) | at(i + 1) << 8) : static_cast<uint16_t>(at(i) << 8 | at(i + 1)));
        for (size_t i = 0; i < units.size(); ++i) {
            const uint32_t u = units[i];
            if (u >= 0xD800 && u < 0xDC00 && i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] < 0xE000) {
                put(0x10000 + ((u - 0xD800) << 10) + (units[i + 1] - 0xDC00u));
                ++i;
            } else if (u >= 0xD800 && u < 0xE000) {
                put(0xFFFD);
            } else {
                put(u);
            }
        }
        return out;
    }
    if (bytes.size() >= 3 && at(0) == 0xEF && at(1) == 0xBB && at(2) == 0xBF) bytes.remove_prefix(3);
    return std::string(bytes);
}

std::optional<LutFile> parseLutFile(std::string_view fileName, std::string_view bytes, std::string* error)
{
    return parseLutAs(detectLutFormat(fileName, bytes), bytes, error);
}

// Un lien travaille directement en RVB. Un profil abstrait transforme les couleurs
// dans le PCS (Lab ou XYZ), entre les deux conversions du profil du document.
std::shared_ptr<const LookupProfile> openLookupProfile(LutFormat format, std::string_view bytes, const IccProfile* space, std::string* error)
{
    const auto bad = [error](std::string why) -> std::shared_ptr<const LookupProfile> {
        fail(error, std::move(why));
        return nullptr;
    };
    using Profile = std::unique_ptr<void, decltype(&cmsCloseProfile)>;
    using Transform = std::unique_ptr<void, decltype(&cmsDeleteTransform)>;
    if (bytes.size() < 128 || bytes.size() > kLookupProfileLimit) return bad(translate("core", "taille de profil ICC invalide"));
    Profile profile(cmsOpenProfileFromMem(bytes.data(), static_cast<cmsUInt32Number>(bytes.size())), &cmsCloseProfile);
    if (!profile) return bad(translate("core", "profil ICC illisible"));
    const auto kind = cmsGetDeviceClass(profile.get());
    const auto input = cmsGetColorSpace(profile.get()), output = cmsGetPCS(profile.get());
    constexpr auto flags = cmsFLAGS_NOOPTIMIZE | cmsFLAGS_NOCACHE;
    Profile rgb(nullptr, &cmsCloseProfile);
    Transform transform(nullptr, &cmsDeleteTransform);
    if (format == LutFormat::DeviceLink) {
        if (kind != cmsSigLinkClass || input != cmsSigRgbData || output != cmsSigRgbData)
            return bad(translate("core", "un profil de liaison RVB vers RVB est requis"));
        transform.reset(cmsCreateTransform(profile.get(), TYPE_RGB_FLT, nullptr, TYPE_RGB_FLT, INTENT_PERCEPTUAL, flags));
    } else {
        const auto pcs = [](auto s) { return s == cmsSigLabData || s == cmsSigXYZData; };
        if (kind != cmsSigAbstractClass || !pcs(input) || !pcs(output))
            return bad(translate("core", "un profil ICC abstrait Lab ou XYZ est requis"));
        if (space && space->space() == IccSpace::Rgb) {
            const auto& data = space->bytes();
            rgb.reset(cmsOpenProfileFromMem(data.data(), static_cast<cmsUInt32Number>(data.size())));
        } else {
            rgb.reset(cmsCreate_sRGBProfile());
        }
        if (!rgb) return bad(translate("core", "profil RVB du document illisible"));
        cmsHPROFILE chain[] = {rgb.get(), profile.get(), rgb.get()};
        transform.reset(cmsCreateMultiprofileTransform(chain, 3, TYPE_RGB_FLT, TYPE_RGB_FLT, INTENT_RELATIVE_COLORIMETRIC, flags));
    }
    if (!transform) return bad(translate("core", "transformation ICC impossible"));
    auto result = std::make_shared<LookupProfile>();
    if (format == LutFormat::Abstract && space && space->space() == IccSpace::Rgb) result->space = IccProfile::parse(space->bytes());
    result->apply = [t = std::shared_ptr<void>(transform.release(), &cmsDeleteTransform)](const float* in, float* out) {
        cmsDoTransform(t.get(), in, out, 1);
        for (int i = 0; i < 3; ++i) out[i] = std::isfinite(out[i]) ? std::clamp(out[i], 0.f, 1.f) : 0.f;
    };
    return result;
}

std::optional<LutFile> LookupProfile::fallback() const
{
    // Compatibilité avec les lecteurs du format .imagine antérieurs aux profils ICC.
    return lutFromFn({}, 33, [this](std::array<float, 3> color) {
        std::array<float, 3> result;
        apply(color.data(), result.data());
        return result;
    });
}

std::optional<LutFile> parseLutAs(LutFormat format, std::string_view bytes, std::string* error, const IccProfile* space)
{
    switch (format) {
    case LutFormat::Abstract:
    case LutFormat::DeviceLink: {
        const auto profile = openLookupProfile(format, bytes, space, error);
        return profile ? profile->fallback() : std::nullopt;
    }
    case LutFormat::ThreeDl: return parse3dl(decodeLutText(bytes), error);
    case LutFormat::Look: return parseLook(decodeLutText(bytes), error);
    case LutFormat::Cube: return parseCubeLut(decodeLutText(bytes), error);
    }
    return std::nullopt;
}

std::optional<LutFile> parseCubeLut(std::string_view text, std::string* error)
{
    std::string title;
    uint64_t size3 = 0, size1 = 0;
    std::array<float, 3> dmin{0, 0, 0}, dmax{1, 1, 1};
    std::vector<float> rows;
    constexpr uint64_t rowLimit = 256ull * 256 * 256;
    const auto bad = [error](std::string why) -> std::optional<LutFile> {
        fail(error, std::move(why));
        return std::nullopt;
    };
    for (const std::string_view raw : splitLines(text)) {
        const std::string_view line = trim(beforeHash(raw));
        // Un titre entre guillemets peut contenir un #
        if (const std::string_view t = trimStart(raw); t.starts_with("TITLE") && t.size() > 5 && isSpace(t[5])) {
            std::string_view r = trimStart(t.substr(5));
            if (r.starts_with('"')) {
                r.remove_prefix(1);
                const size_t q = r.find('"');
                if (q == std::string_view::npos) return bad(translate("core", "TITLE entre guillemets non fermé"));
                title = std::string(r.substr(0, q));
                continue;
            }
        }
        if (line.empty() || line[0] == '#') continue;
        std::string_view key = line, rest;
        if (const size_t sp = std::find_if(line.begin(), line.end(), isSpace) - line.begin(); sp < line.size()) {
            key = line.substr(0, sp);
            rest = trim(line.substr(sp));
        }
        if (key == "TITLE") {
            std::string_view r = rest;
            while (!r.empty() && r.front() == '"') r.remove_prefix(1);
            while (!r.empty() && r.back() == '"') r.remove_suffix(1);
            title = std::string(r);
        } else if (key == "LUT_3D_SIZE") {
            const auto w = words(rest);
            const std::string_view value = w.empty() ? std::string_view() : w[0];
            if (!parseUnsigned(value, size3)) return bad(arg(translate("core", "LUT_3D_SIZE illisible « %1 »"), std::string(value)));
            if (size3 < 2 || size3 > static_cast<uint64_t>(kLutMaxSize)) return bad(arg(translate("core", "LUT_3D_SIZE %1 hors limites"), std::to_string(size3)));
        } else if (key == "LUT_1D_SIZE") {
            const auto w = words(rest);
            if (w.empty() || !parseUnsigned(w[0], size1)) return bad(translate("core", "LUT_1D_SIZE illisible"));
            if (size1 > rowLimit) return bad(translate("core", "table 1D trop longue"));
        } else if (key == "DOMAIN_MIN") {
            if (!cubeTriplet(rest, dmin)) return bad(translate("core", "DOMAIN_MIN illisible"));
        } else if (key == "DOMAIN_MAX") {
            if (!cubeTriplet(rest, dmax)) return bad(translate("core", "DOMAIN_MAX illisible"));
        } else if (key == "LUT_3D_INPUT_RANGE" || key == "LUT_1D_INPUT_RANGE") {
            const auto w = words(rest);
            float lo = 0, hi = 0;
            if (w.size() == 2 && parseFloat(w[0], lo) && parseFloat(w[1], hi)) {
                dmin = {lo, lo, lo};
                dmax = {hi, hi, hi};
            }
        } else {
            const char c0 = key[0];
            float probe = 0;
            const bool numeric = std::isdigit(static_cast<unsigned char>(c0)) || c0 == '-' || c0 == '+' || c0 == '.';
            if (numeric || parseFloat(key, probe)) {
                std::array<float, 3> row{};
                if (!cubeTriplet(line, row)) return bad(arg(translate("core", "ligne illisible « %1 »"), std::string(line)));
                if (rows.size() / 3 >= rowLimit) return bad(translate("core", "table plus longue que permis"));
                rows.insert(rows.end(), row.begin(), row.end());
            }
            // Les autres mots-clés sont ignorés
        }
    }
    bool domainOk = true;
    for (int k = 0; k < 3; ++k) domainOk = domainOk && dmin[k] < dmax[k] && std::isfinite(dmin[k]) && std::isfinite(dmax[k]);
    if ((size3 > 0 || size1 >= 2) && !domainOk)
        return bad(arg(arg(translate("core", "DOMAIN_MIN %1 doit être sous DOMAIN_MAX %2"), triple(dmin)), triple(dmax)));
    if (size3 > 0) return checked(LutFile{title, static_cast<int>(size3), std::move(rows), dmin, dmax}, error);
    if (size1 >= 2) {
        if (rows.size() != size1 * 3) return bad(translate("core", "pas de LUT_3D_SIZE dans le fichier .cube"));
        const size_t n1 = size1;
        // Le domaine d'entrée est cuit dans l'étalement sur la table 0..1 : une entrée v lit la table en
        // (v - min) / (max - min), bornée
        const auto curve = [&](int ch, float v) {
            const float t = (v - dmin[ch]) / (dmax[ch] - dmin[ch]);
            const float x = (std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f) * static_cast<float>(n1 - 1);
            const size_t i = std::min(static_cast<size_t>(std::floor(x)), n1 - 2);
            const float f = x - static_cast<float>(i);
            return rows[i * 3 + ch] * (1.0f - f) + rows[(i + 1) * 3 + ch] * f;
        };
        auto l = lutFromFn(title, 33, [&](std::array<float, 3> c) { return std::array<float, 3>{curve(0, c[0]), curve(1, c[1]), curve(2, c[2])}; });
        if (!l) return bad(translate("core", "table 1D illisible"));
        const bool nonDefault = dmin != std::array<float, 3>{0, 0, 0} || dmax != std::array<float, 3>{1, 1, 1};
        if (nonDefault) {
            // #8913 : une courbe raide sur un domaine étroit ne survit pas à la grille de 33 points (la table cuite
            // décale les couleurs). On mesure l'écart réel entre la table cuite, lue par interpolation linéaire, et
            // la courbe du fichier, et on refuse au-delà de deux niveaux 8 bits.
            constexpr float kMaxBakeError = 2.0f / 255.0f;
            for (int ch = 0; ch < 3; ++ch) {
                const size_t stride = ch == 0 ? 1 : ch == 1 ? 33 : 33 * 33;
                float worst = 0;
                for (int k = 0; k <= 256; ++k) {
                    const float v = static_cast<float>(k) / 256.0f;
                    const float x = v * 32.0f;
                    const size_t i = std::min(static_cast<size_t>(x), size_t{31});
                    const float f = x - static_cast<float>(i);
                    const float baked = l->data[i * stride * 3 + ch] * (1.0f - f) + l->data[std::min(i + 1, size_t{32}) * stride * 3 + ch] * f;
                    worst = std::max(worst, std::abs(baked - curve(ch, v)));
                }
                if (worst > kMaxBakeError) {
                    std::string m = translate("core", "table 1D : sur le %1, le domaine %2..%3 change plus vite que la grille de 33 points ne peut le "
                                                      "garder (la cuisson décale les couleurs jusqu'à %4 niveaux 8 bits) ; exportez le look en "
                                                      "table 3D ou élargissez DOMAIN_MIN/DOMAIN_MAX");
                    m = arg(arg(arg(arg(std::move(m), ch == 0 ? translate("core", "rouge") : ch == 1 ? translate("core", "vert") : translate("core", "bleu")), num(dmin[ch])), num(dmax[ch])), std::format("{:.0f}", worst * 255.0f));
                    return bad(std::move(m));
                }
            }
        }
        l->title = title;
        return checked(std::move(*l), error);
    }
    return bad(translate("core", "pas de LUT_3D_SIZE dans le fichier .cube"));
}

std::optional<LutFile> parse3dl(std::string_view text, std::string* error, ThreeDlScale scalePolicy)
{
    const auto bad = [error](std::string why) -> std::optional<LutFile> {
        fail(error, std::move(why));
        return std::nullopt;
    };
    std::optional<std::pair<uint32_t, uint32_t>> mesh;
    std::vector<std::array<double, 3>> rows;
    // Nombre de valeurs de la première ligne de nombres : une mise en forme de n ≤ 3 valeurs ressemble à un nœud
    std::optional<size_t> firstLen;
    // Une ligne de texte avant les nœuds est un en-tête : sans en-tête, une table culminant à 255 ou 1023 est sur
    // l'échelle 12 bits (#9121)
    bool header = false;
    std::optional<std::vector<double>> shaper;
    for (const std::string_view raw : splitLines(text)) {
        const std::string_view line = trim(beforeHash(raw));
        const auto w = words(line);
        if (w.empty()) continue;
        const std::string_view first = w[0];
        double probe = 0;
        std::string firstLower(first);
        for (char& c : firstLower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        // Un en-tête est 3DMESH ou commence par un mot (Mesh 4 12) : une lettre, et pas un nombre (NaN, inf)
        if (firstLower == "3dmesh" || (startsAlpha(first) && !parseDouble(first, probe))) {
            header = true;
            // Seul Mesh porte des données : exactement deux entiers après le mot ; sinon ce n'est pas une
            // déclaration et la table est déduite comme sans en-tête (#9078)
            if (firstLower == "mesh" && w.size() == 3) {
                uint64_t n = 0, bits = 0;
                if (parseUnsigned(w[1], n) && parseUnsigned(w[2], bits) && n >= 1 && n <= 7 && bits >= 1 && bits <= 16)
                    mesh = std::pair<uint32_t, uint32_t>(static_cast<uint32_t>(n), static_cast<uint32_t>(bits));
            }
            continue;
        }
        // Chaque mot est un nombre : un mot illisible est refusé plutôt que perdu
        std::vector<double> v(w.size());
        for (size_t k = 0; k < w.size(); ++k)
            if (!parseDouble(w[k], v[k])) return bad(arg(translate("core", "ligne illisible « %1 »"), std::string(line)));
        if (!firstLen) firstLen = v.size();
        if (v.size() == 3) {
            rows.push_back({v[0], v[1], v[2]});
        } else if (v.size() >= 2) {
            // La mise en forme : une seule ligne de valeurs avant la table (deux valeurs : celle d'une table 2³)
            if (shaper || !rows.empty()) return bad(arg(translate("core", "seconde ligne de mise en forme « %1 »"), std::string(line)));
            shaper = std::move(v);
        }
    }
    size_t n = 0;
    std::span<const std::array<double, 3>> nodes(rows);
    double scale = 1;
    const auto peak = [](std::span<const std::array<double, 3>> rs) {
        double m = 0;
        for (const auto& r : rs)
            for (const double v : r) m = std::max(m, v);
        return m;
    };
    if (mesh) {
        n = (size_t{1} << mesh->first) + 1;
        const size_t expected = n * n * n;
        // Une ligne de plus que le cube déclaré, et la première a exactement n valeurs : c'est la mise en forme,
        // pas un 28e nœud d'un cube 3³ (#9078)
        if (!shaper && rows.size() == expected + 1 && firstLen == n) {
            shaper = std::vector<double>(rows.front().begin(), rows.front().end());
            nodes = nodes.subspan(1);
        }
        if (nodes.size() != expected)
            return bad(arg(arg(arg(translate("core", "%1 lignes attendues pour le cube %2³ déclaré, %3 trouvées"), std::to_string(expected)), std::to_string(n)),
                           std::to_string(nodes.size())));
        // Sous une déclaration valable, les codes sont des entiers de la plage déclarée (#9073) ; un nœud au-delà
        // est une mauvaise déclaration, et l'ancienne déduction garde le fichier lisible
        const double max = peak(nodes);
        const double declared = std::pow(2.0, mesh->second) - 1.0;
        scale = max > declared ? inferred3dlScale(max, header) : declared;
    } else {
        n = static_cast<size_t>(std::llround(std::cbrt(static_cast<double>(rows.size()))));
        if (n < 2 || n * n * n != rows.size()) return bad(arg(translate("core", "%1 lignes ne font pas un cube"), std::to_string(rows.size())));
        const double max = peak(nodes);
        if (max <= 4095.0 && trim(text.substr(0, text.find('\n'))) == kThreeDl12BitHeader) {
            scale = 4095.0;
        } else if (scalePolicy == ThreeDlScale::Standard) {
            scale = inferred3dlScale(max, header);
        } else {
            scale = max;
            for (const double s : {255.0, 1023.0, 4095.0, 65535.0})
                if (max <= s) {
                    scale = s;
                    break;
                }
        }
    }
    if (n > static_cast<size_t>(kLutMaxSize)) return bad(arg(translate("core", "taille de table %1 non prise en charge"), std::to_string(n)));
    LutFile lut;
    lut.size = static_cast<int>(n);
    lut.data.assign(n * n * n * 3, 0.0f);
    for (size_t i = 0; i < nodes.size(); ++i) {
        const size_t r = i / (n * n), g = (i / n) % n, b = i % n;
        const size_t at = ((b * n + g) * n + r) * 3;
        for (size_t k = 0; k < 3; ++k) lut.data[at + k] = static_cast<float>(nodes[i][k] / scale);
    }
    auto out = checked(std::move(lut), error);
    if (!out) return std::nullopt;
    if (shaper) return applyShaper(std::move(*out), *shaper, error);
    return out;
}

std::optional<LutFile> parseLook(std::string_view input, std::string* error)
{
    const auto bad = [error](std::string why) -> std::optional<LutFile> {
        fail(error, std::move(why));
        return std::nullopt;
    };
    // Les commentaires peuvent contenir des balises : ils sont retirés d'abord (#9109)
    std::string text;
    text.reserve(input.size());
    std::string_view rest = input;
    for (size_t i; (i = rest.find("<!--")) != std::string_view::npos;) {
        text += rest.substr(0, i);
        const size_t e = rest.find("-->", i + 4);
        rest = e == std::string_view::npos ? std::string_view() : rest.substr(e + 3);
    }
    text += rest;
    const auto tag = [&text](const std::string& name) -> std::optional<std::string> {
        const std::string open = "<" + name + ">", close = "</" + name + ">";
        const size_t s = text.find(open);
        if (s == std::string::npos) return std::nullopt;
        const size_t start = s + open.size();
        const size_t end = text.find(close, start);
        if (end == std::string::npos) return std::nullopt;
        std::string_view v = trim(std::string_view(text).substr(start, end - start));
        while (!v.empty() && v.front() == '"') v.remove_prefix(1);
        while (!v.empty() && v.back() == '"') v.remove_suffix(1);
        return std::string(trim(v));
    };
    uint64_t size = 0;
    const auto sizeText = tag("size");
    if (!sizeText || !parseUnsigned(*sizeText, size)) return bad(translate("core", "pas de <size> dans le .look"));
    if (size < 2 || size > static_cast<uint64_t>(kLutMaxSize)) return bad(arg(translate("core", "taille de table %1 non prise en charge"), std::to_string(size)));
    const auto data = tag("data");
    if (!data) return bad(translate("core", "pas de <data> dans le .look"));
    std::string hex;
    for (const char c : *data)
        if (!isSpace(c)) hex += c;
    if (std::any_of(hex.begin(), hex.end(), [](char c) { return !std::isxdigit(static_cast<unsigned char>(c)); }))
        return bad(translate("core", "<data> hexadécimal invalide dans le .look"));
    // Huit chiffres par flottant : un flottant incomplet est refusé
    if (hex.size() % 8 != 0) return bad(translate("core", "flottant incomplet dans <data> du .look"));
    const auto nib = [](char c) -> uint32_t { return std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10); };
    std::vector<float> floats(hex.size() / 8);
    for (size_t i = 0; i < floats.size(); ++i) {
        uint32_t bits = 0;
        for (int b = 0; b < 4; ++b) {
            const uint32_t byte = nib(hex[i * 8 + b * 2]) << 4 | nib(hex[i * 8 + b * 2 + 1]);
            bits |= byte << (8 * b);
        }
        std::memcpy(&floats[i], &bits, 4);
    }
    const size_t entries = size * size * size;
    LutFile lut;
    lut.size = static_cast<int>(size);
    if (floats.size() == entries * 4) {
        lut.data.reserve(entries * 3);
        for (size_t i = 0; i < entries; ++i) lut.data.insert(lut.data.end(), floats.begin() + static_cast<std::ptrdiff_t>(i * 4), floats.begin() + static_cast<std::ptrdiff_t>(i * 4 + 3));
    } else {
        lut.data = std::move(floats);
    }
    lut.title = tag("title").value_or("");
    return checked(std::move(lut), error);
}

std::string writeCube(const LutFile& l)
{
    std::string s;
    if (!l.title.empty()) {
        std::string t = l.title;
        std::replace(t.begin(), t.end(), '"', '\'');
        s += "TITLE \"" + t + "\"\n";
    }
    // Le domaine donne le sens de chaque ligne : une table lue avec un autre domaine le garde
    if (!l.domainIsDefault()) {
        s += "DOMAIN_MIN " + num(l.domainMin[0]) + " " + num(l.domainMin[1]) + " " + num(l.domainMin[2]) + "\n";
        s += "DOMAIN_MAX " + num(l.domainMax[0]) + " " + num(l.domainMax[1]) + " " + num(l.domainMax[2]) + "\n";
    }
    s += "LUT_3D_SIZE " + std::to_string(l.size) + "\n";
    for (size_t i = 0; i + 2 < l.data.size(); i += 3) s += std::format("{:.6f} {:.6f} {:.6f}\n", l.data[i], l.data[i + 1], l.data[i + 2]);
    return s;
}

std::optional<LutFile> lutFromFn(const std::string& title, int size, const std::function<std::array<float, 3>(std::array<float, 3>)>& f)
{
    if (size < 2 || size > kLutMaxSize) return std::nullopt;
    const float m = static_cast<float>(size - 1);
    LutFile lut;
    lut.title = title;
    lut.size = size;
    lut.data.reserve(static_cast<size_t>(size) * size * size * 3);
    for (int b = 0; b < size; ++b)
        for (int g = 0; g < size; ++g)
            for (int r = 0; r < size; ++r) {
                const auto o = f({static_cast<float>(r) / m, static_cast<float>(g) / m, static_cast<float>(b) / m});
                for (const float v : o) lut.data.push_back(std::clamp(v, 0.0f, 1.0f));
            }
    return lut;
}

std::optional<LutFile> identityLut(int size)
{
    return lutFromFn("Identity", size, [](std::array<float, 3> c) { return c; });
}

std::array<float, 3> lutSampleTrilinear(const LutFile& l, std::array<float, 3> rgb)
{
    const size_t n = static_cast<size_t>(std::max(l.size, 0));
    const auto loc = [n](float v) {
        const float p = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(n - 1);
        const size_t i = std::min(static_cast<size_t>(p), n >= 2 ? n - 2 : 0);
        return std::pair<size_t, float>(i, p - static_cast<float>(i));
    };
    const auto [r0, fr] = loc(rgb[0]);
    const auto [g0, fg] = loc(rgb[1]);
    const auto [b0, fb] = loc(rgb[2]);
    const auto at = [&](size_t r, size_t g, size_t b, size_t k) {
        const size_t i = ((b * n + g) * n + r) * 3 + k;
        return i < l.data.size() ? l.data[i] : 0.0f;
    };
    std::array<float, 3> o{};
    for (size_t k = 0; k < 3; ++k) {
        const auto c = [&](size_t r, size_t g, size_t b) { return at(r, g, b, k); };
        const float x00 = c(r0, g0, b0) + (c(r0 + 1, g0, b0) - c(r0, g0, b0)) * fr;
        const float x10 = c(r0, g0 + 1, b0) + (c(r0 + 1, g0 + 1, b0) - c(r0, g0 + 1, b0)) * fr;
        const float x01 = c(r0, g0, b0 + 1) + (c(r0 + 1, g0, b0 + 1) - c(r0, g0, b0 + 1)) * fr;
        const float x11 = c(r0, g0 + 1, b0 + 1) + (c(r0 + 1, g0 + 1, b0 + 1) - c(r0, g0 + 1, b0 + 1)) * fr;
        const float y0 = x00 + (x10 - x00) * fg;
        const float y1 = x01 + (x11 - x01) * fg;
        o[k] = y0 + (y1 - y0) * fb;
    }
    return o;
}

const std::array<BuiltinLook, 8> kBuiltinLooks = {{
    {"warm", "Warm Filter"},
    {"cool", "Cool Filter"},
    {"tealOrange", "Teal & Orange"},
    {"bleachBypass", "Bleach Bypass"},
    {"fadedFilm", "Faded Film"},
    {"dayForNight", "Day for Night"},
    {"monoContrast", "Mono High Contrast"},
    {"crossProcess", "Cross Process"},
}};

const BuiltinLook* builtinLookByLabel(std::string_view label)
{
    for (const BuiltinLook& b : kBuiltinLooks)
        if (label == b.label) return &b;
    return nullptr;
}

std::optional<LutFile> builtinLook(std::string_view id)
{
    const BuiltinLook* look = nullptr;
    for (const BuiltinLook& b : kBuiltinLooks)
        if (id == b.id) look = &b;
    if (!look) return std::nullopt;
    using C = std::array<float, 3>;
    std::function<C(C)> f;
    if (id == "warm") {
        f = [](C c) { return C{c[0] * 0.92f + 0.08f, c[1] * 0.97f + 0.02f, c[2] * 0.85f}; };
    } else if (id == "cool") {
        f = [](C c) { return C{c[0] * 0.86f, c[1] * 0.97f + 0.01f, c[2] * 0.9f + 0.1f}; };
    } else if (id == "tealOrange") {
        // Ombres vers le bleu canard, hautes lumières vers l'orange, tons moyens gardés
        f = [](C c) {
            const float l = luma(c);
            const float t = smooth(l);
            constexpr C teal{0.0f, 0.5f, 0.55f}, orange{1.0f, 0.62f, 0.3f};
            C o{};
            for (int k = 0; k < 3; ++k) {
                const float tint = teal[k] * (1.0f - t) + orange[k] * t;
                o[k] = c[k] * 0.75f + std::min(tint * l * 1.1f, 1.0f) * 0.25f + (smooth(c[k]) - c[k]) * 0.3f;
            }
            return o;
        };
    } else if (id == "bleachBypass") {
        f = [](C c) {
            const float l = luma(c);
            const float s = smooth(l);
            C o{};
            for (int k = 0; k < 3; ++k) {
                const float desat = c[k] * 0.45f + l * 0.55f;
                o[k] = desat * 0.5f + s * 0.5f;
            }
            return o;
        };
    } else if (id == "fadedFilm") {
        f = [](C c) {
            const float l = luma(c);
            constexpr C tint{1.0f, 0.96f, 0.88f};
            C o{};
            for (int k = 0; k < 3; ++k) o[k] = (0.08f + (c[k] * 0.8f + l * 0.2f) * 0.84f) * tint[k] + 0.02f;
            return o;
        };
    } else if (id == "dayForNight") {
        f = [](C c) {
            const float l = luma(c);
            return C{l * 0.35f, l * 0.45f + c[1] * 0.05f, l * 0.65f + c[2] * 0.15f};
        };
    } else if (id == "monoContrast") {
        f = [](C c) {
            const float v = smooth(smooth(luma(c)));
            return C{v, v, v};
        };
    } else {
        f = [](C c) { return C{smooth(c[0]) * 1.05f, c[1] * 1.1f - 0.03f, c[2] * 0.7f + 0.15f}; };
    }
    return lutFromFn(look->label, 33, f);
}

std::vector<std::pair<std::string, std::string>> listLutFolder(const std::string& dir)
{
    namespace fs = std::filesystem;
    constexpr size_t kMaxFiles = 500;
    constexpr uintmax_t kMaxBytes = uintmax_t{64} << 20; // un .cube 129³ fait environ 60 Mo
    std::vector<std::pair<std::string, std::string>> out;
    std::error_code ec;
    fs::directory_iterator it(fs::path(dir), ec);
    if (ec) return out;
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) break;
        const fs::directory_entry& entry = *it;
        const std::string name = entry.path().filename().string();
        const size_t dot = name.rfind('.');
        if (dot == std::string::npos || name.starts_with('.')) continue;
        std::string ext = name.substr(dot + 1);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != "cube" && ext != "3dl" && ext != "look") continue;
        std::error_code e;
        // fs::status suit les liens : un lien vers une table est gardé
        if (!fs::is_regular_file(fs::status(entry.path(), e)) || e) continue;
        const uintmax_t bytes = fs::file_size(entry.path(), e);
        if (e || bytes > kMaxBytes) continue;
        out.emplace_back(name, entry.path().string());
    }
    const auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::stable_sort(out.begin(), out.end(), [&](const auto& a, const auto& b) { return lower(a.first) < lower(b.first); });
    if (out.size() > kMaxFiles) out.resize(kMaxFiles);
    return out;
}

} // namespace img
