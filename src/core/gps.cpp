#include "gps.h"
#include "exif.h"
#include "jxlfile.h"

#include "pngtext.h"
#include "translate.h"
#include "xmp.h"

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace img {

namespace {

using Numbers = std::optional<std::vector<double>>;
using Text = std::optional<std::string>;

constexpr size_t kMaxText = 200; // caractères gardés par ligne : un fichier hostile peut en porter des mégaoctets

std::string trimmed(std::string_view s)
{
    const auto blank = [](char c) { return static_cast<unsigned char>(c) <= ' '; };
    while (!s.empty() && blank(s.front())) s.remove_prefix(1);
    while (!s.empty() && blank(s.back())) s.remove_suffix(1);
    return std::string(s);
}

std::optional<double> number(const std::string& text)
{
    const std::string s = trimmed(text);
    double v = 0;
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || error != std::errc{} || end != s.data() + s.size() || !std::isfinite(v)) return std::nullopt;
    return v;
}

// Décimal court : decimals chiffres au plus, sans zéro final
std::string shortNumber(double v, int decimals)
{
    char buffer[400];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, v);
    std::string s(buffer);
    for (char& c : s)
        if (c == ',') c = '.'; // selon la langue du système
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

// Une ligne : ni caractère de commande, ni plus de kMaxText caractères (UTF-8)
std::string clean(const std::string& text)
{
    std::string out;
    size_t count = 0;
    for (size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        n = std::min(n, text.size() - i);
        const bool control = c < 0x20 || c == 0x7F || (c == 0xC2 && n == 2 && static_cast<unsigned char>(text[i + 1]) < 0xA0);
        if (!control) {
            if (++count > kMaxText) break;
            out.append(text, i, n);
        }
        i += n;
    }
    return trimmed(out);
}

std::string unescaped(std::string s)
{
    for (const auto& [from, to] : {std::pair{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}})
        for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += 1) s.replace(at, std::strlen(from), to);
    return s;
}

// Degrés à partir de degrés, degrés et minutes, ou degrés, minutes et secondes
std::optional<double> toDegrees(const Numbers& list)
{
    if (!list || list->empty() || list->size() > 3 || (*list)[0] < 0) return std::nullopt;
    double total = (*list)[0], scale = 60;
    for (size_t i = 1; i < list->size(); ++i, scale *= 60) {
        if (!((*list)[i] >= 0 && (*list)[i] < 60)) return std::nullopt;
        total += (*list)[i] / scale;
    }
    return total;
}

std::string dms(double value, const std::string& positive, const std::string& negative)
{
    const double a = std::abs(value);
    double degrees = std::floor(a), minutes = std::floor((a - degrees) * 60), seconds = ((a - degrees) * 60 - minutes) * 60;
    // L'arrondi des secondes au centième peut passer dans les minutes, puis dans les degrés
    if (std::round(seconds * 100) >= 6000) seconds = 0, minutes += 1;
    if (minutes >= 60) minutes = 0, degrees += 1;
    return shortNumber(degrees, 0) + "° " + shortNumber(minutes, 0) + "' " + shortNumber(seconds, 2) + "\" " + (value < 0 ? negative : positive);
}

bool digits(std::string_view s)
{
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return !s.empty();
}

std::chrono::sys_days dayOf(std::string_view s, bool& ok)
{
    using namespace std::chrono;
    ok = s.size() == 10 && digits(s.substr(0, 4)) && digits(s.substr(5, 2)) && digits(s.substr(8, 2)) && s[4] == s[7] && (s[4] == ':' || s[4] == '-');
    if (!ok) return {};
    const auto at = [&](size_t from, size_t n) { return std::atoi(std::string(s.substr(from, n)).c_str()); };
    const year_month_day d{year{at(0, 4)}, month{static_cast<unsigned>(at(5, 2))}, day{static_cast<unsigned>(at(8, 2))}};
    ok = d.ok();
    return ok ? sys_days{d} : sys_days{};
}

std::string dayText(std::chrono::sys_days t)
{
    const std::chrono::year_month_day d{t};
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%04d-%02u-%02u", static_cast<int>(d.year()), static_cast<unsigned>(d.month()), static_cast<unsigned>(d.day()));
    return buffer;
}

