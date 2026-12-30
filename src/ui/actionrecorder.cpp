#include "actionrecorder.h"

#include "actionspanel.h"
#include "blendcombo.h"
#include "contentawarefilldialog.h"
#include "core/artboard.h"
#include "core/base64.h"
#include "core/document.h"
#include "core/livegradient.h"
#include "core/textpath.h"
#include "layercolors.h"
#include "toolcolor.h"
#include "propertylinkdialog.h"
#include "session.h"
#include "toolstate.h"

#include <QComboBox>
#include <QPointer>

#include <algorithm>
#include <utility>

namespace recorder {

static QPointer<ActionsPanel> target; // le panneau qui enregistre

static Held* held = nullptr;

void attach(ActionsPanel* panel) { target = panel; }
bool on() { return target && target->listening(); }
bool strokes() { return on() && ActionsPanel::toolRecording(); }

void send(const img::ActionStep& step, Merge merge)
{
    if (held) held->steps_.emplace_back(step, merge);
    else if (target) target->addStep(step, merge);
}

Held::Held() { held = this; }
Held::~Held()
{
    held = nullptr;
    for (const auto& [step, merge] : steps_) send(step, merge);
}

static img::ActionStep step(const std::vector<Op>& ops)
{
    img::ActionStep s;
    s.command = img::kActionPhotoshopStep;
    s.label = label(ops.front()).toStdString();
    for (const Op& op : ops) {
        s.values.push_back(img::atn::value(op));
        for (const QString& d : details(op)) s.details.push_back(d.toStdString());
    }
    return s;
}

void add(const std::vector<Op>& ops, Merge merge)
{
    if (on() && !ops.empty()) send(step(ops), merge);
}
void add(const Op& op, Merge merge) { add(std::vector{op}, merge); }

static img::ActionStep commandStep(const char* id, std::vector<std::string> values)
{
    img::ActionStep s;
    s.command = id;
    const QString name = target->commandLabel ? target->commandLabel(QLatin1String(id)) : QString();
    s.label = name.isEmpty() ? s.command : QString(name).remove(QStringLiteral("…")).remove(QLatin1Char('&')).toStdString();
    for (const std::string& v : values)
        if (v.starts_with("l:")) s.details.push_back(ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(v.substr(2))).toStdString());
    s.values = std::move(values);
    return s;
}

void command(const char* id, std::vector<std::string> values, bool dialog)
{
    if (!on()) return;
    img::ActionStep s = commandStep(id, std::move(values));
    s.hasDialog = dialog;
    send(s, Merge::None);
}

void instead(const std::vector<Op>& ops)
{
    if (!target || ops.empty()) return;
    if (on()) add(ops);
    else target->replaceCommand(step(ops));
}

void drop()
{
    if (target) target->dropCommand();
}

void insteadCommand(const char* id, std::vector<std::string> values, bool dialog)
{
    if (!target) return;
    img::ActionStep s = commandStep(id, std::move(values));
    s.hasDialog = true;
    s.dialog = dialog;
    if (on()) send(s, Merge::None);
    else {
        target->replaceCommand(s);
        target->keepCommand(); // une boîte fermée par Échap compte aussi
    }
}

void boardBackground(Session& s, const img::Artboard& next, bool chosen)
{
    const auto state = [&s] { return s.history().stateId(s.history().index()); };
    const uint64_t before = state();
    const int active = s.doc().activeOrNone(), at = active < 0 ? -1 : img::artboardOf(s.doc(), active);
    if (chosen) s.setArtboardBackground(next);
    else if (at >= 0) s.setArtboardBackground(next, at);
    if (state() == before || at < 0 || !on()) return;
    const img::Artboard& now = *s.doc().layer(at).artboard;
    // Sans couleur personnalisée, Photoshop écrit du blanc
    const QColor c = now.background == img::Artboard::Background::Custom ? toolColor(now.color) : QColor(Qt::white);
    const auto level = [](double v) { return std::round(std::clamp(v, 0.0, 1.0) * 255000) / 1000; };
    Op op{.kind = Kind::BoardBackground, .v = {double(now.background), level(c.redF()), level(c.greenF()), level(c.blueF()), double(chosen && s.selectedArtboards().size() > 1)}};
    op.text = img::atn::joined(now.preset, QStringLiteral("%1;%2;%3;%4").arg(now.rect.y).arg(now.rect.x).arg(now.rect.bottom()).arg(now.rect.right()).toStdString());
    add(op);
}

std::optional<Op> boardCopyOp(const img::Document& doc, uint64_t board, const std::string& name)
{
    std::vector<std::string> above; // les plans de travail au-dessus de lui
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc.layer(i);
        if (!l.artboard || doc.parentOf(i) >= 0) continue;
        if (l.uid == board) return Op{.kind = Kind::DuplicateLayer, .v = {1, double(std::ranges::count(above, l.name))}, .text = img::atn::joined(name, l.name)};
        above.push_back(l.name);
    }
    return std::nullopt;
}

std::vector<Op> look(const img::Layer& before, const img::Layer& after)
{
    std::vector<Op> out;
    const auto percent = [](uint8_t v) { return double((v * 100 + 127) / 255); };
    const bool blend = before.blend != after.blend, opacity = before.opacity != after.opacity;
    if (blend || opacity) out.push_back({.kind = Kind::SetLayer, .v = {opacity ? percent(after.opacity) : -1, blend ? double(after.blend) : -1}});
    if (before.fillOpacity != after.fillOpacity) out.push_back({.kind = Kind::LayerFill, .v = {percent(after.fillOpacity)}});
    const auto style = [](const img::Layer& l) { return l.style ? *l.style : img::LayerStyle{}; };
    if (before.advanced != after.advanced) out.push_back(img::atn::blendOptionsOp(after.advanced));
    if (img::encodeStyle(style(before)) != img::encodeStyle(style(after))) out.push_back(img::atn::styleOp(style(after)));
    return out;
}

