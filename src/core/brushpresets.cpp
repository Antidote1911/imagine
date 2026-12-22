#include "brushpresets.h"

#include "translate.h"

namespace img {

namespace {

BrushDynamic pressure(float minimum = 0)
{
    BrushDynamic d;
    d.control = BrushControl::PenPressure;
    d.minimum = minimum;
    return d;
}

std::vector<BrushPreset> build()
{
    const std::string general = img::translate("core", "Formes générales");
    BrushSettings base;
    base.pressureSize = false;
    base.spacing = 0.25f;
    BrushSettings hard = base;
    hard.spacing = 0.05f; // tampons serrés : grands contours nets continus
    const auto with = [](BrushSettings b, float size, float hardness) {
        b.size = size;
        b.hardness = hardness;
        return b;
    };
    const auto sizeDyn = [](BrushSettings b) {
        b.shapeDynamics.enabled = true;
        b.shapeDynamics.size = pressure();
        return b;
    };
    const auto transfer = [](BrushSettings b, BrushDynamic opacity, BrushDynamic flow) {
        b.transfer.enabled = true;
        b.transfer.opacity = opacity;
        b.transfer.flow = flow;
        return b;
    };
    std::vector<BrushPreset> out;
    const auto round = [&](std::string name, const BrushSettings& b) { out.push_back({std::move(name), general, b, false, false}); };
    const auto plain = [&](std::string name, const BrushSettings& b) { out.push_back({std::move(name), general, b, true, false}); };
    // Les paires de Photoshop d'abord : simple, taille selon la pression, opacité, opacité et flux
    round(img::translate("core", "Rond flou"), with(base, 45, 0));
    round(img::translate("core", "Rond dur"), with(hard, 30, 1));
    round(img::translate("core", "Rond flou Taille selon la pression"), sizeDyn(with(base, 45, 0)));
    round(img::translate("core", "Rond dur Taille selon la pression"), sizeDyn(with(hard, 30, 1)));
    round(img::translate("core", "Rond flou Opacité selon la pression"), transfer(with(base, 45, 0), pressure(), {}));
    round(img::translate("core", "Rond dur Opacité selon la pression"), transfer(with(hard, 30, 1), pressure(), {}));
    round(img::translate("core", "Rond flou Opacité et flux selon la pression"), transfer(with(base, 45, 0), pressure(), pressure(0.2f)));
    round(img::translate("core", "Rond dur Opacité et flux selon la pression"), transfer(with(hard, 30, 0.9f), pressure(), pressure(0.2f)));
    // Formes propres à PhotoCraft, rangées après
    round(img::translate("core", "Rond dur fin"), with(hard, 5, 1));
    BrushSettings large = with(base, 300, 0);
    large.spacing = 0.15f;
    round(img::translate("core", "Rond flou grand"), large);
    BrushSettings air = with(base, 80, 0);
    air.flow = 0.1f;
    air.spacing = 0.1f;
    air.buildUp = true;
    air.buildUpRate = 25;
    plain(img::translate("core", "Aérographe flou"), air);
    BrushSettings airFlow = with(base, 120, 0);
    airFlow.flow = 0.15f;
    airFlow.spacing = 0.1f;
    airFlow.buildUp = true;
    airFlow.buildUpRate = 30;
    plain(img::translate("core", "Aérographe Flux selon la pression"), transfer(airFlow, {}, pressure()));
    BrushSettings flat = with(base, 28, 1);
    flat.roundness = 0.2f;
    flat.angle = 45;
    flat.spacing = 0.05f;
    plain(img::translate("core", "Calligraphie plate"), flat);
    return out;
}

} // namespace

const std::vector<BrushPreset>& builtinBrushPresets()
{
    static const std::vector<BrushPreset> presets = build();
    return presets;
}

const std::vector<std::string>& brushPresetGroups()
{
    static const std::vector<std::string> groups = {img::translate("core", "Formes générales")};
    return groups;
}

BrushSettings pickPreset(const BrushPreset& preset, const BrushSettings& current)
{
    BrushSettings b = preset.brush;
    if (!preset.capturesSize) b.resizeWithDual(current.size);
    if (current.protectTexture && current.texture.enabled && b.texture.enabled) {
        b.texture.pattern = current.texture.pattern;
        b.texture.scale = current.texture.scale;
        b.protectTexture = true;
    }
    // Les sections verrouillées de l'outil restent (PhotoCraft, picked_over)
    const auto kept = [&](BrushSection s) { return current.locked(s); };
    if (kept(BrushSection::Shape)) b.shapeDynamics = current.shapeDynamics;
    if (kept(BrushSection::Scattering)) b.scattering = current.scattering;
    if (kept(BrushSection::Texture)) b.texture = current.texture;
    if (kept(BrushSection::Dual)) b.dualBrush = current.dualBrush;
    if (kept(BrushSection::Color)) b.colorDynamics = current.colorDynamics;
    if (kept(BrushSection::Transfer)) b.transfer = current.transfer;
    if (kept(BrushSection::Pose)) b.pose = current.pose;
    if (kept(BrushSection::Noise)) b.noise = current.noise;
    if (kept(BrushSection::WetEdges)) b.wetEdges = current.wetEdges;
    if (kept(BrushSection::BuildUp)) {
        b.buildUp = current.buildUp;
        b.buildUpRate = current.buildUpRate;
    }
    if (kept(BrushSection::ProtectTexture)) b.protectTexture = current.protectTexture;
    b.locks = current.locks;
    if (!preset.capturesToolSettings) {
        b.mode = current.mode;
        b.opacity = current.opacity;
        b.flow = current.flow;
        b.pressureSize = current.pressureSize;
        b.pressureFlow = current.pressureFlow;
        b.pressureOpacity = current.pressureOpacity;
    }
    // Ce qui appartient à l'outil : lissage, bord net du crayon, pavé de la gomme, couleur d'arrière-plan
    b.smoothing = current.smoothing;
    b.aliased = current.aliased;
    b.square = current.square;
    b.background = current.background;
    return b;
}

} // namespace img
