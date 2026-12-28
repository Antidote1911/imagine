#include "stylepresets.h"

#include "layer.h"
#include "translate.h"

#include <cstring>
#include <memory>

namespace img {

namespace {

std::array<float, 3> hex(uint32_t c) { return {((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f}; }

// Un effet d'après ses valeurs par défaut, modifié par f
template <class F> Effect fx(FxKind kind, F f)
{
    Effect e = defaultEffect(kind);
    if (kind == FxKind::BevelEmboss) e.opacity = e.shadowOpacity = .75f; // les styles fournis gardent leur relief
    f(e);
    return e;
}

// Angle donné : l'effet n'utilise plus l'éclairage global
void angle(Effect& e, float a)
{
    e.angle = a;
    e.globalLight = false;
}

Effect gradientOverlay(uint32_t from, uint32_t to, float a)
{
    return fx(FxKind::GradientOverlay, [&](Effect& e) {
        e.gradient.kind = FillContent::Kind::Gradient;
        e.gradient.stops = {{0.f, hex(from)}, {1.f, hex(to)}};
        e.gradient.angle = a;
    });
}

// Style par défaut (aucun) : ni effet ni option de fusion (PhotoCraft)
StylePreset plain(std::string name)
{
    StylePreset p;
    p.name = std::move(name);
    p.blend = BlendMode::Normal;
    p.fill = p.opacity = 255;
    return p;
}

StylePreset preset(std::string name, std::vector<Effect> effects, std::optional<uint8_t> fill = std::nullopt)
{
    StylePreset p;
    p.name = std::move(name);
    p.style.items = std::move(effects);
    p.fill = fill;
    return p;
}

} // namespace

std::vector<StyleGroup> builtinStyles()
{
    using K = FxKind;
    std::vector<StyleGroup> groups;
    groups.push_back({img::translate("core", "Bases"),
                      {
                          plain(img::translate("core", "Style par défaut (aucun)")),
                          preset(img::translate("core", "Ombre portée"), {fx(K::DropShadow, [](Effect& e) { e.distance = 6, e.size = 8, e.opacity = .6f; })}),
                          preset(img::translate("core", "Ombre douce"), {fx(K::DropShadow, [](Effect& e) { e.distance = 2, e.size = 16, e.opacity = .45f; })}),
                          preset(img::translate("core", "Contour noir"), {fx(K::Stroke, [](Effect& e) { e.size = 3, e.color = hex(0x000000), e.position = StrokePosition::Outside; })}),
                          preset(img::translate("core", "Contour blanc"), {fx(K::Stroke, [](Effect& e) { e.size = 3, e.color = hex(0xffffff), e.position = StrokePosition::Outside; })}),
                          preset(img::translate("core", "Ombre interne"), {fx(K::InnerShadow, [](Effect& e) { e.distance = 4, e.size = 6, e.opacity = .55f; })}),
                          preset(img::translate("core", "Lueur externe"), {fx(K::OuterGlow, [](Effect& e) { e.size = 14, e.color = hex(0xffe9a8), e.opacity = .8f; })}),
                          preset(img::translate("core", "Estampage"), {fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::Emboss, e.size = 4, e.depth = 1.2f; })}),
                      }});
    const auto neon = [&](std::string name, uint32_t light, uint32_t inner, uint32_t outer) {
        return preset(std::move(name), {fx(K::ColorOverlay, [&](Effect& e) { e.color = hex(light); }),
                             fx(K::InnerGlow, [&](Effect& e) { e.color = hex(inner), e.size = 6, e.opacity = .9f, e.blend = BlendMode::Normal; }),
                             fx(K::OuterGlow, [&](Effect& e) { e.color = hex(outer), e.size = 22, e.opacity = .9f; })});
    };
    groups.push_back(
        {img::translate("core", "Effets de texte"),
         {
             neon(img::translate("core", "Néon bleu"), 0xd8f4ff, 0x3fb6ff, 0x1e90ff),
             neon(img::translate("core", "Néon rose"), 0xffe1f3, 0xff4fb4, 0xff2d95),
             preset(img::translate("core", "Chrome"), {gradientOverlay(0x3a3f47, 0xf4f6f8, 90),
                               fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::InnerBevel, e.size = 6, e.depth = 2.5f, e.soften = 1; }),
                               fx(K::Stroke, [](Effect& e) { e.size = 1, e.color = hex(0x2a2d33), e.position = StrokePosition::Outside; })}),
             preset(img::translate("core", "Or"), {gradientOverlay(0x8a5a12, 0xffe08a, 90), fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::InnerBevel, e.size = 5, e.depth = 1.8f; }),
                           fx(K::DropShadow, [](Effect& e) { e.distance = 3, e.size = 5, e.opacity = .5f; })}),
             preset(img::translate("core", "Contour bande dessinée"),
                    {fx(K::ColorOverlay, [](Effect& e) { e.color = hex(0xffd23f); }),
                     fx(K::Stroke, [](Effect& e) { e.size = 4, e.color = hex(0x111111), e.position = StrokePosition::Outside; }),
                     fx(K::DropShadow, [](Effect& e) { e.distance = 6, e.size = 0, e.opacity = 1, angle(e, 135); })}),
             preset(img::translate("core", "Typographie en creux"),
                    {fx(K::ColorOverlay, [](Effect& e) { e.color = hex(0x5b6168); }),
                     fx(K::InnerShadow, [](Effect& e) { e.distance = 2, e.size = 2, e.opacity = .7f; }),
                     fx(K::DropShadow, [](Effect& e) { e.distance = 1, e.size = 0, e.color = hex(0xffffff), e.opacity = .6f, e.blend = BlendMode::Screen, angle(e, 90); })}),
             preset(img::translate("core", "Évidé"), {fx(K::Stroke, [](Effect& e) { e.size = 2, e.color = hex(0x222222), e.position = StrokePosition::Inside; })}, uint8_t(0)),
         }});
    groups.push_back(
        {img::translate("core", "Boutons"),
         {
             preset(img::translate("core", "Verre"), {gradientOverlay(0x2b6cb0, 0x90cdf4, 90),
                              fx(K::InnerGlow, [](Effect& e) { e.color = hex(0xffffff), e.size = 6, e.opacity = .45f, e.blend = BlendMode::Screen; }),
                              fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::InnerBevel, e.size = 8, e.depth = 1, e.soften = 4; }),
                              fx(K::DropShadow, [](Effect& e) { e.distance = 3, e.size = 8, e.opacity = .4f; })}),
             preset(img::translate("core", "Gel vert"), {gradientOverlay(0x1f7a3a, 0x7be495, 90), fx(K::InnerShadow, [](Effect& e) { e.distance = 2, e.size = 5, e.opacity = .35f; }),
                                 fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::InnerBevel, e.size = 10, e.depth = 1.5f, e.soften = 6; })}),
             preset(img::translate("core", "Enfoncé"), {fx(K::ColorOverlay, [](Effect& e) { e.color = hex(0xd7dbe0); }),
                                fx(K::InnerShadow, [](Effect& e) { e.distance = 3, e.size = 6, e.opacity = .6f; }),
                                fx(K::Stroke, [](Effect& e) { e.size = 1, e.color = hex(0x9aa1a9), e.position = StrokePosition::Inside; })}),
             preset(img::translate("core", "Pilule rouge"), {gradientOverlay(0x9b1c1c, 0xf87171, 90),
                                     fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::PillowEmboss, e.size = 6, e.depth = 1.2f; }),
                                     fx(K::DropShadow, [](Effect& e) { e.distance = 2, e.size = 4, e.opacity = .45f; })}),
             preset(img::translate("core", "Ombre plate"), {fx(K::ColorOverlay, [](Effect& e) { e.color = hex(0x3b82f6); }),
                                    fx(K::DropShadow, [](Effect& e) { e.distance = 5, e.size = 0, e.opacity = .35f, angle(e, 90); })}),
             preset(img::translate("core", "Satin prune"), {fx(K::ColorOverlay, [](Effect& e) { e.color = hex(0x7e3a8c); }),
                                    fx(K::Satin, [](Effect& e) { e.color = hex(0x1b0420), e.opacity = .55f, e.size = 18, e.distance = 14; }),
                                    fx(K::BevelEmboss, [](Effect& e) { e.style = BevelStyle::InnerBevel, e.size = 4, e.depth = .8f; })}),
         }});
    // L'ordre de la liste de Photoshop dans chaque style (Biseautage en haut, Ombre portée en bas)
    static constexpr FxKind order[] = {K::BevelEmboss, K::Stroke,          K::InnerShadow,    K::InnerGlow, K::Satin,
                                       K::ColorOverlay, K::GradientOverlay, K::PatternOverlay, K::OuterGlow, K::DropShadow};
    const auto rank = [](FxKind k) {
        for (int i = 0; i < 10; ++i)
            if (order[i] == k) return i;
        return 10;
    };
    for (StyleGroup& g : groups)
        for (StylePreset& p : g.items)
            std::stable_sort(p.style.items.begin(), p.style.items.end(), [&](const Effect& a, const Effect& b) { return rank(a.kind) < rank(b.kind); });
    return groups;
}

