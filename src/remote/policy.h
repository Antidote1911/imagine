// Les commandes du programme que le pilotage externe peut jouer (PhotoCraft authorize_engine_command) : aucune qui lirait
// ou écrirait un fichier hors des dossiers accordés, ni qui changerait les préférences.
#pragma once

#include "core/actions.h"
#include "core/json.h"

#include <QString>

class MainWindow;

namespace remote {

bool commandAllowed(const QString& id);
QString commandRefusal(const QString& id); // pourquoi elle est refusée
// Les réglages reçus, avant d'en faire une étape : Correspondance de couleurs y lirait le fichier nommé ; vide : permis
QString paramsRefusal(const QString& id, const img::json::Value& params);
// Une étape et ses réglages, dans le document au premier plan ; vide : permise. Chaque étape d'une action jouée y passe
QString stepRefusal(const MainWindow& window, const img::ActionStep& step);

} // namespace remote
