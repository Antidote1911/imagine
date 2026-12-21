// Menu et liste de paramètres prédéfinis de Virage HDR.
#pragma once

#include "core/hdt.h"

#include <functional>

class QAction;
class QComboBox;

namespace hdrpresets {

void bind(QComboBox* names, QAction* save, QAction* load, QAction* remove, std::function<img::HdrPreset()> current,
          std::function<void(const img::HdrPreset&)> apply);

} // namespace hdrpresets
