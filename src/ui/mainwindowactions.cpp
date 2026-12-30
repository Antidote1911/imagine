// Lecture des étapes d'actions de Photoshop.
#include "mainwindow.h"
#include "mainwindow_p.h"

#include "actionrecorder.h"
#include "savewebdialog.h"
#include "actionspanel.h"
#include "adjustdialogs.h"
#include "batchdialog.h"
#include "blendcombo.h"
#include "canvaswidget.h"
#include "channeldialogs.h"
#include "colordialogs.h"
#include "contentawarefilldialog.h"
#include "core/applyimage.h"
#include "core/artboard.h"
#include "core/base64.h"
#include "core/blendnative.h"
#include "core/colormode.h"
#include "core/fileformat.h"
#include "core/filtergallery.h"
#include "core/gradientmask.h"
#include "core/guides.h"
#include "core/history.h"
#include "core/psd/atn.h"
#include "core/psd/psdmap.h"
#include "core/selectmodify.h"
#include "core/smartadjustment.h"
#include "core/smartobject.h"
#include "core/smartwarp.h"
#include "imagedialogs.h"
#include "imageio.h"
#include "layercompspanel.h"
#include "optionsbar.h"
#include "patternpicker.h"
#include "saveoptions.h"
#include "session.h"
#include "stylepicker.h"
#include "textlayeroptions.h"

#include <QAction>
#include <QColor>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QPoint>
#include <QTimer>
#include <QPointF>
#include <QScopedValueRollback>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QStatusBar>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

bool MainWindow::playPhotoshopTransform(Session* s, const img::atn::Op& op)
{
    using Op = img::atn::Op;
    const int flags = static_cast<int>(op.v[5]);
    const bool outline = flags & Op::Outline;
    const img::Document& d = s->doc();
    if (outline ? !d.hasSelection() : !d.hasActive()) return false;
    const double unit = flags & Op::InPoints ? d.resolution / 72 : 1;
    double dx = op.v[3] * unit, dy = op.v[4] * unit;
    // Perspective : en pourcentage par point du document (mesurée dans Photoshop 28.1, à 72 et 144 ppp)
    const QStringList tilt = QString::fromStdString(op.text).split(QLatin1Char(';'));
    const double dot = d.resolution > 0 ? d.resolution / 72 : 1;
    const double ph = tilt.size() == 2 ? tilt[0].toDouble() / 100 / dot : 0, pv = tilt.size() == 2 ? tilt[1].toDouble() / 100 / dot : 0;
    const bool perspective = ph != 0 || pv != 0;
    const bool moves = op.v[0] == 100 && op.v[1] == 100 && op.v[2] == 0 && !perspective;
    if ((flags & 15) == Op::WithSelection) { // les calques entiers et la sélection, en un seul état (PhotoCraft #27053)
        if (!moves || !s->moveRefusal().isEmpty() || ((flags & Op::Copy) && !s->duplicateForMove())) return false;
        const QPoint by(qRound(dx), qRound(dy));
        const img::Mask outline = d.selection();
        s->moveActiveLayerBy(by.x(), by.y());
        if (!outline.empty()) s->moveOutlineTo(outline, by.x(), by.y(), true);
        s->commitMove(tr("Déplacement"));
        return true;
    }
    if (flags & Op::Copy) {
        if (d.hasSelection()) return false; // Photoshop copie alors les pixels sélectionnés : pas la même commande
        const int before = d.layerCount();
        s->duplicateLayer(QString());
        if (d.layerCount() == before) return false;
    }
    if (!outline && moves && !d.hasSelection() && dx == std::round(dx) && dy == std::round(dy)) {
        if (dx == 0 && dy == 0) return true;
        if (!s->moveRefusal().isEmpty()) return false;
        s->moveActiveLayerBy(static_cast<int>(dx), static_cast<int>(dy));
        s->commitMove(tr("Déplacement"));
        return true;
    }
    if (moves && dx == std::round(dx) && dy == std::round(dy) && d.hasSelection() && !(flags & Op::Copy)) {
        if (dx == 0 && dy == 0) return true;
        if (outline) {
            s->moveOutlineTo(d.selection(), static_cast<int>(dx), static_cast<int>(dy));
            s->endMoveOutline();
            return true;
        }
        // Les pixels sélectionnés, comme l'outil Déplacement ; un objet qu'il refuse passe par la transformation
        if (s->beginMoveSelected(false, s->docColor(toRgba8(tools_.background))).isEmpty()) {
            s->moveSelectedTo(static_cast<int>(dx), static_cast<int>(dy));
            s->endMoveSelected();
            return true;
        }
    }
    const int part = flags & 15;
    if (!outline && !perspective && op.v[0] == 100 && op.v[1] == 100 && std::abs(op.v[2]) == 90 && part == 0 && dx == 0 && dy == 0) {
        s->turnLayer(op.v[2] > 0 ? img::Turn::Rotate90Cw : img::Turn::Rotate90Ccw);
        return true;
    }
    if (!s->beginTransform(outline)) return false;
    // Autour du point de référence du cadre, comme les champs de la barre d'options
    const QRectF r = s->floatingBox();
    static constexpr double places[9][2] = {{.5, .5}, {0, 0}, {1, 0}, {1, 1}, {0, 1}, {.5, 0}, {1, .5}, {.5, 1}, {0, .5}};
    const double x = r.x() + r.width() * places[std::min(part, 8)][0], y = r.y() + r.height() * places[std::min(part, 8)][1];
    const double a = qDegreesToRadians(op.v[2]), c = std::cos(a), sn = std::sin(a), sx = op.v[0] / 100, sy = op.v[1] / 100;
    img::Affine m{c * sx, sn * sx, -sn * sy, c * sy, 0, 0};
    m.tx = x + dx - m.a * x - m.c * y;
    m.ty = y + dy - m.b * x - m.d * y;
    const int shifted = flags / Op::MethodShift;
    const img::Resample method = shifted > 0 ? static_cast<img::Resample>(std::min(shifted - 1, static_cast<int>(img::Resample::Automatic))) : tools_.transformInterpolation();
    if (perspective) {
        // L'échelle et la perspective dans le cadre d'origine, puis la rotation et le décalage. Un coin qui passerait derrière
        // l'horizon : Photoshop refuse aussi.
        for (const double cx : {r.left() - x, r.right() - x})
            for (const double cy : {r.top() - y, r.bottom() - y})
                if (1 + ph * cx + pv * cy < 0.01) {
                    s->endTransform(nullptr, method);
                    return false;
                }
        const img::Homography local{{m.a, m.c, 0, m.b, m.d, 0, ph, pv, 1}}, from{{1, 0, -x, 0, 1, -y, 0, 0, 1}}, to{{1, 0, x + dx, 0, 1, y + dy, 0, 0, 1}};
        const img::Homography whole = to * local * from;
        const bool fits = s->transformTooLarge(whole).isEmpty();
        s->endTransformProjective(whole, method);
        return fits;
    }
    const bool fits = s->transformTooLarge(img::homographyOf(m)).isEmpty();
    s->endTransform(&m, method);
    return fits;
}

std::vector<std::string> MainWindow::actionValues(const img::ActionStep& step) const
{
    // Un effet de la Galerie enregistré par Photoshop prend les couleurs du moment, pas celles de l'étape
    std::vector<std::string> values = step.values;
    // Une correspondance par profil prend l'espace du document où l'étape se joue
    if (const Session* s = step.command.ends_with(".colorLookup") ? currentSession() : nullptr)
        for (std::string& v : values)
            if (const auto a = img::storedSmartAdjustment({v}); a && img::isLookupProfile(a->lutFormat)) v = img::smartAdjustmentValue(img::lookupInSpace(*a, s->doc().color.profile.get()));
    const auto at = std::ranges::find(values, img::psd::kGalleryColors);
    if (at == values.end()) return values;
    values.erase(at);
    auto stack = img::gallery::recorded(values);
    const auto rgb = [](const QColor& c) { return std::array<float, 3>{c.redF(), c.greenF(), c.blueF()}; };
    for (auto& e : stack) {
        e.foreground = rgb(tools_.foreground);
        e.background = rgb(tools_.background);
    }
    for (std::string& v : values)
        if (const size_t hash = v.find('#'); v.starts_with("l:") && hash != std::string::npos && !stack.empty()) v = v.substr(0, hash + 1) + img::gallery::encode(stack);
    return values;
}

// L'outil Recadrage de perspective, ouvert sur le cadre de l'étape : Entrée recadre et l'action continue, Échap, un autre outil
// ou un autre document l'arrêtent (PhotoCraft #18090)
bool MainWindow::playPerspectiveCropSession(const img::Quad& quad, const img::Quad::value_type& center, double width, double height, double resolution)
{
    setTool(Tool::PerspectiveCrop);
    // La taille et la résolution de l'étape remplacent celles des champs, où elles se retouchent
    tools_.perspective.width = {std::round(width), 0}, tools_.perspective.height = {std::round(height), 0};
    tools_.perspective.resolution = std::clamp(resolution, 0.0, ToolState::kPerspectivePpi), tools_.perspective.perCentimeter = false;
    optionsBar_->refresh();
    const QPointer<CanvasWidget> c = currentCanvas();
    c->playPerspectiveCrop(quad, {center});
    QEventLoop loop;
    QTimer watch;
    connect(&watch, &QTimer::timeout, &loop, [&] {
        if (!c || !c->perspectiveQuad() || currentCanvas() != c || tools_.tool != Tool::PerspectiveCrop || actionsPanel_->stopping()) loop.quit();
    });
    watch.start(20);
    loop.exec();
    if (!c) return false;
    const bool cropped = c->perspectivePlayback() && c->perspectivePlayback()->cropped;
    if (c->perspectiveQuad()) c->cancelCrop();
    c->endPerspectivePlayback();
    if (!cropped) actionsPanel_->stop(); // sans l'alerte d'une commande indisponible
    return true;
}

// Le lot d'une étape Traitement par lots, avec les actions du panneau ou du droplet qui se joue (PhotoCraft #17198)
bool MainWindow::playBatch(const img::atn::BatchStep& step)
{
    const auto found = actionsPanel_->actionNamed(img::atn::joined(step.action, step.set));
    if (!found) {
        actionsPanel_->setStepRefusal(tr("L'action « %1 » du traitement par lots est introuvable.").arg(QString::fromStdString(step.action)));
        return false;
    }
    const std::string key = img::atn::joined(found->second.name, found->first);
    if (std::ranges::find(batches_, key) != batches_.end()) {
        actionsPanel_->setStepRefusal(tr("Le traitement par lots « %1 » se relance lui-même.").arg(QString::fromStdString(step.action)));
        return false;
    }
    BatchSettings st;
    st.droplet = found->second;
    st.dropletLibrary = actionsPanel_->library;
    st.inputDir = QString::fromStdString(step.input);
    st.outputDir = QString::fromStdString(step.output);
    st.subfolders = step.subfolders;
    st.overrideOpen = step.overrideOpen, st.overrideSave = step.overrideSave;
    st.suppressOpenDialogs = step.quietOpen, st.suppressProfileWarnings = step.quietProfiles;
    st.destination = static_cast<BatchSettings::Destination>(step.to);
    st.naming = step.naming, st.startSerial = step.startSerial, st.compat = step.compat;
    if (!QFileInfo(st.inputDir).isDir()) {
        actionsPanel_->setStepRefusal(tr("Le dossier source « %1 » est introuvable.").arg(QDir::toNativeSeparators(st.inputDir)));
        return false;
    }
    batches_.push_back(key);
    QStringList errors;
    actionsPanel_->playingFrom(found->first, [&] { runBatch(st, &errors); });
    batches_.pop_back();
    if (!errors.isEmpty()) actionsPanel_->setStepRefusal(errors.first());
    return errors.isEmpty();
}