Op gradientOp(const img::FillContent& before, const img::FillContent& after, img::Rect frame, int parts, bool dialog)
{
    const bool chosen = parts != 0;
    const auto changed = [&](bool different, int part) { parts |= !chosen && different ? part : 0; };
    changed(before.stops != after.stops || before.midpoints != after.midpoints || before.opacity != after.opacity || before.opacityMidpoints != after.opacityMidpoints ||
                before.smoothness != after.smoothness || before.method != after.method,
            Op::Stops);
    changed(before.aspectRatio != after.aspectRatio, Op::Ratio);
    changed(before.style != after.style, Op::Style);
    changed(before.reverse != after.reverse, Op::Reversed);
    changed(before.dither != after.dither, Op::Dither);
    changed(before.align != after.align, Op::Aligned);
    if (dialog && before.style != after.style) parts |= Op::Angle | Op::Scale | Op::Offset; // la boîte garde les siens
    else if (before.style == after.style) { // un style changé garde ses deux bouts
        changed(before.angle != after.angle, Op::Angle);
        changed(before.scale != after.scale, Op::Scale);
        changed(before.offsetX != after.offsetX || before.offsetY != after.offsetY, Op::Offset);
    }
    const img::GradientLine b = img::gradientHandles(after, frame);
    return {.kind = Kind::GradientEdit, .v = {double(parts), b.start[0], b.start[1], b.end[0], b.end[1]}, .text = img::base64Encode(img::encodeFill(after))};
}
void gradient(const img::FillContent& before, const img::FillContent& after, img::Rect frame, int parts)
{
    if (on()) add(gradientOp(before, after, frame, parts));
}

Op pathChoice(const img::Document& doc, int index)
{
    const bool named = index >= 0 && !doc.paths[static_cast<size_t>(index)].work;
    return {.kind = Kind::SelectPath, .v = {index >= 0 ? 0.0 : index == -1 ? 1.0 : 2.0}, .text = named ? doc.paths[static_cast<size_t>(index)].name : std::string()};
}

void path(const img::Document& doc, const QString& label, int index, int chosen, bool draws)
{
    if (!target) return;
    const img::Layer* l = doc.activeLayer();
    const bool saved = index >= 0 && index < static_cast<int>(doc.paths.size());
    const auto type = !saved && index < -1 && l && !l->vmask && l->text ? img::typePath(*l->text) : std::nullopt;
    if (type) return instead({img::atn::editPathOp(Op::LayerPath, {}, label.toStdString(), *type)});
    if (!saved && (index >= 0 || index == -1 || !l || !l->vmask)) return;
    if (!saved) return instead({img::atn::editPathOp(Op::LayerPath, {}, label.toStdString(), l->vmask->path)});
    const img::NamedPath& p = doc.paths[static_cast<size_t>(index)];
    std::vector<Op> ops{img::atn::editPathOp(p.work ? Op::WorkPath : Op::SavedPath, p.work ? std::string() : p.name, label.toStdString(), p.path)};
    if (index != chosen && !draws) ops.push_back(pathChoice(doc, chosen)); // rejouée, l'étape choisit le tracé : il ne l'était pas
    instead(ops);
}

int ordinal(const img::Document& doc, int layer)
{
    int rank = 0;
    for (int i = layer + 1; i < doc.layerCount(); ++i) rank += doc.layer(i).name == doc.layer(layer).name;
    return rank;
}

Op layer(const img::Document& doc, int i, int how)
{
    return {.kind = Kind::SelectLayer, .v = {Op::Named, double(how), double(ordinal(doc, i))}, .text = doc.layer(i).name};
}

void duplicatedChannel(const Session& s, int c, const std::string& name, bool invert, int to, const std::string& document)
{
    if (!on()) return;
    const img::Document& d = s.doc();
    const int k = c - img::alphaBase(d);
    const img::AlphaChannel* from = k >= 0 ? &d.channels[static_cast<size_t>(k)] : nullptr;
    int rank = 0; // parmi les couches de ce nom
    for (int i = 0; from && i < k; ++i) rank += !d.channels[static_cast<size_t>(i)].quickMask && d.channels[static_cast<size_t>(i)].name == from->name;
    // Dans ce document, les évènements de Photoshop, qui duplique la couche ciblée et cible la copie (PhotoCraft #27478). Ils ne
    // disent ni les couches de même nom, ni la copie du masque temporaire ; inverser après coup suivrait la sélection
    if (to == Op::ThisDocument && !invert && rank == 0 && !s.inQuickMask() && !s.editingVectorMask() && !s.editingFilterMask()) {
        const int target = s.alphaRow();
        const bool aimed = from                         ? target == k
                           : c == Session::kMaskChannel ? target < 0 && s.editingMask()
                           : target >= 0 || s.editingMask() ? false
                           : c < 0                          ? s.allColorsTargeted() || !img::panelColors(d)
                                                            : !s.allColorsTargeted() && s.colorTarget() == 1u << c;
        if (!aimed)
            add(from                         ? Op{.kind = Kind::SelectChannel, .text = from->name}
                : c == Session::kMaskChannel ? Op{.kind = Kind::TargetMask, .v = {1}}
                                             : Op{.kind = Kind::SelectChannel, .v = {double(c), double(d.color.format.mode)}});
        return add({.kind = Kind::DuplicateChannel, .text = name});
    }
    const int kind = !from ? c == Session::kMaskChannel ? Op::MaskOfLayer : Op::ColorOf : from->quickMask ? Op::QuickMask : Op::NamedChannel;
    add({.kind = Kind::CopyChannel,
         .v = {double(kind), double(from ? rank : std::max(c, -1)), double(d.color.format.mode), double(invert), double(to)},
         .text = img::atn::joined(img::atn::joined(name, from && !from->quickMask ? from->name : std::string()), document)});
}

