#include "codepage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <iconv.h>
#endif

namespace img {
namespace {

constexpr size_t kSample = 64 * 1024, kKnown = 256;
constexpr CodePage kPages[] = {CodePage::ShiftJis, CodePage::Gbk, CodePage::Big5, CodePage::EucKr, CodePage::Windows1252, CodePage::Windows1251, CodePage::MacRoman};

// Les octets 80 à FF ; un octet sans caractère garde son numéro
constexpr std::array<char16_t, 128> kWindows1252{
    0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
    0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178,
    0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf,
    0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf,
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf,
    0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};
constexpr std::array<char16_t, 128> kWindows1251{
    0x402, 0x403, 0x201a, 0x453, 0x201e, 0x2026, 0x2020, 0x2021, 0x20ac, 0x2030, 0x409, 0x2039, 0x40a, 0x40c, 0x40b, 0x40f,
    0x452, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x459, 0x203a, 0x45a, 0x45c, 0x45b, 0x45f,
    0xa0, 0x40e, 0x45e, 0x408, 0xa4, 0x490, 0xa6, 0xa7, 0x401, 0xa9, 0x404, 0xab, 0xac, 0xad, 0xae, 0x407,
    0xb0, 0xb1, 0x406, 0x456, 0x491, 0xb5, 0xb6, 0xb7, 0x451, 0x2116, 0x454, 0xbb, 0x458, 0x405, 0x455, 0x457,
    0x410, 0x411, 0x412, 0x413, 0x414, 0x415, 0x416, 0x417, 0x418, 0x419, 0x41a, 0x41b, 0x41c, 0x41d, 0x41e, 0x41f,
    0x420, 0x421, 0x422, 0x423, 0x424, 0x425, 0x426, 0x427, 0x428, 0x429, 0x42a, 0x42b, 0x42c, 0x42d, 0x42e, 0x42f,
    0x430, 0x431, 0x432, 0x433, 0x434, 0x435, 0x436, 0x437, 0x438, 0x439, 0x43a, 0x43b, 0x43c, 0x43d, 0x43e, 0x43f,
    0x440, 0x441, 0x442, 0x443, 0x444, 0x445, 0x446, 0x447, 0x448, 0x449, 0x44a, 0x44b, 0x44c, 0x44d, 0x44e, 0x44f};
constexpr std::array<char16_t, 128> kMacRoman{
    0xc4, 0xc5, 0xc7, 0xc9, 0xd1, 0xd6, 0xdc, 0xe1, 0xe0, 0xe2, 0xe4, 0xe3, 0xe5, 0xe7, 0xe9, 0xe8,
    0xea, 0xeb, 0xed, 0xec, 0xee, 0xef, 0xf1, 0xf3, 0xf2, 0xf4, 0xf6, 0xf5, 0xfa, 0xf9, 0xfb, 0xfc,
    0x2020, 0xb0, 0xa2, 0xa3, 0xa7, 0x2022, 0xb6, 0xdf, 0xae, 0xa9, 0x2122, 0xb4, 0xa8, 0x2260, 0xc6, 0xd8,
    0x221e, 0xb1, 0x2264, 0x2265, 0xa5, 0xb5, 0x2202, 0x2211, 0x220f, 0x3c0, 0x222b, 0xaa, 0xba, 0x3a9, 0xe6, 0xf8,
    0xbf, 0xa1, 0xac, 0x221a, 0x192, 0x2248, 0x2206, 0xab, 0xbb, 0x2026, 0xa0, 0xc0, 0xc3, 0xd5, 0x152, 0x153,
    0x2013, 0x2014, 0x201c, 0x201d, 0x2018, 0x2019, 0xf7, 0x25ca, 0xff, 0x178, 0x2044, 0x20ac, 0x2039, 0x203a, 0xfb01, 0xfb02,
    0x2021, 0xb7, 0x201a, 0x201e, 0x2030, 0xc2, 0xca, 0xc1, 0xcb, 0xc8, 0xcd, 0xce, 0xcf, 0xcc, 0xd3, 0xd4,
    0xf8ff, 0xd2, 0xda, 0xdb, 0xd9, 0x131, 0x2c6, 0x2dc, 0xaf, 0x2d8, 0x2d9, 0x2da, 0xb8, 0x2dd, 0x2db, 0x2c7};

bool wide(CodePage page) { return page < CodePage::Windows1252; }
const std::array<char16_t, 128>& table(CodePage page) { return page == CodePage::Windows1251 ? kWindows1251 : page == CodePage::MacRoman ? kMacRoman : kWindows1252; }

std::u32string narrow(std::string_view bytes, CodePage page)
{
    std::u32string out;
    for (const char c : bytes) out += static_cast<uint8_t>(c) < 0x80 ? char32_t(c) : char32_t(table(page)[static_cast<uint8_t>(c) - 0x80]);
    return out;
}

void put(std::string& out, char32_t c)
{
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += static_cast<char>(0xc0 | c >> 6), out += static_cast<char>(0x80 | (c & 0x3f));
    else out += static_cast<char>(0xe0 | c >> 12), out += static_cast<char>(0x80 | (c >> 6 & 0x3f)), out += static_cast<char>(0x80 | (c & 0x3f));
}

// Du texte UTF-8 déjà vérifié
std::u32string points(const std::string& s)
{
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<uint8_t>(s[i]);
        const int more = c < 0xc0 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        char32_t v = more ? c & (0x3f >> more) : c;
        for (int k = 1; k <= more && i + k < s.size(); ++k) v = v << 6 | (static_cast<uint8_t>(s[i + k]) & 0x3f);
        out += v;
        i += static_cast<size_t>(more) + 1;
    }
    return out;
}

bool within(char32_t c, char32_t low, char32_t high) { return c >= low && c <= high; }
bool asciiLetter(char32_t c) { return within(c, 'A', 'Z') || within(c, 'a', 'z'); }
bool digit(char32_t c) { return within(c, '0', '9'); }
bool cyrillic(char32_t c) { return within(c, 0x400, 0x481) || within(c, 0x48a, 0x4ff); }
bool letter(char32_t c)
{
    return asciiLetter(c) || c == 0xaa || c == 0xb5 || c == 0xba || (within(c, 0xc0, 0x24f) && c != 0xd7 && c != 0xf7) || within(c, 0x2c6, 0x2d1) ||
           (within(c, 0x386, 0x3ff) && c != 0x387 && c != 0x3f6) || c == 0x2126 || cyrillic(c) || within(c, 0xfb00, 0xfb06) || within(c, 0x3041, 0x3096) || within(c, 0x30a1, 0x30ff) ||
           within(c, 0x3400, 0x9fff) || within(c, 0xac00, 0xd7a3);
}
// Seulement les lettres accentuées de l'Europe occidentale, celles que le texte du fichier partage avec ces pages
char32_t lower(char32_t c)
{
    if (within(c, 0xc0, 0xde) && c != 0xd7) return c + 32;
    if (c == 0x178) return 0xff;
    if (c == 0x152 || c == 0x160 || c == 0x17d) return c + 1;
    return c;
}
constexpr std::u32string_view kRare1252 = U"\u0160\u0161\u017d\u017e\u0178\u0192\u02c6"; // Š š Ž ž Ÿ ƒ ˆ : des minuscules accentuées du Mac
constexpr std::u32string_view kTypographic = U"\u2018\u2019\u201a\u201c\u201d\u201e\u2013\u2014\u2026\u2022";
constexpr std::u32string_view kSymbols = U"\u00a2\u00a3\u00a9\u00ab\u00b0\u00b1\u00b2\u00b3\u00b6\u00b7"; // sans lettre du Mac sur leur octet
bool among(std::u32string_view set, char32_t c) { return set.find(c) != set.npos; }

// Un nom lu dans une page à un octet, avec ce que demandent les règles de place, trouvé en un passage
struct Name {
    std::u32string text;
    std::vector<size_t> letters;                   // combien de lettres se suivent à partir de là
    std::vector<std::pair<size_t, size_t>> run;    // la suite de lettres cyrilliques autour
    size_t bang = std::u32string::npos;            // le dernier « ! »
    explicit Name(std::u32string t) : text(std::move(t)), letters(text.size() + 1), run(text.size()), bang(text.rfind(U'!'))
    {
        for (size_t i = text.size(); i-- > 0;) letters[i] = letter(text[i]) ? letters[i + 1] + 1 : 0;
        for (size_t i = 0; i < text.size();) {
            size_t end = i;
            while (end < text.size() && cyrillic(text[end])) ++end;
            if (end == i) run[i] = {i, i + 1}, ++i;
            else
                for (const size_t from = i; i < end; ++i) run[i] = {from, end};
        }
    }
    bool afterAscii(size_t i) const { return i && (asciiLetter(text[i - 1]) || digit(text[i - 1])); }
    // « ¡ » ouvre une exclamation espagnole ; sur le même octet, le Mac a le signe degré
    bool exclaims(size_t i) const { return !afterAscii(i) && letters[i + 1] >= 2 && bang != text.npos && bang > i; }
    bool cyrillicWord(size_t i) const
    {
        const auto [from, to] = run[i];
        return to - from >= 2 && !afterAscii(from) && !(to < text.size() && asciiLetter(text[to]));
    }
    bool aloneAfterDigit(size_t i) const { return run[i].second - run[i].first == 1 && i && digit(text[i - 1]); }
};

// Les octets hors ASCII : ceux qui se lisent en texte courant, puis tous
struct Share {
    uint64_t common = 0, high = 0;
    Share& operator+=(Share o)
    {
        common += o.common, high += o.high;
        return *this;
    }
    // Des parts comparées sans division
    int against(Share o) const
    {
        const uint64_t a = common * (o.high ? o.high : 1), b = o.common * (high ? high : 1);
        return a > b ? 1 : a < b ? -1 : 0;
    }
};

bool commonPair(CodePage page, uint8_t lead, uint8_t trail)
{
    const int both = lead << 8 | trail;
    switch (page) {
    case CodePage::Gbk: return trail >= 0xa1 && trail <= 0xfe && ((lead >= 0xb0 && lead <= 0xf7) || lead == 0xa1 || lead == 0xa3);
    case CodePage::Big5: return (lead >= 0xa4 && lead <= 0xc6) || lead == 0xa1;
    case CodePage::ShiftJis: return (both >= 0x829f && both <= 0x8396) || (both >= 0x889f && both <= 0x9872) || (both >= 0x8140 && both <= 0x81fc);
    case CodePage::EucKr: return trail >= 0xa1 && ((lead >= 0xb0 && lead <= 0xc8) || lead == 0xa1);
    default: return false;
    }
}

Share score(std::string_view bytes, CodePage page, const std::set<char32_t>& written)
{
    Share out;
    if (!wide(page)) {
        const Name name(narrow(bytes, page));
        const bool russian = std::ranges::count_if(name.text, cyrillic) >= std::ranges::count_if(name.text, asciiLetter);
        for (size_t i = 0; i < name.text.size(); ++i) {
            const char32_t c = name.text[i];
            if (c < 0x80) continue;
            bool counts;
            if (page == CodePage::Windows1252 && among(kRare1252, c)) {
                // Au début d'un mot seulement, et si le texte du fichier n'écrit pas la lettre que le Mac a sur cet octet
                const char32_t mac = kMacRoman[static_cast<uint8_t>(bytes[i]) - 0x80];
                counts = !name.afterAscii(i) && name.letters[i + 1] >= 1 && (written.contains(lower(c)) || !(letter(mac) && written.contains(lower(mac))));
            } else if (page == CodePage::Windows1251 && cyrillic(c)) counts = (russian && !name.aloneAfterDigit(i)) || name.cyrillicWord(i);
            else counts = letter(c) || among(kTypographic, c) || c == 0xb0 || (c == 0xa1 && name.exclaims(i));
            out.common += counts;
            ++out.high;
        }
        return out;
    }
    for (size_t i = 0; i < bytes.size();) {
        const auto lead = static_cast<uint8_t>(bytes[i]);
        if (lead < 0x80) {
            ++i;
            continue;
        }
        if (lead == 0x80 || (page == CodePage::ShiftJis ? (lead >= 0xa0 && lead <= 0xdf) || lead >= 0xfd : lead == 0xff)) { // un octet seul
            ++out.high, ++i;
            continue;
        }
        if (i + 1 >= bytes.size()) break; // coupé là par l'échantillon
        const auto trail = static_cast<uint8_t>(bytes[i + 1]);
        const size_t n = std::min<size_t>(page == CodePage::Gbk && digit(trail) ? 4 : 2, bytes.size() - i);
        out.high += n;
        if (n == 2 && commonPair(page, lead, trail)) out.common += 2;
        i += n;
    }
    return out;
}

// Les pages que désigne l'écriture du texte Unicode du fichier, la plus probable d'abord
std::vector<CodePage> hinted(const std::u32string& hint)
{
    const auto has = [&](char32_t low, char32_t high) { return std::ranges::any_of(hint, [&](char32_t c) { return within(c, low, high) && letter(c); }); };
    if (has(0x3040, 0x30ff)) return {CodePage::ShiftJis};
    if (has(0xac00, 0xd7a3)) return {CodePage::EucKr};
    if (has(0x400, 0x4ff)) return {CodePage::Windows1251};
    if (has(0x4e00, 0x9fff)) return {CodePage::Gbk, CodePage::Big5, CodePage::ShiftJis};
    if (has(0xc0, 0x24f)) return {CodePage::Windows1252, CodePage::MacRoman};
    return {};
}

} // namespace

