// La ligne de commande d'imagine-cli : sous-commandes, options et aide, celles de photocraft-cli (apps/photocraft-cli/
// src/args.rs). Une option inconnue, répétée ou de valeur refusée est une erreur d'usage qui la nomme (code 2), avant
// tout travail. Une valeur qui commence par « - » s'écrit --out=-image.png.
#pragma once

#include <QHash>
#include <QPair>
#include <QString>
#include <QStringList>

#include <vector>

namespace cli {

// Un texte de la ligne de commande : français dans les sources, traduit par translations/imagine_en.ts
QString text(const char* source);

// Pourquoi une sous-commande échoue : « error: … », code 1
struct Error {
    QString message;
};

struct Option {
    const char* name;            // sans « -- »
    const char* value = nullptr; // nom de sa valeur ; nul : une simple option
    const char* help = nullptr;
    QString (*check)(const QString& value) = nullptr; // vide : la valeur convient, sinon pourquoi
    bool repeats = false, negative = false;           // --cmd, --params ; accepte un nombre négatif
};

struct Positional {
    const char* name;
    const char* help;
    bool required = true, multiple = false;
};

struct Command {
    const char* name;
    const char* about;
    const char* details; // suite de l'aide (nul : rien)
    std::vector<Positional> positionals;
    std::vector<Option> options;
};
const std::vector<Command>& commands();
QString usageOf(const Command* c); // « imagine-cli convert [OPTIONS] <IN> <OUT> » ; nul : le programme

struct Args {
    const Command* command = nullptr;
    QStringList positionals;
    QHash<QString, QString> values;            // options sans répétition ; une simple option est présente, vide
    QList<QPair<QString, QString>> steps;      // --cmd et --params, dans l'ordre de la ligne
    bool has(const char* option) const { return values.contains(QLatin1String(option)); }
    QString value(const char* option, const QString& other = {}) const { return values.value(QLatin1String(option), other); }
};

// Lit la ligne (sans le nom du programme). Rend -1 quand args est à exécuter ; sinon le code de sortie : l'aide ou la
// version dans out (0), une erreur d'usage dans err (2).
int parse(const QStringList& line, Args& args, QString& out, QString& err);

// Photomerge et Fusion HDR Pro lisent leurs propres images : run peut commencer par elles, sans document
bool readsItsImages(const QString& id);

// Une option refusée après la lecture (elle dépend d'une autre) : le message, l'usage et le renvoi à l'aide
QString usageError(const Command* command, const QString& message);

} // namespace cli