Picked picked(const img::Document& doc) { return {doc.selectedLayers(), doc.activeOrNone()}; }

void selection(const img::Document& doc, const Picked& before)
{
    const Picked now = picked(doc);
    if (!on() || now == before) return;
    if (now.layers.empty()) return command("select.deselectLayers");
    const auto had = [&](int i) { return std::ranges::find(before.layers, i) != before.layers.end(); };
    const auto has = [&](int i) { return std::ranges::find(now.layers, i) != now.layers.end(); };
    // Un calque de plus, qui devient actif, ou un de moins : le geste de Photoshop
    const auto kept = std::ranges::count_if(before.layers, has);
    if (!before.layers.empty() && kept == std::ssize(before.layers) && now.layers.size() == before.layers.size() + 1 && !had(now.active)) return add(layer(doc, now.active, 1));
    if (before.layers.size() > 1 && now.layers.size() + 1 == before.layers.size() && kept == std::ssize(now.layers))
        for (const int i : before.layers)
            if (!has(i)) return add(layer(doc, i, 3));
    // Sinon toute la sélection, le calque actif en dernier
    int how = 0;
    for (const int i : now.layers)
        if (i != now.active) add(layer(doc, i, std::exchange(how, 1)));
    add(layer(doc, now.active, how));
}

static QString blendModeName(img::BlendMode mode)
{
    QComboBox names;
    fillBlendModes(&names, true, true);
    setPassThroughOffered(&names, true);
    return names.itemText(names.findData(int(mode)));
}

void dynamicMask(const Session& s)
{
    const img::LayerMask* mask = s.chosenMask();
    if (mask && mask->dynamic) add({.kind = Kind::MaskEdit, .v = {Op::MaskDynamic, 0, -1}, .text = img::writeDynamicSettings(*mask->dynamic)}, Merge::Replace);
}

void maskEdit(Op::MaskPart part, double value, int mask, const std::string& name)
{
    add({.kind = Kind::MaskEdit, .v = {double(part), value, double(mask)}, .text = name});
}

