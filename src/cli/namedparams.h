// Les réglages d'une commande par leur nom, ceux de photocraft-cli ({"radius": 2}) : ils deviennent l'étape d'action que joue
// Imagine, les valeurs de la boîte dans l'ordre de ses champs, un réglage ou une opération entière. Le texte de chaque
// commande est celui de PhotoCraft (engine-core/src/cmd/table, filters.rs) : un nom inconnu, un genre ou une plage refusés
// sont dits avant que rien ne change.
#pragma once

#include "core/actions.h"
#include "core/document.h"
#include "core/json.h"

#include <QString>

#include <array>
#include <optional>

namespace cli {

// Les réglages nommés de la commande, comme photocraft-cli les montre ({"radius":0.1..1000=1}) ; vide : elle n'en a pas
QString namedSchema(const QString& id);
// Où l'étape se jouera : son document (nul : pas encore connu, les réglages sont seulement vérifiés) et les couleurs des outils
struct Place {
    const img::Document* doc = nullptr;
    std::array<float, 3> foreground{0, 0, 0}, background{1, 1, 1};
};
// L'étape qui joue id avec ces réglages. Rien : la commande n'a pas de réglages nommés, ou aucun n'est donné et elle
// n'en a pas besoin
std::optional<img::ActionStep> namedStep(const QString& id, const img::json::Value& params, const Place& place);
// Les effets de la Galerie de filtres et leurs réglages ({"list":true})
img::json::Value galleryCatalogue();
// La graine que porte une étape
std::optional<uint32_t> stepSeed(const img::ActionStep& step);
// La carte que demande une étape de Dispersion : {"path" ou "document" (rang ou nom), "layer"}
std::optional<img::json::Value> stepMap(const img::ActionStep& step);

} // namespace cli