// « 2024-05-01T12:30:05+02:00 » : jour et heure, en temps universel si la zone est donnée ; les fractions sont ôtées
bool isoStamp(const std::string& text, Text& day, Text& time)
{
    std::string s = trimmed(text);
    bool ok = false;
    std::chrono::sys_seconds t = dayOf(std::string_view(s).substr(0, std::min<size_t>(10, s.size())), ok);
    if (!ok || s[4] != '-') return false;
    if (s.size() == 10) {
        day = dayText(std::chrono::floor<std::chrono::days>(t));
        return true;
    }
    const auto two = [&](size_t at) { return at + 2 <= s.size() && digits(std::string_view(s).substr(at, 2)) ? (s[at] - '0') * 10 + s[at + 1] - '0' : -1; };
    if ((s[10] != 'T' && s[10] != ' ') || s.size() < 16 || s[13] != ':') return false;
    const int h = two(11), m = two(14);
    int sec = 0;
    size_t at = 16;
    if (at < s.size() && s[at] == ':') {
        sec = two(17);
        at = 19;
        if (at < s.size() && s[at] == '.') {
            const size_t from = ++at;
            while (at < s.size() && s[at] >= '0' && s[at] <= '9') ++at;
            if (at == from) return false;
        }
    }
    if (h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 59) return false;
    int offset = 0;
    if (at < s.size() && !(at + 1 == s.size() && s[at] == 'Z')) {
        const char sign = s[at];
        const int oh = two(at + 1), om = at + 3 == s.size() ? 0 : s[at + 3] == ':' && s.size() == at + 6 ? two(at + 4) : s.size() == at + 5 ? two(at + 3) : -1;
        if ((sign != '+' && sign != '-') || oh < 0 || oh > 23 || om < 0 || om > 59) return false;
        offset = (oh * 60 + om) * (sign == '-' ? -1 : 1);
    }
    t += std::chrono::hours{h} + std::chrono::minutes{m - offset} + std::chrono::seconds{sec};
    const auto date = std::chrono::floor<std::chrono::days>(t);
    const std::chrono::hh_mm_ss clock{t - date};
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%02d:%02d:%02d", static_cast<int>(clock.hours().count()), static_cast<int>(clock.minutes().count()),
                  static_cast<int>(clock.seconds().count()));
    day = dayText(date);
    time = buffer;
    return true;
}

struct Source {
    std::span<const uint8_t> tiff;
    const std::string& xmp;
    bool little = false, wide = false; // wide : BigTIFF, adresses et comptes sur 8 octets
    struct Entry {
        uint16_t type = 0;
        size_t count = 0, at = 0;
    };
    std::array<Entry, 0x1F> rows{};

    Source(std::span<const uint8_t> exif, const std::string& packet) : tiff(exif), xmp(packet)
    {
        if (tiff.size() >= 6 && std::memcmp(tiff.data(), "Exif\0\0", 6) == 0) tiff = tiff.subspan(6);
        if (tiff.size() < 8 || tiff[0] != tiff[1] || (tiff[0] != 'I' && tiff[0] != 'M')) return;
        little = tiff[0] == 'I';
        if (!readable()) return;
        size_t gps = 0;
        each(first(), [&](uint16_t tag, const Entry& e) {
            if (tag == 0x8825 && e.count == 1) gps = child(e);
        });
        if (gps)
            each(gps, [&](uint16_t tag, const Entry& e) {
                if (tag < rows.size() && !rows[tag].type) rows[tag] = e;
            });
    }
    bool has(size_t at, size_t n) const { return at <= tiff.size() && n <= tiff.size() - at; }
    uint32_t u16(size_t at) const { return !has(at, 2) ? 0u : little ? tiff[at] | tiff[at + 1] << 8 : tiff[at] << 8 | tiff[at + 1]; }
    uint32_t u32(size_t at) const { return little ? u16(at) | u16(at + 2) << 16 : u16(at) << 16 | u16(at + 2); }
    // Une adresse, ou un compte, sur 4 octets, 8 dans un BigTIFF ; trop grande : hors du fichier
    size_t address(size_t at) const
    {
        if (!wide) return u32(at);
        const uint64_t v = little ? u32(at) | uint64_t{u32(at + 4)} << 32 : uint64_t{u32(at)} << 32 | u32(at + 4);
        return static_cast<size_t>(std::min<uint64_t>(v, SIZE_MAX));
    }
    bool readable()
    {
        wide = u16(2) == 43;
        return u16(2) == 42 || (wide && u16(4) == 8 && has(0, 16));
    }
    size_t first() const { return address(wide ? 8 : 4); }
    size_t child(const Entry& e) const { return width(e.type) == 8 ? address(e.at) : u32(e.at); } // un autre répertoire
    static size_t width(uint16_t type)
    {
        switch (type) {
        case 1: case 2: case 6: case 7: return 1;
        case 3: case 8: return 2;
        case 4: case 9: case 11: case 13: return 4;
        case 5: case 10: case 12: case 16: case 18: return 8;
        default: return 0;
        }
    }
    template <typename F> void each(size_t ifd, F&& f) const
    {
        if (!has(ifd, wide ? 8 : 2)) return;
        const size_t n = wide ? std::min<size_t>(address(ifd), 0xffff) : u16(ifd), from = ifd + (wide ? 8 : 2), step = wide ? 20 : 12, room = wide ? 8 : 4;
        for (size_t k = 0; k < n && has(from + k * step, step); ++k) {
            const size_t at = from + k * step;
            Entry e{static_cast<uint16_t>(u16(at + 2)), address(at + 4), 0};
            const size_t w = width(e.type);
            if (!w || e.count == 0 || e.count > tiff.size() / w) continue;
            e.at = e.count * w <= room ? at + 4 + room : address(at + 4 + room);
            if (has(e.at, e.count * w)) f(static_cast<uint16_t>(u16(at)), e);
        }
    }