QString label(const Op& op)
{
    const bool on = op.v[0] != 0;
    switch (op.kind) {
    case Kind::SelectLayer: return ActionsPanel::tr("Sélectionner le calque");
    case Kind::ShowLayer: return on ? ActionsPanel::tr("Afficher le calque") : ActionsPanel::tr("Masquer le calque");
    case Kind::SetLayer: return !op.text.empty() ? ActionsPanel::tr("Renommer le calque") : op.v[1] >= 0 ? ActionsPanel::tr("Mode de fusion") : ActionsPanel::tr("Opacité du calque");
    case Kind::LayerFill: return ActionsPanel::tr("Opacité du fond");
    case Kind::Style: return ActionsPanel::tr("Style de calque");
    case Kind::SelectAndMask: return ActionsPanel::tr("Sélectionner et masquer");
    case Kind::StylePreset: return ActionsPanel::tr("Appliquer le style");
    case Kind::LayerColor: return ActionsPanel::tr("Couleur du calque");
    case Kind::Lock: return ActionsPanel::tr("Verrouiller le calque");
    case Kind::MoveTo:
    case Kind::Reorder: return op.kind == Kind::Reorder && op.v[3] != 0 ? ActionsPanel::tr("Dupliquer le calque") : ActionsPanel::tr("Ordre des calques");
    case Kind::DuplicateLayer: return ActionsPanel::tr("Dupliquer le calque");
    case Kind::EffectVisible: return op.v[2] != 0 ? ActionsPanel::tr("Afficher l'effet de calque") : ActionsPanel::tr("Masquer l'effet de calque");
    case Kind::PropertyLink: return op.v[0] > 0 ? ActionsPanel::tr("Lier par propriété") : ActionsPanel::tr("Délier les propriétés");
    case Kind::MaskEdit:
        switch (static_cast<int>(op.v[0])) {
        case Op::MaskChosen: return ActionsPanel::tr("Cibler le masque de fusion");
        case Op::MaskOperation: return ActionsPanel::tr("Opération du masque de fusion");
        case Op::MaskInverted: return ActionsPanel::tr("Inverser le masque de fusion");
        case Op::MaskMoved: return ActionsPanel::tr("Ordre des masques de fusion");
        case Op::MaskNamed: return ActionsPanel::tr("Renommer le masque de fusion");
        case Op::MaskDynamic: return ActionsPanel::tr("Régler le masque dynamique");
        case Op::MaskEnabled: return op.v[1] != 0 ? ActionsPanel::tr("Activer le masque de fusion") : ActionsPanel::tr("Désactiver le masque de fusion");
        default: return op.v[1] != 0 ? ActionsPanel::tr("Lier le masque de fusion") : ActionsPanel::tr("Délier le masque de fusion");
        }
    case Kind::AlignCanvas: return ActionsPanel::tr("Aligner sur le canevas");
    case Kind::MoveMask: return static_cast<int>(op.v[0]) & 2 ? ActionsPanel::tr("Copier le masque") : ActionsPanel::tr("Déplacer le masque");
    case Kind::FillFrame: return ActionsPanel::tr("Remplacer le contenu du cadre");
    case Kind::TargetMask: return op.v[0] == 2 ? ActionsPanel::tr("Cibler le masque vectoriel") : ActionsPanel::tr("Cibler le masque de fusion");
    case Kind::LoadChannel:
    case Kind::Select:
    case Kind::Polygon: return ActionsPanel::tr("Définir une sélection");
    case Kind::PathSelection: return ActionsPanel::tr("Sélection d'après le tracé");
    case Kind::Wand: return toolShortName(Tool::MagicWand);
    case Kind::SaveSelection: return ActionsPanel::tr("Mémoriser la sélection");
    case Kind::SelectChannel: return ActionsPanel::tr("Sélectionner la couche");
    case Kind::ColorChannel:
    case Kind::ShowChannel: return op.v[op.kind == Kind::ColorChannel ? 1 : 0] != 0 ? ActionsPanel::tr("Afficher la couche") : ActionsPanel::tr("Masquer la couche");
    case Kind::NewChannel: return ActionsPanel::tr("Nouvelle couche");
    case Kind::CopyChannel:
    case Kind::DuplicateChannel: return ActionsPanel::tr("Dupliquer la couche");
    case Kind::DeleteChannel: return ActionsPanel::tr("Supprimer la couche");
    case Kind::RenameChannel: return ActionsPanel::tr("Renommer la couche");
    case Kind::ChannelOptions: return ActionsPanel::tr("Options de couche");
    case Kind::MoveChannel: return ActionsPanel::tr("Réorganiser les couches");
    case Kind::SplitChannels: return ActionsPanel::tr("Diviser les couches");
    case Kind::AlteredVideo: return op.v[0] != 0 ? ActionsPanel::tr("Afficher la vidéo modifiée") : ActionsPanel::tr("Masquer la vidéo modifiée");
    case Kind::VideoFile: return op.v[0] != 0 ? ActionsPanel::tr("Remplacer le métrage") : ActionsPanel::tr("Nouveau calque vidéo d'après un fichier");
    case Kind::TextList:
        return op.v[0] == 0 ? ActionsPanel::tr("Retirer la liste") : img::TextContent::bulleted(static_cast<img::TextContent::List>(static_cast<int>(op.v[0]))) ? ActionsPanel::tr("Liste à puces") : ActionsPanel::tr("Liste numérotée");
    case Kind::TextOptions: {
        const auto o = img::atn::textOptions(op);
        const bool characters = o && !o->chars.empty(), paragraphs = o && (o->paras.fields || o->list);
        return characters == paragraphs || o->antialias ? ActionsPanel::tr("Modifier le calque de texte") : characters ? ActionsPanel::tr("Définir le style de caractère") : ActionsPanel::tr("Définir le style de paragraphe");
    }
    case Kind::LinkState: return op.v[0] != 0 ? ActionsPanel::tr("Lier les calques") : ActionsPanel::tr("Délier les calques");
    case Kind::StampVisible: return ActionsPanel::tr("Tampon des calques visibles");
    case Kind::StampDown: return ActionsPanel::tr("Estampiller les calques");
    case Kind::AssignProfile: return ActionsPanel::tr("Attribuer un profil");
    case Kind::PlaceFile: return static_cast<int>(op.v[0]) & 1 ? ActionsPanel::tr("Importer et lier") : ActionsPanel::tr("Importer et incorporer");
    case Kind::SmartFile:
        switch (static_cast<int>(op.v[0])) {
        case Op::ReplaceContents: return ActionsPanel::tr("Remplacer le contenu");
        case Op::RelinkToFile: return ActionsPanel::tr("Rééditer le lien au fichier");
        case Op::ExportContents: return ActionsPanel::tr("Exporter le contenu");
        default: return ActionsPanel::tr("Convertir en objet lié");
        }
    case Kind::BoardFromGroup: return ActionsPanel::tr("Plan de travail d'après un groupe");
    case Kind::BoardBackground: return ActionsPanel::tr("Modifier le plan de travail");
    case Kind::CollapseGroups: return ActionsPanel::tr("Réduire tous les groupes");
    case Kind::Conditional: return ActionsPanel::tr("Si");
    case Kind::WebFile: return ActionsPanel::tr("Enregistrer pour le web");
    case Kind::PasteAs: return ActionsPanel::tr("Coller");
    case Kind::MergeSpot: return ActionsPanel::tr("Fusionner la couche de ton direct");
    case Kind::SelectPath: return op.text.empty() && op.v[0] == 1 ? ActionsPanel::tr("Désélectionner le tracé") : ActionsPanel::tr("Sélectionner le tracé");
    case Kind::NewPath: return ActionsPanel::tr("Nouveau tracé");
    case Kind::SavePath: return ActionsPanel::tr("Enregistrer le tracé");
    case Kind::RenamePath: return ActionsPanel::tr("Renommer le tracé");
    case Kind::DuplicatePath: return ActionsPanel::tr("Dupliquer le tracé");
    case Kind::DeletePath: return ActionsPanel::tr("Supprimer le tracé");
    case Kind::ClippingPath: return ActionsPanel::tr("Tracé de détourage");
    case Kind::WorkPath: return ActionsPanel::tr("Tracé de travail d'après la sélection");
    case Kind::FillPath: return ActionsPanel::tr("Fond du tracé");
    case Kind::StrokePath: return ActionsPanel::tr("Contour du tracé");
    case Kind::SetPath: return ActionsPanel::tr("Définir le tracé de travail");
    case Kind::Snapshot: return ActionsPanel::tr("Nouvel instantané");
    case Kind::ApplyComp: return op.text.empty() && op.v[0] == 0 ? ActionsPanel::tr("Rétablir le dernier état du document") : ActionsPanel::tr("Appliquer la composition de calques");
    case Kind::SelectSnapshot: return ActionsPanel::tr("Sélectionner l'instantané");
    case Kind::DeleteSnapshot: return ActionsPanel::tr("Supprimer l'instantané");
    case Kind::DeleteState: return ActionsPanel::tr("Supprimer l'état");
    case Kind::ClearHistory: return ActionsPanel::tr("Effacer l'historique");
    case Kind::Crop: return toolShortName(Tool::Crop);
    case Kind::PerspectiveCrop: return toolShortName(Tool::PerspectiveCrop);
    case Kind::Transform:
        if (op.v[0] == 100 && op.v[1] == 100 && op.v[2] == 0) return static_cast<int>(op.v[5]) & Op::Outline ? ActionsPanel::tr("Déplacer la sélection") : ActionsPanel::tr("Déplacement");
        return ActionsPanel::tr("Transformation");
    case Kind::Distort: return ActionsPanel::tr("Transformation");
    case Kind::Warp: return ActionsPanel::tr("Déformation");
    case Kind::PuppetWarp: return ActionsPanel::tr("Déformation de la marionnette");
    case Kind::PerspectiveWarp: return ActionsPanel::tr("Déformation de perspective");
    case Kind::CopySelected: return ActionsPanel::tr("Copier et déplacer");
    case Kind::Gradient: return toolShortName(Tool::Gradient);
    case Kind::Bucket: return toolShortName(Tool::PaintBucket);
    case Kind::NewText: return ActionsPanel::tr("Calque de texte");
    case Kind::AddText: return op.v[2] != 0 ? ActionsPanel::tr("Modifier le texte") : ActionsPanel::tr("Calque de texte");
    case Kind::Color: return on ? ActionsPanel::tr("Couleur d'arrière-plan") : ActionsPanel::tr("Couleur de premier plan");
    case Kind::PaintStroke: return ActionsPanel::tr("Trait");
    case Kind::Open: return img::atn::parted(op.text).second.empty() ? ActionsPanel::tr("Ouvrir") : ActionsPanel::tr("Ouvrir sous");
    case Kind::Save: return on ? ActionsPanel::tr("Enregistrer une copie") : ActionsPanel::tr("Enregistrer sous");
    case Kind::ContentFill: return ActionsPanel::tr("Remplissage d'après le contenu");
    case Kind::PathTransform:
        if (static_cast<int>(op.v[5]) == Op::SymmetryAxes) return ActionsPanel::tr("Transformer la symétrie");
        return img::atn::parted(img::atn::parted(op.text).first).second.empty() ? ActionsPanel::tr("Transformer le tracé") : ActionsPanel::tr("Transformer les points");
    case Kind::NewFill: return op.v[5] == 1 ? ActionsPanel::tr("Nouveau calque Dégradé") : op.v[5] == 2 ? ActionsPanel::tr("Nouveau calque Motif") : ActionsPanel::tr("Nouveau calque Couleur unie");
    case Kind::SetAdjustment: return ActionsPanel::tr("Modifier le calque de réglage");
    case Kind::GradientEdit: return op.v[5] != 0 ? ActionsPanel::tr("Nouveau calque Dégradé") : ActionsPanel::tr("Modifier le remplissage en dégradé");
    case Kind::FilterVisible:
        if (op.v[0] < 0) return op.v[2] != 0 ? ActionsPanel::tr("Activer les filtres dynamiques") : ActionsPanel::tr("Désactiver les filtres dynamiques");
        return op.v[2] != 0 ? ActionsPanel::tr("Afficher le filtre dynamique") : ActionsPanel::tr("Masquer le filtre dynamique");
    case Kind::QuickSelect: return toolShortName(Tool::QuickSelection);
    case Kind::ObjectSelect: return toolShortName(Tool::ObjectSelection);
    case Kind::BlendOptions: return ActionsPanel::tr("Options de fusion");
    case Kind::ScriptFill: return ActionsPanel::tr("Remplir");
    case Kind::EditPath: {
        const std::string name = img::atn::parted(img::atn::parted(op.text).first).second;
        return name.empty() ? ActionsPanel::tr("Modifier le tracé") : QString::fromStdString(name);
    }
    case Kind::GradientPreset: return ActionsPanel::tr("Dégradé prédéfini");
    case Kind::TextPath: return ActionsPanel::tr("Placer le texte sur le tracé");
    case Kind::EditFill: return on ? ActionsPanel::tr("Remplissage de motif") : ActionsPanel::tr("Modifier le calque de couleur unie");
    case Kind::Symmetry:
        switch (static_cast<int>(op.v[0])) {
        case Op::SymmetryOff: return ActionsPanel::tr("Désactiver la symétrie");
        case Op::SymmetryPreset: return ActionsPanel::tr("Nouveau tracé de symétrie");
        case Op::SymmetryOfPath: return ActionsPanel::tr("Créer un tracé de symétrie");
        case Op::SymmetryLast: return ActionsPanel::tr("Dernière symétrie utilisée");
        default: return op.v[1] != 0 ? ActionsPanel::tr("Masquer la symétrie") : ActionsPanel::tr("Afficher la symétrie");
        }
    default: return ActionsPanel::tr("Étape");
    }
}

