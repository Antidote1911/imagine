#pragma once

#include "core/adjust.h"

#include <functional>

class QWidget;
class QComboBox;

namespace adjustmentpresets {

using Current = std::function<img::Adjustment()>;
using Apply = std::function<void(const img::Adjustment&)>;

void levels(QWidget* row, QComboBox* channels, Current current, Apply apply);
void mixer(QWidget* row, Current current, Apply apply);
void exposure(QWidget* row, Current current, Apply apply);
void selective(QWidget* row, Current current, Apply apply);
void hue(QWidget* row, Current current, Apply apply);
void blackWhite(QWidget* row, Current current, Apply apply);
void edited(QWidget* row);
void matchExposure(QWidget* row, const img::Adjustment& value);

} // namespace adjustmentpresets
