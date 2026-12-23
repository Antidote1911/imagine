// « vouliez-vous dire … ? » pour un identifiant de commande inconnu (engine-core/src/command_hints.rs de PhotoCraft, #3674, #27730)
#pragma once

#include <QStringList>

namespace cli {

// Au plus trois noms proches de name, le meilleur d'abord : une autre casse ou quelques fautes de frappe, puis les noms qu'il
// commence, le même dernier mot dans un autre groupe, et le même groupe avec un dernier mot plus long
QStringList nearMatches(const QString& name, const QStringList& names);
QString didYouMean(const QStringList& names); // « ; vouliez-vous dire `a`, `b` ou `c` ? », vide sans nom
QString unknownCommandHint(const QString& id, const QStringList& ids);

} // namespace cli
