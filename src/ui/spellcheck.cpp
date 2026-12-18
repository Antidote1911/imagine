#include "spellcheck.h"

#include <QCoreApplication>
#include <QFile>

#include <zlib.h>

#include <algorithm>
#include <tuple>

namespace spell {

namespace {

// Un fichier gzip des ressources, décompressé
QString gunzip(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray in = f.readAll();
    z_stream z{};
    if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK) return {};
    QByteArray out;
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.constData()));
    z.avail_in = static_cast<uInt>(in.size());
    char buf[1 << 16];
    int r = Z_OK;
    while (r == Z_OK) {
        z.next_out = reinterpret_cast<Bytef*>(buf);
        z.avail_out = sizeof buf;
        r = inflate(&z, Z_NO_FLUSH);
        out.append(buf, static_cast<qsizetype>(sizeof buf - z.avail_out));
    }
    inflateEnd(&z);
    return r == Z_STREAM_END ? QString::fromUtf8(out) : QString();
}

// Apostrophes typographiques → '
QString normalize(QString w)
{
    for (QChar& c : w)
        if (c == QChar(0x2019) || c == QChar(0x2018) || c == QChar(0x02BC)) c = QLatin1Char('\'');
    return w;
}

QString capitalize(const QString& w)
{
    if (w.isEmpty()) return w;
    const int first = w.at(0).isHighSurrogate() && w.size() > 1 ? 2 : 1;
    return w.left(first).toUpper() + w.mid(first);
}

bool anyUpper(const QString& w)
{
    const QList<uint> u = w.toUcs4();
    return std::any_of(u.begin(), u.end(), [](uint c) { return QChar::isUpper(c); });
}

// Tous les caractères alphabétiques en capitales (vrai sans lettre)
bool allCapsLetters(const QString& w)
{
    for (uint c : w.toUcs4())
        if (QChar::isLetter(c) && !QChar::isUpper(c)) return false;
    return true;
}

int letterCount(const QString& w)
{
    const QList<uint> u = w.toUcs4();
    return static_cast<int>(std::count_if(u.begin(), u.end(), [](uint c) { return QChar::isLetter(c); }));
}

// Distance de Damerau-Levenshtein (alignement optimal) en caractères ; −1 au-delà de max
int distance(const char32_t* a, int n, const char32_t* b, int m, int max, std::vector<int>& prev2, std::vector<int>& prev, std::vector<int>& cur)
{
    if (std::abs(n - m) > max) return -1;
    prev2.assign(static_cast<size_t>(m) + 1, 0);
    prev.resize(static_cast<size_t>(m) + 1);
    for (int j = 0; j <= m; ++j) prev[static_cast<size_t>(j)] = j;
    cur.assign(static_cast<size_t>(m) + 1, 0);
    for (int i = 1; i <= n; ++i) {
        cur[0] = i;
        int rowMin = cur[0];
        for (int j = 1; j <= m; ++j) {
            const int cost = a[i - 1] != b[j - 1];
            int v = std::min({prev[static_cast<size_t>(j)] + 1, cur[static_cast<size_t>(j) - 1] + 1, prev[static_cast<size_t>(j) - 1] + cost});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) v = std::min(v, prev2[static_cast<size_t>(j) - 2] + 1);
            cur[static_cast<size_t>(j)] = v;
            rowMin = std::min(rowMin, v);
        }
        if (rowMin > max) return -1;
        std::swap(prev2, prev);
        std::swap(prev, cur);
    }
    return prev[static_cast<size_t>(m)] <= max ? prev[static_cast<size_t>(m)] : -1;
}

} // namespace