    Numbers numbers(int tag) const
    {
        const Entry& e = rows[static_cast<size_t>(tag)];
        if (!e.type || e.type == 2 || e.count > 8) return std::nullopt;
        std::vector<double> out;
        for (size_t i = 0; i < e.count; ++i) {
            const size_t at = e.at + i * width(e.type);
            double v = 0;
            switch (e.type) {
            case 1: case 7: v = tiff[at]; break;
            case 6: v = static_cast<int8_t>(tiff[at]); break;
            case 3: v = u16(at); break;
            case 8: v = static_cast<int16_t>(u16(at)); break;
            case 4: v = u32(at); break;
            case 9: v = static_cast<int32_t>(u32(at)); break;
            case 5: v = double(u32(at)) / u32(at + 4); break;
            case 10: v = double(static_cast<int32_t>(u32(at))) / static_cast<int32_t>(u32(at + 4)); break;
            default: return std::nullopt;
            }
            if (!std::isfinite(v)) return std::nullopt; // dénominateur nul
            out.push_back(v);
        }
        return out;
    }
    Text ascii(int tag) const
    {
        const Entry& e = rows[static_cast<size_t>(tag)];
        if (e.type != 2) return std::nullopt;
        std::string s;
        for (size_t i = 0; i < e.count; ++i)
            if (tiff[e.at + i]) s += static_cast<char>(tiff[e.at + i]);
        s = trimmed(s);
        return s.empty() ? std::nullopt : Text(s);
    }
    // Propriété exif:nom du paquet : attribut ou élément simple
    Text prop(const std::string& name) const
    {
        const std::string key = "exif:" + name;
        for (size_t at = 0; (at = xmp.find(key, at)) != std::string::npos; at += key.size()) {
            size_t p = at + key.size();
            if (at == 0) continue;
            if (xmp[at - 1] == '<') {
                const size_t open = xmp.find('>', p), close = open == std::string::npos ? open : xmp.find("</" + key, open);
                if (p < xmp.size() && (xmp[p] == '>' || xmp[p] <= ' ') && close != std::string::npos) return unescaped(xmp.substr(open + 1, close - open - 1));
                continue;
            }
            if (xmp[at - 1] == '/') continue;
            while (p < xmp.size() && xmp[p] <= ' ' && xmp[p] >= 0) ++p;
            if (p >= xmp.size() || xmp[p] != '=') continue;
            for (++p; p < xmp.size() && xmp[p] <= ' ' && xmp[p] >= 0;) ++p;
            if (p >= xmp.size() || (xmp[p] != '"' && xmp[p] != '\'')) continue;
            const size_t end = xmp.find(xmp[p], p + 1);
            if (end != std::string::npos) return unescaped(xmp.substr(p + 1, end - p - 1));
        }
        return std::nullopt;
    }
    std::optional<double> one(int tag, const std::string& name) const
    {
        if (const Numbers list = numbers(tag)) return list->size() == 1 ? std::optional((*list)[0]) : std::nullopt;
        const Text text = prop(name);
        if (!text) return std::nullopt;
        const size_t slash = text->find('/');
        if (slash == std::string::npos) return number(*text);
        const auto a = number(text->substr(0, slash)), b = number(text->substr(slash + 1));
        return a && b && *b != 0 ? std::optional(*a / *b) : std::nullopt;
    }
    char reference(int tag, const std::string& name) const // lettre en capitale ; 0 : aucune
    {
        Text text = ascii(tag);
        if (!text) text = prop(name);
        const std::string s = text ? trimmed(*text) : std::string();
        if (s.size() != 1) return 0;
        const char c = static_cast<char>(s[0] >= 'a' && s[0] <= 'z' ? s[0] - 32 : s[0]);
        return c >= 'A' && c <= 'Z' ? c : '\0';
    }
    std::optional<double> degrees(int tag, int ref, const std::string& name, char positive, char negative, double limit) const
    {
        const auto sign = [&](char c) { return c >= 'a' ? c - 32 == positive ? 1 : c - 32 == negative ? -1 : 0 : c == positive ? 1 : c == negative ? -1 : 0; };
        std::optional<double> v;
        if (const Text letter = ascii(ref); letter && sign((*letter)[0]))
            if (const auto d = toDegrees(numbers(tag))) v = *d * sign((*letter)[0]);
        if (!v)
            if (const Text text = prop(name)) {
                std::string s = trimmed(*text);
                const int k = s.empty() ? 0 : sign(s.back());
                if (k) {
                    s.pop_back();
                    std::vector<double> list;
                    bool ok = true;
                    for (size_t from = 0; ok && from <= s.size();) {
                        const size_t comma = std::min(s.find(',', from), s.size());
                        const auto n = number(s.substr(from, comma - from));
                        ok = n.has_value();
                        if (n) list.push_back(*n);
                        from = comma + 1;
                    }
                    if (ok)
                        if (const auto d = toDegrees(list)) v = *d * k;
                }
            }
        return v && std::abs(*v) <= limit ? v : std::nullopt;
    }
    std::string location(int latRef, const std::string& lat, const std::string& lon) const
    {
        const auto a = degrees(latRef + 1, latRef, lat, 'N', 'S', 90), b = degrees(latRef + 3, latRef + 2, lon, 'E', 'W', 180);
        if (!a || !b) return {};
        return dms(*a, translate("core", "N"), translate("core", "S")) + ", " + dms(*b, translate("core", "E"), translate("core", "O"));
    }
    std::string altitude() const
    {
        const auto metres = one(6, "GPSAltitude");
        if (!metres || !(*metres >= 0 && *metres < 1e9)) return {};
        const auto ref = rows[5].type ? (numbers(5) && numbers(5)->size() == 1 ? std::optional((*numbers(5))[0]) : std::nullopt) : one(5, "GPSAltitudeRef");
        return shortNumber(*metres, 2) + " m" + (ref == 1.0 ? " " + translate("core", "sous le niveau de la mer") : "");
    }
    std::string direction(int ref, const std::string& name) const
    {
        const auto v = one(ref + 1, name);
        if (!v || !(*v >= 0 && *v <= 360)) return {};
        const char north = reference(ref, name + "Ref");
        return shortNumber(*v, 2) + "°" + (north == 'T' ? " " + translate("core", "(nord géographique)") : north == 'M' ? " " + translate("core", "(nord magnétique)") : "");
    }
    std::string distance() const
    {
        const auto v = one(0x1A, "GPSDestDistance");
        const char unit = reference(0x19, "GPSDestDistanceRef");
        if (!v || !(*v >= 0 && *v < 1e12) || (unit != 'K' && unit != 'M' && unit != 'N')) return {};
        return shortNumber(*v, 3) + " " + (unit == 'K' ? "km" : unit == 'M' ? translate("core", "miles") : translate("core", "milles marins"));
    }
    std::string movement() const
    {
        const auto v = one(0x0D, "GPSSpeed");
        const char unit = reference(0x0C, "GPSSpeedRef");
        std::string out;
        if (v && *v >= 0 && *v < 1e9 && (unit == 'K' || unit == 'M' || unit == 'N'))
            out = shortNumber(*v, 2) + " " + (unit == 'K' ? "km/h" : unit == 'M' ? "mph" : translate("core", "nœuds"));
        const std::string track = direction(0x0E, "GPSTrack");
        if (track.empty()) return out;
        return (out.empty() ? out : out + ", ") + arg(translate("core", "cap %1"), track);
    }
    std::string stamp() const
    {
        Text day, time;
        if (const Text s = ascii(0x1D)) {
            bool ok = false;
            const auto d = dayOf(*s, ok);
            if (ok) day = dayText(d);
        }
        if (const Numbers t = numbers(7); t && t->size() == 3) {
            const double h = (*t)[0], m = (*t)[1], s = (*t)[2], rounded = std::round(s * 1000) / 1000, limit = s >= 60 ? 61 : 60;
            if (h == std::floor(h) && h >= 0 && h < 24 && m == std::floor(m) && m >= 0 && m < 60 && s >= 0 && s < limit && rounded < limit) {
                char buffer[20];
                std::snprintf(buffer, sizeof buffer, "%02d:%02d:%s", static_cast<int>(h), static_cast<int>(m), rounded < 10 ? "0" : "");
                time = buffer + shortNumber(rounded, 3);
            }
        }
        if (!day || !time)
            if (const Text p = prop("GPSTimeStamp")) {
                Text d, t;
                if (isoStamp(*p, d, t)) {
                    if (!day) day = d;
                    if (!time) time = t;
                }
            }
        return day && time ? *day + " " + *time : day.value_or(time.value_or(""));
    }
    // Méthode de traitement et zone : texte de type indéfini, après huit octets qui nomment son codage
    std::string text(int tag, const std::string& name) const
    {
        const Entry& e = rows[static_cast<size_t>(tag)];
        if (const Text s = ascii(tag)) return *s;
        if (e.type == 7) {
            std::string s;
            bool readable = true;
            for (size_t i = 0; i < e.count; ++i) {
                const uint8_t c = tiff[e.at + i];
                if (!c) continue;
                readable = readable && c >= 0x20 && c < 0x7F;
                s += static_cast<char>(c);
            }
            for (const char* charset : {"ASCII", "UNICODE", "JIS"})
                if (s.starts_with(charset)) {
                    s.erase(0, std::strlen(charset));
                    break;
                }
            s = trimmed(s);
            if (readable && !s.empty()) return s;
        }
        return prop(name).value_or("");
    }
    std::string differential() const
    {
        const auto v = one(0x1E, "GPSDifferential");
        return v == 0.0 ? translate("core", "Aucune correction") : v == 1.0 ? translate("core", "Correction appliquée") : std::string();
    }
    std::string version() const
    {
        std::string out;
        if (const Numbers list = numbers(0)) {
            if (list->size() > 4) return {};
            for (double n : *list) {
                if (n != std::floor(n) || n < 0 || n > 99) return {};
                out += (out.empty() ? "" : ".") + shortNumber(n, 0);
            }
            return out;
        }
        const Text s = prop("GPSVersionID");
        if (!s || s->size() > 16) return {};
        for (size_t from = 0; from <= s->size();) {
            const size_t dot = std::min(s->find('.', from), s->size());
            if (dot - from > 2 || !digits(std::string_view(*s).substr(from, dot - from))) return {};
            from = dot + 1;
        }
        return *s;
    }
};

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }

} // namespace

