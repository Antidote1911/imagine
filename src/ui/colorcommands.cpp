// Commandes de la couleur : Image › Mode, Edition › Couleurs…, Attribuer un profil, Convertir en profil, Affichage ›
// Format d'épreuve › Personnalisé…, Couleurs non imprimables, Options d'aperçu 32 bits, et Changement de mode
// conditionnel. Questions, grisage et coches de PhotoCraft.
#include "actionspanel.h"
#include "mainwindow.h"

#include "canvaswidget.h"
#include "colordialogs.h"
#include "layerspanel.h"
#include "session.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>

using img::ColorMode;
using img::SampleType;

namespace {

img::Rgba8 rgba(const QColor& c)
{
    return {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
}

struct WaitCursor {
    WaitCursor() { QApplication::setOverrideCursor(Qt::WaitCursor); }
    ~WaitCursor() { QApplication::restoreOverrideCursor(); }
};

} // namespace

// Certains réglages ne passent pas d'un document RVB 8 bits à un autre mode : OK les supprime, Aplatir garde son effet. Vide : annulé
std::optional<bool> MainWindow::askLosesAdjustment()
{
    QMessageBox box(QMessageBox::Warning, tr("Imagine"), tr("Le changement de mode va supprimer un calque de réglage. Changer de mode quand même ?"), QMessageBox::Ok | QMessageBox::Cancel, this);
    const QAbstractButton* flatten = box.addButton(tr("Aplatir"), QMessageBox::ActionRole);
    const int answer = box.exec();
    if (box.clickedButton() == flatten) return true;
    if (answer == QMessageBox::Ok) return false;
    return std::nullopt;
}

// État d'historique nommé comme la ligne d'Image › Mode (PhotoCraft #15245)
static QString modeStepLabel(ColorMode mode)
{
    switch (mode) {
    case ColorMode::Bitmap: return MainWindow::tr("Bitmap");
    case ColorMode::Grayscale: return MainWindow::tr("Niveaux de gris");
    case ColorMode::Duotone: return MainWindow::tr("Bichromie");
    case ColorMode::Indexed: return MainWindow::tr("Couleurs indexées");
    case ColorMode::Rgb: return MainWindow::tr("Couleurs RVB");
    case ColorMode::Cmyk: return MainWindow::tr("Couleurs CMJN");
    case ColorMode::Lab: return MainWindow::tr("Couleurs Lab");
    case ColorMode::Multichannel: return MainWindow::tr("Multicouche");
    }
    return {};
}

// askChannel : une seule couche gardée se demande aussi depuis Changement de mode conditionnel
void MainWindow::changeMode(ColorMode mode, bool ask, bool flatten, bool askChannel)
{
    Session* s = idleSession();
    if (!s) return;
    if (!s->admitMode(mode)) return;
    const ColorMode from = s->doc().color.format.mode;
    const bool loses = from == ColorMode::Rgb || from == ColorMode::Cmyk || from == ColorMode::Lab || from == ColorMode::Indexed;
    // « Ne plus afficher » n'est retenu qu'une fois la conversion faite (PhotoCraft #23482)
    QString skipLater;
    const auto keepSkip = [](const QString& key) {
        if (!key.isEmpty()) QSettings().setValue(key, true);
    };
    if (const auto only = mode == ColorMode::Grayscale ? s->onlyChannelTarget() : std::nullopt) {
        const auto agreed = [this, &skipLater](const QString& question, const QString& yes, const char* skipKey) {
            if (skipKey && QSettings().value(QLatin1String(skipKey)).toBool()) return true;
            QMessageBox box(QMessageBox::Warning, tr("Imagine"), question, QMessageBox::Cancel, this);
            const QPushButton* ok = box.addButton(yes, QMessageBox::AcceptRole);
            box.setObjectName(skipKey ? QStringLiteral("grayDiscardChannels") : QStringLiteral("grayFlattenChannel"));
            box.setDefaultButton(const_cast<QPushButton*>(ok));
            auto* skip = skipKey ? new QCheckBox(tr("Ne plus afficher")) : nullptr;
            if (skip) box.setCheckBox(skip);
            box.exec();
            if (box.clickedButton() != ok) return false;
            if (skip && skip->isChecked()) skipLater = QLatin1String(skipKey);
            return true;
        };
        if (askChannel) {
            if (s->doc().layerCount() > 1 && !agreed(tr("Seule la couche active est gardée comme image en niveaux de gris. Aplatir les calques ?"), tr("Aplatir"), nullptr)) return;
            if (!agreed(tr("Garder seulement la couche active et supprimer toutes les autres couches ?"), tr("OK"), "color/skipDiscardChannels")) return;
        }
        const WaitCursor wait;
        colorui::awaitWorking(ColorMode::Grayscale);
        img::Document doc = s->doc();
        if (img::extractChannel(doc, only->first, only->second, tr("Arrière-plan").toStdString())) {
            s->extractChannel(std::move(doc), tr("Extraire la couche"));
            keepSkip(skipLater);
        }
        return;
    }
    const bool lossy = mode == ColorMode::Grayscale ? img::losesAdjustments(s->doc(), img::LossyMode::Grayscale)
                     : mode == ColorMode::Cmyk      ? img::losesAdjustments(s->doc(), img::LossyMode::Cmyk)
                                                    : mode == ColorMode::Lab && img::losesAdjustments(s->doc(), img::LossyMode::Lab);
    if (ask && lossy) { // PhotoCraft #28453, #28454
        const std::optional<bool> f = askLosesAdjustment();
        if (!f) return;
        flatten = *f;
    }
    if (ask && mode == ColorMode::Grayscale && loses) {
        // Couleurs jetées : aplatir d'abord ? puis la question des couleurs, qu'on peut ne plus montrer
        if (lossy) {
        } else if (s->doc().layerCount() > 1) {
            QMessageBox box(QMessageBox::Warning, tr("Imagine"), tr("Le changement de mode peut changer l'aspect des calques. Aplatir l'image avant de changer de mode ?"), QMessageBox::Cancel, this);
            QPushButton* yes = box.addButton(tr("Aplatir"), QMessageBox::AcceptRole);
            const QAbstractButton* no = box.addButton(tr("Ne pas aplatir"), QMessageBox::DestructiveRole);
            box.setDefaultButton(yes);
            box.exec();
            if (box.clickedButton() != yes && box.clickedButton() != no) return;
            flatten = box.clickedButton() == yes;
        }
        if (!QSettings().value(QStringLiteral("color/skipDiscard")).toBool()) {
            const bool rgb = from == ColorMode::Rgb;
            QMessageBox box(rgb ? QMessageBox::Question : QMessageBox::Warning, tr("Imagine"),
                            rgb ? tr("Supprimer les informations de couleur ? Image › Réglages › Noir et blanc permet de mieux maîtriser la conversion.") : tr("Supprimer les informations de couleur ?"),
                            QMessageBox::Cancel, this);
            QPushButton* yes = box.addButton(rgb ? tr("Supprimer") : tr("OK"), QMessageBox::AcceptRole);
            box.setDefaultButton(yes);
            auto* skip = new QCheckBox(tr("Ne plus afficher"));
            box.setCheckBox(skip);
            box.exec();
            if (box.clickedButton() != yes) return;
            if (skip->isChecked()) skipLater = QStringLiteral("color/skipDiscard");
        }
    }
    if (flatten) actionsPanel_->recordSettings({img::atn::kModeFlatten});
    const WaitCursor wait;
    colorui::awaitUntagged(s->doc().color);
    colorui::awaitWorking(mode);
    const QString label = modeStepLabel(mode);
    s->changeWhole(label, [mode, flatten, name = tr("Arrière-plan").toStdString()](img::Document& doc) { return img::convertMode(doc, mode, flatten, name, img::colorSettings().dither); },
                   [s, label, keepSkip, skipLater](img::Document doc) {
                       s->replaceColors(std::move(doc), label);
                       keepSkip(skipLater);
                   });
}

void MainWindow::changeDepth(SampleType depth)
{
    Session* s = idleSession();
    if (!s || s->doc().color.format.sample == depth) return;
    std::optional<bool> flatten;
    if (!actionsPanel_->playing() && depth == SampleType::F32 && img::losesAdjustments(s->doc(), img::LossyMode::Bits32)) {
        flatten = askLosesAdjustment();
        if (!flatten) return;
        actionsPanel_->recordSettings({*flatten ? img::atn::kModeFlatten : img::atn::kModeDiscard});
    }
    changeDepth(depth, flatten);
}

void MainWindow::changeDepth(SampleType depth, std::optional<bool> flatten)
{
    Session* s = idleSession();
    if (!s || s->doc().color.format.sample == depth) return;
    const WaitCursor wait;
    if (s->doc().color.format.sample == SampleType::F32) colorui::awaitWorking(s->doc().color.format.mode); // un profil linéaire y revient
    const QString label = tr("%1 bits/couche").arg(depth == SampleType::U8 ? 8 : depth == SampleType::U16 ? 16 : 32);
    s->changeWhole(label, [depth, flatten, back = tr("Arrière-plan").toStdString(), merged = tr("Calque 1").toStdString()](img::Document& doc) {
        return img::convertDepth(doc, depth, flatten.value_or(false), back, merged, flatten.has_value() && !*flatten);
    }, [s, label](img::Document doc) { s->replaceColors(std::move(doc), label); });
}

void MainWindow::addColorHandlers(QHash<QString, Handler>& h)
{
    const auto onSession = [this](bool (*run)(QWidget*, Session*)) {
        return Handler{[this, run] {
            if (Session* s = idleSession()) run(this, s);
        }};
    };
    const std::pair<const char*, ColorMode> modes[] = {{"grayscale", ColorMode::Grayscale}, {"rgb", ColorMode::Rgb}, {"cmyk", ColorMode::Cmyk}, {"lab", ColorMode::Lab}};
    for (const auto& [id, mode] : modes)
        h.insert(QStringLiteral("image.mode.") + QLatin1String(id), {[this, mode] { changeMode(mode, !actionsPanel_->playing(), false, !actionsPanel_->playing()); }});
    const std::pair<const char*, SampleType> depths[] = {{"bits8", SampleType::U8}, {"bits16", SampleType::U16}, {"bits32", SampleType::F32}};
    for (const auto& [id, depth] : depths) h.insert(QStringLiteral("image.mode.") + QLatin1String(id), {[this, depth] { changeDepth(depth); }});
    h.insert(QStringLiteral("image.mode.bitmap"), {[this] {
                 if (Session* s = idleSession()) {
                     colorui::awaitUntagged(s->doc().color);
                     colorui::runBitmap(this, s, tools_.pattern);
                 }
             }});
    h.insert(QStringLiteral("image.mode.duotone"), onSession(colorui::runDuotone));
    h.insert(QStringLiteral("image.mode.colorTable"), onSession(colorui::runColorTable));
    h.insert(QStringLiteral("image.mode.indexedColor"), {[this] {
                 Session* s = idleSession();
                 if (!s || !s->admitMode(ColorMode::Indexed)) return;
                 colorui::awaitUntagged(s->doc().color);
                 colorui::awaitWorking(ColorMode::Rgb);
                 colorui::runIndexed(this, s, {rgba(tools_.foreground), rgba(tools_.background)});
             }});
    h.insert(QStringLiteral("image.mode.multichannel"), {[this] {
                 Session* s = idleSession();
                 if (!s || !s->admitMode(ColorMode::Multichannel)) return;
                 const WaitCursor wait;
                 colorui::awaitUntagged(s->doc().color);
                 const QString label = tr("Multicouche");
                 const img::InkNames names{tr("Cyan").toStdString(), tr("Magenta").toStdString(), tr("Jaune").toStdString(), tr("Noir").toStdString(), tr("Alpha").toStdString()};
                 s->changeWhole(label, [names, back = tr("Arrière-plan").toStdString()](img::Document& doc) {
                     img::convertToMultichannel(doc, names, back);
                     return true;
                 }, [s, label](img::Document doc) { s->replaceColors(std::move(doc), label); });
             }});
    h.insert(QStringLiteral("edit.assignProfile"), onSession(colorui::runAssignProfile));
    h.insert(QStringLiteral("edit.convertToProfile"), onSession(colorui::runConvertProfile));
    h.insert(QStringLiteral("edit.colorSettings"), {[this] {
                 const auto now = colorui::askColorSettings(this);
                 if (!now || *now == img::colorSettings()) return;
                 img::colorSettings() = *now;
                 colorui::saveSettings();
                 colorSettingsChanged();
             },
                                                     false});
    h.insert(QStringLiteral("view.proofSetup.custom"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 const auto setup = colorui::askProofSetup(this, c->viewColor().setup);
                 if (!setup) return;
                 img::ViewColor v = c->viewColor();
                 v.setup = *setup;
                 v.proof = true;
                 c->setViewColor(v);
                 updateActions();
             }});
    h.insert(QStringLiteral("view.gamutWarning"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 img::ViewColor v = c->viewColor();
                 v.gamutWarning = !v.gamutWarning;
                 c->setViewColor(gamutLook(v));
                 updateActions();
             }});
    h.insert(QStringLiteral("view.thirtyTwoBitPreviewOptions"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c || c->session()->doc().color.format.sample != SampleType::F32) return;
                 if (const auto hdr = colorui::askHdrPreview(this, c->viewColor().hdr)) {
                     img::ViewColor v = c->viewColor();
                     v.hdr = *hdr;
                     c->setViewColor(v);
                     updateStatus(); // Exposition 32 bits
                 }
             }});
    h.insert(QStringLiteral("file.automate.conditionalModeChange"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 const auto m = colorui::askConditionalMode(this);
                 const ColorMode from = s->doc().color.format.mode;
                 if (!m || std::find(m->sources.begin(), m->sources.end(), from) == m->sources.end()) return;
                 const QPointer<Session> kept(s);
                 changeMode(m->target, false, false, !actionsPanel_->playing()); // sans autre question
                 // Annuler et un passage sans conversion laissent les réglages d'avant ; une action joue les siens (PhotoCraft #13680)
                 if (kept && !actionsPanel_->playing() && from != m->target && kept->doc().color.format.mode == m->target) colorui::keepConditionalMode(*m);
             }});
}

