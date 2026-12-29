// Propositions de commandes pour l'import Photoshop. Comme craft-keymap (import/namematch.rs),
// la ressemblance des noms ne suffit jamais à attribuer un raccourci.
#include "kys.h"

#include "shortcutsdialog.h"
#include "toolcatalog.h"

#include <QSet>

#include <algorithm>
#include <cstdint>
#include <string>

namespace kys {
namespace {

// Coefficient de Sørensen-Dice entre deux listes triées, répétitions comprises.
template<class T>
double overlap(const std::vector<T>& a, const std::vector<T>& b)
{
    if (a.empty() || b.empty()) return 0;
    size_t i = 0, j = 0, common = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] < b[j]) ++i;
        else if (b[j] < a[i]) ++j;
        else {
            ++common;
            ++i;
            ++j;
        }
    }
    return 2. * common / (a.size() + b.size());
}

struct Name {
    std::u32string letters;
    std::vector<std::u32string> words;
    std::vector<uint64_t> pairs;

    explicit Name(const QString& text)
    {
        std::u32string word;
        bool lower = false;
        int n = 0;
        // La limite porte sur 200 caractères Unicode, y compris les paires de substituts.
        for (auto c : text.left(400).toUcs4()) {
            if (++n > 200) break;
            const bool letter = QChar::isLetterOrNumber(c);
            if (!letter || (lower && QChar::isUpper(c))) {
                if (!word.empty()) words.push_back(std::move(word));
                word.clear();
            }
            lower = QChar::isLower(c) || (c >= '0' && c <= '9');
            if (!letter) continue;
            const auto folded = QChar::toLower(c);
            if (!letters.empty()) pairs.push_back((uint64_t(letters.back()) << 32) | folded);
            letters.push_back(folded);
            word.push_back(folded);
        }
        if (!word.empty()) words.push_back(std::move(word));
        std::ranges::sort(words);
        std::ranges::sort(pairs);
    }
};

struct Candidate {
    QString id;
    Name command;
    std::vector<Name> labels;

    double score(const Name& name) const
    {
        if (name.letters.empty()) return 0;
        if (name.letters == command.letters) return 1;
        double best = overlap(name.words, command.words);
        for (const auto& label : labels) {
            if (name.letters == label.letters) return 1;
            best = std::max({best, overlap(name.words, label.words), 0.9 * overlap(name.pairs, label.pairs)});
        }
        return best;
    }
};

std::vector<Candidate> catalog(const std::vector<ShortcutEntry>& entries, bool tools)
{
    std::vector<Candidate> result;
    QSet<QString> seen;
    for (const auto& entry : entries) {
        if ((entry.tool >= 0) != tools || !entry.scope.isEmpty() || seen.contains(entry.id)) continue;
        seen.insert(entry.id);
        auto id = entry.id;
        auto labels = entry.importNames;
        labels << entry.label;
        if (tools && size_t(entry.tool) < std::size(catalogTools)) {
            const auto& tool = catalogTools[entry.tool];
            id = QStringLiteral("tools.select.") + QLatin1String(tool.id);
            labels << QString::fromUtf8(tool.label) << QString::fromUtf8(toolInfo(static_cast<Tool>(entry.tool)).name);
        }
        if (id.startsWith("tool:") || id.startsWith("panel:")) id = id.section(u':', 1);
        Candidate c{entry.id, Name(id), {}};
        labels.removeDuplicates();
        for (const auto& text : labels) c.labels.emplace_back(text);
        result.push_back(std::move(c));
    }
    return result;
}

QStringList propose(const Name& name, const std::vector<Candidate>& pool)
{
    std::vector<std::pair<double, size_t>> scores;
    for (size_t i = 0; i < pool.size(); ++i) {
        const double score = pool[i].score(name);
        if (score >= .3) scores.emplace_back(-score, i);
    }
    if (scores.empty()) return {};
    std::ranges::sort(scores); // À égalité, dans l'ordre du catalogue
    const double best = -scores.front().first;
    const bool clear = best >= .6 && (scores.size() == 1 || best + scores[1].first >= .1);
    QStringList ids;
    for (size_t i = 0; i < std::min<size_t>(scores.size(), clear ? 1 : 5); ++i) ids << pool[scores[i].second].id;
    return ids;
}

} // namespace

QHash<size_t, QStringList> suggestions(const Set& set, const std::vector<ShortcutEntry>& entries, const Plan& initial)
{
    QHash<size_t, QStringList> result;
    std::optional<std::vector<Candidate>> commands, tools;
    int count = 0;
    for (size_t i = 0; i < std::min(maxRows, set.rows.size()) && count < 200; ++i) {
        const auto& row = set.rows[i];
        if (row.shortcuts.empty() || initial.matched.contains(i)) continue;
        ++count;
        auto& pool = row.tool ? tools : commands;
        if (!pool) pool = catalog(entries, row.tool);
        const auto picks = propose(Name(row.name), *pool);
        if (!picks.isEmpty()) result.insert(i, picks);
    }
    return result;
}

} // namespace kys