// L'action qu'une étape joue : son nom, ou son rang et l'ensemble où il compte
static QString actionName(const std::string& target)
{
    const auto [name, set] = img::atn::parted(target);
    const auto rank = img::atn::rankOf(name), setRank = img::atn::rankOf(set);
    if (!rank && !setRank) return QString::fromStdString(name);
    const QString one = rank ? ActionsPanel::tr("n° %1").arg(*rank) : QString::fromStdString(name);
    return setRank ? ActionsPanel::tr("%1 de l'ensemble n° %2").arg(one).arg(*setRank) : ActionsPanel::tr("%1 de l'ensemble « %2 »").arg(one, QString::fromStdString(set));
}

static QString conditionName(const std::string& condition)
{
    static constexpr std::pair<std::string_view, const char*> names[] = {
        {"always", QT_TRANSLATE_NOOP("ActionsPanel", "Toujours")},
        {"never", QT_TRANSLATE_NOOP("ActionsPanel", "Jamais")},
        {"isOpen", QT_TRANSLATE_NOOP("ActionsPanel", "Un document est ouvert")},
        {"landscape", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en paysage")},
        {"square", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est carré")},
        {"portrait", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en portrait")},
        {"modeIsRGB", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Couleurs RVB")},
        {"modeIsCMYK", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Couleurs CMJN")},
        {"modeIsGrayscale", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Niveaux de gris")},
        {"modeIsLab", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Couleurs Lab")},
        {"modeIsBitmap", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Bitmap")},
        {"modeIsIndexed", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Couleurs indexées")},
        {"modeIsDuotone", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Bichromie")},
        {"modeIsMultichannel", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en Multicouche")},
        {"depth8", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en 8 bits par couche")},
        {"depth16", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en 16 bits par couche")},
        {"depth32", QT_TRANSLATE_NOOP("ActionsPanel", "Le document est en 32 bits par couche")},
        {"unsaved", QT_TRANSLATE_NOOP("ActionsPanel", "Le document a des modifications non enregistrées")},
        {"hasSelection", QT_TRANSLATE_NOOP("ActionsPanel", "Le document a une sélection")},
        {"hasLayers", QT_TRANSLATE_NOOP("ActionsPanel", "Le document a des calques")},
        {"hasAlphaChannels", QT_TRANSLATE_NOOP("ActionsPanel", "Le document a des couches alpha")},
        {"isBackground", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est l'arrière-plan")},
        {"isPixelLayer", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est un calque de pixels")},
        {"isAdjustmentLayer", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est un calque de réglage")},
        {"isShapeLayer", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est un calque de forme")},
        {"isTypeLayer", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est un calque de texte")},
        {"isSmartObject", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est un objet dynamique")},
        {"isLayerGroup", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est un groupe")},
        {"isLocked", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est verrouillé")},
        {"isVisible", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque est visible")},
        {"hasPixelMask", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque a un masque de fusion")},
        {"hasVectorMask", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque a un masque vectoriel")},
        {"hasEffects", QT_TRANSLATE_NOOP("ActionsPanel", "Le calque a des effets")},
    };
    const auto at = std::ranges::find(names, condition, &std::pair<std::string_view, const char*>::first);
    return at == std::end(names) ? QString::fromStdString(condition) : ActionsPanel::tr(at->second);
}

QStringList details(const Op& op)
{
    const auto pixels = [](double v) { return QStringLiteral("%1 px").arg(v); };
    const auto percent = [](double v) { return QStringLiteral("%1 %").arg(v); };
    const auto named = [&op] { return ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(op.text)); };
    const auto combined = [](int how) {
        return QStringList(how == Op::Add ? ActionsPanel::tr("Ajouter à la sélection") : how == Op::Subtract ? ActionsPanel::tr("Soustraire de la sélection") : how == Op::Intersect ? ActionsPanel::tr("Intersection avec la sélection") : QString());
    };
    QStringList out;
    switch (op.kind) {
    case Kind::SelectLayer:
    case Kind::ShowLayer:
    case Kind::NewChannel:
    case Kind::ShowChannel:
    case Kind::DuplicateChannel:
    case Kind::RenameChannel:
    case Kind::ChannelOptions:
    case Kind::MoveChannel:
    case Kind::SaveSelection:
    case Kind::SelectPath:
    case Kind::NewPath:
    case Kind::SavePath:
    case Kind::RenamePath:
    case Kind::DuplicatePath:
    case Kind::ClippingPath:
    case Kind::Snapshot:
    case Kind::SelectSnapshot:
    case Kind::DeleteSnapshot:
    case Kind::VideoFile:
    case Kind::PlaceFile:
    case Kind::SmartFile:
    case Kind::DeleteLayer:
        if (!op.text.empty()) out << named();
        break;
    case Kind::ApplyComp:
        if (op.v[0] == 1 || op.v[0] == 2) out << ActionsPanel::tr("Composition %1").arg(op.v[1]);
        else if (op.v[0] == 0 && !op.text.empty()) out << named();
        break;
    case Kind::DuplicateLayer: {
        const auto [names, document] = op.v[0] >= 2 ? img::atn::parted(op.text) : std::pair{op.text, std::string()};
        const auto [copy, board] = op.v[0] == 1 || op.v[0] == 2 ? img::atn::parted(names) : std::pair{names, std::string()};
        if (!copy.empty()) out << ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(copy));
        if (op.v[0] == 2) out << ActionsPanel::tr("Dans : %1").arg(QString::fromStdString(document));
        if (op.v[0] == 3) out << ActionsPanel::tr("Dans : %1").arg(document.empty() ? ActionsPanel::tr("Nouveau document") : QString::fromStdString(document));
        if (!board.empty()) out << ActionsPanel::tr("Dans le plan de travail : %1").arg(QString::fromStdString(board));
        break;
    }
    case Kind::TextOptions: {
        const auto o = img::atn::textOptions(op);
        if (!o) break;
        using C = img::CharPatch;
        using P = img::ParaPatch;
        const img::CharStyle& c = o->chars.value;
        const img::ParaStyle& p = o->paras.value;
        const auto points = [](double v) { return ActionsPanel::tr("%1 pt").arg(QLocale().toString(v, 'g', 6)); };
        const uint32_t f = o->chars.fields, g = o->paras.fields;
        if (f & C::Family) out << ActionsPanel::tr("Police : %1").arg(QString::fromStdString(c.family));
        if (f & C::FontStyle) out << ActionsPanel::tr("Style : %1").arg(QString::fromStdString(c.style));
        if (f & C::Size) out << ActionsPanel::tr("Corps : %1").arg(points(c.size));
        if (f & C::Leading) out << ActionsPanel::tr("Interligne : %1").arg(c.leading > 0 ? points(c.leading) : ActionsPanel::tr("automatique"));
        if (f & C::Tracking) out << ActionsPanel::tr("Approche : %1").arg(c.tracking);
        if (f & C::Tsume) out << ActionsPanel::tr("Tsume : %1 %").arg(std::lround(c.tsume * 100));
        if (f & C::Color) out << ActionsPanel::tr("Couleur : %1").arg(QColor::fromRgbF(std::clamp(c.color[0], 0.0f, 1.0f), std::clamp(c.color[1], 0.0f, 1.0f), std::clamp(c.color[2], 0.0f, 1.0f)).name());
        if (g & P::Alignment) {
            using J = img::ParaStyle::Justify;
            using A = img::ParaStyle::Align;
            out << ActionsPanel::tr("Alignement : %1").arg(p.justify == J::All          ? ActionsPanel::tr("tout justifié")
                                                           : p.justify == J::LastLeft   ? ActionsPanel::tr("justifié, dernière ligne à gauche")
                                                           : p.justify == J::LastCenter ? ActionsPanel::tr("justifié, dernière ligne au centre")
                                                           : p.justify == J::LastRight  ? ActionsPanel::tr("justifié, dernière ligne à droite")
                                                           : p.align == A::Center       ? ActionsPanel::tr("au centre")
                                                           : p.align == A::Right        ? ActionsPanel::tr("à droite")
                                                                                        : ActionsPanel::tr("à gauche"));
        }
        if (g & P::IndentLeft) out << ActionsPanel::tr("Retrait à gauche : %1").arg(points(p.indentLeft));
        if (g & P::IndentRight) out << ActionsPanel::tr("Retrait à droite : %1").arg(points(p.indentRight));
        if (g & P::IndentFirst) out << ActionsPanel::tr("Retrait de première ligne : %1").arg(points(p.indentFirst));
        if (g & P::SpaceBefore) out << ActionsPanel::tr("Espace avant : %1").arg(points(p.spaceBefore));
        if (g & P::SpaceAfter) out << ActionsPanel::tr("Espace après : %1").arg(points(p.spaceAfter));
        if (o->list) out << label({.kind = Kind::TextList, .v = {double(*o->list)}});
        img::CharPatch rest = o->chars;
        rest.fields &= ~(C::Family | C::FontStyle | C::Size | C::Leading | C::Tracking | C::Tsume | C::Color);
        if (!rest.empty() || o->antialias || (g & ~(P::Alignment | P::IndentLeft | P::IndentRight | P::IndentFirst | P::SpaceBefore | P::SpaceAfter))) out << ActionsPanel::tr("Autres réglages de texte");
        break;
    }
    case Kind::SelectChannel:
        if (!op.text.empty()) out << named();
        else out << (op.v[0] < 0 ? ActionsPanel::tr("Couche composite") : ActionsPanel::tr("Couche %1").arg(op.v[0] + 1));
        break;
    case Kind::Reorder: out << (op.text.empty() ? ActionsPanel::tr("En bas de la pile") : ActionsPanel::tr("Au-dessus de : %1").arg(QString::fromStdString(op.text))); break;
    case Kind::SetLayer:
        if (!op.text.empty()) out << named();
        if (op.v[0] >= 0) out << ActionsPanel::tr("Opacité : %1").arg(percent(op.v[0]));
        if (op.v[1] >= 0) out << ActionsPanel::tr("Mode : %1").arg(blendModeName(static_cast<img::BlendMode>(static_cast<int>(op.v[1]))));
        break;
    case Kind::LayerFill: out << ActionsPanel::tr("Fond : %1").arg(percent(op.v[0])); break;
    case Kind::LayerColor: out << layerColorName(std::clamp(static_cast<int>(op.v[0]), 0, static_cast<int>(layerColors().size()) - 1)); break;
    case Kind::Select: out << combined(static_cast<int>(op.v[0]) / 10) << (static_cast<int>(op.v[0]) % 10 ? toolShortName(Tool::EllipseMarquee) : toolShortName(Tool::RectMarquee)); break;
    case Kind::Polygon:
    case Kind::PathSelection:
    case Kind::LoadChannel: out << combined(static_cast<int>(op.v[0])); break;
    case Kind::Wand: out << combined(static_cast<int>(op.v[5]) & 3) << ActionsPanel::tr("Tolérance : %1").arg(op.v[3]); break;
    case Kind::Bucket: out << ActionsPanel::tr("Tolérance : %1").arg(op.v[3]) << ActionsPanel::tr("Opacité : %1").arg(percent(op.v[5])); break;
    case Kind::CopySelected: out << ActionsPanel::tr("Décalage : %1 ; %2").arg(pixels(op.v[0]), pixels(op.v[1])); break;
    case Kind::Transform:
        if (op.v[0] != 100 || op.v[1] != 100) out << ActionsPanel::tr("Échelle : %1 ; %2").arg(percent(op.v[0]), percent(op.v[1]));
        if (op.v[2] != 0) out << ActionsPanel::tr("Angle : %1°").arg(op.v[2]);
        if (op.v[3] != 0 || op.v[4] != 0) out << ActionsPanel::tr("Décalage : %1 ; %2").arg(pixels(op.v[3]), pixels(op.v[4]));
        break;
    case Kind::Crop: out << QStringLiteral("%1 × %2").arg(pixels(op.v[3] - op.v[1]), pixels(op.v[2] - op.v[0])); break;
    case Kind::PerspectiveCrop: if (op.v[0] > 0 && op.v[1] > 0) out << QStringLiteral("%1 × %2").arg(pixels(op.v[0]), pixels(op.v[1])); break;
    case Kind::Open: out << ActionsPanel::tr("Fichier : %1").arg(QString::fromStdString(img::atn::parted(op.text).first)); break;
    case Kind::Save: out << ActionsPanel::tr("Dans : %1").arg(QString::fromStdString(img::atn::parted(op.text).first)); break;
    case Kind::PasteAs: {
        static constexpr const char* forms[] = {QT_TRANSLATE_NOOP("ActionsPanel", "Comme : objet dynamique"), QT_TRANSLATE_NOOP("ActionsPanel", "Comme : pixels"),
                                                QT_TRANSLATE_NOOP("ActionsPanel", "Comme : tracé"), QT_TRANSLATE_NOOP("ActionsPanel", "Comme : calque de forme")};
        out << ActionsPanel::tr(forms[std::clamp(static_cast<int>(op.v[0]), 0, 3)]);
        break;
    }
    case Kind::WebFile: out << ActionsPanel::tr("Dans : %1").arg(QString::fromStdString(img::atn::parted(op.text).first)); break;
    case Kind::Play: out << ActionsPanel::tr("Action : %1").arg(actionName(op.text)); break;
    case Kind::Conditional:
        if (const auto c = img::atn::conditional(op)) {
            const auto action = [](const std::string& target) { return target.empty() ? ActionsPanel::tr("Aucune") : actionName(target); };
            out << conditionName(c->condition) << ActionsPanel::tr("Alors : %1").arg(action(c->then)) << ActionsPanel::tr("Sinon : %1").arg(action(c->otherwise));
        }
        break;
    case Kind::ContentFill: out << contentFillDetails(op); break;
    case Kind::PathTransform:
        if (static_cast<int>(op.v[5]) == Op::SavedPath) out << ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(img::atn::parted(img::atn::parted(op.text).first).first));
        break;
    case Kind::FilterVisible:
        if (!op.text.empty()) out << named();
        if (op.v[0] >= 0) out << ActionsPanel::tr("Filtre : %1").arg(op.v[0] + 1);
        break;
    case Kind::StylePreset:
    case Kind::FillFrame: out << named(); break;
    case Kind::AlignCanvas: {
        static constexpr const char* edges[] = {QT_TRANSLATE_NOOP("ActionsPanel", "Bords supérieurs"), QT_TRANSLATE_NOOP("ActionsPanel", "Centres verticaux"),
                                                QT_TRANSLATE_NOOP("ActionsPanel", "Bords inférieurs"), QT_TRANSLATE_NOOP("ActionsPanel", "Bords gauches"),
                                                QT_TRANSLATE_NOOP("ActionsPanel", "Centres horizontaux"), QT_TRANSLATE_NOOP("ActionsPanel", "Bords droits")};
        out << ActionsPanel::tr(edges[std::clamp(static_cast<int>(op.v[0]), 0, 5)]);
        break;
    }
    case Kind::MoveMask: out << ActionsPanel::tr("Vers le calque « %1 »").arg(QString::fromStdString(img::atn::parted(op.text).second)); break;
    case Kind::PropertyLink:
        if (op.v[0] > 0) out << PropertyLinkDialog::names(static_cast<uint16_t>(static_cast<int>(op.v[0]) & img::ShareAll));
        break;
    case Kind::MaskEdit:
        if (op.v[2] >= 0) out << ActionsPanel::tr("Masque %1").arg(op.v[2] + 1);
        if (op.v[0] == Op::MaskOperation) out << Session::maskOpName(static_cast<img::MaskOp>(static_cast<int>(op.v[1])));
        if (op.v[0] == Op::MaskNamed) out << named();
        break;
    case Kind::EditPath:
        if (static_cast<int>(op.v[0]) == Op::SavedPath) out << ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(img::atn::parted(img::atn::parted(op.text).first).first));
        break;
    case Kind::NewFill:
        if (const std::string name = img::atn::parted(op.text).first; !name.empty()) out << ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(name));
        break;
    case Kind::GradientPreset: out << ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(img::atn::parted(op.text).first)); break;
    case Kind::EditFill:
        if (op.v[0] == 0) break;
        if (!op.text.empty()) out << ActionsPanel::tr("Motif : %1").arg(QString::fromStdString(op.text));
        if (op.v[1] != Op::kKept) out << ActionsPanel::tr("Échelle : %1").arg(percent(op.v[1]));
        if (op.v[2] != Op::kKept) out << ActionsPanel::tr("Angle : %1°").arg(op.v[2]);
        if (op.v[3] != Op::kKept) out << (op.v[3] != 0 ? ActionsPanel::tr("Lié au calque") : ActionsPanel::tr("Non lié au calque"));
        if (op.v[4] != Op::kKept) out << ActionsPanel::tr("Origine : %1 ; %2").arg(pixels(op.v[4]), pixels(op.v[5]));
        break;
    case Kind::QuickSelect: out << combined(static_cast<int>(op.v[0])) << ActionsPanel::tr("Épaisseur : %1").arg(pixels(op.v[1])); break;
    case Kind::ObjectSelect: out << combined(static_cast<int>(op.v[0])); break;
    case Kind::CopyChannel: {
        const auto [names, document] = img::atn::parted(op.text);
        out << ActionsPanel::tr("Nom : %1").arg(QString::fromStdString(img::atn::parted(names).first));
        if (op.v[4] == Op::OpenDocument) out << ActionsPanel::tr("Dans : %1").arg(QString::fromStdString(document));
        if (op.v[4] == Op::FreshDocument) out << ActionsPanel::tr("Dans : %1").arg(ActionsPanel::tr("Nouveau document"));
        if (op.v[3] != 0) out << ActionsPanel::tr("Inverser");
        break;
    }
    default: break;
    }
    out.removeAll(QString());
    return out;
}

} // namespace recorder
