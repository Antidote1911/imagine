// Déformation de la marionnette et Déformation de perspective sur un objet dynamique : des filtres dynamiques, comme dans
// Photoshop et PhotoCraft (crates/engine-core/src/cmd/distort_cmds.rs). Leurs réglages entiers (épingles ou plans, en pixels du
// document) sont un seul texte, exact au bit près ; le maillage se refait sur l'image que le filtre reçoit.
//
// Lu dans un PSD, le filtre garde aussi son élément d'origine (« x:psd= ») : la marionnette se dessine alors par le maillage
// que Photoshop y a rangé, tant qu'elle n'est pas modifiée et que l'objet n'est que déplacé.
#pragma once

#include "perspectivewarp.h"
#include "puppet.h"
#include "smartobject.h"

#include <optional>
#include <string>
#include <vector>

namespace img {

inline constexpr const char* kPuppetFilter = "edit.puppetWarp";
inline constexpr const char* kPerspectiveFilter = "edit.perspectiveWarp";

struct SavedPuppet {
    PuppetWarp warp;
    Resample method = Resample::Bicubic;
    bool operator==(const SavedPuppet&) const = default;
};
struct SavedPerspective {
    std::vector<PerspectivePlane> planes;
    Resample method = Resample::Bicubic;
    bool operator==(const SavedPerspective&) const = default;
};

std::string puppetValue(const SavedPuppet& p);
std::string perspectiveValue(const SavedPerspective& p);
// Lus dans les réglages d'un filtre, là où l'objet les a emmenés (filterMove) ; rien : absents ou abîmés
std::optional<SavedPuppet> savedPuppet(const std::vector<std::string>& values);
std::optional<SavedPerspective> savedPerspective(const std::vector<std::string>& values);

bool isWarpFilter(const SmartFilter& f);
// Le calcul du filtre d'après ses réglages ; vide : ce n'est pas l'un des deux, ou ils sont abîmés
PlaneFilter recordedWarpFilter(const SmartFilter& f);
// L'objet change d'échelle, tourne ou se met en perspective : les épingles et les plans suivent, le maillage de Photoshop non
// (PhotoCraft). Rend faux si rien n'a changé
bool placeWarpFilter(SmartFilter& f, const Homography& h);

} // namespace img
