#include "brushpresets.h"

#include "proceduraltips.h"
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

// Une forme intégrée garde le flux de l'outil : sa pâleur est dans son Transfert (PhotoCraft #27094). Un Fondu dont la réponse
// reste nulle tient le Minimum dès la première touche
BrushDynamic faintFlow(float amount)
{
    BrushDynamic d;
    d.control = BrushControl::Fade;
    d.fadeSteps = 1;
    d.minimum = amount;
    d.curve = ResponseCurve(CurvePoints{{0.f, 0.f}, {1.f, 0.f}});
    return d;
}

// La pression règle le flux, jusqu'à amount à pleine pression
BrushDynamic faintPressureFlow(float amount)
{
    BrushDynamic d = pressure();
    d.curve = ResponseCurve(CurvePoints{{0.f, 0.f}, {1.f, amount}});
    return d;
}

BrushSettings baseBrush()
{
    BrushSettings base;
    base.pressureSize = false;
    base.spacing = 0.25f;
    return base;
}

void addGeneral(std::vector<BrushPreset>& out)
{
    const std::string& general = brushPresetGroups()[0];
    const BrushSettings base = baseBrush();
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
    air.spacing = 0.1f;
    air.buildUp = true;
    air.buildUpRate = 25;
    plain(img::translate("core", "Aérographe flou"), transfer(air, {}, faintFlow(0.1f)));
    BrushSettings airFlow = with(base, 120, 0);
    airFlow.spacing = 0.1f;
    airFlow.buildUp = true;
    airFlow.buildUpRate = 30;
    plain(img::translate("core", "Aérographe Flux selon la pression"), transfer(airFlow, {}, faintPressureFlow(0.15f)));
    BrushSettings flat = with(base, 28, 1);
    flat.roundness = 0.2f;
    flat.angle = 45;
    flat.spacing = 0.05f;
    plain(img::translate("core", "Calligraphie plate"), flat);
}

BrushDynamic jitter(float amount, float minimum = 0) { return {.jitter = amount, .minimum = minimum}; }

BrushDynamic control(BrushControl c) { return {.control = c}; }

BrushTexture texture(BrushPatternStyle style, int size, uint32_t seed, float depth, MaskMode mode = MaskMode::Multiply)
{
    BrushTexture t;
    t.enabled = true;
    t.pattern = {.style = style, .size = size, .seed = seed};
    t.depth = depth;
    t.mode = mode;
    // Soustraction enlève la peinture où le motif est clair ; ici, ce sont ses parties sombres qui l'enlèvent
    t.invert = mode == MaskMode::Subtract;
    return t;
}

// Une forme d'un des groupes à pointes calculées : sa taille en fait partie, pas les réglages de la barre d'options
class PresetMaker {
public:
    PresetMaker(std::vector<BrushPreset>& out, std::string group) : out_(out), group_(std::move(group)) {}
    // Reste valable jusqu'à la forme suivante
    BrushSettings& add(std::string name, float size, float spacing, tips::Tip tip = {})
    {
        BrushSettings b = baseBrush();
        b.size = size;
        b.hardness = 1;
        b.spacing = spacing;
        b.tip = std::move(tip);
        if (b.tip) b.tipName = name;
        out_.push_back({std::move(name), group_, std::move(b), true, false});
        return out_.back().brush;
    }

private:
    std::vector<BrushPreset>& out_;
    std::string group_;
};

void shape(BrushSettings& b, BrushDynamic size, BrushDynamic angle = {}, BrushDynamic roundness = {})
{
    b.shapeDynamics.enabled = true;
    b.shapeDynamics.size = size;
    b.shapeDynamics.angle = angle;
    b.shapeDynamics.roundness = roundness;
}

void scatter(BrushSettings& b, float amount, bool bothAxes = true, int count = 1, float countJitter = 0)
{
    b.scattering = {.enabled = true, .scatter = jitter(amount), .bothAxes = bothAxes, .count = count, .countJitter = jitter(countJitter)};
}

void transfer(BrushSettings& b, BrushDynamic opacity, BrushDynamic flow = {}) { b.transfer = {.enabled = true, .opacity = opacity, .flow = flow}; }

