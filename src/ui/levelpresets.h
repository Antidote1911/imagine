#pragma once

#include "core/adjust.h"

#include <functional>

class QWidget;
class QComboBox;

namespace levelpresets {

// Les champs déjà présents dans le dialogue gardent leur ordre pour les actions enregistrées.
void populate(QWidget* row, QComboBox* channels, std::function<img::Adjustment()> current,
              std::function<void(const img::Adjustment&)> apply);
void edited(QWidget* row);

} // namespace levelpresets
