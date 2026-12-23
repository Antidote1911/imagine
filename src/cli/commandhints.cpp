#include "commandhints.h"

#include "args.h"

#include <QCoreApplication>

#include <algorithm>
#include <climits>
#include <tuple>
#include <vector>

namespace cli {

namespace {

constexpr qsizetype kMaxSuggestions = 3;

// Des noms attendus que l'orthographe seule ne retrouve pas, et la commande qui le fait
constexpr std::pair<const char*, const char*> kAliases[] = {
    {"engine.commands", "command.list"},
    {"document.undo", "edit.undo"},
    {"document.redo", "edit.redo"},
    {"document.new", "file.new"},
    {"document.info", "document.inspect"}, // que run joue sans menu
};

// Distance de Damerau-Levenshtein (alignement optimal)
int distance(const QString& a, const QString& b)
{
    const size_t n = size_t(a.size()), m = size_t(b.size());
    std::vector<std::vector<int>> d(n + 1, std::vector<int>(m + 1));
    for (size_t i = 0; i <= n; ++i) d[i][0] = int(i);
    for (size_t j = 0; j <= m; ++j) d[0][j] = int(j);
    const auto at = [](const QString& s, size_t i) { return s[qsizetype(i)]; };
    for (size_t i = 1; i <= n; ++i)
        for (size_t j = 1; j <= m; ++j) {
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (at(a, i - 1) != at(b, j - 1))});
            if (i > 1 && j > 1 && at(a, i - 1) == at(b, j - 2) && at(a, i - 2) == at(b, j - 1)) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
        }
    return d[n][m];
}

} // namespace

QStringList nearMatches(const QString& name, const QStringList& names)
{
    const QString lower = name.toLower();
    const int most = std::clamp(int(lower.size() / 4), 1, 4);
    const bool dotted = lower.contains(QLatin1Char('.'));
    const auto head = [](const QString& s) { return s.section(QLatin1Char('.'), 0, 0); };
    const auto tail = [](const QString& s) { return s.section(QLatin1Char('.'), -1); };
    const QString last = tail(lower);
    const bool longTail = last.size() >= 3;
    std::vector<std::tuple<int, int, QString>> scored;
    for (const QString& c : names) {
        if (c == name) continue;
        const QString cl = c.toLower();
        const int d = distance(lower, cl);
        int tier = 0;
        if (d > most) {
            if (!dotted) continue;
            if (cl.startsWith(lower)) tier = 1;
            else if (longTail && tail(cl) == last) tier = 2;
            else if (longTail && cl.contains(QLatin1Char('.')) && head(cl) == head(lower) && tail(cl).contains(last)) tier = 3;
            else continue;
        }
        scored.emplace_back(tier, tier && d > 64 ? INT_MAX : d, c);
    }
    std::ranges::sort(scored);
    QStringList out;
    for (const auto& [tier, d, c] : scored)
        if (out.size() < kMaxSuggestions && !out.contains(c)) out << c;
    return out;
}

QString didYouMean(const QStringList& names)
{
    if (names.isEmpty()) return {};
    QStringList quoted;
    for (const QString& n : names) quoted << QLatin1Char('`') + n + QLatin1Char('`');
    const QString last = quoted.takeLast();
    if (quoted.isEmpty()) return text(QT_TRANSLATE_NOOP("cli", "; vouliez-vous dire %1 ?")).arg(last);
    return text(QT_TRANSLATE_NOOP("cli", "; vouliez-vous dire %1 ou %2 ?")).arg(quoted.join(QStringLiteral(", ")), last);
}

QString unknownCommandHint(const QString& id, const QStringList& ids)
{
    QStringList names;
    for (const auto& [from, to] : kAliases)
        if (id == QLatin1String(from)) names << QLatin1String(to);
    for (const QString& n : nearMatches(id, ids))
        if (names.size() < kMaxSuggestions && !names.contains(n)) names << n;
    return didYouMean(names);
}

} // namespace cli