bool MainWindow::playPhotoshopOp(const img::atn::Op& op, bool dialog)
{
    using Kind = img::atn::Op::Kind;
    const auto rgb = [](double r, double g, double b) {
        return QColor::fromRgbF(static_cast<float>(std::clamp(r, 0.0, 1.0)), static_cast<float>(std::clamp(g, 0.0, 1.0)), static_cast<float>(std::clamp(b, 0.0, 1.0)));
    };
    switch (op.kind) { // sans document
    case Kind::Batch: {
        const auto step = img::atn::batch(op);
        return step && playBatch(*step);
    }
    case Kind::Color: (op.v[0] == 0 ? tools_.foreground : tools_.background) = rgb(op.v[1], op.v[2], op.v[3]); colorsChanged(); return true;
    case Kind::DefaultColors:
        tools_.resetColors();
        colorsChanged();
        return true;
    case Kind::SwapColors: tools_.swapColors(); colorsChanged(); return true;
    case Kind::NewDocument: {
        const auto side = [&](double v) { return static_cast<int>(std::lround(static_cast<int>(op.v[4]) == img::atn::Op::Points ? v * op.v[2] / 72 : v)); };
        const int w = side(op.v[0]), h = side(op.v[1]);
        if (w < 1 || h < 1 || w > 300000 || h > 300000) return false;
        const char fill = static_cast<char>(op.v[3]);
        CanvasWidget* c = newDocument(w, h, fill != 't', fill == 'b' ? tools_.background : QColor(Qt::white), op.v[2]);
        if (!op.text.empty()) c->session()->setUntitledName(QString::fromStdString(op.text));
        updateActions();
        return true;
    }
    case Kind::Open: {
        const auto [path, format] = img::atn::parted(op.text);
        return !path.empty() && openFile(QString::fromStdString(path), QString::fromStdString(format));
    }
    default: break;
    }
    Session* s = idleSession();
    if (!s) return false;
    const img::Document& d = s->doc();
    const int active = d.activeOrNone();
    using Op = img::atn::Op;
    // L'étape de Photoshop et celle d'Imagine se posent comme avec l'outil Texte, selon le mode du document cible.
    const auto placeText = [this, s](img::TextContent text, const QString& label) {
        if (s->textBecomesPixels(text)) paintFlatText(tools_, *s, std::move(text));
        else {
            s->newTextLayer(text);
            s->commit(label);
        }
        return true;
    };
    // Une longueur du document, en pixels
    const auto length = [&d](double v, double u, int side) { const int unit = static_cast<int>(u); return unit == Op::Percent ? v * side / 100 : unit == Op::Points ? v * d.resolution / 72 : v; };
    const auto run = [this](const char* id) {
        updateActions();
        QAction* a = commands_.value(QLatin1String(id));
        if (!a || !a->isEnabled()) return false;
        a->trigger();
        return true;
    };
    // La première couche alpha de ce nom ; sinon −1
    const auto channelNamed = [&d](const std::string& name) {
        for (size_t k = 0; k < d.channels.size(); ++k)
            if (!d.channels[k].quickMask && d.channels[k].name == name) return static_cast<int>(k);
        return -1;
    };
    const auto layerNamed = [&d](const std::string& name, double rank = 0) { // rank : parmi ceux de ce nom, du plus haut
        for (int i = d.layerCount() - 1; i >= 0; --i)
            if (d.layer(i).name == name && --rank < 0) return i;
        return -1;
    };
    const auto pathNamed = [s](const std::string& name) {
        const auto& paths = s->paths();
        const auto at = std::ranges::find_if(paths, [&](const img::NamedPath& p) { return name.empty() ? p.work : !p.work && p.name == name; });
        return at == paths.end() ? -1 : static_cast<int>(at - paths.begin());
    };
    const auto combine = [](double v) { return static_cast<img::Mask::Op>(std::clamp(static_cast<int>(v), 0, 3)); };
    const auto unlocked = [&](int i) { return i >= 0 && !(d.layer(i).allLocks() & img::LockAll); };
    // L'arrière-plan refuse effets et options de fusion : ni étape, ni pièce flottante posée (PhotoCraft 647b145011, b42fce2a6e)
    const auto takesStyle = [&] { return s->canStyle(active) && !d.layer(active).background; };
    // L'opacité ou le fond des calques choisis
    const auto levels = [&d](bool opacity) {
        std::vector<uint8_t> out;
        for (const int i : d.selectedLayers()) out.push_back(opacity ? d.layer(i).opacity : d.layer(i).fillOpacity);
        return out;
    };
    // La couleur d'un Remplir ou d'un Fond du tracé
    const auto fillColor = [&](char content) {
        return content == 'b'   ? tools_.background
               : content == 'w' ? QColor(Qt::white)
               : content == 'k' ? QColor(Qt::black)
               : content == 'g' ? QColor(128, 128, 128)
               : content == 'c' ? opColor(op.text).value_or(tools_.foreground)
                                : tools_.foreground;
    };
    // Derrière et Effacer changent la transparence : une étape Remplir qui la conserve, ou un calque qui la verrouille, les
    // refuse au lieu de ne rien changer (PhotoCraft #16707)
    // En Fondu, l'opacité compte en pour-cent entiers : 50,4 % peint le motif de 50 % (PhotoCraft #17480)
    const auto fillOpacity = [](const img::atn::Op& fill) {
        const bool dissolve = static_cast<img::BlendMode>(static_cast<int>(fill.v[2])) == img::BlendMode::Dissolve;
        return static_cast<float>(dissolve ? std::round(fill.v[1]) : fill.v[1]) / 100.0f;
    };
    const auto refusesAlphaFill = [&](const img::atn::Op& fill) {
        const auto asked = static_cast<img::BlendMode>(static_cast<int>(fill.v[2]));
        if (s->grayTarget() || (asked != img::BlendMode::Behind && asked != img::BlendMode::Clear)) return false;
        const img::Layer* l = s->doc().activeLayer();
        if (fill.v[3] == 0 && !(l && !l->background && l->transparencyLocked())) return false;
        actionsPanel_->setStepRefusal(tr("Derrière et Effacer ne peuvent pas changer une transparence verrouillée ou conservée."));
        return true;
    };
    // « Contour progressif » d'un outil de sélection
    const auto soft = [](img::Mask shape, double feather) { return feather > 0 ? img::featherSelection(shape, static_cast<float>(feather), false) : shape; };
    switch (op.kind) {
    case Kind::LoadChannel: {
        const auto how = combine(op.v[0]);
        switch (static_cast<int>(op.v[1])) {
        case Op::Channel: return s->loadSelection(Session::SelectionSource::Channel, channelNamed(op.text), false, how);
        case Op::Composite: return s->loadSelection(Session::SelectionSource::Color, static_cast<int>(op.v[3]) - 1, false, how);
        case Op::VectorMask: {
            const int i = op.text.empty() ? active : layerNamed(op.text, op.v[2]);
            if (i < 0 || !d.layer(i).vmask) return false;
            s->selectFromVectorMask(i, how);
            return true;
        }
        case Op::Transparency:
        case Op::LayerMask: {
            const int i = op.text.empty() ? active : layerNamed(op.text, op.v[2]);
            const bool mask = static_cast<int>(op.v[1]) == Op::LayerMask;
            const int k = mask ? static_cast<int>(op.v[3]) - 1 : -1;
            if (i < 0 || (mask && (!d.layer(i).mask || k < -1 || k >= d.layer(i).mask->count()))) return false;
            s->selectFromLayer(i, mask, how, k);
            return true;
        }
        case Op::Target: {
            if (s->allInks()) return false; // plusieurs couches : aucune à charger
            if (s->alphaTarget() >= 0) return s->loadSelection(Session::SelectionSource::Channel, s->alphaTarget(), false, how);
            if (s->editingMask()) return s->loadSelection(Session::SelectionSource::LayerMask, 0, false, how);
            if (s->allColorsTargeted()) return s->loadSelection(Session::SelectionSource::Color, -1, false, how);
            const unsigned target = s->colorTarget();
            return std::has_single_bit(target) && s->loadSelection(Session::SelectionSource::Color, std::countr_zero(target), false, how);
        }
        default: return false;
        }
    }
    case Kind::SaveSelection:
        if (std::ranges::any_of(op.v, [](double v) { return v != 0; })) { // avec les options de la boîte Nouvelle couche
            img::AlphaChannel o;
            o.name = op.text;
            o.selectedAreas = op.v[0] != 0;
            o.color = {static_cast<float>(op.v[1]), static_cast<float>(op.v[2]), static_cast<float>(op.v[3])};
            o.opacity = static_cast<float>(op.v[4] / 100);
            return s->saveSelection(o);
        }
        return s->saveSelection(-1, QString::fromStdString(op.text), img::Mask::Op::Replace);
    case Kind::DuplicateChannel: {
        // La couche ciblée, quelle qu'elle soit
        const unsigned colors = s->colorTarget();
        const int k = s->alphaRow();
        const int c = k >= 0                                                                                    ? img::alphaBase(d) + k
                      : s->editingMask()                                                                        ? Session::kMaskChannel
                      : !s->allColorsTargeted() && img::panelColors(d) && std::has_single_bit(colors) ? std::countr_zero(colors)
                                                                                                                : -1;
        if (s->editingFilterMask() || !s->canDuplicateChannel(c)) return false; // le masque filtrant n'est pas une couche
        const QString source = k >= 0                     ? QString::fromStdString(d.channels[static_cast<size_t>(k)].name)
                               : c == Session::kMaskChannel ? tr("%1 Masque").arg(QString::fromStdString(d.layer(active).name))
                               : c < 0                      ? compositeChannelName(d.color.format.mode)
                                                            : colorChannelNames(d.color.format.mode).value(c);
        return s->duplicateChannel(c, op.text.empty() ? tr("%1 copie").arg(source) : QString::fromStdString(op.text));
    }
    case Kind::CopyChannel: {
        const auto [names, document] = img::atn::parted(op.text);
        const auto [name, source] = img::atn::parted(names);
        int c = Session::kMaskChannel;
        switch (static_cast<int>(op.v[0])) {
        case Op::MaskOfLayer: break;
        case Op::ColorOf:
            if (static_cast<int>(op.v[2]) != static_cast<int>(d.color.format.mode)) return false;
            c = static_cast<int>(op.v[1]);
            if (c < -1 || c >= img::panelColors(d)) return false;
            break;
        default: {
            const bool quick = op.v[0] == Op::QuickMask;
            int rank = quick ? 0 : static_cast<int>(op.v[1]);
            const auto at = std::ranges::find_if(d.channels, [&](const img::AlphaChannel& a) { return a.quickMask == quick && (quick || a.name == source) && --rank < 0; });
            if (at == d.channels.end()) return false;
            c = img::alphaBase(d) + static_cast<int>(at - d.channels.begin());
        }
        }
        Session* to = op.v[4] == Op::ThisDocument ? s : nullptr;
        if (op.v[4] == Op::OpenDocument) {
            const std::vector<Session*> open = channelTargets(s);
            const auto at = std::ranges::find_if(open, [&](const Session* one) { return one != s && one->title().toStdString() == document; });
            if (at == open.end()) return false;
            to = *at;
        }
        if (!copyChannel(s, c, QString::fromStdString(name), op.v[3] != 0, to)) return false;
        updateActions();
        return true;
    }
    case Kind::DeleteChannel: {
        if (op.text.empty() && s->alphaRow() < 0) return s->editingMask() && run("layer.layerMask.delete");
        return s->deleteChannel(op.text.empty() ? s->alphaRow() : channelNamed(op.text));
    }
    case Kind::SplitChannels: return splitChannels();
    case Kind::MergeSpot: { // sans couche alpha ciblée, la première encre (PhotoCraft)
        if (!op.text.empty()) return s->mergeSpotChannel(channelNamed(op.text));
        const auto first = std::ranges::find_if(d.channels, &img::AlphaChannel::spot);
        return s->mergeSpotChannel(s->alphaRow() >= 0 ? s->alphaRow() : static_cast<int>(first - d.channels.begin()));
    }
    case Kind::ChannelOptions:
    case Kind::RenameChannel: {
        const int k = s->alphaRow();
        if (k < 0 || d.channels[static_cast<size_t>(k)].quickMask) return false;
        img::AlphaChannel options = d.channels[static_cast<size_t>(k)];
        options.name = op.text;
        if (op.kind == Kind::ChannelOptions) {
            options.selectedAreas = op.v[0] != 0;
            for (size_t c = 0; c < 3; ++c) options.color[c] = static_cast<float>(op.v[c + 1]);
            options.opacity = static_cast<float>(op.v[4] / 100);
        }
        return s->setChannelOptions(k, options, tr("Options de couche"));
    }
    case Kind::SelectChannel: {
        if (!op.text.empty()) {
            const int k = channelNamed(op.text);
            if (k < 0) return false;
            s->selectChannel(img::alphaBase(d) + k, op.v[2] != 0);
            return true;
        }
        // La couche composite existe dans tous les modes
        if (op.v[0] >= 0 && static_cast<int>(op.v[1]) != static_cast<int>(d.color.format.mode)) return false;
        s->selectChannel(static_cast<int>(op.v[0]), op.v[2] != 0);
        s->setEditingMask(false); // la cible redevient les pixels, comme au panneau
        return true;
    }
    case Kind::ColorChannel:
        s->setChannelVisible(static_cast<int>(op.v[0]), op.v[1] != 0);
        return true;
    case Kind::MoveChannel: {
        const int k = channelNamed(op.text);
        return k >= 0 && (k == static_cast<int>(op.v[0]) || s->moveChannel(k, static_cast<int>(op.v[0])));
    }
    case Kind::MaskEdit: {
        if (!s->hasMask()) return false;
        using Edit = recorder::Op;
        const int count = d.layer(active).mask->count();
        const int k = op.v[2] < 0 ? d.chosenMaskIndex() : static_cast<int>(op.v[2]);
        if (k >= count) return false;
        const bool on = op.v[1] != 0;
        const img::LayerMask& mask = d.layer(active).mask->at(k);
        switch (static_cast<int>(op.v[0])) {
        case Edit::MaskChosen:
            if (s->alphaTarget() >= 0) s->selectChannel(-1, false);
            s->chooseMask(k);
            return s->editingMask();
        case Edit::MaskOperation: {
            if (op.v[1] < 0 || op.v[1] > static_cast<int>(img::MaskOp::Exclude)) return false;
            const auto to = static_cast<img::MaskOp>(static_cast<int>(op.v[1]));
            return mask.op == to || s->setMaskOp(to);
        }
        case Edit::MaskInverted: return mask.inverted == on || s->setMaskInverted(on);
        case Edit::MaskMoved: return s->moveMask(static_cast<int>(op.v[1]));
        case Edit::MaskNamed: return mask.name == op.text || s->renameMask(QString::fromStdString(op.text));
        case Edit::MaskDynamic: {
            const auto dynamic = img::readDynamicSettings(op.text);
            return dynamic && mask.dynamic && s->setDynamicMask(*dynamic, true).isEmpty();
        }
        case Edit::MaskEnabled: s->setMaskEnabled(on, active, k); return true;
        case Edit::MaskLinked: s->setMaskLinked(on, active, k); return true;
        default: return false;
        }
    }
    case Kind::PropertyLink: {
        if (active < 0) return false;
        if (op.v[0] < 0) return s->leavePropertyLink();
        const auto parts = static_cast<uint16_t>(static_cast<int>(op.v[0]) & img::ShareAll);
        const img::PropertyLink now = d.layer(active).shared;
        return s->linkByProperty(parts) || (parts && now.parts == parts); // déjà lié ainsi
    }
    case Kind::FillFrame: {
        const int frame = layerNamed(op.text, op.v[0]);
        return active >= 0 && frame >= 0 && d.layer(frame).frame && s->fillFrame(d.layer(frame).uid, d.layer(active).uid, op.v[1] != 0);
    }
    case Kind::MoveMask: {
        const auto [source, name] = img::atn::parted(op.text);
        const int from = source.empty() ? active : layerNamed(source, op.v[1]), to = layerNamed(name, op.v[2]), how = static_cast<int>(op.v[0]);
        return from >= 0 && to >= 0 && s->dropMask(how & 1, from, to, how & 2);
    }
    case Kind::TargetMask:
        if (op.v[0] == 1 && !s->hasMask()) return false;
        if (s->alphaTarget() >= 0) s->selectChannel(-1, false);
        if (op.v[0] == 2) {
            s->setEditingVectorMask(true);
            return s->editingVectorMask();
        }
        s->setEditingMask(op.v[0] != 0);
        return true;
    case Kind::ShowChannel: {
        const int k = channelNamed(op.text);
        if (k < 0) return false;
        s->setChannelVisible(img::alphaBase(d) + k, op.v[0] != 0);
        return true;
    }
    case Kind::NewChannel: {
        img::AlphaChannel c;
        c.name = op.text.empty() ? s->nextChannelName().toStdString() : op.text;
        c.selectedAreas = op.v[0] != 0;
        for (size_t k = 0; k < 3; ++k) c.color[k] = static_cast<float>(op.v[k + 1]);
        c.opacity = static_cast<float>(op.v[4] / 100);
        return s->newChannel(c);
    }
    case Kind::DeleteLayer: {
        const int i = layerNamed(op.text);
        if (i < 0) return false;
        s->setActiveLayer(i);
        if (!s->activeIsGroup()) return run("layer.delete");
        s->removeLayer(true); // et son contenu, sans la question de la commande
        return true;
    }
    case Kind::NewLayer: {
        if (!s->layerModeRefusal().isEmpty()) return false;
        const auto mode = static_cast<img::BlendMode>(static_cast<int>(op.v[0]));
        std::optional<img::Rgba8> neutral;
        if (op.v[3] != 0) {
            const auto n = neutralColor(mode);
            if (!n) return false;
            neutral = n->first;
        }
        s->newLayer(QString::fromStdString(op.text), std::clamp(static_cast<int>(op.v[4]), 0, 11), mode, qRound(op.v[1]), op.v[2] != 0, neutral);
        return true;
    }
    case Kind::NewFill: {
        auto content = img::atn::fill(op);
        if (!content && img::atn::parted(op.text).second.empty()) { // sans couleur : celle de premier plan
            content.emplace();
            const QColor c = tools_.foreground;
            content->color = {c.redF(), c.greenF(), c.blueF()};
        }
        if (!content) return false;
        const bool pattern = content->kind == img::FillContent::Kind::Pattern;
        const QString kind = content->kind == img::FillContent::Kind::Gradient ? tr("Dégradé") : pattern ? tr("Motif") : tr("Couleur unie");
        if (pattern && content->patternPixels.empty()) { // nommé : celui de la bibliothèque ; sans nom : le premier
            const auto& groups = PatternLibrary::instance().groups();
            const auto group = std::ranges::find_if(groups, [](const img::PatternGroup& g) { return !g.items.empty(); });
            const img::Pattern* p = !content->patternName.empty() ? PatternLibrary::instance().find(content->patternName) : group != groups.end() ? &group->items.front() : nullptr;
            if (!p) return false;
            setFillPattern(*content, *p);
        }
        if (!content->inks.all().empty() && d.color.format.mode != img::ColorMode::Cmyk) content->inks = {};
        img::toneFillGradient(*content, d.color);
        const std::string name = img::atn::parted(op.text).first;
        auto mode = static_cast<img::BlendMode>(static_cast<int>(op.v[0]));
        QString called = name.empty() ? nextLayerName(d, kind) : QString::fromStdString(name);
        double opacity = op.v[1], color = op.v[4];
        // Le calque vide actif reçoit le motif et garde ce que l'étape laisse par défaut (PhotoCraft, insert_fill_layer)
        const int empty = pattern ? d.emptyPixelLayer() : -1;
        const uint8_t kept = empty >= 0 ? d.layer(empty).opacity : uint8_t(255);
        const bool keeps = empty >= 0 && opacity == 100;
        if (empty >= 0) {
            const img::Layer& l = d.layer(empty);
            if (name.empty() && !s->defaultLayerName(l.name)) called = QString::fromStdString(l.name);
            if (mode == img::BlendMode::Normal) mode = l.blend;
            if (color == 0) color = l.color;
        }
        const int at = s->newContentLayer(
            [&](img::Layer& l) {
                l.fill = std::make_shared<const img::FillContent>(*content);
                l.clipped = op.v[2] != 0 && d.layerCount() > 1;
                l.color = static_cast<uint8_t>(std::clamp(color, 0.0, 11.0));
                if (!pattern) return;
                // Placé dans le document, pas dans le cadre du masque
                if (const auto anchor = img::patternAnchor(l, d.bounds())) {
                    img::FillContent f = *l.fill;
                    f.patternX -= static_cast<float>((*anchor)[0]);
                    f.patternY -= static_cast<float>((*anchor)[1]);
                    l.fill = std::make_shared<const img::FillContent>(std::move(f));
                }
            },
            called, kind, mode, qRound(opacity), false, true, empty >= 0);
        if (keeps) s->doc().layer(at).opacity = kept;
        s->commit(tr("Nouveau calque %1").arg(kind));
        if (s->hasMask()) s->setEditingMask(true); // l'étape suivante, « Nuages » par exemple, vise le masque
        return true;
    }
    case Kind::Guide:
        s->addGuide({op.v[0] != 0, length(op.v[1], op.v[2], op.v[0] != 0 ? d.width() : d.height()), std::nullopt}, tr("Nouveau repère"));
        return true;
    case Kind::GuideLayout: {
        img::GuideLayout l;
        l.columns = static_cast<int>(op.v[0]);
        l.rows = static_cast<int>(op.v[2]);
        l.gutter = length(op.v[1], op.v[5], d.width());
        l.rowGutter = length(op.v[3], op.v[5], d.height());
        l.clear = op.v[4] != 0;
        std::string why;
        auto guides = img::layoutGuides(l, d.bounds(), d.guides, why);
        if (guides) s->setGuides(std::move(*guides), tr("Nouvelle disposition de repères"));
        return guides.has_value();
    }
    case Kind::Group: return s->groupSelected(QString::fromStdString(op.text));
    case Kind::Crop: {
        Session::CropOptions o;
        o.fitArtboard = false;
        o.deletePixels = (static_cast<int>(op.v[5]) & 1) || s->cropAlwaysDeletes();
        o.contentAware = (static_cast<int>(op.v[5]) & 2) && s->contentAwareCropRefusal().isEmpty();
        o.fitArtboard = static_cast<int>(op.v[5]) & 4;
        o.fill = s->docColor(toRgba8(tools_.background));
        o.resample = tools_.imageInterpolation;
        if (const QStringList to = QString::fromStdString(op.text).split(QLatin1Char(';')); to.size() == 3) {
            o.target = QSize(std::clamp(to[0].toInt(), 1, 300000), std::clamp(to[1].toInt(), 1, 300000));
            o.resolution = to[2].toDouble();
        }
        const auto edge = [&](size_t k) { return op.v[4] == 0 ? std::round(op.v[k]) : op.v[k]; };
        s->cropFrame({edge(1), edge(0), edge(3), edge(2), op.v[4]}, o);
        return true;
    }
    case Kind::Transform: return playPhotoshopTransform(s, op);
    case Kind::Distort: {
        const QStringList n = QString::fromStdString(op.text).split(QLatin1Char(';'));
        const int flags = static_cast<int>(op.v[0]);
        const bool outline = flags & Op::Outline;
        if (n.size() != 9 || (outline ? !d.hasSelection() : !d.hasActive())) return false;
        img::Homography local;
        for (size_t k = 0; k < 9; ++k) local.m[k] = n[static_cast<qsizetype>(k)].toDouble();
        if (!s->beginTransform(outline)) return false;
        const QRectF r = s->floatingBox();
        const double x = r.center().x(), y = r.center().y();
        const img::Resample method = flags >= Op::MethodShift ? static_cast<img::Resample>(std::min(flags / Op::MethodShift - 1, static_cast<int>(img::Resample::Automatic))) : tools_.transformInterpolation();
        // Sur un cadre plus grand, un coin peut passer derrière l'horizon
        for (const double cx : {r.left() - x, r.right() - x})
            for (const double cy : {r.top() - y, r.bottom() - y})
                if (local.m[6] * cx + local.m[7] * cy + local.m[8] < 0.01) {
                    s->endTransform(nullptr, method);
                    return false;
                }
        s->endTransformProjective(img::Homography{{1, 0, x, 0, 1, y, 0, 0, 1}} * local * img::Homography{{1, 0, -x, 0, 1, -y, 0, 0, 1}}, method);
        return true;
    }
    case Kind::Warp:
    case Kind::PuppetWarp:
    case Kind::PerspectiveWarp: {
        // En pixels du document, comme dans PhotoCraft : l'étape ne suit pas le cadre du calque où elle se joue
        const int flags = static_cast<int>(op.v[5]);
        const img::Resample method = img::offeredTransformMethod(d, flags >= Op::MethodShift ? static_cast<img::Resample>(std::min(flags / Op::MethodShift - 1, static_cast<int>(img::Resample::Automatic))) : tools_.transformInterpolation());
        if (op.kind == Kind::Warp) {
            const bool outline = flags & Op::Outline;
            const auto warp = img::atn::warp(op);
            if (!warp || (outline ? !d.hasSelection() : !d.hasActive())) return false;
            // Un calque à la fois ; un texte ne prend que les styles de Déformer le texte
            if (!outline && !s->transformMembers().empty()) return false;
            const bool type = !outline && d.activeLayer()->text && !s->maskTransformTarget();
            if (type && (d.hasSelection() || d.activeLayer()->text->has(img::TextContent::FauxBold) || warp->style == img::WarpStyle::Custom)) return false;
            if (!s->beginTransform(outline)) return false;
            if (type) {
                if (const QString why = s->typeWarpRefusal(*warp); !why.isEmpty()) {
                    s->endTransform(nullptr, method);
                    actionsPanel_->setStepRefusal(why);
                    return false;
                }
                const bool bent = s->endTransformType(*warp, 0, 0);
                return bent || warp->isIdentity() || warp->style == img::WarpStyle::Cylinder;
            }
            // Sur un objet dynamique déjà déformé, elle remplace sa déformation, ou la retire si elle est plane (PhotoCraft) ; la
            // grille d'un objet tourné se reconnaît à sa boîte
            if (const img::StoredWarp* stored = s->storedWarp()) {
                s->endTransformStoredWarp(*warp, stored->overSource && warp->style == img::WarpStyle::Custom && warp->bounds == stored->warp.bounds);
                return true;
            }
            if (warp->isIdentity()) {
                s->endTransform(nullptr, method);
                return false;
            }
            s->endTransformWarp(*warp, method, {}, tools_.imageInterpolation == img::Resample::Nearest);
            return true;
        }
        if (!s->canPuppetWarp(op.kind == Kind::PerspectiveWarp)) return false;
        const bool object = d.activeLayer()->smart != nullptr;
        if (op.kind == Kind::PerspectiveWarp) {
            const auto planes = img::atn::planes(op);
            if (!planes || img::perspectiveIdentity(*planes) ||
                !(object ? s->beginSmartWarp(QLatin1String(img::kPerspectiveFilter), -1) : s->beginTransform(false, true))) return false;
            s->endTransformPerspective(*planes, method);
            return true;
        }
        const auto warp = img::atn::puppet(op);
        if (!warp || warp->isIdentity() || !(object ? s->beginSmartWarp(QLatin1String(img::kPuppetFilter), -1) : s->beginTransform(false, false, false, false, true))) return false;
        const bool meshed = !img::buildPuppetMesh(s->floatingSource(), warp->density, warp->expansion).tris.empty();
        s->endTransformPuppet(*warp, method); // sans pixel assez opaque, il rend le calque tel quel
        return meshed;
    }
    case Kind::PathTransform: {
        const auto t = img::atn::pathTransform(op);
        if (!t) return false;
        const bool axes = t->target == Op::SymmetryAxes;
        const int index = t->target == Op::LayerPath ? Session::kLayerPath : axes ? -1 : pathNamed(t->target == Op::WorkPath ? std::string() : t->name);
        const img::Path* path = index == -1 ? nullptr : s->pathAt(index);
        if (axes ? !t->knots.empty() || !s->symmetry() || (t->warp && s->symmetry()->mode != img::SymmetryMode::Path) : !path) return false;
        for (const auto& [sub, knot] : t->knots) // un autre tracé peut avoir moins de points
            if (sub >= static_cast<int>(path->subpaths.size()) || knot >= static_cast<int>(path->subpaths[static_cast<size_t>(sub)].knots.size())) return false;
        if (t->matrix && !t->matrix->inverted()) return false;
        if (!(axes ? s->beginSymmetryTransform() : s->beginPathTransform(index, t->knots))) return false;
        const img::Resample method = tools_.transformInterpolation();
        if (t->warp) {
            s->endTransformWarp(*t->warp, method, {}, false);
        } else if (const auto& m = t->matrix->m; m[6] == 0 && m[7] == 0) {
            const img::Affine a{m[0] / m[8], m[3] / m[8], m[1] / m[8], m[4] / m[8], m[2] / m[8], m[5] / m[8]};
            s->endTransform(&a, method);
        } else {
            s->endTransformProjective(*t->matrix, method);
        }
        return true;
    }
    case Kind::EditPath: {
        auto edit = img::atn::pathEdit(op);
        if (!edit) return false;
        int index = Session::kLayerPath;
        const QString label = edit->label.empty() ? tr("Modifier le tracé") : QString::fromStdString(edit->label);
        if (edit->target == Op::LayerPath && s->hasTypePath()) return unlocked(active) && s->replaceTypePath(std::move(edit->path), label);
        if (edit->target == Op::LayerPath) {
            if (!s->hasLayerPath() || !unlocked(active)) return false;
        } else if (index = pathNamed(edit->target == Op::WorkPath ? std::string() : edit->name); index < 0) {
            // PhotoCraft (path.set) crée le tracé qui manque
            if (edit->target == Op::WorkPath) return s->workPathFromPath(std::move(edit->path), QString::fromStdString(edit->label), false);
            index = s->newPath(QString::fromStdString(edit->name));
        }
        s->setActivePath(index);
        *s->pathAt(index) = std::move(edit->path);
        s->pathEdited(label, true, false);
        return true;
    }
    case Kind::EditFill: {
        if (active < 0 || !d.layer(active).fill || d.layer(active).pixelsLocked()) return false;
        const img::FillContent was = *d.layer(active).fill;
        const bool pattern = op.v[0] != 0;
        if (was.kind != (pattern ? img::FillContent::Kind::Pattern : img::FillContent::Kind::Solid)) return false;
        img::FillContent f = was;
        if (!pattern) {
            const auto c = img::atn::editedColor(op, d.color.cmyk);
            if (!c) return false;
            f.color = c->color;
            f.inks = d.color.format.mode == img::ColorMode::Cmyk ? c->inks : img::ExactInks{};
        } else {
            const auto kept = [](double v) { return v == Op::kKept; };
            if (!op.text.empty()) {
                const img::Pattern* p = PatternLibrary::instance().find(op.text);
                if (!p) return false;
                setFillPattern(f, *p);
            }
            if (!kept(op.v[1])) f.scale = static_cast<float>(std::clamp(op.v[1], 1.0, 1000.0) / 100);
            if (!kept(op.v[2])) f.patternAngle = static_cast<float>(std::clamp(op.v[2], -180.0, 180.0));
            img::Layer moved = d.layer(active);
            const auto anchor = img::patternAnchor(moved, d.bounds());
            if (!kept(op.v[3])) f.align = op.v[3] != 0;
            moved.fill = std::make_shared<const img::FillContent>(f);
            if (!kept(op.v[3])) img::keepPatternTiles(moved, anchor, d.bounds()); // les carreaux restent où ils sont
            f = *moved.fill;
            if (!kept(op.v[4])) {
                const auto at = img::patternAnchor(moved, d.bounds()).value_or(std::array<int, 2>{0, 0});
                f.patternX = static_cast<float>(op.v[4] - at[0]);
                f.patternY = static_cast<float>(op.v[5] - at[1]);
            }
        }
        if (!img::atn::editFillOp(was, {0, 0}, f, {0, 0})) return true; // rien ne change : pas d'état
        s->setLayerFill(active, f);
        s->commit(f.kind == img::FillContent::Kind::Solid ? tr("Modifier le calque de remplissage de couleur") : tr("Modifier le calque de remplissage"));
        return true;
    }
    case Kind::GradientPreset: {
        const auto preset = img::atn::gradientPreset(op);
        if (!preset) return false;
        if (op.v[0] == 0) return !gradientFillLocked() && gradientPresetClicked(*preset);
        const auto rgb = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
        return s->dropGradient(*preset, {static_cast<int>(op.v[1]), static_cast<int>(op.v[2])}, rgb(tools_.foreground), rgb(tools_.background)) >= 0;
    }
    case Kind::Symmetry: {
        const int mode = static_cast<int>(op.v[1]);
        switch (static_cast<int>(op.v[0])) {
        case Op::SymmetryOff: return s->disableSymmetry();
        case Op::SymmetryPreset: {
            if (mode >= Op::SymmetryCurves && mode <= Op::SymmetryCurves + static_cast<int>(img::SymmetryCurve::Parallel))
                return s->newSymmetryCurve(static_cast<img::SymmetryCurve>(mode - Op::SymmetryCurves));
            if (mode < 0 || mode >= static_cast<int>(img::SymmetryMode::Path)) return false;
            auto chosen = img::Symmetry::forDocument(static_cast<img::SymmetryMode>(mode), d.width(), d.height());
            const auto range = img::Symmetry::axesRange(chosen.mode);
            chosen.axes = std::clamp(static_cast<int>(op.v[2]), range[0], range[1]);
            return s->newSymmetryPath(chosen);
        }
        case Op::SymmetryOfPath: return s->makeSymmetryPath(s->activePath());
        case Op::SymmetryLast: return s->restoreSymmetry();
        case Op::SymmetryHide:
            if (!s->symmetry()) return false;
            s->setSymmetryHidden(mode != 0);
            return true;
        default: return false;
        }
    }
    case Kind::GradientEdit: {
        CanvasWidget* c = currentCanvas();
        return c && c->session() == s && c->playGradient(op);
    }
    case Kind::FilterVisible: {
        const int i = op.text.empty() ? active : layerNamed(op.text, op.v[3]);
        const int filter = static_cast<int>(op.v[0]);
        const auto state = [&](const img::SmartObject& sm) { return filter < 0 ? sm.filtersEnabled : sm.filters[static_cast<size_t>(filter)].visible; };
        if (i < 0 || !d.layer(i).smart || d.layer(i).smart->filters.empty() || filter >= static_cast<int>(d.layer(i).smart->filters.size())) return false;
        setSmartFilterVisible(i, filter, op.v[2] != 0);
        return state(*d.layer(i).smart) == (op.v[2] != 0);
    }
    case Kind::QuickSelect:
    case Kind::ObjectSelect: {
        const bool quick = op.kind == Kind::QuickSelect;
        if (!CanvasWidget::formatRefusal(quick ? Tool::QuickSelection : Tool::ObjectSelection, d.color.format).isEmpty()) return false;
        std::vector<QPointF> at;
        for (const auto& p : img::atn::points(op.text)) at.emplace_back(p[0], p[1]);
        if (at.empty()) return false;
        // Sans sélection, Soustraire de la Sélection rapide en commence une (PhotoCraft)
        const img::Mask::Op how = quick && static_cast<int>(op.v[0]) == Op::Subtract && !d.hasSelection() ? img::Mask::Op::Replace : combine(op.v[0]);
        const int flags = static_cast<int>(op.v[quick ? 2 : 1]);
        if (quick) return s->quickSelection(at, static_cast<float>(std::clamp(op.v[1], 1.0, 5000.0)), flags & 1, how, flags & 2);
        const bool all = flags & Op::SampleAll, hard = flags & Op::HardEdge;
        if (flags & Op::AtPoint) return s->objectSelectionAt(at.front(), all, how, hard);
        if (flags & Op::Lassoed) return s->objectSelection(QRect(), at, all, how, flags & Op::ObjectSubtract, hard);
        return at.size() == 2 && s->objectSelection(QRect(at[0].toPoint(), QSize(qRound(at[1].x() - at[0].x()), qRound(at[1].y() - at[0].y()))), {}, all, how, flags & Op::ObjectSubtract, hard);
    }
    case Kind::PerspectiveCrop: {
        const QStringList n = QString::fromStdString(op.text).split(QLatin1Char(';'));
        if (n.size() != 8 && n.size() != 10) return false;
        const auto at = [&](size_t k) { return n[static_cast<qsizetype>(k)].toDouble() * (op.v[3] != 0 ? d.resolution / 72 : 1); };
        img::Quad q;
        for (size_t k = 0; k < 4; ++k) q[k] = {at(2 * k), at(2 * k + 1)};
        if (!img::convexQuadAnyWinding(q)) return false;
        const auto center = n.size() == 10 ? img::Quad::value_type{at(8), at(9)} : img::Quad::value_type{d.width() / 2.0, d.height() / 2.0};
        if (dialog && currentCanvas() && currentCanvas()->session() == s) return playPerspectiveCropSession(q, center, op.v[0], op.v[1], op.v[2]);
        // Une taille absente vient de la perspective, autour du centre optique ; une seule garde ses proportions
        const auto [fw, fh] = img::quadFreeSize(q, center);
        double w = op.v[0], h = op.v[1];
        if (w <= 0 && h <= 0) w = fw, h = fh;
        else if (h <= 0) h = w * fh / fw;
        else if (w <= 0) w = h * fw / fh;
        w = std::max(1.0, std::round(w)), h = std::max(1.0, std::round(h));
        if (!(w <= 300000 && h <= 300000)) return false;
        return s->perspectiveCrop(q, static_cast<int>(w), static_cast<int>(h), s->docColor(toRgba8(tools_.background)), tools_.transformInterpolation(), std::clamp(op.v[2], 0.0, ToolState::kPerspectivePpi));
    }
    case Kind::Bucket: {
        if (!currentCanvas() || currentCanvas()->isStroking() || !canPaint(s) || s->targetLocked()) return false;
        const QPoint at(static_cast<int>(std::floor(length(op.v[0], op.v[2], d.width()))), static_cast<int>(std::floor(length(op.v[1], op.v[2], d.height()))));
        const int flags = static_cast<int>(op.v[4]);
        const auto [mode, name] = img::atn::parted(op.text);
        const img::Pattern* pattern = !(flags & Op::WithPattern) ? nullptr : name.empty() ? &tools_.pattern : PatternLibrary::instance().find(name);
        if (!s->docRect().contains(at) || ((flags & Op::WithPattern) && !pattern)) return false;
        img::FillOptions options;
        options.opacity = static_cast<float>(std::clamp(op.v[5], 0.0, 100.0)) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(std::clamp(QString::fromStdString(mode).toInt(), 0, static_cast<int>(img::BlendMode::Clear))), s->targetHasTransparency(), true);
        return s->bucketFill(at, s->docColor(toToolColor(tools_.foreground)), qRound(op.v[3]), !(flags & Op::Scattered), flags & Op::Smooth, flags & Op::Merged, options, pattern);
    }
    case Kind::PaintStroke: {
        CanvasWidget* c = currentCanvas();
        return c && c->session() == s && canPaint(s) && c->playTape(op.text);
    }
    case Kind::AddText: {
        const auto bytes = img::base64Decode(op.text);
        img::Document own;
        std::string error;
        if (!bytes || !img::decodeDocument(bytes->data(), bytes->size(), own, error)) return false;
        const auto from = std::ranges::find_if(own.layers(), [](const img::Layer& l) { return l.text != nullptr; });
        if (from == own.layers().end()) return false;
        img::TextContent t = *from->text;
        if (op.v[2] != 0) { // un autre texte pour le calque actif, à sa place
            if (active < 0 || !d.layer(active).text || !unlocked(active)) return false;
            s->changeActiveText(
                [&](const img::TextContent& was) {
                    img::TextContent to = t;
                    to.m = was.m;
                    return to;
                },
                tr("Modifier le calque de texte"));
            return true;
        }
        const double k = own.resolution > 0 && d.resolution > 0 ? d.resolution / own.resolution : 1;
        for (size_t i = 0; i < 4; ++i) t.m[i] *= k;
        t.m[4] = std::round(op.v[0] * d.width() / 100), t.m[5] = std::round(op.v[1] * d.height() / 100);
        return placeText(std::move(t), tr("Calque de texte"));
    }
    case Kind::Style: {
        const auto style = img::atn::style(op);
        if (!style || !takesStyle() || s->effectsLocked(active)) return false;
        if (op.v[0] != 0 || op.v[2] != 0) { // l'éclairage global du document, dans le même état
            img::GlobalLight light = d.light;
            if (op.v[0] != 0) light.angle = static_cast<float>(op.v[1]);
            if (op.v[2] != 0) light.altitude = static_cast<float>(op.v[3]);
            s->setGlobalLight(light, QString());
        }
        return s->setLayerStyle(active, *style, tr("Style de calque"));
    }
    case Kind::StylePreset:
        for (const img::StyleGroup& g : StyleLibrary::instance().groups())
            for (const img::StylePreset& p : g.items)
                if (p.name == op.text) return s->applyStylePreset(p, op.v[0] != 0);
        return false;
    case Kind::LayerFill: {
        if (!unlocked(active) || d.layer(active).group) return false;
        const auto was = levels(false);
        s->setSelectedFillOpacity(qRound(op.v[0]));
        if (levels(false) != was) s->commitLayerFillOpacity();
        return true;
    }
    case Kind::LayerColor:
        if (active < 0) return false;
        s->setLayerColor(std::clamp(static_cast<int>(op.v[0]), 0, 7));
        return true;
    case Kind::Reorder: {
        const int ref = op.text.empty() ? -1 : layerNamed(op.text, op.v[0]);
        if (active < 0 || (ref < 0 && !op.text.empty()) || (op.v[1] != 0 && !d.isGroup(ref))) return false;
        return s->moveSelectedBlocks(ref, op.v[1] != 0, ref < 0 ? 0 : op.v[1] != 0 ? d.depth(ref) + 1 : std::min(static_cast<int>(op.v[2]), d.depth(ref)), op.v[3] != 0);
    }
    case Kind::EffectVisible: {
        const int i = op.text.empty() ? active : layerNamed(op.text, op.v[3]);
        if (i < 0 || !d.layer(i).style) return false;
        int effect = -1;
        if (op.v[0] >= 0) {
            double rank = op.v[1];
            const auto& items = d.layer(i).style->items;
            for (size_t k = 0; k < items.size() && effect < 0; ++k)
                if (static_cast<int>(items[k].kind) == static_cast<int>(op.v[0]) && --rank < 0) effect = static_cast<int>(k);
            if (effect < 0) return false;
        }
        return s->setEffectVisible(i, effect, op.v[2] != 0);
    }
    case Kind::SelectPath: {
        const int to = !op.text.empty() || op.v[0] == 0 ? pathNamed(op.text) : op.v[0] == 2 ? Session::kLayerPath : -1;
        if (to == -1 && (!op.text.empty() || op.v[0] != 1)) return false;
        if (to == Session::kLayerPath && !s->hasLayerPath()) return false;
        s->setActivePath(to);
        return true;
    }
    case Kind::NewPath: s->newPath(op.text.empty() ? s->nextPathName() : QString::fromStdString(op.text)); return true;
    case Kind::SavePath: {
        const int work = pathNamed({});
        if (work < 0) return false;
        s->savePath(work, op.text.empty() ? s->nextPathName() : QString::fromStdString(op.text));
        return true;
    }
    case Kind::RenamePath:
    case Kind::DuplicatePath:
    case Kind::DeletePath: {
        const int i = s->activePath();
        if (i < 0) return false;
        const auto& path = s->paths()[static_cast<size_t>(i)];
        if (op.kind == Kind::DeletePath) s->deletePath(i);
        else if (op.kind == Kind::RenamePath) {
            if (path.work) return false;
            s->renamePath(i, QString::fromStdString(op.text));
        } else {
            s->duplicatePath(i, QString::fromStdString(op.text));
        }
        return true;
    }
    case Kind::ClippingPath: {
        const int i = op.text.empty() ? -1 : pathNamed(op.text);
        return (i >= 0 || op.text.empty()) && (s->setClippingPath(i, op.v[0]) || true);
    }
    case Kind::PathSelection: return s->pathAt(s->activePath()) && s->selectionFromPath(s->activePath(), op.v[1], op.v[2] != 0, combine(op.v[0]));
    case Kind::WorkPath: return d.hasSelection() && s->workPathFromSelection(op.v[0]);
    case Kind::SetPath: {
        auto path = img::atn::path(op);
        return path && s->workPathFromPath(std::move(*path), tr("Définir le tracé de travail"));
    }
    case Kind::FillPath: {
        const int i = s->activePath();
        if (!currentCanvas() || currentCanvas()->isStroking() || !s->pathAt(i) || !canPaint(s)) return false;
        const char content = static_cast<char>(op.v[0]);
        const img::Pattern* pattern = content != 'p' ? nullptr : op.text.empty() ? &tools_.pattern : PatternLibrary::instance().find(op.text);
        if (content == 'p' && !pattern) return false;
        img::FillOptions options;
        options.opacity = static_cast<float>(op.v[1]) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(static_cast<int>(op.v[2])), !s->grayTarget() && s->targetHasTransparency(), !s->grayTarget());
        options.preserveTransparency = op.v[3] != 0;
        options.halfGray = content == 'g';
        const bool own = content == 'f' || content == 'b';
        if (own) options.exact = tools_.pickedValues(content == 'b', d.color.format.mode);
        const QScopedValueRollback tool(s->toolColors, own);
        return s->fillPath(i, toToolColor(fillColor(content)), options, op.v[4], op.v[5] != 0, pattern);
    }
    case Kind::StrokePath: {
        CanvasWidget* c = currentCanvas();
        return c && c->session() == s && s->pathAt(s->activePath()) && strokePathRefusal(s).isEmpty() && canPaint(s) && c->strokePath(s->pathForPainting(s->activePath(), {}), static_cast<Tool>(static_cast<int>(op.v[0])), op.v[1] != 0);
    }
    case Kind::SelectSnapshot:
    case Kind::DeleteSnapshot: {
        for (int i = 0; i < s->history().snapshotCount(); ++i)
            if (s->history().snapshotName(i) == op.text) return op.kind == Kind::SelectSnapshot ? s->selectSnapshot(i) : s->deleteSnapshot(i);
        return false;
    }
    case Kind::ApplyComp: { // la première de ce nom ; déjà en place, l'étape est faite
        const auto& comps = d.comps;
        if (op.v[0] != 0) { // par son rang, qu'un autre document peut ne pas avoir, son identifiant ou sa place (PhotoCraft #10603)
            uint32_t id = 0;
            if (op.v[0] == 1) {
                if (!(op.v[1] >= 1 && op.v[1] <= double(comps.list.size()))) return true;
                id = comps.list[static_cast<size_t>(op.v[1]) - 1].id;
            } else if (op.v[0] == 2) id = comps.find(static_cast<uint32_t>(op.v[1])) ? static_cast<uint32_t>(op.v[1]) : 0;
            else {
                // Photoshop prend la dernière appliquée pour « la suivante » et « la précédente », et la première pour les autres
                const bool applied = (op.text == "Trgt" || op.text == "Nxt" || op.text == "Prvs") && comps.find(comps.lastApplied);
                id = applied ? comps.lastApplied : comps.list.empty() ? 0 : comps.list.front().id;
            }
            if (!id) return false;
            layerCompsPanel_->applyComp(id);
            return true;
        }
        const auto it = std::ranges::find(comps.list, op.text, &img::LayerComp::name);
        if (op.text.empty() ? !comps.lastState.has_value() : it == comps.list.end()) return false;
        layerCompsPanel_->applyComp(op.text.empty() ? 0 : it->id);
        return true;
    }
    case Kind::DeleteState: return s->deleteHistoryFrom(s->history().index() + static_cast<int>(op.v[0]));
    case Kind::Lock:
        if (active < 0 || d.layer(active).background || d.color.format.mode == img::ColorMode::Indexed) return false;
        s->setSelectedLocks(static_cast<uint8_t>(op.v[0]), static_cast<uint8_t>(op.v[1]));
        return true;
    case Kind::Stroke: {
        if (!currentCanvas() || currentCanvas()->isStroking() || !canPaint(s, true) || !s->canStroke()) return false;
        const auto color = opColor(op.text);
        img::FillOptions options;
        options.opacity = static_cast<float>(op.v[2]) / 100.0f;
        options.mode = usableMode(static_cast<img::BlendMode>(static_cast<int>(op.v[3])), !s->grayTarget() && s->targetHasTransparency(), !s->grayTarget());
        options.preserveTransparency = op.v[4] != 0;
        return s->stroke(qRound(op.v[0]), static_cast<int>(op.v[1]), toRgba8(color.value_or(tools_.foreground)), options);
    }
    case Kind::Fade:
        if (!s->fadeable()) return false;
        s->fadePreview(qRound(op.v[0]), static_cast<img::BlendMode>(static_cast<int>(op.v[1])));
        s->endFade(true);
        return true;
    case Kind::Polygon: {
        const QStringList parts = QString::fromStdString(op.text).split(QLatin1Char(';'));
        std::vector<img::PointF> points;
        for (qsizetype k = 0; k + 1 < parts.size(); k += 2)
            points.push_back({static_cast<float>(length(parts[k].toDouble(), op.v[1], d.width())), static_cast<float>(length(parts[k + 1].toDouble(), op.v[1], d.height()))});
        if (points.size() < 3) return false;
        const img::Mask shape = soft(img::Mask::polygon(d.width(), d.height(), points, op.v[2] != 0, img::Mask::Rule::Lasso), op.v[3]);
        if (static_cast<int>(op.v[0]) == Op::Replace) s->selectMask(shape, tr("Lasso polygonal"));
        else s->combineSelection(shape, combine(op.v[0]), tr("Lasso polygonal"));
        return true;
    }
    case Kind::Wand: {
        const QPoint at(static_cast<int>(std::floor(length(op.v[0], op.v[2], d.width()))), static_cast<int>(std::floor(length(op.v[1], op.v[2], d.height()))));
        if (!s->docRect().contains(at)) return false;
        const int flags = static_cast<int>(op.v[5]);
        return s->magicWand(at, tools_.wand.sampleSize, qRound(op.v[3]), flags ? !(flags & Op::AnyPlace) : tools_.wand.contiguous, op.v[4] != 0, flags ? (flags & Op::AllLayers) != 0 : tools_.wand.allLayers, combine(flags & 3));
    }
    case Kind::Grow:
        if (!d.hasSelection()) return false;
        s->growSelection(qRound(op.v[0]), tools_.wand.allLayers, true);
        return true;
    case Kind::StampVisible: return s->stampVisible();
    case Kind::StampDown: return s->stampDown();
    case Kind::PasteAs: {
        QString error;
        if (pasteVector(static_cast<int>(op.v[0]), &error)) return true;
        actionsPanel_->setStepRefusal(error);
        return false;
    }
    case Kind::AlignCanvas: return s->alignLayers(static_cast<int>(op.v[0]), nullptr, true);
    case Kind::ShowOnly: return s->showOnly(active);
    case Kind::MoveTo: {
        const auto to = img::atn::moveTarget(d, active, static_cast<int>(op.v[0]));
        if (to.at < 0) return false;
        if (to.at != active || to.depth != d.depth(active)) s->moveLayerBlock(active, to.at, to.depth);
        return true;
    }
    case Kind::Subject: op.v[0] != 0 ? selectSky(false) : selectSubject(false); return true;
    case Kind::SelectAndMask: {
        auto r = img::atn::selectAndMask(op);
        if (!r || active < 0 || (r->targetMask && !s->hasMask()) || (!s->canSelectAndMask() && r->edits.empty())) return false;
        Session::RefineEdgeOptions o;
        o.params = r->params;
        o.decontaminate = r->decontaminate;
        o.amount = r->amount;
        o.sampleAllLayers = r->allLayers;
        o.targetMask = r->targetMask;
        o.strokes = std::move(r->strokes);
        o.edits = std::move(r->edits);
        if (r->output >= 0) o.output = static_cast<Session::RefineOutput>(r->output);
        return refineSelection([&](std::optional<img::Document>* doc) { return s->selectAndMask(o, doc); });
    }
    case Kind::ConvertProfile: {
        const img::IccProfilePtr profile = img::resolveProfile(op.text);
        if (!profile) return false;
        colorui::awaitUntagged(d.color);
        img::Document doc = d;
        const bool flatten = op.v[3] != 0 && d.layerCount() > 1;
        if (flatten) img::flattenNative(doc, tr("Arrière-plan").toStdString());
        const bool frozen = !flatten && op.v.size() > 4 && op.v[4] != 0 && img::rasterizeSmartObjects(doc);
        const auto own = img::embeddedProfile(doc.color);
        const bool same = own && doc.color.format.mode != img::ColorMode::Indexed && img::sameColors(own, profile);
        if (!same && !img::convertToProfile(doc, profile, {static_cast<img::RenderingIntent>(static_cast<int>(op.v[0])), op.v[1] != 0, op.v[2] != 0 && doc.color.format.sample == img::SampleType::U8})) return false;
        if (!same || flatten || frozen) s->replaceColors(std::move(doc), tr("Convertir en profil"));
        return true;
    }
    case Kind::Close: {
        CanvasWidget* c = currentCanvas();
        if (!c || c->session() != s) return false;
        if (op.v[0] == 0) s->setUnsaved(false); // les modifications sont abandonnées, comme l'action le demande
        const QPointer<CanvasWidget> closing(c);
        const bool saved = op.v[0] == 0 || save(c);
        // Un script des événements peut fermer le document qu'il vient de voir enregistrer, ou en montrer un autre :
        // l'étape ne ferme que le sien (PhotoCraft #7367)
        const int at = closing ? area_->indexOf(closing) : -1;
        if (at < 0) actionsPanel_->setStepRefusal(tr("Le document enregistré n'est plus ouvert."));
        return saved && at >= 0 && closeTab(at);
    }
    case Kind::ClearHistory: s->purgeHistory(true); return true;
    case Kind::PixelAspect: s->setPixelAspect(op.v[0], QString::fromStdString(op.text), tr("Format des pixels")); return true;
    case Kind::TextWarp: {
        if (active < 0 || !d.layer(active).text) return false;
        s->changeActiveText(
            [&](const img::TextContent& t) {
                img::TextContent to = t;
                to.warpStyle = static_cast<uint8_t>(std::clamp(static_cast<int>(op.v[0]), 0, 16));
                to.warpVertical = op.v[1] != 0;
                to.warpBend = static_cast<float>(op.v[2]);
                to.warpHDistort = static_cast<float>(op.v[3]);
                to.warpVDistort = static_cast<float>(op.v[4]);
                to.cylinder.reset();
                return to;
            },
            tr("Déformer le texte"));
        return true;
    }
    case Kind::TextPath: {
        if (active < 0 || !d.layer(active).text) return false;
        std::string why;
        if (d.layer(active).allLocks() & (img::LockAll | img::LockPosition)) why = tr("La position du calque de texte est verrouillée.").toStdString();
        img::TextContent t = *d.layer(active).text;
        const auto given = [&op](size_t i) { return op.v[i] == Op::kKept ? std::nullopt : std::optional(op.v[i]); };
        const auto yes = [&](size_t i) { return given(i) ? std::optional(op.v[i] != 0) : std::nullopt; };
        if (!why.empty() || !img::placeTextOnPath(t, {given(0), given(1), op.v[2] == 1, yes(3), yes(4)}, why)) {
            actionsPanel_->setStepRefusal(QString::fromStdString(why));
            return false;
        }
        s->changeActiveText([&](const img::TextContent&) { return t; }, tr("Placer le texte sur le tracé"));
        return true;
    }
    case Kind::NewText: {
        auto t = img::atn::newText(op);
        if (!t) return false;
        // Les corps sont en points : la matrice les met à la résolution du document
        const double k = d.resolution > 0 ? d.resolution / 72 : 1;
        t->text.m = {k * t->scaleX, 0, 0, k * t->scaleY, std::round(t->x * d.width() / 100), std::round(t->y * d.height() / 100)};
        return placeText(std::move(t->text), tr("Outil Texte horizontal"));
    }
    case Kind::Save: {
        CanvasWidget* c = currentCanvas();
        if (!c || c->session() != s) return false;
        const auto [where, format] = img::atn::parted(op.text);
        const QString answers = QString::fromStdString(format).section(QLatin1Char(';'), 1);
        QString path = QString::fromStdString(where);
        if (op.v[1] != 0) {
            // Sous le nom du document, dans le dossier de l'étape
            if (!QFileInfo(path).isDir()) return false;
            path = QDir(path).filePath(QFileInfo(s->title()).completeBaseName() + QLatin1Char('.') + QString::fromStdString(format).section(QLatin1Char(';'), 0, 0));
        }
        imageio::WriteOptions options;
        if (op.v[0] != 0 && isOwnFile(s, path) && op.v[3] == 0) {
            // Une copie ne remplace pas le fichier du document sans accord (PhotoCraft)
            statusBar()->showMessage(tr("« %1 » est le fichier du document : choisissez un autre dossier pour la copie.").arg(QFileInfo(path).fileName()), 10000);
            return false;
        }
        if (const QString kept = keptOriginal(s, path); !kept.isEmpty()) {
            actionsPanel_->setStepRefusal(kept);
            return false;
        }
        if (op.v[0] != 0 && op.v[1] != 0) options.tiffLayers = false; // une copie dans un dossier est aplatie, sauf réponse contraire
        if (!answers.isEmpty() && !saveoptions::setAnswers(options, answers)) return false;
        if (op.v[2] >= 0) options.quality = std::clamp(qRound(op.v[2] * 100 / 12), 1, 100), options.qualityAsked = true;
        const int left = static_cast<int>(op.v[4]);
        options.copyLayers = !(left & 1), options.copyAlpha = !(left & 2);
        QString failure;
        if (writeFile(c, path, op.v[0] != 0 || savesCopy(s, path, options), &failure, &options)) return true;
        statusBar()->showMessage(failure, 10000);
        return false;
    }
    case Kind::WebFile: {
        const auto web = img::atn::webExport(op);
        if (!web) return false;
        updateActions();
        const QFileInfo to(QString::fromStdString(web->path));
        if (!commands_.value(QStringLiteral("file.export.saveForWebLegacy"))->isEnabled() || !(web->folder ? to.isDir() : to.absoluteDir().exists())) return false;
        s->finishLate();
        SaveForWebDialog dialog(this, s);
        QString error;
        if (!dialog.play(*web, &error)) {
            actionsPanel_->setStepRefusal(error);
            return false;
        }
        fireScriptEvent(QStringLiteral("export"));
        return true;
    }
    case Kind::ScreenView: return (op.text.starts_with("view.") || op.text.starts_with("window.panel.")) && run(op.text.c_str());
    case Kind::CopySelected: {
        const QPoint by(qRound(length(op.v[0], op.v[2], d.width())), qRound(length(op.v[1], op.v[2], d.height())));
        if (!d.hasSelection() || !s->beginMoveSelected(true, toToolColor(tools_.background)).isEmpty()) return false;
        s->moveSelectedTo(by.x(), by.y());
        s->endMoveSelected();
        return true;
    }
    case Kind::DuplicateLayer: {
        if (active < 0) return false;
        if (op.v[0] == 0) return s->duplicateLayer(QString::fromStdString(op.text));
        if (op.v[0] == 3) {
            if (!s->duplicateRefusal().isEmpty()) return false;
            const auto [name, called] = img::atn::parted(op.text);
            duplicateToNewDocument(s, QString::fromStdString(name), QString::fromStdString(called));
            return true;
        }
        // Dans un plan de travail : le rang v[1] depuis le haut parmi ceux de ce nom ; 0 : aucun
        const auto [names, title] = op.v[0] == 2 ? img::atn::parted(op.text) : std::pair{op.text, std::string()};
        const auto [name, named] = img::atn::parted(names);
        const QString as = QString::fromStdString(name);
        const auto boardIn = [&](const img::Document& in) -> uint64_t {
            int rank = static_cast<int>(op.v[1]);
            for (int i = in.layerCount() - 1; i >= 0; --i)
                if (in.layer(i).artboard && in.parentOf(i) < 0 && in.layer(i).name == named && rank-- == 0) return in.layer(i).uid;
            return 0;
        };
        const bool canvas = op.v[1] < 0;
        if (op.v[0] == 2) {
            // Le document de ce titre, et l'original reste actif ; aucun autre ouvert : dans celui-ci, où le plan ne compte que
            // si c'est lui que l'étape nomme (PhotoCraft #32900)
            const std::vector<Session*> open = layerTargets(s);
            const auto to = std::ranges::find_if(open, [&](const Session* one) { return one != s && one->title().toStdString() == title; });
            if (to != open.end()) {
                const uint64_t board = canvas ? 0 : boardIn((*to)->doc());
                QString why;
                return (canvas || board) && s->duplicateRefusal().isEmpty() && (*to)->receiveLayers(s->doc(), as, board, &why);
            }
            if (canvas || s->title().toStdString() != title) return s->duplicateLayer(as);
        }
        const uint64_t board = boardIn(d);
        return board && s->duplicateLayer(as, board);
    }
    case Kind::ApplyMerged: {
        const Session::ImageApplied through(s);
        if (!currentCanvas() || currentCanvas()->isStroking() || d.color.format.mode != img::ColorMode::Rgb || !canPaint(s) || !s->paintTarget() || s->grayTarget() || !s->allColorsTargeted()) return false;
        const auto planes = std::make_shared<const img::SourcePlanes>(img::sourcePlanes(d, -1, 0, false));
        const img::Layer* l = d.activeLayer();
        const bool keep = l->background || l->transparencyLocked() || l->pixelsLocked();
        s->previewFilter([planes, color = d.color, w = d.width(), keep](img::Plane& plane, const img::Rect& area, const img::Mask& sel) {
            img::ApplyBlend b;
            b.mode = img::BlendMode::Normal;
            return img::applyImage(plane, color, area, sel, *planes, w, b, 1.0f, keep);
        });
        s->endPreview(true, tr("Appliquer une image"));
        return true;
    }
    case Kind::Calculation: {
        const auto [first, second] = img::atn::parted(op.text);
        std::array<std::vector<float>, 2> planes;
        for (size_t k = 0; k < 2; ++k) {
            const auto from = img::atn::calculationSource(k ? second : first);
            if (!from) return false;
            int channel = 0;
            if (from->kind == img::atn::CalculationInput::Kind::Merged) {
                if (d.color.format.mode != img::ColorMode::Rgb) return false;
                channel = from->color + 1;
            } else {
                const int at = from->kind == img::atn::CalculationInput::Kind::Channel ? channelNamed(from->name) : s->alphaRow();
                const unsigned colors = s->colorTarget();
                if (at >= 0) channel = img::kSourceAlpha + at;
                else if (from->kind == img::atn::CalculationInput::Kind::Target && !s->grayTarget() && std::has_single_bit(colors)) channel = std::countr_zero(colors) + 1;
                else return false;
            }
            planes[k] = img::grayPlane(d, -1, channel, false);
        }
        img::ApplyBlend b;
        b.kind = op.v[0] < 0 ? img::ApplyBlend::Kind::Add : img::ApplyBlend::Kind::Mode;
        if (op.v[0] >= 0) b.mode = static_cast<img::BlendMode>(static_cast<int>(op.v[0]));
        b.scale = static_cast<float>(std::clamp(op.v[2], 1.0, 2.0));
        b.offset = static_cast<float>(std::clamp(op.v[3], -255.0, 255.0));
        return s->applyCalculations(img::calculations(planes[0], planes[1], b, 1.0f), op.v[1] != 0 ? 2 : 0);
    }
    case Kind::Gradient: {
        if (!currentCanvas() || currentCanvas()->isStroking() || !canPaint(s)) return false;
        const int unit = static_cast<int>(op.v[4]) % 10, look = static_cast<int>(op.v[5]);
        const QPointF from(length(op.v[0], unit, d.width()), length(op.v[1], unit, d.height())), to(length(op.v[2], unit, d.width()), length(op.v[3], unit, d.height()));
        // Le dégradé par défaut : du premier plan à l'arrière-plan, opaque
        ToolState classic = tools_;
        classic.gradient = GradientSettings{};
        classic.gradient.method = img::GradientMethod::Classic;
        img::GradientOptions o;
        o.type = static_cast<img::GradientType>(std::clamp(static_cast<int>(op.v[4]) / 10, 0, static_cast<int>(img::GradientType::Diamond)));
        o.from = toToolColor(tools_.foreground);
        o.to = toToolColor(tools_.background);
        const std::shared_ptr<const img::ColorTransform> tones = s->grayTarget() || s->inQuickMask() ? nullptr : img::patternGrayTransform(d.color);
        o.stops = classic.gradientStops(false, img::linearLight(d.color.format), tones.get());
        if (!op.text.empty()) { // enregistré avec ses couleurs, comme l'outil les pose
            const auto look = img::atn::gradientLook(op);
            if (!look) return false;
            const bool light = img::linearLight(d.color.format);
            GradientSettings& g = classic.gradient;
            g.preset = img::fillGradientPreset(look->fill);
            g.method = look->fill.method;
            g.transparency = look->transparency;
            img::GradientPreset preset = g.preset;
            preset.smoothness = 1;
            const std::array<float, 3> none{};
            const bool gray = d.color.format.mode == img::ColorMode::Grayscale && (d.color.format.sample == img::SampleType::U8 || d.color.format.sample == img::SampleType::U16) && !s->grayTarget() && !s->inQuickMask();
            if (s->grayTarget() || s->inQuickMask() || !img::setLinearToolGradient(o, d.color.format, preset, none, none, g.method, g.transparency)) o.stops = classic.gradientStops(gray, light, tones.get());
            o.fill.opacity = static_cast<float>(look->opacity) / 100.0f;
            o.fill.mode = usableMode(static_cast<img::BlendMode>(look->mode), s->targetHasTransparency(), true);
            if (const auto greyed = img::greyedLayerModes(d.color.format); std::ranges::find(greyed, o.fill.mode) != greyed.end()) o.fill.mode = img::BlendMode::Normal;
            if (!g.transparency) preset.opacity.clear();
            if (s->editingMask() && s->alphaTarget() < 0 && !s->inQuickMask())
                if (auto mask = img::maskToolGradient(preset, none, none, g.method, g.classic, o.fill.mode == img::BlendMode::Normal, d.color)) o.stops = std::move(*mask);
        }
        o.dither = look & 1;
        o.reverse = look & 2;
        if (!op.text.empty() && classic.gradient.classic && !s->grayTarget() && !s->inQuickMask() && !s->spotTarget()) {
            img::GradientPreset preset = classic.gradient.preset;
            preset.smoothness = 1;
            img::setInkToolGradient(o, d.color, preset, {}, {}, classic.gradient.method, classic.gradient.transparency);
        }
        return s->gradient(from, to, o);
    }
    case Kind::BlendIf: {
        const QStringList n = QString::fromStdString(op.text).split(QLatin1Char(';'));
        const int source = static_cast<int>(op.v[0]);
        if (n.size() != 8 || source < 0 || source > 3 || !takesStyle() || d.color.format.mode != img::ColorMode::Rgb) return false;
        const img::Layer& l = d.layer(active);
        img::AdvancedBlending advanced = l.advanced;
        for (size_t k = 0; k < 2; ++k) {
            const auto at = [&](size_t i) { return static_cast<float>(std::clamp(n[static_cast<qsizetype>(4 * k + i)].toDouble(), 0.0, 255.0)); };
            img::BlendRange& range = advanced.blendIf[static_cast<size_t>(source)][k];
            for (size_t i = 0; i < 2; ++i) {
                range.black[i] = static_cast<std::remove_reference_t<decltype(range.black[i])>>(at(i));
                range.white[i] = static_cast<std::remove_reference_t<decltype(range.white[i])>>(at(2 + i));
            }
        }
        if (advanced == l.advanced) return true;
        const auto percent = [](uint8_t v) { return (v * 100 + 127) / 255; };
        s->setStyleState(active, l.style ? std::optional(*l.style) : std::nullopt, l.blend, percent(l.opacity), percent(l.fillOpacity), d.light, advanced);
        s->commit(tr("Options de fusion"));
        return true;
    }
    case Kind::BlendOptions: {
        const auto advanced = img::atn::blendOptions(op);
        if (!advanced || !takesStyle()) return false;
        const img::Layer& l = d.layer(active);
        if (*advanced == l.advanced) return true;
        const auto percent = [](uint8_t v) { return (v * 100 + 127) / 255; };
        s->setStyleState(active, l.style ? std::optional(*l.style) : std::nullopt, l.blend, percent(l.opacity), percent(l.fillOpacity), d.light, *advanced);
        s->commit(tr("Options de fusion"));
        return true;
    }
    case Kind::LinkLayers: {
        const int other = layerNamed(op.text);
        if (active < 0 || other < 0 || other == active) return false;
        if (d.layer(active).link && d.layer(active).link == d.layer(other).link) return true;
        const std::vector<int> picked = d.selectedLayers();
        s->setLayerSelection({std::min(active, other), std::max(active, other)}, active);
        s->toggleLinkLayers();
        s->setLayerSelection(picked, active);
        s->amendLast();
        return true;
    }
    case Kind::AlteredVideo: {
        if (active < 0 || !img::isVideo(d.layer(active))) return false;
        if (d.layer(active).video->showAltered == (op.v[0] != 0)) return true;
        return run("layer.videoLayers.showAlteredVideo");
    }
    case Kind::VideoFile: {
        const QString path = QString::fromStdString(op.text);
        if (!QFileInfo(path).isFile()) return false;
        return op.v[0] != 0 ? replaceFootage(path) : newVideoLayerFromFile(path);
    }
    case Kind::TextList: {
        using List = img::TextContent::List;
        if (op.v[0] < 0 || op.v[0] > double(List::Bullet)) return false;
        const std::vector<int> texts = s->selectedTextLayers();
        if (texts.empty() || !std::ranges::all_of(texts, unlocked)) return false;
        s->changeTexts(texts, [list = static_cast<List>(static_cast<int>(op.v[0]))](const img::TextContent& was) {
            img::TextContent t = was;
            for (auto [i, last] = t.paragraphsIn(0, t.text.size()); i <= last; ++i) t.setList(i, list);
            return t;
        }, CanvasWidget::tr("Définir le style de paragraphe"));
        return true;
    }
    case Kind::AssignProfile: { // sans la mise en garde de la commande ; un profil livré, jamais un fichier
        const img::IccProfilePtr profile = img::IccProfile::builtin(op.text);
        updateActions();
        if (!profile || !commands_.value(QStringLiteral("edit.assignProfile"))->isEnabled()) return false;
        colorui::awaitUntagged(d.color);
        if (d.color.profile == profile) return true;
        img::Document doc = d;
        if (!img::assignProfile(doc, profile)) return false;
        s->replaceColors(std::move(doc), tr("Attribuer un profil"));
        return true;
    }
    case Kind::PlaceFile: {
        const QString path = QString::fromStdString(op.text);
        CanvasWidget* c = currentCanvas();
        const int flags = static_cast<int>(op.v[0]);
        updateActions();
        if (!c || c->session() != s || !QFileInfo(path).isFile() || !commands_.value(QStringLiteral("file.placeEmbedded"))->isEnabled() || refusesPlacing(s)) return false;
        const double unit = flags & 2 ? d.resolution / 72 : 1;
        const PlacePose pose{op.v[1], op.v[2], op.v[3] * unit, op.v[4] * unit, op.v[5]};
        QString failure;
        const uint64_t before = s->history().currentId();
        placeOne(c, {path}, flags & 1, &failure, &pose);
        if (!failure.isEmpty()) actionsPanel_->setStepRefusal(failure);
        return failure.isEmpty() && s->history().currentId() != before;
    }
    case Kind::SmartFile: {
        const QString path = QString::fromStdString(op.text);
        const int action = static_cast<int>(op.v[0]);
        static constexpr const char* ids[] = {"layer.smartObjects.replaceContents", "layer.smartObjects.relinkToFile", "layer.smartObjects.exportContents", "layer.smartObjects.convertToLinked"};
        updateActions();
        if (action < 0 || action >= static_cast<int>(std::size(ids)) || path.isEmpty() || !commands_.value(QLatin1String(ids[action]))->isEnabled()) return false;
        if (action <= Op::RelinkToFile ? !QFileInfo(path).isFile() : !QFileInfo(path).absoluteDir().exists()) return false;
        return action == Op::ReplaceContents ? replaceSmartContents(path) : action == Op::RelinkToFile ? relinkSmartObject(path) : action == Op::ExportContents ? exportSmartContents(path) : convertToLinked(path);
    }
    case Kind::BoardFromGroup:
    case Kind::BoardBackground: {
        img::Artboard board;
        board.background = static_cast<img::Artboard::Background>(std::clamp(static_cast<int>(op.v[0]), 0, 3));
        board.color = toToolColor(rgb(op.v[1] / 255, op.v[2] / 255, op.v[3] / 255));
        if (op.kind == Kind::BoardBackground) { // le fond seul : le cadre enregistré ne change pas la taille
            const int at = active < 0 ? -1 : img::artboardOf(d, active);
            if (at < 0) return false;
            s->setArtboardBackground(board, op.v[4] != 0 ? -1 : at);
            return true;
        }
        if (active < 0) return false;
        const img::Layer& l = d.layer(active);
        if (!l.group || l.artboard || l.frame) return true; // Photoshop passe l'étape (PhotoCraft #14560)
        board.preset = op.text;
        updateActions();
        if (!commands_.value(QStringLiteral("layer.new.artboardFromGroup"))->isEnabled()) return false;
        if (!s->editLayers([&](img::Document& doc) { return img::artboardFromGroup(doc, doc.active(), board) >= 0; }, tr("Plan de travail d'après un groupe"))) return false;
        setTool(Tool::Artboard);
        return true;
    }
    case Kind::CollapseGroups: s->collapseAllGroups(); return true;
    case Kind::TextOptions: { // les réglages posés hors saisie, sur les textes choisis
        auto o = img::atn::textOptions(op);
        const std::vector<int> texts = s->selectedTextLayers();
        if (!o || texts.empty() || !std::ranges::all_of(texts, unlocked)) return false;
        const bool characters = !o->chars.empty(), paragraphs = o->paras.fields || o->list;
        s->changeTexts(texts, [&o, points = img::pointsPerPixel(d.resolution)](const img::TextContent& was) {
            img::TextContent t = was;
            ToolState::applyTextOptions(t, 0, t.text.size(), *o, points);
            return t;
        }, characters == paragraphs || o->antialias ? CanvasWidget::tr("Modifier le calque de texte") : characters ? CanvasWidget::tr("Définir le style de caractère") : CanvasWidget::tr("Définir le style de paragraphe"));
        return true;
    }
    case Kind::LinkState: return s->linkLayers(op.v[0] != 0);
    case Kind::IndexedExact: {
        img::Document doc = d;
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        o.forced = img::ForcedColors::None;
        o.dither = img::DitherKind::None;
        if (doc.color.format.mode != img::ColorMode::Rgb || !img::convertToIndexed(doc, o, tr("Index").toStdString(), tr("Arrière-plan").toStdString())) return false;
        s->replaceColors(std::move(doc), tr("Couleurs indexées"));
        return true;
    }
    case Kind::SetLayer: {
        if (active < 0 || (d.layer(active).allLocks() & img::LockAll)) return false;
        if (!op.text.empty()) s->renameLayer(active, QString::fromStdString(op.text));
        if (op.v[1] >= 0) {
            const auto mode = static_cast<img::BlendMode>(static_cast<int>(op.v[1]));
            if (mode == img::BlendMode::PassThrough && !d.layer(active).group) return false;
            s->setSelectedBlend(mode);
        }
        if (op.v[0] >= 0) {
            const auto was = levels(true);
            s->setSelectedOpacity(qRound(op.v[0]));
            if (levels(true) != was) s->commitLayerOpacity();
        }
        return true;
    }
    case Kind::SetAdjustment: {
        auto adj = img::storedSmartAdjustment({op.text});
        if (adj) adj = img::lookupInSpace(*adj, d.color.profile.get());
        if (active < 0 || !adj || !d.layer(active).adjustment || d.layer(active).adjustment->kind != adj->kind || (d.layer(active).allLocks() & img::LockAll)) return false;
        if (img::smartAdjustmentValue(*d.layer(active).adjustment) == op.text) return true;
        s->setLayerAdjustment(active, *adj);
        const AdjustmentLayerKind* k = adjustmentLayerKind(adj->kind);
        s->commit(k ? tr(k->name) : tr("Réglage"));
        return true;
    }
    case Kind::ShowLayer: {
        const int i = op.text.empty() ? active : layerNamed(op.text, op.v[1]);
        if (i < 0) return false;
        s->setLayerVisible(i, op.v[0] != 0);
        return true;
    }
    case Kind::SelectLayer: {
        // Les lignes du panneau Calques, de haut en bas ; un groupe fermé compte pour une seule (PhotoCraft layer_nav_cmds)
        std::vector<int> rows;
        int closed = -1, here = -1;
        for (int i = d.layerCount() - 1; i >= 0; --i) {
            const img::Layer& l = d.layer(i);
            if (closed >= 0 && l.depth <= closed) closed = -1;
            if (closed < 0) {
                rows.push_back(i);
                if (l.group && !l.expanded) closed = l.depth;
            }
            if (i == active) here = static_cast<int>(rows.size()) - 1;
        }
        const int last = static_cast<int>(rows.size()) - 1;
        if (last < 0) return false;
        int to = -1;
        switch (static_cast<int>(op.v[0])) {
        case img::atn::Op::Named:
            to = layerNamed(op.text, op.v[2]);
            break;
        case img::atn::Op::Front: to = rows.front(); break;
        case img::atn::Op::Back: to = rows.back(); break;
        case img::atn::Op::Above: to = rows[static_cast<size_t>(here < 0 ? 0 : here == 0 ? last : here - 1)]; break;
        case img::atn::Op::Background: if (d.layer(0).background) to = 0; break;
        case img::atn::Op::Below: to = rows[static_cast<size_t>(here < 0 ? last : here == last ? 0 : here + 1)]; break;
        default: break;
        }
        if (to < 0) return false;
        if (op.v[1] == 3) { // retiré de la sélection
            if (d.isSelected(to) && d.selectedLayers().size() > 1) s->toggleLayerSelected(to);
            return true;
        }
        if (op.v[1] != 0 && active >= 0) { // ajouté à la sélection, seul ou avec les calques entre les deux
            std::vector<int> picked = d.selectedLayers();
            const auto a = std::ranges::find(rows, active), b = std::ranges::find(rows, to);
            if (op.v[1] == 2 && a != rows.end() && b != rows.end()) picked.insert(picked.end(), std::min(a, b), std::max(a, b));
            picked.push_back(to);
            std::ranges::sort(picked);
            picked.erase(std::unique(picked.begin(), picked.end()), picked.end());
            s->setLayerSelection(picked, to);
            return true;
        }
        s->setActiveLayer(to);
        return true;
    }
    case Kind::Fill: {
        if (!currentCanvas() || currentCanvas()->isStroking() || s->severalToFill() || !canPaint(s, true)) return false;
        const char content = static_cast<char>(op.v[0]);
        const QColor color = fillColor(content);
        // Un motif sans nom : le motif courant, le dernier défini
        const img::Pattern* pattern = content != 'p' ? nullptr : op.text.empty() ? &tools_.pattern : PatternLibrary::instance().find(op.text);
        if (content == 'p' && !pattern) return false;
        const img::Layer* layer = d.activeLayer();
        const bool locked = !s->grayTarget() && layer && layer->transparencyLocked();
        const bool transparency = !s->grayTarget() && s->targetHasTransparency();
        // Un masque ou une couche alpha refuse les modes de couleur, Derrière, Effacer et la transparence conservée (PhotoCraft #27910)
        if (const auto asked = static_cast<img::BlendMode>(static_cast<int>(op.v[2])); s->grayTarget() && (op.v[3] != 0 || usableMode(asked, false, false) != asked)) return false;
        if (refusesAlphaFill(op)) return false;
        img::FillOptions options;
        options.opacity = fillOpacity(op);
        options.mode = usableMode(static_cast<img::BlendMode>(static_cast<int>(op.v[2])), transparency, !s->grayTarget());
        options.preserveTransparency = locked ? !layer->background : op.v[3] != 0;
        options.halfGray = content == 'g';
        if (content == 'a') { // Contenu pris en compte : sans sélection, rien à remplir (PhotoCraft #2266)
            if (!d.hasSelection()) return false;
            const int bits = static_cast<int>(op.v[4]);
            return s->contentAwareFill(options.mode, options.opacity, options.preserveTransparency, tr("Remplir"), bits & img::atn::Op::FillColor, img::atn::turnedSources(bits));
        }
        const bool own = content != 'w' && content != 'k' && content != 'g' && content != 'c' && content != 'p';
        const QScopedValueRollback tool(s->toolColors, own);
        if (own) options.exact = tools_.pickedValues(content == 'b', d.color.format.mode);
        s->fill(toToolColor(color), options, tr("Remplir"), pattern);
        if (content == 'c' && opColor(op.text)) { // la boîte Remplir s'ouvrira sur cette couleur (PhotoCraft #17471)
            fillCustom_ = color;
            fillCustomPick_.reset();
        }
        return true;
    }
    case Kind::ScriptFill: {
        const auto fill = img::atn::scriptFill(op);
        const img::Pattern* pattern = PatternLibrary::instance().find(img::atn::parted(op.text).first);
        if (!fill || !pattern || !currentCanvas() || currentCanvas()->isStroking() || s->severalToFill() || !canPaint(s, true)) return false;
        const auto asked = static_cast<img::BlendMode>(static_cast<int>(op.v[2]));
        if (s->grayTarget() && (op.v[3] != 0 || usableMode(asked, false, false) != asked)) return false;
        if (refusesAlphaFill(op)) return false;
        img::FillOptions options;
        options.opacity = fillOpacity(op);
        options.mode = usableMode(asked, !s->grayTarget() && s->targetHasTransparency(), !s->grayTarget());
        options.preserveTransparency = op.v[3] != 0;
        QString why;
        const bool done = s->fillScripted(*pattern, *fill, options, tr("Remplir"), &why);
        if (!why.isEmpty()) actionsPanel_->setStepRefusal(why);
        return done;
    }
    case Kind::Select: {
        const auto at = [&](size_t k, int side) { return qRound(length(op.v[k], op.v[5], side)); };
        const int top = at(1, d.height()), left = at(2, d.width()), bottom = at(3, d.height()), right = at(4, d.width());
        const int shape = static_cast<int>(op.v[0]) % 10, how = static_cast<int>(op.v[0]) / 10;
        // Un cadre vide ne choisit rien : il désélectionne, ou ne change pas la sélection (PhotoCraft, select.rect)
        const bool empty = right <= left || bottom <= top;
        const img::Mask mask = empty ? img::Mask(d.width(), d.height()) : soft(shape ? img::Mask::ellipse(d.width(), d.height(), static_cast<float>(left), static_cast<float>(top), static_cast<float>(right), static_cast<float>(bottom), shape == 1)
                                     : img::Mask::rect(d.width(), d.height(), {left, top, right - left, bottom - top}),
                                    QString::fromStdString(op.text).toDouble());
        const QString label = shape ? tr("Sélection elliptique") : tr("Sélection rectangulaire");
        if (how == Op::Replace) s->selectMask(mask, label);
        else s->combineSelection(mask, combine(how), label);
        return true;
    }
    case Kind::ContentFill: {
        const bool remembered = op.v[0] < 0;
        const ContentFillMemory memory = remembered ? rememberedContentFill() : ContentFillMemory{};
        const auto rq = remembered ? std::optional(memory.request) : img::atn::contentFill(op);
        if (!rq || !s->contentAwareFillUnavailable().isEmpty()) return false;
        if (remembered && rq->sampling == img::CafSampling::Custom) { // sa zone est peinte : elle n'est pas retenue
            actionsPanel_->setStepRefusal(ContentAwareFillDialog::tr(kCustomAreaNotRemembered));
            return false;
        }
        const bool sampleAll = remembered ? memory.sampleAll.value_or(d.activeLayer()->pixels.tiles().empty()) : op.v[1] != 0;
        QString why;
        const bool done = s->contentAwareFillWorkspace(d.active(), *rq, remembered ? memory.output : static_cast<Session::CafOutput>(static_cast<int>(op.v[5])), sampleAll, &why);
        if (!done) actionsPanel_->setStepRefusal(why);
        return done;
    }
    case Kind::Snapshot:
        return s->newSnapshot(op.text.empty() ? s->nextSnapshotName() : QString::fromStdString(op.text), static_cast<img::History::SnapshotFrom>(std::clamp(static_cast<int>(op.v[0]), 0, 2))) >= 0;
    default: return false;
    }
}