GpsRows readGps(std::span<const uint8_t> exif, const std::string& xmp)
{
    const Source s(exif, xmp);
    GpsRows out{s.location(1, "GPSLatitude", "GPSLongitude"), s.altitude(), s.direction(0x10, "GPSImgDirection"),
                s.location(0x13, "GPSDestLatitude", "GPSDestLongitude"), s.direction(0x17, "GPSDestBearing"), s.distance(), s.stamp(), s.movement(),
                s.text(0x1B, "GPSProcessingMethod"), s.text(0x12, "GPSMapDatum"), s.text(0x1C, "GPSAreaInformation"), s.differential(), s.version()};
    for (std::string& row : out) row = clean(row);
    return out;
}

CameraRows readCamera(std::span<const uint8_t> exif, const std::string& xmp)
{
    const Source s(exif, xmp);
    // Les premières entrées du répertoire principal et du répertoire EXIF
    std::map<uint16_t, Source::Entry> main, photo;
    if (s.has(0, 8) && (s.u16(2) == 42 || s.wide) && s.tiff[0] == s.tiff[1] && (s.tiff[0] == 'I' || s.tiff[0] == 'M')) {
        size_t next = 0;
        s.each(s.first(), [&](uint16_t tag, const Source::Entry& e) {
            if (tag == 0x8769 && e.count == 1) next = s.child(e);
            else main.try_emplace(tag, e);
        });
        if (next) s.each(next, [&](uint16_t tag, const Source::Entry& e) { photo.try_emplace(tag, e); });
    }
    const auto entry = [&](uint16_t tag) -> const Source::Entry* {
        if (const auto it = photo.find(tag); it != photo.end()) return &it->second;
        const auto it = main.find(tag);
        return it == main.end() ? nullptr : &it->second;
    };
    const auto value = [&](const Source::Entry& e) -> std::optional<double> {
        double v = 0;
        switch (e.type) {
        case 3: v = s.u16(e.at); break;
        case 4: v = s.u32(e.at); break;
        case 5: v = double(s.u32(e.at)) / s.u32(e.at + 4); break;
        case 10: v = double(static_cast<int32_t>(s.u32(e.at))) / static_cast<int32_t>(s.u32(e.at + 4)); break;
        default: return std::nullopt;
        }
        return std::isfinite(v) ? std::optional(v) : std::nullopt;
    };
    const auto ascii = [&](const Source::Entry& e) {
        std::string t(reinterpret_cast<const char*>(s.tiff.data() + e.at), std::min<size_t>(e.count, 1 << 20));
        while (!t.empty() && !t.back()) t.pop_back();
        return trimmed(t);
    };
    using Names = std::initializer_list<const char*>;
    const auto stored = [&](Names names) -> std::string {
        for (const char* name : names)
            if (const auto v = xmpValue(xmp, name)) return *v;
        return {};
    };
    const auto text = [&](uint16_t tag, Names names) {
        const auto* e = entry(tag);
        const std::string t = e && e->type == 2 ? ascii(*e) : std::string();
        return t.empty() ? stored(names) : t;
    };
    const auto num = [&](uint16_t tag, Names names) {
        const auto* e = entry(tag);
        std::optional<double> v = e ? value(*e) : std::nullopt;
        if (v && *v > 0) return v;
        for (const char* name : names) {
            const auto t = xmpValue(xmp, name);
            if (!t) continue;
            const size_t slash = t->find('/');
            const auto a = number(t->substr(0, slash)), b = slash == std::string::npos ? std::optional(1.) : number(t->substr(slash + 1));
            if (a && b && *b != 0) return *a / *b > 0 ? std::optional(*a / *b) : std::nullopt;
        }
        return std::optional<double>();
    };
    // Valeur d'une balise écrite en toutes lettres : codes nommés, fractions à quatre décimales
    const auto spelled = [&](uint16_t tag, bool inMain, bool inPhoto) -> std::string {
        const Source::Entry* e = nullptr;
        if (const auto it = photo.find(tag); inPhoto && it != photo.end()) e = &it->second;
        else if (const auto m = main.find(tag); inMain && m != main.end()) e = &m->second;
        if (!e) return {};
        if (e->type == 2) return ascii(*e);
        const auto v = value(*e);
        if (!v) return e->type == 5 || e->type == 10 ? "—" : std::string();
        if (e->type > 4) return shortNumber(*v, 4);
        const auto code = [&](std::initializer_list<std::pair<int, std::string>> names) {
            for (const auto& [n, name] : names)
                if (n == *v) return name;
            return shortNumber(*v, 0);
        };
        switch (tag) {
        case 0x0112:
            return code({{1, translate("core", "Horizontale (normale)")}, {2, translate("core", "Symétrie horizontale")}, {3, translate("core", "Rotation de 180°")},
                         {4, translate("core", "Symétrie verticale")}, {6, translate("core", "Rotation de 90° horaire")}, {8, translate("core", "Rotation de 90° antihoraire")}});
        case 0x0128: return code({{2, translate("core", "pouces")}, {3, translate("core", "centimètres")}});
        case 0x9209:
            return code({{0, translate("core", "Sans flash")}, {1, translate("core", "Déclenché")}, {5, translate("core", "Déclenché, retour non détecté")},
                         {7, translate("core", "Déclenché, retour détecté")}, {9, translate("core", "Activé, déclenché")}, {16, translate("core", "Désactivé, non déclenché")},
                         {24, translate("core", "Automatique, non déclenché")}, {25, translate("core", "Automatique, déclenché")}, {32, translate("core", "Appareil sans flash")}});
        default: return shortNumber(*v, 0);
        }
    };
    const auto extra = [&](std::string t, Names names) { return t.empty() ? stored(names) : t; };
    const auto unit = [](const std::optional<double>& v, int decimals, const char* before, const char* after) {
        return v ? before + shortNumber(*v, decimals) + after : std::string();
    };
    // « 1/250 s » sous le dixième de seconde ou quand l'inverse est presque entier ; sinon trois chiffres significatifs
    std::string exposure;
    if (const auto t = num(0x829A, {"exif:ExposureTime"})) {
        const double r = 1 / *t, n = std::round(r);
        if (std::isfinite(n) && n >= 1 && n <= 1e9 && (*t < 0.1 || (*t < 1 && n > 1 && std::abs(r - n) <= r * 0.01))) exposure = "1/" + shortNumber(n, 0) + " s";
        else exposure = shortNumber(*t, static_cast<int>(std::clamp(2 - std::floor(std::log10(*t)), 0., 320.))) + " s";
    }
    std::string date = text(0x9003, {"exif:DateTimeOriginal"});
    if (date.size() >= 10 && digits(date.substr(0, 4)) && digits(date.substr(5, 2)) && digits(date.substr(8, 2)) && (date[4] == ':' || date[4] == '-') && (date[7] == ':' || date[7] == '-')) {
        date[4] = date[7] = '-';
        const bool clock = date.size() >= 19 && digits(date.substr(11, 2)) && digits(date.substr(14, 2)) && digits(date.substr(17, 2)) &&
                           (date[10] == ' ' || date[10] == 'T') && date[13] == ':' && date[16] == ':';
        date = date.substr(0, 10) + (clock ? " " + date.substr(11, 8) : "");
    }
    const std::string width = extra(spelled(0xA002, false, true).empty() ? spelled(0x0100, true, false) : spelled(0xA002, false, true), {"exif:PixelXDimension", "tiff:ImageWidth"});
    const std::string height = extra(spelled(0xA003, false, true).empty() ? spelled(0x0101, true, false) : spelled(0xA003, false, true), {"exif:PixelYDimension", "tiff:ImageLength"});
    const std::string x = extra(spelled(0x011A, true, false), {"tiff:XResolution"}), y = extra(spelled(0x011B, true, false), {"tiff:YResolution"});
    const std::string per = extra(spelled(0x0128, true, false), {"tiff:ResolutionUnit"});
    std::string resolution = x.empty() ? y : y.empty() ? x : x + " x " + y;
    if (!resolution.empty() && !per.empty()) resolution += " / " + per;
    CameraRows out{text(0x010F, {"tiff:Make"}), text(0x0110, {"tiff:Model"}), extra(spelled(0xA430, false, true), {"exifEX:CameraOwnerName", "aux:OwnerName"}),
                   text(0xA434, {"exifEX:LensModel", "aux:Lens"}), unit(num(0x920A, {"exif:FocalLength"}), 1, "", " mm"), exposure,
                   width.empty() || height.empty() ? std::string() : width + " x " + height, extra(spelled(0x0112, true, false), {"tiff:Orientation"}), resolution,
                   extra(spelled(0x9209, false, true), {"exif:Flash", "exif:Fired"}), date, unit(num(0x829D, {"exif:FNumber"}), 1, "f/", ""),
                   unit(num(0x8827, {"exif:ISOSpeedRatings", "exifEX:PhotographicSensitivity"}), 0, "ISO ", ""), unit(num(0xA405, {"exif:FocalLengthIn35mmFilm"}), 1, "", " mm")};
    for (std::string& row : out) row = clean(row);
    return out;
}