std::optional<Language> languageOf(const std::string& tag)
{
    if (tag.empty()) return Language::English;
    if (tag.size() > 255) return std::nullopt;
    std::vector<std::string> parts;
    for (size_t at = 0;;) {
        const size_t dash = tag.find('-', at);
        parts.push_back(tag.substr(at, dash == std::string::npos ? std::string::npos : dash - at));
        if (dash == std::string::npos) break;
        at = dash + 1;
    }
    const auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const std::string primary = lower(parts[0]);
    const std::optional<Language> language = primary == "en" ? std::optional(Language::English) : primary == "de" ? std::optional(Language::German) : std::nullopt;
    if (!language) return std::nullopt;
    const auto alnum = [](const std::string& p) { return std::all_of(p.begin(), p.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)); }); };
    const auto alpha = [](const std::string& p) { return std::all_of(p.begin(), p.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)); }); };
    const auto digits = [](const std::string& p) { return std::all_of(p.begin(), p.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }); };
    for (const std::string& p : parts)
        if (p.empty() || p.size() > 8 || !alnum(p)) return std::nullopt;
    // Extensions de langue, écriture, région, puis variantes, extensions et usage privé (règle de PhotoCraft)
    size_t i = 1;
    while (i <= 3 && i < parts.size() && parts[i].size() == 3 && alpha(parts[i])) ++i;
    if (i < parts.size() && parts[i].size() == 4 && alpha(parts[i])) ++i;
    if (i < parts.size() && ((parts[i].size() == 2 && alpha(parts[i])) || (parts[i].size() == 3 && digits(parts[i])))) ++i;
    const size_t variants = i;
    while (i < parts.size() && (parts[i].size() >= 5 || (parts[i].size() == 4 && std::isdigit(static_cast<unsigned char>(parts[i][0]))))) {
        for (size_t k = variants; k < i; ++k)
            if (lower(parts[k]) == lower(parts[i])) return std::nullopt;
        ++i;
    }
    uint64_t extensions = 0;
    while (i < parts.size()) {
        if (parts[i].size() != 1) return std::nullopt;
        const char key = static_cast<char>(std::tolower(static_cast<unsigned char>(parts[i][0])));
        ++i;
        if (key == 'x') return i < parts.size() ? language : std::nullopt;
        const int bit = std::isdigit(static_cast<unsigned char>(key)) ? key - '0' : key - 'a' + 10;
        if (extensions & (uint64_t(1) << bit)) return std::nullopt;
        extensions |= uint64_t(1) << bit;
        const size_t start = i;
        while (i < parts.size() && parts[i].size() >= 2) ++i;
        if (i == start) return std::nullopt;
    }
    return language;
}

QString languageName(Language language)
{
    return language == Language::English ? QCoreApplication::translate("Spelling", "Anglais : États-Unis")
                                         : QCoreApplication::translate("Spelling", "Allemand : réforme de 2006");
}

void Dictionary::add(const QString& word, uint8_t rank)
{
    if (word.isEmpty()) return;
    const QString lower = word.toLower();
    QList<Form>& forms = byLower_[lower];
    const QString literal = word == lower ? QString() : word;
    if (std::any_of(forms.begin(), forms.end(), [&](const Form& f) { return f.literal == literal; })) return;
    forms.append({literal, rank});
    ++count_;
}

void Dictionary::finish()
{
    for (auto it = byLower_.cbegin(); it != byLower_.cend(); ++it) {
        const size_t len = static_cast<size_t>(it.key().toUcs4().size());
        if (byLength_.size() <= len) byLength_.resize(len + 1);
        uint8_t rank = 255;
        for (const Form& f : it.value()) rank = std::min(rank, f.rank);
        byLength_[len].words.emplace_back(it.key(), rank);
    }
}

Dictionary Dictionary::fromList(const QString& list)
{
    Dictionary d;
    uint8_t level = 50;
    for (QStringView line : QStringView(list).split(QLatin1Char('\n'))) {
        const QStringView w = line.trimmed();
        if (w.startsWith(QLatin1Char('#'))) {
            bool ok = false;
            const int l = w.mid(1).toInt(&ok);
            if (ok && l >= 0 && l < 256) level = static_cast<uint8_t>(l);
            continue;
        }
        d.add(w.toString(), level);
    }
    d.finish();
    return d;
}