void applyStylePreset(Layer& layer, const StylePreset& preset, bool add)
{
    LayerStyle s;
    if (add && layer.style) s = *layer.style;
    s.items.insert(s.items.end(), preset.style.items.begin(), preset.style.items.end());
    s.enabled = true;
    layer.style = s.items.empty() ? nullptr : std::make_shared<const LayerStyle>(std::move(s));
    // En ajoutant, le calque garde ses options de fusion, sauf si le style en porte (PhotoCraft) ; le style par défaut n'ajoute rien
    const bool none = preset.style.items.empty() && preset.blend == BlendMode::Normal && preset.fill == 255 && preset.opacity == 255;
    if (!add || ((preset.blend || preset.opacity) && !none)) {
        if (preset.blend) layer.blend = *preset.blend;
        if (preset.fill) layer.fillOpacity = *preset.fill; // un style qui n'en dit rien laisse celui du calque (PhotoCraft #32108)
        if (preset.opacity) layer.opacity = *preset.opacity;
    }
}

std::vector<uint8_t> encodeStylePreset(const StylePreset& p)
{
    // nom (longueur sur 4 octets), drapeaux, mode, fond, opacité, puis le style
    std::vector<uint8_t> out;
    const uint32_t n = static_cast<uint32_t>(p.name.size());
    for (int k = 0; k < 4; ++k) out.push_back(static_cast<uint8_t>(n >> (8 * k)));
    out.insert(out.end(), p.name.begin(), p.name.end());
    out.push_back(static_cast<uint8_t>((p.blend ? 1 : 0) | (p.fill ? 2 : 0) | (p.opacity ? 4 : 0)));
    out.push_back(p.blend ? static_cast<uint8_t>(*p.blend) : 0);
    out.push_back(p.fill.value_or(0));
    out.push_back(p.opacity.value_or(0));
    const std::vector<uint8_t> style = encodeStyle(p.style);
    out.insert(out.end(), style.begin(), style.end());
    return out;
}

std::optional<StylePreset> decodeStylePreset(const uint8_t* data, size_t size)
{
    if (size < 8) return std::nullopt;
    uint32_t n = 0;
    for (int k = 0; k < 4; ++k) n |= static_cast<uint32_t>(data[k]) << (8 * k);
    if (size < 8 + static_cast<size_t>(n)) return std::nullopt;
    StylePreset p;
    p.name.assign(reinterpret_cast<const char*>(data + 4), n);
    const uint8_t* q = data + 4 + n;
    const uint8_t flags = q[0];
    if (flags & 1) {
        if (q[1] >= static_cast<uint8_t>(BlendMode::Count)) return std::nullopt;
        p.blend = static_cast<BlendMode>(q[1]);
    }
    if (flags & 2) p.fill = q[2];
    if (flags & 4) p.opacity = q[3];
    const auto style = decodeStyle(q + 4, size - 8 - n);
    if (!style) return std::nullopt;
    p.style = *style;
    return p;
}

} // namespace img
