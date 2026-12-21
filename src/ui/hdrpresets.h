// Menu et liste de paramètres prédéfinis de Virage HDR.
#pragma once

#include "core/hdt.h"

#include <functional>

class QAction;
class QComboBox;
class QCheckBox;
class CurveEditor;
class QWidget;

namespace hdrpresets {

struct Controls {
    QWidget* row;
    QComboBox* names;
    QAction *save, *load, *remove;
};
Controls create();
void bind(const Controls& controls, std::function<img::HdrPreset()> current,
          std::function<void(const img::HdrPreset&)> apply, const img::HdrPreset& defaults = {});
QCheckBox* bindCorner(CurveEditor* editor);

} // namespace hdrpresets