namespace
{
constexpr uint8_t kXmpBox[] = {0xBE, 0x7A, 0xCF, 0xCB, 0x97, 0xA9, 0x42, 0xE8, 0x9C, 0x71, 0x99, 0x94, 0x91, 0xE3, 0xAF, 0xAC};

// Le paquet XMP des RAW que rawExif lit : la balise 700 d'un RW2 ou d'un ORF, sinon le JPEG que l'appareil y a mis ; le JPEG d'un
// RAF ; une boîte uuid d'un CR3
std::string rawXmp(std::span<const uint8_t> f)
{
    std::string out;
    const auto text = [&](size_t at, size_t n) { return std::string(reinterpret_cast<const char*>(f.data()) + at, n); };
    const auto fromJpeg = [&](size_t at, size_t n) {
        if (n > 3 && std::memcmp(&f[at], "\xFF\xD8\xFF", 3) == 0) out = metadataBlocks(f.subspan(at, n)).xmp;
    };
    if (f[0] == 'I' || f[0] == 'M') {
        const Source t(f, out);
        size_t jpeg = 0, size = 0;
        t.each(t.first(), [&](uint16_t tag, const Source::Entry& e) {
            if (Source::width(e.type) != 1) return;
            if (tag == 700 && e.count <= 16u << 20) out = text(e.at, e.count);
            if (tag == 0x2E) jpeg = e.at, size = e.count;
        });
        if (out.empty() && size) fromJpeg(jpeg, size);
    } else if (std::memcmp(f.data(), "FUJI", 4) == 0) {
        const size_t at = be32(&f[84]), n = be32(&f[88]);
        if (at < f.size() && n <= f.size() - at) fromJpeg(at, n);
    } else
        for (size_t at = 0; at + 8 <= f.size();) {
            const size_t len = be32(&f[at]);
            if (len < 8 || len > f.size() - at) break; // les données de l'image, sur 64 bits, viennent en dernier
            if (len > 24 && std::memcmp(&f[at + 4], "uuid", 4) == 0 && std::memcmp(&f[at + 8], kXmpBox, 16) == 0) return text(at + 24, len - 24);
            at += len;
        }
    return out;
}
} // namespace