std::optional<std::string> decodePage(std::string_view bytes, CodePage page)
{
    std::string out;
    if (!wide(page)) {
        for (const char32_t c : narrow(bytes, page)) put(out, c);
        return out;
    }
    if (bytes.empty()) return out;
    const size_t at = static_cast<size_t>(page);
#if defined(_WIN32)
    constexpr UINT kIds[] = {932, 54936, 950, 949};
    const int n = MultiByteToWideChar(kIds[at], MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (n <= 0) return std::nullopt;
    std::wstring text(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(kIds[at], MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), text.data(), n);
    out.resize(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), n, nullptr, 0, nullptr, nullptr)));
    WideCharToMultiByte(CP_UTF8, 0, text.data(), n, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
#elif defined(__linux__)
    constexpr const char* kIds[] = {"CP932", "GB18030", "BIG5-HKSCS", "UHC"};
    const iconv_t cd = iconv_open("UTF-8", kIds[at]);
    if (cd == reinterpret_cast<iconv_t>(-1)) return std::nullopt;
    out.resize(bytes.size() * 4 + 16);
    char *from = const_cast<char*>(bytes.data()), *to = out.data();
    size_t left = bytes.size(), room = out.size();
    const bool ok = iconv(cd, &from, &left, &to, &room) != static_cast<size_t>(-1) && iconv(cd, nullptr, nullptr, &to, &room) != static_cast<size_t>(-1) && left == 0;
    iconv_close(cd);
    if (!ok) return std::nullopt;
    out.resize(out.size() - room);
    return out;
#else
    (void)at;
    return std::nullopt;
#endif
}