Dictionary Dictionary::fromRankedLines(const QString& list)
{
    Dictionary d;
    for (QStringView line : QStringView(list).split(QLatin1Char('\n'))) {
        const qsizetype tab = line.indexOf(QLatin1Char('\t'));
        if (tab < 0) continue;
        const QStringView level = line.left(tab);
        const uint8_t rank = level == QLatin1String("10") ? 10 : level == QLatin1String("50") ? 50 : 0;
        if (!rank) continue;
        QStringView word = line.mid(tab + 1);
        if (word.endsWith(QLatin1Char('\r'))) word.chop(1);
        d.add(word.toString(), rank); // les espaces et les « # » font partie des formes
    }
    d.finish();
    return d;
}

const Dictionary& Dictionary::of(Language language)
{
    if (language == Language::German) {
        static const Dictionary german = fromRankedLines(gunzip(QStringLiteral(":/dict/de_DE-morphy-1.2.4.txt.gz")));
        return german;
    }
    static const Dictionary english = fromList(gunzip(QStringLiteral(":/dict/en_US-scowl-50.txt.gz")));
    return english;
}

namespace {

QString stem(const QString& word)
{
    QString w = normalize(word);
    if ((w.endsWith(QLatin1String("'s")) || w.endsWith(QLatin1String("'S"))) && w.size() > 2) w.chop(2);
    while (w.startsWith(QLatin1Char('\''))) w.remove(0, 1);
    while (w.endsWith(QLatin1Char('\''))) w.chop(1);
    return w;
}

bool exempt(const QString& w)
{
    const auto u = w.toUcs4();
    return w.isEmpty() || std::any_of(u.begin(), u.end(), [](uint c) { return QChar::isNumber(c); }) ||
           std::none_of(u.begin(), u.end(), [](uint c) { return QChar::isLetter(c); });
}

} // namespace

QString dictionaryKey(const QString& word) { return stem(word).toLower(); }

bool Dictionary::check(const QString& word, const QSet<QString>& user) const
{
    const QString w = stem(word);
    if (exempt(w)) return true;
    const auto u = w.toUcs4();
    const QString lower = w.toLower();
    if (user.contains(lower)) return true;
    const auto it = byLower_.constFind(lower);
    if (it == byLower_.cend()) return false;
    const auto spelling = [&lower](const Form& f) { return f.literal.isEmpty() ? lower : f.literal; };
    for (const Form& f : *it)
        if (spelling(f) == w) return true;
    const bool allCaps = allCapsLetters(w);
    const bool firstCap = QChar::isUpper(u.first()) && std::none_of(u.begin() + 1, u.end(), [](uint c) { return QChar::isUpper(c); });
    for (const Form& f : *it) {
        const QString s = spelling(f);
        // « the » → « The », « THE » ; « Paris » → « PARIS » ; « NASA » reste tel quel (comparé plus haut)
        if (allCaps || (!anyUpper(s) && firstCap) || (firstCap && capitalize(s) == w)) return true;
    }
    return false;
}