void addDry(std::vector<BrushPreset>& out)
{
    PresetMaker make(out, brushPresetGroups()[1]);
    const BrushDynamic direction = control(BrushControl::Direction);
    make.add(img::translate("core", "Crayon dur"), 3, 0.1f).aliased = true;
    {
        auto& b = make.add(img::translate("core", "Crayon tendre"), 6, 0.08f);
        b.hardness = 0.6f;
        shape(b, pressure(0.4f));
        transfer(b, pressure(0.15f));
        b.texture = texture(BrushPatternStyle::Paper, 128, 21, 0.8f);
        b.texture.scale = 0.5f;
    }
    {
        auto& b = make.add(img::translate("core", "Craie"), 40, 0.2f, tips::chalk(64, 7));
        shape(b, jitter(0.15f), jitter(1));
        b.texture = texture(BrushPatternStyle::Paper, 128, 3, 0.6f);
    }
    {
        auto& b = make.add(img::translate("core", "Fusain"), 45, 0.12f, tips::charcoal(64, 4));
        shape(b, pressure(0.5f), direction);
        transfer(b, pressure(0.3f));
        b.texture = texture(BrushPatternStyle::Paper, 128, 5, 0.7f, MaskMode::Subtract);
    }
    {
        auto& b = make.add(img::translate("core", "Pastel"), 50, 0.15f, tips::chalk(64, 31));
        shape(b, {}, jitter(1), jitter(0.3f, 0.5f));
        scatter(b, 0.25f, false);
        b.texture = texture(BrushPatternStyle::Canvas, 64, 2, 0.55f, MaskMode::Subtract);
    }
    {
        auto& b = make.add(img::translate("core", "Crayon de cire"), 22, 0.08f);
        b.hardness = 0.85f;
        b.roundness = 0.7f;
        shape(b, {}, direction);
        b.texture = texture(BrushPatternStyle::Paper, 128, 17, 0.9f, MaskMode::HardMix);
        b.texture.eachTip = true;
        b.texture.depthJitter = jitter(0.3f);
    }
    {
        auto& b = make.add(img::translate("core", "Soies sèches"), 50, 0.04f, tips::bristle(64, 5));
        shape(b, {}, direction);
        transfer(b, {}, {.control = BrushControl::Fade, .fadeSteps = 400, .minimum = 0.1f});
    }
    {
        auto& b = make.add(img::translate("core", "Râteau"), 60, 0.03f, tips::rake(64, 3, 7));
        shape(b, {}, direction);
        transfer(b, pressure(0.25f));
    }
}

// Aquarelle : une tache mouillée dont le bord sèche en trait fin sous Bords humides, un peu de diffusion et une Forme
// double déchirée pour un contour irrégulier. Toutes sèchent sur la même feuille : un seul motif, une seule graine.
void watercolor(BrushSettings& b, float grain, float brightness)
{
    b.wetEdges = true;
    shape(b, jitter(0.06f), jitter(1));
    scatter(b, 0.05f);
    transfer(b, pressure(0.35f));
    b.texture = texture(BrushPatternStyle::Wash, 512, 9, 1);
    b.texture.scale = grain;
    b.texture.brightness = brightness;
}

void addWet(std::vector<BrushPreset>& out)
{
    PresetMaker make(out, brushPresetGroups()[2]);
    const BrushDynamic direction = control(BrushControl::Direction);
    const tips::Tip blot = tips::wetBlot(256, 3, 0.15f), ragged = tips::raggedDisc(256, 7);
    // Pas plus large que celui de la pointe principale : des tampons doubles serrés coûtent plusieurs fois le trait
    const auto bitten = [&](BrushSettings& b) {
        b.dualBrush.enabled = b.dualBrush.bothAxes = b.dualBrush.flip = true;
        b.dualBrush.tip = ragged;
        b.dualBrush.size = b.size;
        b.dualBrush.spacing = 0.2f;
        b.dualBrush.scatter = 0.08f;
    };
    {
        auto& b = make.add(img::translate("core", "Aquarelle Bords humides"), 60, 0.1f, blot);
        watercolor(b, 0.5f, 0);
        bitten(b);
    }
    {
        auto& b = make.add(img::translate("core", "Aquarelle Lavis"), 160, 0.1f, tips::wetBlot(256, 3, 0.08f));
        watercolor(b, 1, -0.3f);
        bitten(b);
    }
    {
        auto& b = make.add(img::translate("core", "Aquarelle Détail"), 20, 0.03f, blot);
        watercolor(b, 0.3f, 0);
        shape(b, pressure(0.08f), jitter(1));
        transfer(b, pressure(0.5f));
    }
    {
        auto& b = make.add(img::translate("core", "Aquarelle Sel"), 60, 0.3f, tips::salt(64, 77, 28));
        shape(b, jitter(0.4f, 0.4f), jitter(1));
        b.shapeDynamics.flipXJitter = true;
        scatter(b, 1.6f);
        transfer(b, jitter(0.45f), jitter(0.47f));
    }
    {
        auto& b = make.add(img::translate("core", "Plume à encre"), 8, 0.05f);
        shape(b, pressure(0.15f));
        b.smoothing.amount = 0.35f;
    }
    {
        auto& b = make.add(img::translate("core", "Soies à l'huile"), 70, 0.03f, tips::bristle(64, 41));
        shape(b, pressure(0.6f), direction);
        b.colorDynamics = {.enabled = true, .perTip = false, .fgBg = jitter(0.15f), .brightnessJitter = 0.05f};
        b.texture = texture(BrushPatternStyle::Canvas, 64, 4, 0.3f);
    }
    {
        auto& b = make.add(img::translate("core", "Gouache plate"), 40, 0.05f);
        b.hardness = 0.9f;
        b.roundness = 0.35f;
        shape(b, {}, direction);
        transfer(b, {}, {.control = BrushControl::Fade, .fadeSteps = 600, .minimum = 0.35f});
    }
    {
        auto& b = make.add(img::translate("core", "Éponge d'encre"), 70, 0.3f, tips::sponge(96, 8));
        b.wetEdges = true;
        shape(b, jitter(0.2f), jitter(1));
        transfer(b, {}, faintFlow(0.6f));
    }
}

