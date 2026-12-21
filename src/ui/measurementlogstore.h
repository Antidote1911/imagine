// Copie locale facultative du journal. Les points à relever pour les prochaines mesures
// restent dans les préférences et ne dépendent pas des colonnes déjà enregistrées.
#pragma once

#include <QString>

namespace img { struct MeasurementLog; }

namespace measurementlog {

bool read(const QString& path, img::MeasurementLog& log);
bool write(const QString& path, const img::MeasurementLog& log);

} // namespace measurementlog
