// Transcription de craft-proof (hyphen.rs, patterns.rs, dict.rs, bg.rs, ru/hyphen.rs, tr/hyphen.rs, indic.rs) et de
// PhotoCraft crates/text/src/layout/hyphen.rs. Le français, que PhotoCraft ne coupe pas, suit les motifs TeX de hyph-utf8.
#include "ui/hyphenation.h"

#include <QFile>
#include <QStringList>
#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <zlib.h>

namespace hyphenation {
namespace {

using Word = std::u32string;
using Points = std::vector<int>;

constexpr size_t kMaxRunBytes = 4096; // au-delà, la suite de lettres n'est pas coupée

enum class Lang { None, En, De, Fr, It, Pl, Pt, Ru, Bg, Tr, Devanagari, Bengali, Gurmukhi, Gujarati, Odia, Tamil, Telugu, Kannada, Malayalam };

bool indic(Lang l) { return l >= Lang::Devanagari; }

Lang langOf(const std::string& tag)
{
    const QString t = QString::fromStdString(tag).trimmed().toLower();
    if (t.isEmpty()) return Lang::En;
    QString primary = t;
    for (qsizetype i = 0; i < t.size(); ++i)
        if (QStringLiteral("-_.@").contains(t[i])) {
            primary = t.left(i);
            break;
        }
    // Une écriture nommée qui n'est pas celle des règles : le pendjabi en arabe, le hindi en caractères latins…
    QString script;
    for (const QString& part : QString(t).replace(u'_', u'-').split(u'-').mid(1))
        if (part.size() == 4 && part[0].isLetter()) script = part;
    static const std::map<QString, std::pair<Lang, QString>> names = [] {
        std::map<QString, std::pair<Lang, QString>> m;
        const auto add = [&m](const char* tags, Lang l, const char* own = "") {
            for (const QString& s : QString::fromLatin1(tags).split(u' ')) m[s] = {l, QString::fromLatin1(own)};
        };
        add("en eng", Lang::En);
        add("de deu ger", Lang::De);
        add("fr fra fre", Lang::Fr);
        add("it ita", Lang::It);
        add("pl pol", Lang::Pl);
        add("pt por", Lang::Pt);
        add("ru rus", Lang::Ru);
        add("bg bul", Lang::Bg);
        add("tr tur", Lang::Tr);
        add("hi hin", Lang::Devanagari);
        add("mr mar ne npi sa san mai bho kok gom ks kas", Lang::Devanagari, "deva");
        add("bn ben as asm", Lang::Bengali);
        add("pa pan", Lang::Gurmukhi, "guru");
        add("gu guj", Lang::Gujarati);
        add("or ori ory", Lang::Odia);
        add("ta tam", Lang::Tamil);
        add("te tel", Lang::Telugu);
        add("kn kan", Lang::Kannada);
        add("ml mal", Lang::Malayalam);
        return m;
    }();
    const auto it = names.find(primary);
    if (it == names.end()) return Lang::None;
    const auto& [lang, own] = it->second;
    return !own.isEmpty() && !script.isEmpty() && script != own ? Lang::None : lang;
}

bool combining(char32_t c)
{
    const auto k = QChar::category(c);
    return k == QChar::Mark_NonSpacing || k == QChar::Mark_SpacingCombining || k == QChar::Mark_Enclosing;
}
bool joiner(char32_t c) { return c == 0x200C || c == 0x200D; }
bool apostrophe(char32_t c) { return c == U'\'' || c == 0x2019 || c == 0x02BC; }
// La propriété Alphabetic : les lettres, et les signes voyelles des écritures indiennes ; ni le virama, ni le nukta
bool alphabetic(char32_t c)
{
    if (QChar::isLetter(c) || QChar::category(c) == QChar::Number_Letter) return true;
    return c >= 0x0900 && c < 0x0D80 && combining(c) && (c & 0x7F) != 0x3C && (c & 0x7F) != 0x4D;
}
bool wordChar(char32_t c, Lang l) { return QChar::isLetter(c) || alphabetic(c) || apostrophe(c) || combining(c) || (indic(l) && joiner(c)); }

// ---------- motifs de Liang ----------

class Patterns {
public:
    explicit Patterns(const char* name)
    {
        QFile f(QStringLiteral(":/hyphenation/") + QLatin1String(name));
        if (!f.open(QIODevice::ReadOnly)) return;
        enum class Block { Patterns, Exceptions, Skip } block = Block::Patterns;
        for (const QString& raw : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const QString line = raw.trimmed();
            if (line.startsWith(u'#')) continue;
            for (QString tok : line.section(u'%', 0, 0).simplified().split(u' ', Qt::SkipEmptyParts)) {
                if (tok.startsWith(u'\\')) {
                    const QString command = tok.mid(1), what = command.section(u'{', 0, 0);
                    block = what == QLatin1String("hyphenation") ? Block::Exceptions
                            : what == QLatin1String("patterns") || !command.contains(u'{') ? Block::Patterns
                                                                                           : Block::Skip;
                    tok = command.section(u'{', 1);
                }
                const bool closes = tok.endsWith(u'}');
                while (tok.endsWith(u'}')) tok.chop(1);
                if (!tok.isEmpty() && block != Block::Skip) {
                    if (block == Block::Exceptions || tok.contains(u'-')) except(tok);
                    else insert(tok);
                }
                if (closes) block = Block::Patterns;
            }
        }
    }
    bool empty() const { return map_.empty(); }
    const Points* exception(const Word& w) const
    {
        const auto it = exceptions_.find(w);
        return it == exceptions_.end() ? nullptr : &it->second;
    }
    // Rien : une lettre que les motifs ne connaissent pas
    std::optional<Points> points(const Word& w) const
    {
        for (const char32_t c : w)
            if (!alphabet_.count(c)) return std::nullopt;
        const Word padded = U'.' + w + U'.';
        std::vector<uint8_t> values(padded.size() + 1);
        for (size_t s = 0; s < padded.size(); ++s)
            for (size_t n = 1; n <= std::min(longest_, padded.size() - s); ++n)
                if (const auto it = map_.find(padded.substr(s, n)); it != map_.end())
                    for (size_t j = 0; j < it->second.size(); ++j) values[s + j] = std::max(values[s + j], it->second[j]);
        Points out;
        for (size_t i = 1; i < w.size(); ++i)
            if (values[i + 1] % 2) out.push_back(int(i));
        return out;
    }

private:
    void insert(const QString& pattern)
    {
        Word letters;
        std::vector<uint8_t> values{0};
        for (const char32_t c : pattern.toStdU32String()) {
            if (c >= U'0' && c <= U'9') {
                values.back() = uint8_t(c - U'0');
            } else {
                letters.push_back(c);
                values.push_back(0);
            }
        }
        if (letters.empty() || letters.size() > 64) return;
        alphabet_.insert(letters.begin(), letters.end());
        longest_ = std::max(longest_, letters.size());
        map_[letters] = std::move(values);
    }
    void except(const QString& word)
    {
        Word plain;
        Points at;
        for (const char32_t c : word.toLower().toStdU32String()) {
            if (c != U'-') plain.push_back(c);
            else if (!plain.empty() && (at.empty() || at.back() != int(plain.size()))) at.push_back(int(plain.size()));
        }
        std::erase_if(at, [&](int i) { return i >= int(plain.size()); });
        if (!plain.empty()) exceptions_[plain] = std::move(at);
    }
    std::unordered_map<Word, std::vector<uint8_t>> map_;
    std::unordered_map<Word, Points> exceptions_;
    std::set<char32_t> alphabet_;
    size_t longest_ = 0;
};

// ---------- dictionnaire anglais ----------

// Les mots coupés de Moby Hyphenator II : « DCHYPH1\n », puis par ligne la longueur reprise de la précédente et la suite
class Dictionary {
public:
    Dictionary()
    {
        QFile f(QStringLiteral(":/hyphenation/en.dic"));
        if (!f.open(QIODevice::ReadOnly)) return;
        QByteArray packed = f.readAll();
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return;
        z.next_in = reinterpret_cast<Bytef*>(packed.data());
        z.avail_in = static_cast<uInt>(packed.size());
        std::string raw;
        std::vector<char> chunk(1 << 16);
        int state = Z_OK;
        while (state == Z_OK && raw.size() < (size_t{16} << 20)) {
            z.next_out = reinterpret_cast<Bytef*>(chunk.data());
            z.avail_out = static_cast<uInt>(chunk.size());
            state = inflate(&z, Z_NO_FLUSH);
            raw.append(chunk.data(), chunk.size() - z.avail_out);
        }
        inflateEnd(&z);
        if (state != Z_STREAM_END || !raw.starts_with("DCHYPH1\n")) return;
        std::string line;
        for (size_t i = 8; i < raw.size();) {
            const size_t kept = static_cast<unsigned char>(raw[i]), end = raw.find('\n', i + 1);
            if (end == std::string::npos || kept > line.size()) return;
            line.resize(kept);
            line.append(raw, i + 1, end - i - 1);
            i = end + 1;
            Entry e{static_cast<uint32_t>(words_.size()), 0, 0};
            int n = 0;
            for (const char c : line) {
                if (c != '-') {
                    words_.push_back(c);
                    ++n;
                } else if (n > 0 && n < 64) {
                    e.mask |= uint64_t{1} << n;
                }
            }
            e.length = static_cast<uint32_t>(words_.size()) - e.start;
            entries_.push_back(e);
        }
        entries_.shrink_to_fit();
        words_.shrink_to_fit();
    }
    bool empty() const { return entries_.empty(); }
    std::optional<uint64_t> find(std::string_view word) const
    {
        const auto text = [this](const Entry& e) { return std::string_view(words_).substr(e.start, e.length); };
        const auto it = std::lower_bound(entries_.begin(), entries_.end(), word, [&](const Entry& e, std::string_view w) { return text(e) < w; });
        return it != entries_.end() && text(*it) == word ? std::optional(it->mask) : std::nullopt;
    }

private:
    struct Entry {
        uint32_t start, length;
        uint64_t mask;
    };
    std::string words_;
    std::vector<Entry> entries_;
};

// ---------- règle de secours ----------

bool vowel(char32_t c)
{
    static const Word consonants = U"łńśćźżçčďđğģķļľĺňñņřŕšşșťţțžßŋðþ";
    if (c < 128) return Word(U"aeiouy").find(c) != Word::npos;
    return alphabetic(c) && consonants.find(c) == Word::npos;
}

bool onsetPair(char32_t a, char32_t b)
{
    const auto in = [](char32_t c, const char32_t* set) { return Word(set).find(c) != Word::npos; };
    return (b == U'h' && in(a, U"cstpwg")) || (b == U'r' && in(a, U"bcdfgkpt")) || (b == U'l' && in(a, U"bcfgkps")) || (a == U'q' && b == U'u') || (a == U's' && in(b, U"tpck"));
}

// Syllabes : V-CV, VC-CV, en gardant les groupes d'attaque
Points syllables(const Word& c)
{
    const int n = int(c.size());
    if (n < 4 || !std::all_of(c.begin(), c.end(), alphabetic)) return {};
    // La suite doit garder une voyelle sonore : un e, ed ou es final ne compte pas
    const auto end = [&](int i) { return n - i >= 2 && (c.ends_with(U"ed") || c.ends_with(U"es")) ? n - 2 : c.ends_with(U"e") ? n - 1 : n; };
    const auto bytes = [](char32_t x) { return x < 0x80 ? 1 : x < 0x800 ? 2 : x < 0x10000 ? 3 : 4; };
    Points out;
    bool before = false;
    for (int i = 1; i < n; ++i) {
        const auto v = [&](int k) { return k < n && vowel(c[size_t(k)]); };
        const auto at = [&](int k) { return c[size_t(k)]; };
        before = before || v(i - 1);
        bool ok = false;
        if (v(i - 1) && !v(i)) ok = v(i + 1) || (i + 2 < n && onsetPair(at(i), at(i + 1)) && v(i + 2));
        else if (!v(i - 1) && !v(i)) ok = i >= 2 && v(i - 2) && (at(i - 1) == at(i) || (v(i + 1) && !onsetPair(at(i - 1), at(i))));
        if (!ok || !before) continue;
        const int e = end(i);
        int size = 0;
        bool sounded = false;
        for (int k = i; k < e; ++k) {
            size += bytes(at(k));
            sounded = sounded || v(k);
        }
        if (sounded && size > 1) out.push_back(i);
    }
    return out;
}

// Polonais : une coupe entre deux noyaux ; les digrammes et le i qui mouille restent avec leur consonne
Points polishSyllables(const Word& c)
{
    const int n = int(c.size());
    if (n < 4 || !std::all_of(c.begin(), c.end(), alphabetic)) return {};
    const auto v = [&](int k) { return k >= 0 && k < n && vowel(c[size_t(k)]); };
    const auto at = [&](int k) { return k >= 0 && k < n ? c[size_t(k)] : U'\0'; };
    std::vector<int> nuclei;
    for (int i = 0; i < n; ++i)
        if (v(i) && !(at(i) == U'i' && i > 0 && !v(i - 1) && v(i + 1))) nuclei.push_back(i);
    const auto digraph = [](char32_t a, char32_t b) {
        return (a == U'c' && (b == U'h' || b == U'z')) || (a == U'd' && (b == U'z' || b == U'ź' || b == U'ż')) || ((a == U'r' || a == U's') && b == U'z');
    };
    Points out;
    for (size_t k = 1; k < nuclei.size(); ++k) {
        const int start = nuclei[k - 1] + 1, end = nuclei[k];
        if (start >= end) continue;
        std::vector<int> units;
        for (int i = start; i < end;) {
            units.push_back(i);
            i += i + 1 < end && digraph(at(i), at(i + 1)) ? 2 : 1;
            if (i < end && at(i) == U'i') ++i;
        }
        const bool sonorant = Word(U"lłmnńrj").find(at(start)) != Word::npos, single = units.size() >= 2 && units[1] == start + 1;
        out.push_back(single && (sonorant || at(start) == at(start + 1)) ? start + 1 : start);
    }
    return out;
}

// ---------- règles du bulgare, du russe et du turc ----------

bool isBulgarian(char32_t c) { return (c >= U'а' && c <= U'я') || c == U'ѝ'; }

Points bulgarian(const Word& w)
{
    const auto in = [](char32_t c, const char32_t* set) { return Word(set).find(c) != Word::npos; };
    std::vector<size_t> vowels;
    for (size_t i = 0; i < w.size(); ++i)
        if (in(w[i], U"аеиоуъюяѝ")) vowels.push_back(i);
    Points out;
    for (size_t k = 1; k < vowels.size(); ++k) {
        const size_t v1 = vowels[k - 1], v2 = vowels[k];
        size_t at = v2 - v1 - 1 <= 1 ? v1 + 1 : v1 + 2;
        if (v2 - v1 > 2 && in(w[v2 - 1], U"рл") && in(w[v2 - 2], U"бвгдзкпстфх")) at = v2 - 2;
        if (at > v1 + 1 && w[at - 1] == U'д' && in(w[at], U"жз")) --at; // дж, дз : un seul son
        if (at < v2 && w[at] == U'ь' && at > v1 + 1) --at; // ь garde sa consonne
        if (at > v1 && at <= v2 && w[at - 1] != U'ь') out.push_back(int(at));
    }
    return out;
}

bool isCyrillic(char32_t c) { return c >= 0x0400 && c <= 0x052F; }

Points russian(const Word& w)
{
    const auto in = [](char32_t c, const char32_t* set) { return Word(set).find(c) != Word::npos; };
    const size_t n = w.size();
    if (n < 4 || !std::all_of(w.begin(), w.end(), alphabetic)) return {};
    const auto sticks = [&](size_t i) { return in(w[i], U"ьъй"); }; // jamais en début de ligne
    std::vector<size_t> vowels;
    for (size_t i = 0; i < n; ++i)
        if (in(w[i], U"аеёиоуыэюя")) vowels.push_back(i);
    Points out;
    for (size_t k = 1; k < vowels.size(); ++k) {
        const size_t start = vowels[k - 1] + 1, end = vowels[k];
        size_t cut = end;
        if (start != end && w[end - 1] != U'ъ') {
            std::vector<size_t> consonants;
            for (size_t i = start; i < end; ++i)
                if (!sticks(i)) consonants.push_back(i);
            if (!consonants.empty()) cut = consonants.size() == 1 ? consonants[0] : consonants[1];
        }
        while (cut < end && sticks(cut)) ++cut;
        if (cut >= 2 && n - cut >= 2 && (out.empty() || out.back() < int(cut))) out.push_back(int(cut));
    }
    return out;
}

Points turkish(const Word& w)
{
    if (!std::all_of(w.begin(), w.end(), alphabetic)) return {};
    std::vector<size_t> vowels;
    for (size_t i = 0; i < w.size(); ++i)
        if (Word(U"aeıioöuüâîû").find(w[i]) != Word::npos) vowels.push_back(i);
    Points out;
    for (size_t k = 1; k < vowels.size(); ++k) {
        const size_t v1 = vowels[k - 1], v2 = vowels[k], between = v2 - v1 - 1;
        out.push_back(int(between == 0 ? v1 + 1 : between == 2 ? v1 + 2 : v2 - 1));
    }
    return out;
}

// ---------- écritures indiennes : entre deux aksharas ----------

enum class Kind { None, Vowel, Consonant, Virama, Mark, Joiner, Reph };

Kind kindOf(Lang s, char32_t c)
{
    if (joiner(c)) return Kind::Joiner;
    const char32_t base = 0x0900 + 0x80 * (char32_t(s) - char32_t(Lang::Devanagari));
    if (c < base || c >= base + 0x80) return Kind::None;
    const int o = int(c - base);
    const auto in = [o](int a, int b) { return o >= a && o <= b; };
    switch (s) { // ce qui s'écarte de la disposition commune
    case Lang::Devanagari:
        if (o == 0x04 || in(0x72, 0x77)) return Kind::Vowel;
        if (in(0x58, 0x5F) || in(0x78, 0x7F)) return Kind::Consonant;
        if (in(0x4E, 0x4F) || in(0x51, 0x57)) return Kind::Mark;
        break;
    case Lang::Bengali:
        if (o == 0x4E || o == 0x57 || o == 0x7C || o == 0x7E) return Kind::Mark;
        if (in(0x5C, 0x5D) || o == 0x5F || in(0x70, 0x71)) return Kind::Consonant;
        break;
    case Lang::Gurmukhi:
        if (o == 0x51 || in(0x70, 0x71) || o == 0x75) return Kind::Mark;
        if (in(0x59, 0x5E)) return Kind::Consonant;
        if (in(0x72, 0x73)) return Kind::Vowel;
        break;
    case Lang::Gujarati:
        if (o == 0x79) return Kind::Consonant;
        if (in(0x7A, 0x7F)) return Kind::Mark;
        break;
    case Lang::Odia:
        if (in(0x55, 0x57)) return Kind::Mark;
        if (in(0x5C, 0x5D) || o == 0x5F || o == 0x71) return Kind::Consonant;
        break;
    case Lang::Tamil:
        if (o == 0x57) return Kind::Mark;
        break;
    case Lang::Telugu:
        if (o == 0x04 || in(0x55, 0x56) || o == 0x5D) return Kind::Mark;
        if (in(0x58, 0x5A)) return Kind::Consonant;
        break;
    case Lang::Kannada:
        if (in(0x55, 0x56) || o == 0x5D || o == 0x73) return Kind::Mark;
        if (o == 0x5E) return Kind::Consonant;
        if (in(0x71, 0x72)) return Kind::Reph;
        break;
    case Lang::Malayalam:
        if (o == 0x04 || in(0x54, 0x57) || in(0x7A, 0x7F)) return Kind::Mark;
        if (o == 0x3A) return Kind::Consonant;
        if (in(0x3B, 0x3C)) return Kind::Virama;
        if (o == 0x4E) return Kind::Reph;
        if (o == 0x5F) return Kind::Vowel;
        break;
    default: return Kind::None;
    }
    if (in(0x00, 0x03) || in(0x3A, 0x4C) || in(0x62, 0x63)) return Kind::Mark;
    if (in(0x05, 0x14) || in(0x60, 0x61)) return Kind::Vowel;
    if (in(0x15, 0x39)) return Kind::Consonant;
    return o == 0x4D ? Kind::Virama : Kind::None;
}

Points aksharas(Lang s, const Word& w)
{
    const int n = int(w.size());
    std::vector<Kind> kinds;
    for (const char32_t c : w) kinds.push_back(kindOf(s, c));
    const auto at = [&](int i) { return i >= 0 && i < n ? kinds[size_t(i)] : Kind::None; };
    const auto ch = [&](int i) { return i >= 0 && i < n ? w[size_t(i)] : U'\0'; };
    const bool malayalam = s == Lang::Malayalam;
    // NNNA écrit en deux lettres, avec un signe voyelle entre elles (ആൻേറാ)
    const auto nnna = [&](int i) { return malayalam && i >= 2 && ch(i) == 0x0D31 && ch(i - 1) >= 0x0D46 && ch(i - 1) <= 0x0D48 && ch(i - 2) == 0x0D7B; };
    if (malayalam)
        for (int k = 0; k < n; ++k) { // un chillu suivi d'un virama mène un groupe, comme sa consonne
            if (!((ch(k) >= 0x0D54 && ch(k) <= 0x0D56) || (ch(k) >= 0x0D7A && ch(k) <= 0x0D7F))) continue;
            int next = k + 1;
            while (next < n && at(next) == Kind::Joiner) ++next;
            if (at(next) == Kind::Virama || nnna(k + 2)) kinds[size_t(k)] = Kind::Consonant;
        }
    // Lettre morte écrite à l'ancienne : consonne, virama, liant
    const auto legacy = [&](int k) {
        const char32_t c = ch(k);
        const bool base = malayalam ? c == 0x0D23 || c == 0x0D28 || c == 0x0D30 || c == 0x0D32 || c == 0x0D33 : s == Lang::Bengali && c == 0x09A4;
        return base && at(k + 1) == Kind::Virama && ch(k + 2) == 0x200D;
    };
    const auto vowelVirama = [&](int v) { return malayalam && v > 0 && ch(v) == 0x0D4D && ch(v - 1) == 0x0D41; };
    const auto killer = [&](int v) { return malayalam && (ch(v) == 0x0D3B || ch(v) == 0x0D3C); };
    const auto live = [&](int i) { // l'akshara qui commence là a-t-il une voyelle ?
        for (int j = at(i) == Kind::Reph ? i + 1 : i;;) {
            if (at(j) != Kind::Consonant) return true;
            if (legacy(j)) return false;
            ++j;
            while (at(j) == Kind::Mark || at(j) == Kind::Joiner) ++j;
            if (at(j) != Kind::Virama || vowelVirama(j)) return true;
            if (killer(j)) return false;
            ++j;
            while (at(j) == Kind::Joiner) ++j;
            if (at(j) != Kind::Consonant) return false;
        }
    };
    const auto conjunct = [&](int k) { // KSSA et SHRII, les deux groupes du tamoul
        if (at(k + 1) != Kind::Virama) return false;
        return (ch(k) == 0x0B95 && ch(k + 2) == 0x0BB7) || ((ch(k) == 0x0BB8 || ch(k) == 0x0BB6) && ch(k + 2) == 0x0BB0 && ch(k + 3) == 0x0BC0);
    };
    const auto starts = [&](int i) {
        if (s == Lang::Tamil) {
            const bool closes = at(i + 1) == Kind::Virama && !(conjunct(i) && at(i + 3) != Kind::Virama);
            return at(i - 1) != Kind::Joiner && !closes && !(i >= 2 && conjunct(i - 2));
        }
        if (legacy(i) || nnna(i)) return false;
        const Kind before = at(i - 1);
        return ((i >= 3 && legacy(i - 3)) || vowelVirama(i - 1) || killer(i - 1) || (before != Kind::Virama && before != Kind::Joiner && before != Kind::Reph)) && live(i);
    };
    Points out;
    for (int i = 1; i < n; ++i)
        if ((at(i) == Kind::Vowel || at(i) == Kind::Consonant || at(i) == Kind::Reph) && starts(i)) out.push_back(i);
    return out;
}

// ---------- un mot ----------

Points byPatterns(const Patterns& p, const Word& core, bool polish = false)
{
    if (p.empty()) return {};
    if (const Points* e = p.exception(core)) return *e;
    if (auto at = p.points(core)) return *at;
    return polish ? polishSyllables(core) : syllables(core);
}

Points english(const Word& core)
{
    static const Dictionary words;
    static const Patterns patterns("en.pat");
    const std::string s = QString::fromStdU32String(core).toStdString();
    const auto fromMask = [](uint64_t mask, size_t length) {
        Points out;
        for (size_t i = 1; i < std::min<size_t>(length, 64); ++i)
            if (mask >> i & 1) out.push_back(int(i));
        return out;
    };
    if (const auto m = words.find(s)) return fromMask(*m, core.size());
    for (const std::string_view suffix : {"'s", "s", "es", "ed", "d"}) { // une flexion garde les coupes de son radical
        if (!s.ends_with(suffix)) continue;
        const std::string stem = s.substr(0, s.size() - suffix.size());
        const size_t length = core.size() - suffix.size();
        if (length < 2) continue;
        if (const auto m = words.find(stem)) return fromMask(*m, length);
    }
    return byPatterns(patterns, core);
}

Points coreBreaks(const Word& core, Lang lang)
{
    if (core.size() < 2) return {};
    if (indic(lang) && std::all_of(core.begin(), core.end(), [&](char32_t c) { return kindOf(lang, c) != Kind::None; })) return aksharas(lang, core);
    switch (lang) {
    case Lang::Pl: {
        static const Patterns p("pl.pat");
        return byPatterns(p, core, true);
    }
    case Lang::Pt: {
        static const Patterns p("pt.pat");
        return byPatterns(p, core);
    }
    case Lang::It: {
        static const Patterns p("it.pat");
        return byPatterns(p, core);
    }
    case Lang::De: {
        static const Patterns p("de.pat");
        return byPatterns(p, core);
    }
    case Lang::Fr: {
        static const Patterns p("fr.pat");
        return byPatterns(p, core);
    }
    case Lang::Bg:
        if (std::all_of(core.begin(), core.end(), isBulgarian)) return bulgarian(core);
        break;
    case Lang::Ru:
        if (std::all_of(core.begin(), core.end(), isCyrillic)) return russian(core);
        break;
    case Lang::Tr:
        if (std::all_of(core.begin(), core.end(), [](char32_t c) { return c == U'\'' || alphabetic(c); })) {
            Points out;
            for (size_t start = 0; start <= core.size();) { // un suffixe après une apostrophe se coupe à part
                const size_t end = std::min(core.find(U'\'', start), core.size());
                for (const int p : turkish(core.substr(start, end - start))) out.push_back(p + int(start));
                start = end + 1;
            }
            return out;
        }
        break;
    default: break;
    }
    return english(core); // un mot latin dans un texte russe, bulgare ou indien se coupe comme en anglais
}

// Les points d'une suite de lettres, en indices de ses caractères, avec les limites du paragraphe. capital : la première lettre du
// mot dont cette suite continue les lettres (une autre langue finit juste avant), majuscule ou non
Points runPoints(const Word& run, Lang lang, const Limits& limits, std::optional<bool> capital)
{
    size_t a = 0, b = run.size();
    while (a < b && apostrophe(run[a])) ++a;
    while (b > a && apostrophe(run[b - 1])) --b;
    if (std::count_if(run.begin() + std::ptrdiff_t(a), run.begin() + std::ptrdiff_t(b), alphabetic) <= limits.wordSize) return {};
    const auto first = std::find_if(run.begin() + std::ptrdiff_t(a), run.begin() + std::ptrdiff_t(b), alphabetic);
    if (!limits.capitalized && first != run.end() && QChar::isUpper(*first)) return {};
    // Le reste d'un mot à majuscule n'en a pas non plus
    const auto held = !limits.capitalized && capital == true ? std::find_if_not(run.begin(), run.end(), alphabetic) - run.begin() : 0;
    // Composé (NFC) pour les motifs, avec l'indice d'origine de chaque caractère
    Word core;
    std::vector<int> from;
    for (size_t i = a; i < b;) {
        size_t end = i + 1;
        while (end < b && combining(run[end])) ++end;
        const Word group = QString::fromStdU32String(run.substr(i, end - i)).normalized(QString::NormalizationForm_C).toStdU32String();
        for (size_t k = 0; k < group.size(); ++k) {
            core.push_back(apostrophe(group[k]) ? U'\'' : group[k] == U'İ' ? U'i' : QChar::toLower(group[k])); // Qt laisse İ tel quel
            from.push_back(group.size() == end - i ? int(i + k) : k == 0 ? int(i) : -1);
        }
        i = end;
    }
    Points out;
    for (const int p : coreBreaks(core, lang)) {
        if (p <= 0 || p >= int(core.size()) || core[size_t(p) - 1] == U'\'' || core[size_t(p)] == U'\'' || from[size_t(p)] < 0) continue;
        const int at = from[size_t(p)];
        const auto count = [&](size_t x, size_t y) { return std::count_if(run.begin() + std::ptrdiff_t(x), run.begin() + std::ptrdiff_t(y), alphabetic); };
        if (at >= held && count(a, size_t(at)) >= limits.afterFirst && count(size_t(at), b) >= limits.beforeLast) out.push_back(at);
    }
    return out;
}

} // namespace

std::vector<int> points(const QString& text, const std::function<std::string(int)>& language, const Limits& limits)
{
    std::vector<int> out;
    Word run;
    std::vector<int> places; // position UTF-16 de chaque caractère de run
    Lang lang = Lang::None;
    std::optional<bool> capital, before; // la première des lettres qui se suivent est-elle majuscule ? ; de même avant run
    const auto flush = [&] {
        if (!run.empty() && QString::fromStdU32String(run).toUtf8().size() <= qsizetype(kMaxRunBytes))
            for (const int p : runPoints(run, lang, limits, before)) out.push_back(places[size_t(p)]);
        run.clear();
        places.clear();
    };
    std::string tag;
    Lang here = Lang::En;
    for (qsizetype i = 0; i < text.size();) {
        const bool pair = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate();
        const char32_t c = pair ? QChar::surrogateToUcs4(text[i], text[i + 1]) : text[i].unicode();
        if (std::string t = language(int(i)); t != tag) {
            tag = std::move(t);
            here = langOf(tag);
        }
        if (here != lang) { // chaque partie d'un mot suit sa langue
            flush();
            lang = here;
        }
        if (lang != Lang::None && wordChar(c, lang)) {
            if (run.empty()) before = capital;
            run.push_back(c);
            places.push_back(int(i));
        } else {
            flush();
        }
        capital = alphabetic(c) ? std::optional(capital.value_or(QChar::isUpper(c))) : std::nullopt;
        i += pair ? 2 : 1;
    }
    flush();
    return out;
}

QString hyphenated(const QString& word, const std::string& language, const Limits& limits)
{
    QString out = word;
    const auto at = points(word, [&](int) { return language; }, limits);
    for (auto it = at.rbegin(); it != at.rend(); ++it) out.insert(*it, u'-');
    return out;
}

} // namespace hyphenation