QStringList Dictionary::suggest(const QString& word, int max) const
{
    if (max <= 0) return {};
    const QString normalized = normalize(word);
    QString w = normalized, suffix;
    if ((w.endsWith(QLatin1String("'s")) || w.endsWith(QLatin1String("'S"))) && w.size() > 2) {
        suffix = w.right(2);
        w.chop(2);
    }
    const QString lower = w.toLower();
    std::vector<char32_t> lc;
    for (uint c : lower.toUcs4()) lc.push_back(c);
    const int n = static_cast<int>(lc.size());
    const int maxD = n <= 4 ? 1 : 2;
    // Les mêmes lettres dans un autre ordre (frappe inversée) passent d'abord à distance égale
    std::vector<char32_t> sorted = lc;
    std::sort(sorted.begin(), sorted.end());
    std::vector<std::tuple<int, bool, uint8_t, QString>> found;
    std::vector<int> prev2, prev, cur;
    for (int len = std::max(0, n - maxD); len <= n + maxD; ++len) {
        if (len >= static_cast<int>(byLength_.size()) || byLength_[static_cast<size_t>(len)].words.empty()) continue;
        const Bucket& bucket = byLength_[static_cast<size_t>(len)];
        if (bucket.chars.empty())
            for (const auto& [cand, rank] : bucket.words)
                for (uint c : cand.toUcs4()) bucket.chars.push_back(c);
        for (size_t k = 0; k < bucket.words.size(); ++k) {
            const auto& [cand, rank] = bucket.words[k];
            // La terminaison du mot est remise à la fin : pas sur un autre possessif
            if (!suffix.isEmpty() && cand.endsWith(QLatin1String("'s"))) continue;
            const char32_t* cc = bucket.chars.data() + k * static_cast<size_t>(len);
            const int d = distance(lc.data(), n, cc, len, maxD, prev2, prev, cur);
            if (d < 0) continue;
            std::vector<char32_t> s(cc, cc + len);
            std::sort(s.begin(), s.end());
            found.emplace_back(d, s != sorted, rank, cand);
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        if (std::get<0>(a) != std::get<0>(b)) return std::get<0>(a) < std::get<0>(b);
        if (std::get<1>(a) != std::get<1>(b)) return std::get<1>(a) < std::get<1>(b);
        if (std::get<2>(a) != std::get<2>(b)) return std::get<2>(a) < std::get<2>(b);
        return std::get<3>(a).toUtf8() < std::get<3>(b).toUtf8(); // ordre des octets, comme PhotoCraft
    });
    const bool allCaps = allCapsLetters(w) && letterCount(w) > 1;
    const bool firstCap = !w.isEmpty() && QChar::isUpper(w.toUcs4().first());
    QStringList out;
    for (const auto& [d, notAnagram, rank, cand] : found) {
        // Les formes courantes (en minuscules) avant les noms propres : « brwon » → « brown », puis « Brown »
        QStringList forms;
        for (const Form& f : byLower_.value(cand)) forms << (f.literal.isEmpty() ? cand : f.literal);
        std::stable_sort(forms.begin(), forms.end(), [](const QString& a, const QString& b) { return !anyUpper(a) && anyUpper(b); });
        for (const QString& form : forms) {
            QString s = allCaps ? form.toUpper() : firstCap ? capitalize(form) : form;
            s += suffix;
            if (!out.contains(s) && s != normalized) out << s;
        }
        if (out.size() >= max) break;
    }
    while (out.size() > max) out.removeLast();
    return out;
}

QList<QPair<int, int>> words(const QString& text)
{
    const auto apostrophe = [](uint c) { return c == '\'' || c == 0x2019 || c == 0x2018 || c == 0x02BC; };
    QList<QPair<int, int>> out;
    int start = -1;
    for (int i = 0; i < text.size();) {
        const auto codeAt = [&text](int at, int* width) -> uint {
            if (text.at(at).isHighSurrogate() && at + 1 < text.size() && text.at(at + 1).isLowSurrogate()) {
                *width = 2;
                return QChar::surrogateToUcs4(text.at(at), text.at(at + 1));
            }
            *width = 1;
            return uint(text.at(at).unicode());
        };
        int width = 1;
        const uint c = codeAt(i, &width);
        bool inner = false;
        if (apostrophe(c) && start >= 0 && i + width < text.size()) {
            int w2 = 1;
            inner = QChar::isLetter(codeAt(i + width, &w2));
        }
        if (QChar::isLetterOrNumber(c) || inner) {
            if (start < 0) start = i;
        } else if (start >= 0) {
            out.append({start, i});
            start = -1;
        }
        i += width;
    }
    if (start >= 0) out.append({start, static_cast<int>(text.size())});
    return out;
}

