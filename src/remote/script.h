// « imagine-cli run --control » : un fichier de commandes JSONL joué dans l'Imagine ouvert avec --control ou dans
// « imagine-cli serve » (PhotoCraft #3669, docs/cli-command-files.md). Une commande par ligne, {"command", "params", "saveAs"}.
#pragma once

#include "wire.h"

#include <map>
#include <vector>

namespace remote {

struct ScriptStep {
    int line = 0;
    std::string command, saveAs; // saveAs vide : le résultat ne se garde pas
    Value params;
};
using Captures = std::map<std::string, Value>;

inline constexpr qint64 kScriptBytes = 8 << 20, kScriptLine = 256 << 10; // le fichier, les valeurs mises dans une commande, les résultats gardés ; une ligne
inline constexpr int kScriptLines = 4096, kScriptCaptures = 256;
inline constexpr int kScriptDepth = 62; // ce que json::parse admet, une fois la commande dans sa demande

// Le fichier entier vérifié avant toute connexion : cli::Error dit la première ligne refusée
std::vector<ScriptStep> readScript(const QByteArray& bytes);
// Les paramètres où « $nom » et « $nom/champ » sont remplacés par la valeur gardée, « $$ » par un dollar. resolve faux :
// seule leur écriture est vérifiée. left : ce qui reste du budget des valeurs mises
Value filled(const Value& params, const Captures& captures, bool resolve, qint64& left, int depth = 0);

} // namespace remote
