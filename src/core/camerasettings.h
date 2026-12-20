#pragma once
#include "cameraraw.h"
#include <optional>
#include <string_view>

namespace img
{
// Les actions, les filtres dynamiques et les paramètres connus des descripteurs Adobe
// partagent les mêmes champs. Un identifiant PSD vide indique un réglage sans équivalent vérifié.
struct CrField {
    std::string name, key;
    float* value;
    float min = -100, max = 100;
    bool decimal = false;
};
using CrPoints = std::vector<std::array<float, 2>>;
struct CrCurve {
    std::string_view name, key;
    CrPoints* points;
};
std::vector<CrField> crFields(CameraRaw& p);
std::array<CrCurve, 4> crCurves(CameraRaw& p);
std::string crEncode(CameraRaw p);
std::optional<CameraRaw> crDecode(std::string_view text);
} // namespace img
