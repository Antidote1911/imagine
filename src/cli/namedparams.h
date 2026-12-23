// Les réglages d'une commande par leur nom, ceux de photocraft-cli ({"radius": 2}) : ils deviennent l'étape d'action que joue
// Imagine, les valeurs de la boîte dans l'ordre de ses champs, un réglage ou une opération entière. Le texte de chaque
// commande est celui de PhotoCraft (engine-core/src/cmd/table, filters.rs) : un nom inconnu, un genre ou une plage refusés
// sont dits avant que rien ne change.
#pragma once

#include "core/actions.h"
#include "core/document.h"
#include "core/json.h"

#include <QString>

#include <optional>

namespace cli {

// Les réglages nommés de la commande, comme photocraft-cli les montre ({"radius":0.1..1000=1}) ; vide : elle n'en a pas
QString namedSchema(const QString& id);
// L'étape qui joue id avec ces réglages. Rien : la commande n'a pas de réglages nommés, ou aucun n'est donné et elle
// n'en a pas besoin. doc : celui où elle se jouera (nul : pas encore connu)
std::optional<img::ActionStep> namedStep(const QString& id, const img::json::Value& params, const img::Document* doc);
// La graine que porte une étape
std::optional<uint32_t> stepSeed(const img::ActionStep& step);

} // namespace cli
