// Édition › Orthographe… : le vérificateur de PhotoCraft (crates/text/src/spell.rs). Deux dictionnaires livrés avec le
// logiciel, l'anglais des États-Unis (SCOWL 50, 72 000 mots classés par fréquence) et l'allemand (réforme de 2006, d'après
// Morphy) ; un mot se vérifie dans la langue de son premier caractère, un texte sans langue en anglais, une autre langue
// n'est pas vérifiée. Ici plutôt que dans src/core : la casse et les classes de caractères Unicode sont celles de Qt.
#pragma once

#include "core/textlayer.h"

#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

namespace spell {

enum class Language { English, German };

// La langue d'une étiquette BCP 47 : vide, l'anglais ; « en… », l'anglais ; « de… », l'allemand ; sinon, ou une étiquette
// mal formée, aucune
std::optional<Language> languageOf(const std::string& tag);
QString languageName(Language language); // « Anglais : États-Unis », « Allemand : réforme de 2006 »

// Une liste de mots avec leur niveau de fréquence (10 : les plus courants … 50)
class Dictionary {
public:
    // Le dictionnaire livré (lu une fois, au premier usage)
    static const Dictionary& of(Language language);
    // Un mot par ligne ; une ligne « #NN » donne le niveau des mots qui suivent (anglais)
    static Dictionary fromList(const QString& list);
    // « niveau<TAB>mot » par ligne, niveaux 10 et 50 (allemand)
    static Dictionary fromRankedLines(const QString& list);

    int size() const { return count_; }
    // Le mot est-il bien écrit ? (user : mots acceptés en plus, en minuscules.) Un mot du dictionnaire en minuscules
    // s'écrit aussi avec une capitale ou tout en capitales ; un nom propre garde sa capitale ; « 's » final, apostrophes
    // typographiques et mots avec des chiffres sont acceptés.
    bool check(const QString& word, const QSet<QString>& user = {}) const;
    // Jusqu'à max suggestions, les plus proches d'abord (puis les plus courantes), avec la casse du mot
    QStringList suggest(const QString& word, int max) const;

private:
    struct Form {
        QString literal; // vide : la clé en minuscules
        uint8_t rank = 50;
    };
    struct Bucket {
        std::vector<std::pair<QString, uint8_t>> words; // même nombre de caractères
        mutable std::vector<char32_t> chars;           // lu à la première suggestion
    };
    void add(const QString& word, uint8_t rank);
    void finish();
    QHash<QString, QList<Form>> byLower_;
    std::vector<Bucket> byLength_;
    int count_ = 0;
};

// Les mots de text (début, fin, en unités de QString) : lettres et chiffres, avec les apostrophes intérieures (le trait
// d'union sépare)
QList<QPair<int, int>> words(const QString& text);

struct Misspelling {
    int start = 0, end = 0; // en unités de QString
    QString word;
    Language language = Language::English;
    QStringList suggestions;
};
// Les mots mal écrits d'un texte, chacun vérifié dans la langue de son premier caractère
QList<Misspelling> misspellings(const img::TextContent& t, const QSet<QString>& user, int maxSuggestions);

// Lors de la saisie, ignorer aussi les sigles, les liens et les adresses de courrier électronique.
struct Review {
    QList<Misspelling> errors;
    QStringList unchecked; // langues sans dictionnaire, dans leur ordre d'apparition
};
Review asYouType(const img::TextContent& t, const QSet<QString>& user);
QString dictionaryKey(const QString& word);

} // namespace spell