MetadataBlocks metadataBlocks(std::span<const uint8_t> f)
{
    MetadataBlocks out;
    const uint8_t* p = f.data();
    const auto text = [&](size_t at, size_t n) { return std::string(reinterpret_cast<const char*>(p + at), n); };
    const auto exif = [&](size_t at, size_t n) {
        if (out.exif.empty()) out.exif = f.subspan(at, n);
    };
    if (f.size() < 12) return out;
    if (out.unpacked = rawExif(f); !out.unpacked.empty()) {
        out.exif = out.unpacked;
        out.xmp = rawXmp(f);
        return out;
    }
    static constexpr uint8_t kJxl[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 0x87, 10}, kJp2[] = {0, 0, 0, 12, 'j', 'P', ' ', ' ', 13, 10, 0x87, 10};
    if (p[0] == 0xFF && p[1] == 0xD8) {
        static constexpr char kXmp[] = "http://ns.adobe.com/xap/1.0/"; // zéro final compris
        for (size_t at = 2; at + 4 <= f.size() && p[at] == 0xFF;) {
            const uint8_t marker = p[at + 1];
            if (marker == 0xFF) { // octet de remplissage
                ++at;
                continue;
            }
            if (marker == 0xDA || marker == 0xD9) break;
            if (marker == 1 || (marker >= 0xD0 && marker <= 0xD7)) { // marqueur sans contenu
                at += 2;
                continue;
            }
            const size_t len = static_cast<size_t>(p[at + 2] << 8 | p[at + 3]);
            if (len < 2 || at + 2 + len > f.size()) break;
            if (marker == 0xE1 && len >= 8 && std::memcmp(p + at + 4, "Exif\0\0", 6) == 0) exif(at + 10, len - 8);
            else if (marker == 0xE1 && len > sizeof kXmp + 2 && out.xmp.empty() && std::memcmp(p + at + 4, kXmp, sizeof kXmp) == 0)
                out.xmp = text(at + 4 + sizeof kXmp, len - 2 - sizeof kXmp);
            at += 2 + len;
        }
    } else if (std::memcmp(p, "\x89PNG\r\n\x1a\n", 8) == 0) {
        for (size_t at = 8; f.size() - at >= 12;) {
            const size_t len = be32(p + at);
            if (len > f.size() - at - 12) break;
            if (std::memcmp(p + at + 4, "eXIf", 4) == 0) exif(at + 8, len);
            at += len + 12;
        }
        out.xmp = pngText(f, "XML:com.adobe.xmp").value_or("");
    } else if (std::memcmp(p, "RIFF", 4) == 0 && std::memcmp(p + 8, "WEBP", 4) == 0) {
        for (size_t at = 12; at + 8 <= f.size();) {
            const size_t len = le32(p + at + 4);
            if (len > f.size() - at - 8) break;
            if (std::memcmp(p + at, "EXIF", 4) == 0) exif(at + 8, len);
            else if (std::memcmp(p + at, "XMP ", 4) == 0 && out.xmp.empty()) out.xmp = text(at + 8, len);
            const size_t next = at + 8 + len + (len & 1);
            if (next >= f.size()) break;
            at = next;
        }
    } else if (std::memcmp(p, kJxl, 12) == 0 || std::memcmp(p, kJp2, 12) == 0) { // boîtes ISO
        for (size_t at = 12; at + 8 <= f.size();) {
            size_t len = be32(p + at), head = 8;
            if (len == 1 && at + 16 <= f.size()) len = be32(p + at + 8) ? 0 : be32(p + at + 12), head = 16;
            if (len < head || len > f.size() - at) break; // dernière boîte, jusqu'à la fin, ou fichier coupé
            const uint8_t* body = p + at + head;
            const size_t n = len - head;
            // JPEG XL : quatre octets disent où commence le bloc TIFF ; JPEG 2000 : une boîte uuid
            if (std::memcmp(p + at + 4, "Exif", 4) == 0 && n > 4 && be32(body) < n - 4) exif(at + head + 4 + be32(body), n - 4 - be32(body));
            if (std::memcmp(p + at + 4, "uuid", 4) == 0 && n > 16 && std::memcmp(body, "JpgTiffExif->JP2", 16) == 0) exif(at + head + 16, n - 16);
            // Le paquet XMP : une boîte xml dans le JPEG XL, une autre boîte uuid dans le JPEG 2000
            if (out.xmp.empty() && n && p[4] == 'J' && std::memcmp(p + at + 4, "xml ", 4) == 0) out.xmp = text(at + head, n);
            if (out.xmp.empty() && n > 16 && std::memcmp(p + at + 4, "uuid", 4) == 0 && std::memcmp(body, kXmpBox, 16) == 0) out.xmp = text(at + head + 16, n - 16);
            // Une boîte compressée du JPEG XL : le type de son contenu, puis lui
            if (p[4] == 'J' && n > 4 && std::memcmp(p + at + 4, "brob", 4) == 0) {
                if (out.xmp.empty() && std::memcmp(body, "xml ", 4) == 0) {
                    const auto packed = jxlPackedBox(f, "xml ");
                    out.xmp.assign(packed.begin(), packed.end());
                } else if (out.exif.empty() && std::memcmp(body, "Exif", 4) == 0) {
                    out.unpacked = jxlPackedBox(f, "Exif");
                    const std::span<const uint8_t> box(out.unpacked);
                    if (box.size() > 4 && be32(box.data()) < box.size() - 4) out.exif = box.subspan(4 + be32(box.data()));
                }
            }
            at += len;
        }
    } else if (p[0] == p[1] && (p[0] == 'I' || p[0] == 'M')) { // TIFF et fichiers RAW qui en ont la forme
        exif(0, f.size());
        const Source t(f, out.xmp);
        if (t.u16(2) == 42 || t.wide)
            t.each(t.first(), [&](uint16_t tag, const Source::Entry& e) {
                if (tag == 700 && Source::width(e.type) == 1 && e.count <= 16u << 20) out.xmp = text(e.at, e.count);
            });
    }
    return out;
}

} // namespace img