std::optional<bool> MainWindow::playPhotoshopStep(const img::ActionStep& step)
{
    // Une action valide le texte en cours avant une commande que la saisie grise
    if (CanvasWidget* c = currentCanvas(); c && c->isEditingText() && greyedWhileTyping(QString::fromStdString(step.command))) c->commitText();
    if (step.values.empty() && !step.dialog) {
        // Photoshop la passe sans rien dire (PhotoCraft, noop_step)
        if (Session* s = idleSession(); s && img::nothingToDo(s->doc(), step)) return true;
        // « Supprimer » d'un .atn prend le groupe et son contenu, sans la question de la commande
        if (Session* s = idleSession(); s && step.command == "layer.delete" && !step.photoshop.empty() && s->activeIsGroup() && commands_.value(QStringLiteral("layer.delete"))->isEnabled()) {
            s->removeLayer(true);
            return true;
        }
    }
    // Dispersion d'un .atn : la boîte prend la carte que l'étape nomme
    if (constexpr std::string_view map = "x:map="; step.command == "filter.distort.displace") {
        const bool given = !step.values.empty() && step.values.back().starts_with(map);
        setDisplaceMap(given ? img::json::parse(step.values.back().substr(map.size())) : std::nullopt);
    }
    if (step.values.empty() || !step.values[0].starts_with("x:")) return std::nullopt;
    if (step.command == "image.mode.bits32" && (step.values[0] == img::atn::kModeFlatten || step.values[0] == img::atn::kModeDiscard)) {
        updateActions();
        if (!idleSession() || !commands_.value(QStringLiteral("image.mode.bits32"))->isEnabled()) return false;
        changeDepth(img::SampleType::F32, step.values[0] == img::atn::kModeFlatten);
        return true;
    }
    if (step.values[0] == img::atn::kModeFlatten) {
        const std::pair<const char*, img::ColorMode> modes[] = {{"image.mode.grayscale", img::ColorMode::Grayscale}, {"image.mode.rgb", img::ColorMode::Rgb}, {"image.mode.cmyk", img::ColorMode::Cmyk}, {"image.mode.lab", img::ColorMode::Lab}};
        const auto to = std::ranges::find(modes, step.command, [](const auto& m) { return std::string_view(m.first); });
        updateActions();
        if (to == std::end(modes) || !idleSession() || !commands_.value(QString::fromStdString(step.command))->isEnabled()) return false;
        changeMode(to->second, false, true);
        return true;
    }
    if (step.values[0] == img::atn::kSelectedPixels) { // Calque par Copier d'après les pixels sélectionnés, même d'une forme
        Session* s = idleSession();
        updateActions();
        const bool cut = step.command == "layer.new.layerViaCut";
        Session::ViaLook look; // le nom, l'opacité, le mode et la couleur que l'étape donne
        if (const auto o = step.values.size() > 1 ? img::atn::op({step.values[1]}) : std::nullopt; o && o->kind == img::atn::Op::Kind::NewLayer)
            look = {QString::fromStdString(o->text), o->v[1], static_cast<int>(o->v[0]), std::min(static_cast<int>(o->v[4]), 11)};
        return s && commands_.value(QString::fromStdString(step.command))->isEnabled() && s->layerVia(cut, s->docColor(toRgba8(tools_.background)), true, look);
    }
    if (step.values[0] == img::atn::kGroupBelow) {
        if (step.dialog) return std::nullopt; // sa boîte s'ouvre
        Session* s = idleSession();
        updateActions();
        if (!s || !commands_.value(QString::fromStdString(step.command))->isEnabled()) return false;
        if (step.command == "layer.new.layer") s->addLayer(true);
        else s->newGroup(s->nextGroupName(), img::BlendMode::PassThrough, 100, true);
        return true;
    }
    if (step.values[0] == img::atn::kGroupAndContents || step.values[0] == img::atn::kGroupOnly) { // Supprimer un groupe, sans sa question
        Session* s = idleSession();
        if (!s || !s->doc().hasActive()) return false;
        s->removeLayer(step.values[0] == img::atn::kGroupAndContents);
        return true;
    }
    if (const auto all = img::atn::ops(step.values); step.command == img::kActionPhotoshopStep || !all.empty()) {
        if (step.dialog && step.command != img::kActionPhotoshopStep) return std::nullopt; // sa boîte s'ouvre
        return !all.empty() && std::ranges::all_of(all, [this, &step](const img::atn::Op& op) { return playPhotoshopOp(op, step.dialog); });
    }
    const bool clip = step.values[0] == img::atn::kClippingOn, release = step.values[0] == img::atn::kClippingOff;
    auto adjustment = img::storedSmartAdjustment(step.values);
    const auto size = img::atn::imageSize(step.values);
    const auto canvas = img::atn::canvasSize(step.values);
    if ((!clip && !release && !adjustment && !size && !canvas) || (step.dialog && !clip && !release)) return std::nullopt;
    updateActions();
    const QString id = QString::fromStdString(step.command);
    QAction* a = commands_.value(id);
    Session* s = idleSession();
    if (!s || !a || !a->isEnabled()) return false;
    if (adjustment) adjustment = img::lookupInSpace(*adjustment, s->doc().color.profile.get());
    if (clip || release) {
        // Déjà dans l'état demandé : rien à faire
        const img::Layer* l = s->doc().activeLayer();
        return l && (s->clippingReleases() == clip || s->toggleClipping());
    }
    if (size) {
        const auto to = img::atn::resolve(*size, s->doc().width(), s->doc().height(), s->doc().resolution);
        s->resizeImage(to.width, to.height, size->method.value_or(img::Resample::Bicubic), to.resolution, size->scaleStyles, size->noise);
        return true;
    }
    if (canvas) {
        const img::Rect r = img::atn::resolve(*canvas, s->doc().width(), s->doc().height(), s->doc().resolution);
        const QColor fill = canvas->color == 'c'   ? QColor::fromRgbF(canvas->custom[0], canvas->custom[1], canvas->custom[2])
                            : canvas->color == 'f' ? tools_.foreground
                            : canvas->color == 'w' ? QColor(Qt::white)
                            : canvas->color == 'k' ? QColor(Qt::black)
                            : canvas->color == 'g' ? QColor(128, 128, 128)
                                                   : tools_.background;
        const QRect to(r.x, r.y, r.w, r.h);
        if (to != s->docRect()) s->resizeCanvas(to, toRgba8(fill));
        return true;
    }
    if (const auto held = heldAdjustment(adjustment->kind, s->doc().color.format); id.startsWith(QLatin1String("layer.newAdjustmentLayer.")) && held != adjustment->kind) {
        img::Adjustment classic{.kind = held};
        classic.contrast = std::clamp(adjustment->contrast, -50.f, 100.f);
        *adjustment = classic;
    }
    const AdjustmentLayerKind* k = adjustmentLayerKind(adjustment->kind);
    if (!k) return false;
    if (id.startsWith(QLatin1String("layer.newAdjustmentLayer."))) {
        const std::string& last = step.values.back();
        const QString name = last.starts_with("l:") ? QString::fromStdString(last.substr(2)) : nextLayerName(s->doc(), tr(k->name));
        const auto o = img::atn::layerOptions(step.values).value_or(img::atn::LayerOptions{});
        const int at = s->newContentLayer(
            [&](img::Layer& l) {
                l.adjustment = std::make_shared<const img::Adjustment>(*adjustment);
                l.clipped = o.clip && s->doc().layerCount() > 1;
                l.color = static_cast<uint8_t>(o.color);
            },
            name, tr(k->name), static_cast<img::BlendMode>(o.mode), o.opacity, true, true);
        if (at >= 0) editAdjustmentLayer(at, false);
        return at >= 0;
    }
    if (const img::Layer* l = s->doc().activeLayer(); l && l->smart && !s->grayTarget()) return std::nullopt; // un filtre dynamique : par sa boîte
    if (!s->canAdjust()) return false;
    s->adjust(*adjustment, tr(k->name)); // faux aussi quand le réglage ne change rien
    return true;
}