std::optional<CodePage> guessPage(const std::vector<std::pair<std::string, std::string>>& known, const std::vector<std::string>& names, const std::string& hint)
{
    // Un nom gardé aussi en Unicode : la page qui rend le plus de ces textes
    std::optional<CodePage> best;
    long most = 0;
    for (const CodePage page : kPages) {
        const auto end = known.begin() + static_cast<std::ptrdiff_t>(std::min(known.size(), kKnown));
        const long n = std::count_if(known.begin(), end, [&](const auto& k) { return decodePage(k.first, page) == k.second; });
        if (n > most) most = n, best = page;
    }
    if (best) return best;

    std::vector<std::string_view> sample;
    size_t total = 0;
    for (const std::string& name : names) {
        if ((total += name.size()) > kSample) break;
        sample.push_back(name);
    }
    if (names.empty()) return std::nullopt;
    if (sample.empty()) return CodePage::Windows1252; // un seul nom, démesuré
    const std::u32string text = points(hint);
    std::set<char32_t> written;
    for (const char32_t c : text)
        if (c >= 0x80 && letter(c)) written.insert(lower(c));
    std::vector<CodePage> tied;
    Share top;
    for (const CodePage page : kPages) {
        if (wide(page) && !std::ranges::all_of(sample, [&](std::string_view s) { return decodePage(s, page).has_value(); })) continue;
        Share s;
        for (const std::string_view name : sample) s += score(name, page, written);
        const int order = tied.empty() ? 1 : s.against(top);
        if (order > 0) tied = {page}, top = s;
        else if (order == 0) tied.push_back(page);
    }
    const std::vector<CodePage> wanted = hinted(text);
    const auto in = [](const std::vector<CodePage>& v, CodePage p) { return std::ranges::find(v, p) != v.end(); };
    CodePage page = tied.front();
    if (tied.size() > 1) {
        const auto at = std::ranges::find_if(wanted, [&](CodePage p) { return in(tied, p); });
        if (at != wanted.end()) page = *at;
        else if (in(tied, CodePage::Windows1252)) page = CodePage::Windows1252;
    }
    if (page != CodePage::MacRoman) return page;
    // Le Mac doit aussi l'emporter quand les symboles latins sans lettre du Mac sur leur octet comptent (« Größe » »)
    const auto latin = [&](CodePage p) {
        Share s;
        for (const std::string_view bytes : sample) {
            const Name name(narrow(bytes, p));
            for (size_t i = 0; i < name.text.size(); ++i) {
                const char32_t c = name.text[i];
                if (c < 0x80) continue;
                ++s.high;
                s.common += (letter(c) && !among(kRare1252, c) && c != 0x152 && c != 0x153) || among(kTypographic, c) || among(kSymbols, c) || (c == 0xa1 && name.exclaims(i));
            }
        }
        return s;
    };
    return latin(CodePage::Windows1252).against(latin(CodePage::MacRoman)) < 0 ? CodePage::MacRoman : CodePage::Windows1252;
}

bool readsAsCommon(std::string_view bytes, CodePage page)
{
    if (!wide(page)) return false;
    const Share s = score(bytes, page, {});
    return s.high > 0 && s.common == s.high && decodePage(bytes, page).has_value();
}

} // namespace img