void addEffects(std::vector<BrushPreset>& out)
{
    PresetMaker make(out, brushPresetGroups()[3]);
    {
        auto& b = make.add(img::translate("core", "Éclaboussures"), 60, 0.6f, tips::spatter(64, 11, 14));
        shape(b, jitter(0.6f, 0.2f), jitter(1));
        b.shapeDynamics.flipXJitter = b.shapeDynamics.flipYJitter = true;
        scatter(b, 1.5f, true, 2, 0.5f);
    }
    {
        auto& b = make.add(img::translate("core", "Pointillé"), 40, 0.5f, tips::spatter(64, 77, 40));
        shape(b, {}, jitter(1));
        b.shapeDynamics.flipXJitter = true;
        scatter(b, 0.6f);
        transfer(b, pressure());
    }
    {
        auto& b = make.add(img::translate("core", "Confettis"), 24, 1.2f);
        b.roundness = 0.5f;
        shape(b, jitter(0.5f), jitter(1));
        scatter(b, 3, true, 3);
        b.colorDynamics = {.enabled = true, .fgBg = {}, .hueJitter = 1, .saturationJitter = 0.2f, .purity = 0.5f};
    }
    {
        auto& b = make.add(img::translate("core", "Feuillage"), 50, 0.35f, tips::leaf(64));
        shape(b, jitter(0.5f, 0.3f), jitter(1), jitter(0.4f, 0.4f));
        b.shapeDynamics.flipYJitter = true;
        scatter(b, 1.2f, true, 2, 0.5f);
        b.colorDynamics = {.enabled = true, .fgBg = jitter(0.6f), .hueJitter = 0.04f, .brightnessJitter = 0.12f};
    }
    {
        auto& b = make.add(img::translate("core", "Herbe"), 70, 0.25f, tips::grass(96, 6, 11));
        shape(b, {.jitter = 0.4f, .control = BrushControl::PenPressure, .minimum = 0.4f}, jitter(0.06f));
        b.shapeDynamics.flipXJitter = true;
        scatter(b, 0.3f, false);
        b.colorDynamics = {.enabled = true, .fgBg = jitter(0.7f), .hueJitter = 0.03f};
    }
    {
        auto& b = make.add(img::translate("core", "Étincelles"), 40, 1.5f, tips::star(64));
        shape(b, jitter(0.8f, 0.15f));
        scatter(b, 2.5f);
        transfer(b, jitter(0.5f));
    }
    {
        auto& b = make.add(img::translate("core", "Texture éponge"), 60, 0.45f, tips::sponge(64, 19));
        shape(b, {}, jitter(1));
        transfer(b, jitter(0.3f));
    }
    {
        auto& b = make.add(img::translate("core", "Texture toile"), 50, 0.25f);
        b.hardness = 0.8f;
        b.texture = texture(BrushPatternStyle::Canvas, 64, 1, 0.7f, MaskMode::Subtract);
    }
    {
        auto& b = make.add(img::translate("core", "Points de trame"), 80, 0.25f);
        b.hardness = 0.5f;
        b.texture = texture(BrushPatternStyle::Dots, 64, 1, 1, MaskMode::HardMix);
    }
    {
        auto& b = make.add(img::translate("core", "Grain double"), 50, 0.25f);
        b.hardness = 0.6f;
        b.noise = true;
        b.dualBrush.enabled = b.dualBrush.bothAxes = b.dualBrush.flip = true;
        b.dualBrush.tip = tips::spatter(48, 23, 20);
        b.dualBrush.size = 30;
        b.dualBrush.spacing = 0.3f;
        b.dualBrush.scatter = 1;
        b.dualBrush.count = 2;
    }
}

std::vector<BrushPreset> build()
{
    std::vector<BrushPreset> out;
    addGeneral(out);
    addDry(out);
    addWet(out);
    addEffects(out);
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
    static const std::vector<std::string> groups = {img::translate("core", "Formes générales"), img::translate("core", "Formes sèches"),
                                                    img::translate("core", "Formes humides"), img::translate("core", "Formes à effets spéciaux")};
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
    // Ce qui appartient à l'outil : lissage, sauf sa force avec les réglages de l'outil (PhotoCraft #28235), pavé de la gomme,
    // couleur d'arrière-plan
    const float amount = b.smoothing.amount;
    b.smoothing = current.smoothing;
    if (preset.capturesToolSettings && !kept(BrushSection::Smoothing)) b.smoothing.amount = amount;
    b.square = current.square;
    b.background = current.background;
    return b;
}

} // namespace img