// La couleur et l'opacité de Préférences › Transparence et couleurs non imprimables
img::ViewColor MainWindow::gamutLook(img::ViewColor v) const
{
    const img::Rgba8 c = rgba(prefs_.gamutColor);
    v.gamutColor = {c.r, c.g, c.b};
    v.gamutOpacity = static_cast<float>(prefs_.gamutOpacity) / 100.f;
    return v;
}

void MainWindow::colorSettingsChanged()
{
    for (CanvasWidget* c : findChildren<CanvasWidget*>()) {
        c->update();
        updateTabTitle(c);
    }
    layersPanel_->refreshThumbnails(); // elles suivent le profil de l'écran (PhotoCraft #20355)
    updateStatus();
    updateActions();
}

void MainWindow::updateColorActions()
{
    CanvasWidget* c = currentCanvas();
    const img::Document* d = c ? &c->session()->doc() : nullptr;
    const img::PixelFormat f = d ? d->color.format : img::PixelFormat{};
    const auto set = [&](const QString& id, bool on, bool checked, bool checkable = true) {
        QAction* a = commands_[id];
        a->setCheckable(checkable);
        a->setEnabled(c && on);
        if (checkable) a->setChecked(c && checked);
    };
    const auto in = [&f](std::initializer_list<ColorMode> list) { return std::find(list.begin(), list.end(), f.mode) != list.end(); };
    using enum ColorMode;
    const auto mode = [&](const char* id, ColorMode m, bool on) { set(QStringLiteral("image.mode.") + QLatin1String(id), on, f.mode == m); };
    // Bitmap, Bichromie et Couleurs indexées partent d'un gris 8 bits, pas 16 (PhotoCraft #25416)
    const bool gray16 = f.mode == Grayscale && f.sample == SampleType::U16;
    mode("bitmap", Bitmap, in({Grayscale}) && !gray16);
    mode("grayscale", Grayscale, true);
    mode("duotone", Duotone, in({Grayscale, Duotone}) && !gray16);
    mode("indexedColor", Indexed, in({Rgb, Grayscale, Indexed, Duotone, Cmyk, Lab}) && !gray16);
    mode("rgb", Rgb, true);
    mode("cmyk", Cmyk, true);
    mode("lab", Lab, true);
    mode("multichannel", Multichannel, in({Rgb, Cmyk, Lab, Grayscale, Duotone}));
    for (const auto& [id, s] : {std::pair{"bits8", SampleType::U8}, {"bits16", SampleType::U16}, {"bits32", SampleType::F32}})
        // En Couleurs indexées, 8 bits seulement ; en CMJN et en Lab, 8 et 16, sauf un document déjà en 32 bits (PhotoCraft #25415)
        set(QStringLiteral("image.mode.") + QLatin1String(id), s == SampleType::U8 || (f.mode != Indexed && (s == SampleType::U16 || f.sample == s || !in({Cmyk, Lab}))), f.sample == s);
    set(QStringLiteral("image.mode.colorTable"), f.mode == Indexed && d && d->color.table, false, false);
    set(QStringLiteral("edit.assignProfile"), !in({Lab, Bitmap, Multichannel}), false, false);
    set(QStringLiteral("edit.convertToProfile"), !in({Bitmap}), false, false);
    set(QStringLiteral("view.proofSetup.custom"), true, c && c->proofKind() == img::ProofKind::Custom);
    set(QStringLiteral("view.gamutWarning"), true, c && c->viewColor().gamutWarning);
    set(QStringLiteral("view.thirtyTwoBitPreviewOptions"), f.sample == SampleType::F32, false, false);
}