namespace {

using Ranges = QList<QPair<int, int>>;

// Dans « (https://exemple.org/a_(b)),teh », seule l'adresse échappe à la vérification.
void linksIn(QStringView token, int offset, Ranges& links)
{
    const QStringView open = u"([<\"'“‘", close = u")]>\"'”’";
    while (!token.isEmpty()) {
        int opener = -1;
        while (!token.isEmpty() && open.contains(token.front())) {
            opener = static_cast<int>(open.indexOf(token.front()));
            token = token.sliced(1);
            ++offset;
        }
        const auto scheme = token.indexOf(u"://");
        const auto validScheme = [](QChar c) {
            return (c.unicode() < 128 && c.isLetterOrNumber()) || QStringView(u"+-.").contains(c);
        };
        if (!token.startsWith(u"www.", Qt::CaseInsensitive) && !token.startsWith(u"mailto:", Qt::CaseInsensitive) &&
            !(scheme > 0 && scheme + 3 < token.size() && std::all_of(token.begin(), token.begin() + scheme, validScheme))) break;
        int end = 0, depth = 0;
        for (; end < token.size(); ++end) {
            if (opener < 0) continue;
            if (token[end] == close[opener]) {
                if (!depth) break;
                --depth;
            } else if (token[end] == open[opener]) ++depth;
        }
        links.append({offset, offset + end});
        while (end < token.size() && !token[end].isLetterOrNumber() && !open.contains(token[end])) ++end;
        token = token.sliced(end);
        offset += end;
    }
    // Une virgule peut séparer deux adresses électroniques dans un même groupe de caractères.
    for (int i = 1; i < token.size(); ++i) {
        if (token[i] != u'@') continue;
        int a = i, b = i + 1;
        while (a > 0 && (token[a - 1].isLetterOrNumber() || QStringView(u".!#$%&'*+-/=?^_`{|}~").contains(token[a - 1]))) --a;
        while (b < token.size() && (token[b].isLetterOrNumber() || token[b] == u'.' || token[b] == u'-')) ++b;
        while (b > i + 1 && (token[b - 1] == u'.' || token[b - 1] == u'-')) --b;
        const auto domain = token.sliced(i + 1, b - i - 1);
        const auto dot = domain.indexOf(u'.');
        if (a == i || dot < 1 || dot + 1 >= domain.size()) continue;
        if (!links.isEmpty() && links.last().second > offset + a) links.last().second = offset + b;
        else links.append({offset + a, offset + b});
    }
}

Ranges linkRanges(QStringView text)
{
    Ranges links;
    for (int i = 0; i < text.size();) {
        if (text[i].isSpace()) {
            ++i;
            continue;
        }
        const int from = i;
        while (i < text.size() && !text[i].isSpace()) ++i;
        linksIn(text.sliced(from, i - from), from, links);
    }
    return links;
}

Review review(const img::TextContent& t, const QSet<QString>& user, int maxSuggestions, bool typing)
{
    const QString text = QString::fromStdString(t.text);
    const auto runs = t.charRuns();
    const auto links = typing ? linkRanges(text) : Ranges();
    qsizetype link = 0;
    size_t byte = 0, run = 0;
    int previous = 0;
    Review out;
    for (const auto& [a, b] : words(text)) {
        while (link < links.size() && links[link].second < b) ++link;
        if (link < links.size() && links[link].first <= a) continue;
        const QString word = text.mid(a, b - a);
        if (typing && allCapsLetters(word) && letterCount(word) >= 2) continue;
        // Les positions de Qt sont en UTF-16 et les styles en octets UTF-8. Ne parcourir chaque plage qu'une fois.
        byte += static_cast<size_t>(QStringView(text).sliced(previous, a - previous).toUtf8().size());
        previous = a;
        while (run + 1 < runs.size() && runs[run + 1].start <= byte) ++run;
        const auto& tag = runs[run].style.language;
        const auto language = languageOf(tag);
        if (!language) {
            if (typing && !tag.empty() && !exempt(stem(word))) {
                const QString name = QString::fromStdString(tag).trimmed();
                if (!name.isEmpty() && !out.unchecked.contains(name)) out.unchecked.append(name);
            }
            continue;
        }
        const Dictionary& d = Dictionary::of(*language);
        if (!d.check(word, user)) out.errors.append({a, b, word, *language, d.suggest(word, maxSuggestions)});
    }
    return out;
}

} // namespace

QList<Misspelling> misspellings(const img::TextContent& t, const QSet<QString>& user, int maxSuggestions)
{
    return review(t, user, maxSuggestions, false).errors;
}

Review asYouType(const img::TextContent& t, const QSet<QString>& user)
{
    return review(t, user, 0, true);
}

} // namespace spell
