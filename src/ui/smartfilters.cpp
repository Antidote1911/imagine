// Filtres dynamiques (Photoshop) : un filtre du menu Filtre appliqué à un objet dynamique s'ajoute à ses filtres
// dynamiques, refaits à chaque rendu. Ses réglages sont relevés dans sa boîte de dialogue (comme le panneau Actions)
// et gardés avec lui ; un filtre lu dans un fichier est reconstruit en rejouant sa commande, boîte cachée et
// validée seule avec ces réglages. Panneau Calques : une ligne « Filtres dynamiques » (le masque filtrant) et une
// ligne par filtre ; double clic sur un filtre : sa boîte ; sur son icône de réglages : Options de fusion.

#include "core/psd/psdmap.h"
#include "mainwindow.h"
#include "actionspanel.h"
#include "adjustdialogs.h"
#include "blendcombo.h"
#include "canvaswidget.h"
#include "camerarawdialog.h"
#include "core/camerasettings.h"
#include "filterdialogs.h"
#include "filtergallery.h"
#include "lensdialog.h"
#include "liquifydialog.h"
#include "livepreview.h"
#include "session.h"
#include "wideangledialog.h"

#include "core/adjust.h"
#include "core/geometry.h"
#include "core/smartadjustment.h"
#include "core/smartobject.h"
#include "core/smartwarp.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>

#include <algorithm>
#include <bit>

namespace {

QString fromStd(const std::string& s) { return QString::fromStdString(s); }

// Surveille la première boîte de dialogue ouverte par une commande : ses réglages relevés à la validation, ou posés
// à l'ouverture (values), puis la boîte validée seule (headless, cachée : reconstruction d'un filtre)
class FilterDialogWatcher : public QObject {
public:
    using Accepted = std::function<void(const std::vector<std::string>& values, const std::vector<std::string>& details)>;
    FilterDialogWatcher(std::vector<std::string> values, bool headless, Accepted accepted)
        : values_(std::move(values)), headless_(headless), accepted_(std::move(accepted))
    {
        qApp->installEventFilter(this);
    }
    ~FilterDialogWatcher() override { qApp->removeEventFilter(this); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        auto* d = qobject_cast<QDialog*>(watched);
        if (!d || dialog_ || qobject_cast<QFileDialog*>(d) || qobject_cast<QMessageBox*>(d)) return false;
        if (event->type() == QEvent::Polish && headless_) d->setAttribute(Qt::WA_DontShowOnScreen);
        if (event->type() != QEvent::Show) return false;
        dialog_ = d;
        connect(d, &QDialog::accepted, this, [this, d] {
            std::vector<std::string> values, details;
            if (auto* raw = qobject_cast<CameraRawDialog*>(d)) {
                values.push_back("l:" + img::crEncode(raw->settings()));
                for (const auto& v : values_)
                    if (v.starts_with("x:crPsd=")) values.push_back(v);
            } else ActionsPanel::captureDialog(d, values, details);
            if (accepted_) accepted_(values, details);
        });
        // Les réglages posés dès l'ouverture ; la boîte cachée est validée juste après
        if (auto* raw = qobject_cast<CameraRawDialog*>(d); raw && !values_.empty() && values_.front().starts_with("l:"))
            raw->setSettings(CameraRawDialog::decode(fromStd(values_.front().substr(2))), false);
        else if (!values_.empty()) ActionsPanel::applyDialog(d, values_);
        if (headless_) {
            QPointer<QDialog> dp(d);
            QTimer::singleShot(0, d, [dp] {
                if (dp) ActionsPanel::accept(dp);
            });
        }
        return false;
    }

private:
    std::vector<std::string> values_;
    bool headless_;
    Accepted accepted_;
    QPointer<QDialog> dialog_;
};

// Réglages gardés en plus des champs de la boîte (en fin de liste, ignorés par ActionsPanel::applyDialog) : la
// graine d'un filtre aléatoire et les couleurs de premier plan et d'arrière-plan
constexpr const char* kSeed = "x:seed=";
constexpr const char* kForeground = "x:fg=";
constexpr const char* kBackground = "x:bg=";

std::optional<std::string> extra(const std::vector<std::string>& values, const char* key)
{
    for (const std::string& v : values)
        if (v.starts_with(key)) return v.substr(std::char_traits<char>::length(key));
    return std::nullopt;
}

std::optional<uint32_t> storedSeed(const std::vector<std::string>& values)
{
    const auto text = extra(values, kSeed);
    if (!text) return {};
    bool ok = false;
    const auto value = fromStd(*text).toUInt(&ok);
    if (!ok) return {};
    return value;
}

// Les couleurs des outils et le motif font partie du filtre, même quand sa boîte vient d'un autre document.
auto useFilterInputs(ToolState& tools, const std::vector<std::string>& values)
{
    // Rendues à leur cible : la boîte a pu en changer
    const auto pair = tools.colorPair;
    const auto before = tools.pairColors(pair);
    if (const auto c = extra(values, kForeground)) tools.foreground = QColor(fromStd(*c));
    if (const auto c = extra(values, kBackground)) tools.background = QColor(fromStd(*c));
    const auto seed = storedSeed(values);
    const auto previous = seed ? setFilterSeedOverride(seed) : std::nullopt;
    return qScopeGuard([&tools, pair, before, replaced = seed.has_value(), previous] {
        if (replaced) setFilterSeedOverride(previous); // une graine déjà imposée le reste
        tools.setPairColors(pair, before);
    });
}

// Flamme, Cadre et Arbre : Dernier filtre ne les reprend pas
bool drawsArt(const QString& id)
{
    return id == QLatin1String("filter.render.flame") || id == QLatin1String("filter.render.pictureFrame") || id == QLatin1String("filter.render.tree");
}

QString cacheKey(const img::SmartFilter& f)
{
    QString key = fromStd(f.command);
    for (const std::string& v : f.values) key += QChar(0x1f) + fromStd(v);
    return key;
}

} // namespace

// Un calque masqué ne se modifie pas sans être vu : Couper, Effacer, Remplir, Contour et les filtres sont grisés, quel que
// soit le calque ; Copier reste, et Convertir pour les filtres dynamiques, qui ne fait que l'envelopper (PhotoCraft
// #10476, #27088). Flamme, Cadre et Arbre dessinent sur leur propre calque
void MainWindow::greyHiddenLayer()
{
    const Session* s = currentSession();
    if (!s || !s->hiddenForEdits()) return;
    for (const char* id : {"edit.fill", "edit.stroke"}) commands_[QLatin1String(id)]->setEnabled(false);
    // Couper vise aussi des points ou des composants de tracé
    if ((tools_.tool != Tool::PathSelection && tools_.tool != Tool::DirectSelection) || currentCanvas()->selectedComponents().empty())
        commands_[QStringLiteral("edit.cut")]->setEnabled(false);
    // Suppr vise aussi une note ou un tracé
    if (!(tools_.tool == Tool::Note && s->selectedNote() >= 0) && !currentCanvas()->clearsWorkPath()) commands_[QStringLiteral("edit.clear")]->setEnabled(false);
    for (const auto& [id, action] : commands_.asKeyValueRange())
        if (id.startsWith(QLatin1String("filter.")) && id != QLatin1String("filter.convertForSmartFilters") && !drawsArt(id)) action->setEnabled(false);
    for (QAction* a : std::as_const(pluginActions_)) a->setEnabled(false);
    for (QAction* a : std::as_const(galleryMenuItems_))
        if (a->property("galleryEffect").toBool()) a->setEnabled(false);
}

bool MainWindow::filterTakesText(const QString& id) const
{
    if (!id.startsWith(QLatin1String("filter.")) || id == QLatin1String("filter.convertForSmartFilters")) return false;
    // Flamme, Cadre et Arbre se dessinent sur leur propre calque
    if (drawsArt(id)) return false;
    const Session* s = currentSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    return l && l->text && !s->grayTarget() && !s->targetLocked() && (id != QLatin1String("filter.lastFilter") || lastFilter_);
}

bool MainWindow::prepareTextFilter(const QString& id)
{
    Session* s = idleSession();
    if (!s) return false;
    QMessageBox box(QMessageBox::Question, tr("Imagine"),
                    tr("Ce calque de texte doit être pixellisé avant de poursuivre. Son texte ne sera plus modifiable. Pixelliser le texte ?"), QMessageBox::NoButton, this);
    QAbstractButton* raster = box.addButton(tr("Pixelliser"), QMessageBox::AcceptRole);
    // Seulement pour un filtre qui peut devenir dynamique
    const bool dynamic = id == QLatin1String("filter.lastFilter") ? lastFilter_ && lastFilter_->name == lastFilterName_ && smartFilterAllowed(lastFilterCommand_)
                                                                 : smartFilterAllowed(id);
    QAbstractButton* smart = dynamic ? box.addButton(tr("Convertir en objet dynamique"), QMessageBox::ActionRole) : nullptr;
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(static_cast<QPushButton*>(raster));
    box.exec();
    if (box.clickedButton() == raster) return s->rasterizePart(Session::RasterizePart::Text);
    if (!smart || box.clickedButton() != smart) return false;
    convertToSmartObject();
    return s->takesSmartFilter();
}

bool MainWindow::refusesEmptyLayer(const QString& command)
{
    const QString id = command == QLatin1String("filter.lastFilter") && lastFilter_ && lastFilter_->name == lastFilterName_ ? lastFilterCommand_ : command;
    const bool hue = id == QLatin1String("image.adjustments.hueSaturation"), lookup = id == QLatin1String("image.adjustments.colorLookup"),
               bright = id == QLatin1String("image.adjustments.brightnessContrast"), mixer = id == QLatin1String("image.adjustments.channelMixer");
    const bool blackWhite = id == QLatin1String("image.adjustments.blackWhite"), shadows = id == QLatin1String("image.adjustments.shadowsHighlights");
    const bool posterize = id == QLatin1String("image.adjustments.posterize"); // PhotoCraft #25893
    const bool replace = id == QLatin1String("image.adjustments.replaceColor");
    const bool selective = id == QLatin1String("image.adjustments.selectiveColor"), box = id == QLatin1String("filter.blur.boxBlur"),
               minimum = id == QLatin1String("filter.other.minimum"); // PhotoCraft #30898
    // Une seule couche reste permise ; les autres filtres passent sur un calque vide : Nuages le remplit (PhotoCraft #27243, #27719, #31760, #30223, #32197, #31939)
    static const QSet<QString> needPixels{
        QStringLiteral("filter.blur.radialBlur"),     QStringLiteral("filter.blur.smartBlur"),           QStringLiteral("filter.distort.pinch"),
        QStringLiteral("filter.distort.ripple"),      QStringLiteral("filter.distort.spherize"),         QStringLiteral("filter.distort.twirl"),
        QStringLiteral("filter.distort.shear"),       QStringLiteral("filter.distort.wave"),             QStringLiteral("filter.distort.zigZag"),           QStringLiteral("filter.noise.median"),
        QStringLiteral("filter.noise.reduceNoise"),   QStringLiteral("filter.other.hsbHsl"),             QStringLiteral("filter.pixelate.crystallize"),
        QStringLiteral("filter.pixelate.facet"),      QStringLiteral("filter.pixelate.fragment"),        QStringLiteral("filter.pixelate.mezzotint"),
        QStringLiteral("filter.pixelate.pointillize"), QStringLiteral("filter.render.differenceClouds"), QStringLiteral("filter.render.lensFlare"),
        QStringLiteral("filter.sharpen.unsharpMask"), QStringLiteral("filter.stylize.tiles"),            QStringLiteral("filter.stylize.wind"),
        QStringLiteral("filter.stylize.diffuse"),     // PhotoCraft #29484
        QStringLiteral("filter.stylize.extrude"),     // PhotoCraft #29825
        QStringLiteral("filter.sharpen.sharpen"),     QStringLiteral("filter.sharpen.sharpenMore"),
        QStringLiteral("filter.sharpen.sharpenEdges"), // PhotoCraft #30252
        QStringLiteral("filter.stylize.findEdges"),   QStringLiteral("filter.stylize.solarize"), // PhotoCraft #30265
        QStringLiteral("filter.video.deInterlace"),   // PhotoCraft #28016
        QStringLiteral("filter.video.ntscColors")};
    const bool painted = box || minimum || needPixels.contains(id);
    if (!hue && !lookup && !bright && !mixer && !blackWhite && !shadows && !selective && !replace && !posterize && !painted) return false;
    const Session* s = currentSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !l->hasPixels() || s->grayTarget()) return false;
    if (blackWhite && (l->smart || s->doc().color.format.mode != img::ColorMode::Rgb)) return false;
    if ((shadows || selective || replace || posterize || painted) && l->smart) return false;
    if (replace && std::popcount(s->colorTarget()) == 1) return false; // PhotoCraft #26054
    if (painted && (l->text || !s->allColorsTargeted())) return false;
    if (!img::contentBounds(*l).empty()) return false;
    QMessageBox::warning(this, tr("Imagine"),
                         blackWhite ? tr("Impossible d'exécuter la commande Noir et blanc : le calque actif est vide.")
                         : shadows ? tr("Impossible d'exécuter la commande Tons foncés/Tons clairs : le calque actif est vide.")
                         : hue    ? tr("Impossible d'exécuter la commande Teinte/Saturation : le calque actif est vide.")
                         : lookup ? tr("Impossible d'exécuter la commande Correspondance de couleurs : le calque actif est vide.")
                         : selective ? tr("Impossible d'exécuter la commande Correction sélective : le calque actif est vide.")
                         : replace ? tr("Impossible d'exécuter la commande Remplacement de couleur : le calque actif est vide.")
                         : posterize ? tr("Impossible d'exécuter la commande Isohélie : le calque actif est vide.")
                         : box ? tr("Impossible d'exécuter la commande Flou uniforme : la zone sélectionnée est vide.")
                         : minimum ? tr("Impossible d'exécuter la commande Minimum : la zone sélectionnée est vide.")
                         : painted ? tr("Impossible d'exécuter la commande : la zone sélectionnée est vide.")
                         : bright ? tr("Impossible d'exécuter la commande Luminosité/Contraste : le calque actif est vide.")
                                  : tr("Impossible d'exécuter la commande Mélangeur de couches : le calque actif est vide."));
    return true;
}

bool MainWindow::smartFilterAllowed(const QString& id) const
{
    if (id == QLatin1String(kPluginFilter)) return true;
    // Image › Réglages sur un objet dynamique : un filtre dynamique (PhotoCraft adjust_as_smart_filter), sauf Virage HDR et
    // Correspondance de la couleur
    static const QStringList adjustments{
        QStringLiteral("image.adjustments.invert"),         QStringLiteral("image.adjustments.desaturate"),     QStringLiteral("image.adjustments.equalize"),
        QStringLiteral("image.adjustments.brightnessContrast"), QStringLiteral("image.adjustments.posterize"), QStringLiteral("image.adjustments.threshold"),
        QStringLiteral("image.adjustments.exposure"),       QStringLiteral("image.adjustments.hueSaturation"),  QStringLiteral("image.adjustments.levels"),
        QStringLiteral("image.adjustments.curves"),         QStringLiteral("image.adjustments.vibrance"),       QStringLiteral("image.adjustments.colorBalance"),
        QStringLiteral("image.adjustments.blackWhite"),     QStringLiteral("image.adjustments.photoFilter"),    QStringLiteral("image.adjustments.channelMixer"),
        QStringLiteral("image.adjustments.selectiveColor"), QStringLiteral("image.adjustments.gradientMap"),    QStringLiteral("image.adjustments.shadowsHighlights"),
        QStringLiteral("image.adjustments.colorLookup"),    QStringLiteral("image.adjustments.replaceColor")};
    if (adjustments.contains(id)) return commandRuns_.contains(id);
    if (!id.startsWith(QLatin1String("filter.")) || !commandRuns_.contains(id)) return false;
    // Flou de l'objectif et Point de fuite ne sont pas des filtres dynamiques dans Photoshop
    static const QStringList excluded{QStringLiteral("filter.lastFilter"),        QStringLiteral("filter.convertForSmartFilters"),
                                      QStringLiteral("filter.blur.lensBlur"),     QStringLiteral("filter.vanishingPoint"),
                                      QStringLiteral("filter.neuralFilters")};
    return !excluded.contains(id);
}

std::vector<std::string> MainWindow::smartFilterExtras() const
{
    std::vector<std::string> out;
    if (const auto seed = lastFilterSeed()) out.push_back(kSeed + std::to_string(*seed));
    out.push_back(kForeground + tools_.foreground.name(QColor::HexArgb).toStdString());
    out.push_back(kBackground + tools_.background.name(QColor::HexArgb).toStdString());
    return out;
}

// Le nom d'un filtre dynamique : celui de sa commande, comme dans Photoshop
QString MainWindow::filterLabel(const QString& id) const
{
    // Le filtre dynamique prend le nom du calque de réglage (PhotoCraft #26734)
    QString name = labels_.value(id == QLatin1String("image.adjustments.vibrance") ? QStringLiteral("layer.newAdjustmentLayer.vibrance") : id);
    name.remove(QLatin1Char('&'));
    if (name.endsWith(QStringLiteral("…"))) name.chop(1);
    if (name.endsWith(QStringLiteral("..."))) name.chop(3);
    return name;
}

void MainWindow::runSmartFilter(const QString& id, int replace, const std::vector<std::string>& values)
{
    Session* s = idleSession();
    const auto run = commandRuns_.value(id);
    if (!s || !run) return;
    if (s->keptFilterStays(s->doc().active(), nullptr, replace)) return;
    // Réglages hors de la boîte (couleurs, graine) repris quand on modifie un filtre
    const auto inputs = useFilterInputs(tools_, values);
    const uint64_t before = s->history().currentId();
    clearFilterSeed();
    // Un accès direct à la galerie prend le nom de l'effet finalement
    // validé. La boîte peut remplacer l'effet de départ ou en empiler plusieurs.
    const bool direct = initialGalleryFilter_ >= 0 && id == QLatin1String("filter.filterGallery");
    if (replace >= 0) s->setLaterFilters(laterFilters(s, s->doc().active(), replace));
    s->beginSmartFilter(id, replace, direct ? QString() : filterLabel(id));
    s->setSmartFilterValues(smartFilterExtras());
    std::vector<std::string> fields, details; // champs de la boîte, gardés pour Filtre › Dernier filtre
    {
        FilterDialogWatcher watcher(values, false, [this, s, &fields, &details](const std::vector<std::string>& v, const std::vector<std::string>& shown) {
            fields = v, details = shown;
            std::vector<std::string> all = v;
            const auto more = smartFilterExtras();
            all.insert(all.end(), more.begin(), more.end());
            s->setSmartFilterValues(all);
        });
        // Un réglage modifié : sa boîte part du réglage gardé, comme pour un calque de réglage
        const auto stored = img::storedSmartAdjustment(values);
        std::optional<AdjustDialog::SmartEdit> edit;
        if (stored) edit.emplace(*stored);
        run();
    }
    s->endSmartFilter();
    // Une annulation laisse Dernier filtre intact. Après modification, reprendre le motif validé
    // et ses couleurs avant de rendre à l’utilisateur les couleurs courantes de ses outils.
    if ((s->isLate() || s->history().currentId() != before) && lastFilter_ && id.startsWith(QLatin1String("filter.")) && !drawsArt(id)) {
        lastFilterName_ = lastFilter_->name;
        lastFilterCommand_ = id;
        lastFilterValues_ = fields;
        const auto more = smartFilterExtras();
        lastFilterValues_.insert(lastFilterValues_.end(), more.begin(), more.end());
        keepFilterStep(id, fields, details);
    }
    updateActions();
}

// L'aperçu d'un filtre au milieu de la pile montre aussi ceux qui le suivent : il lui faut leur calcul sur une partie de l'image
std::optional<std::vector<Session::PartialFilter>> MainWindow::laterFilters(Session* s, int layer, int index)
{
    std::vector<Session::PartialFilter> out;
    const auto object = s->doc().layer(layer).smart;
    if (!object) return {};
    for (size_t i = static_cast<size_t>(index) + 1; i < object->filters.size(); ++i) {
        const img::SmartFilter& f = object->filters[i];
        if (!f.visible) continue;
        // Une texture se cale sur le contenu placé, pas sur la partie calculée
        if (f.mockup || f.displacement || f.command.starts_with("filter.render.")) return {};
        const bool wide = f.command == "image.adjustments.equalize" || f.command == "image.adjustments.shadowsHighlights";
        if (const auto fn = wide ? Session::Filter() : img::recordedAdjustmentFilter(f)) {
            out.push_back({[fn](double) { return fn; }, 0, 0}); // chaque pixel seul
            continue;
        }
        const QString key = cacheKey(f);
        if (!smartPartialCache_.contains(key)) {
            Session::PartialFilter partial;
            rebuildSmartFilter(s, layer, f, &partial);
            smartPartialCache_.insert(key, std::move(partial));
        }
        const Session::PartialFilter& partial = smartPartialCache_[key];
        if (!partial.make) return {};
        out.push_back(partial);
    }
    return out;
}

Session::Filter MainWindow::rebuildSmartFilter(Session* s, int layer, const img::SmartFilter& f, Session::PartialFilter* partial)
{
    const QString id = fromStd(f.command);
    if (layer < 0 || layer >= s->doc().layerCount()) return {};
    // Une carte incorporée se calcule dans le cœur. Un filtre incomplet ne doit jamais rouvrir le sélecteur de fichier.
    if (id == QLatin1String("filter.distort.displace")) return {};
    if (id == QLatin1String("filter.liquify")) return recordedLiquify(f.values);
    if (id == QLatin1String("filter.adaptiveWideAngle")) return recordedWideAngle(f.values);
    if (img::isWarpFilter(f)) return img::recordedWarpFilter(f);
    if (f.command == kPluginFilter) return recordedPluginFilter(s, f.values);
    if (id == QLatin1String("filter.lensCorrection")) {
        if (auto fn = recordedLensCorrection(f.values)) return makeFilter(s->doc().layer(layer).transparencyLocked(), std::move(*fn));
        return {};
    }
    if (id.startsWith(QLatin1String("filter.blurGallery.")) || id == QLatin1String("filter.render.lightingEffects") ||
        id == QLatin1String("filter.filterGallery")) {
        std::optional<FilterFn> fn;
        if (id == QLatin1String("filter.filterGallery")) fn = recordedFilterGallery(f.values, s->doc().bounds());
        else if (id == QLatin1String("filter.render.lightingEffects")) fn = recordedLighting(f.values, s->doc().bounds());
        else fn = recordedBlurGallery(f.values);
        if (fn) return makeFilter(s->doc().layer(layer).transparencyLocked(), std::move(*fn));
        return {};
    }
    if (id == QLatin1String("filter.cameraRaw")) {
        if (const auto text = extra(f.values, "l:"))
            if (auto p = img::crDecode(*text)) return makeFilter(s->doc().layer(layer).transparencyLocked(), cameraRawFilter(*p, storedSeed(f.values).value_or(0)));
    }
    // Un réglage gardé entier se refait sans sa boîte
    if (auto fn = img::recordedAdjustmentFilter(f)) return fn;
    const auto run = commandRuns_.value(id);
    if (!run) return {};
    // Les réglages retenus des boîtes et le dernier filtre ne changent pas
    QSettings settings;
    settings.beginGroup(QStringLiteral("filter"));
    QHash<QString, QVariant> saved;
    for (const QString& k : settings.allKeys()) saved.insert(k, settings.value(k));
    const auto last = lastFilter_;
    const auto inputs = useFilterInputs(tools_, f.values);
    Session* forced = forcedSession_;
    forcedSession_ = s;
    const int active = s->doc().active();
    if (active != layer) s->setActiveLayer(layer);
    s->setCapturingFilter(true);
    {
        FilterDialogWatcher watcher(f.values, true, nullptr);
        run();
    }
    Session::Filter fn = s->capturedFilter();
    if (partial) *partial = s->capturedPartial();
    s->setCapturingFilter(false);
    if (active != layer) s->setActiveLayer(active);
    forcedSession_ = forced;
    lastFilter_ = last;
    settings.remove(QString());
    for (auto it = saved.cbegin(); it != saved.cend(); ++it) settings.setValue(it.key(), it.value());
    return fn;
}

void MainWindow::resolveSmartFilters(Session* s)
{
    if (!s) return;
    // Calcul retrouvé pour un état d'historique sans lui (le document tel qu'il a été ouvert)
    static QPointer<MainWindow> installed;
    if (installed != this) {
        installed = this;
        img::setSmartFilterResolver([](const img::SmartFilter& f) {
            if (!installed || f.command == "psd.unsupportedFilter") return Session::Filter{};
            return installed->smartFilterCache_.value(cacheKey(f));
        });
    }
    QStringList absent;
    for (int i = 0; i < s->doc().layerCount(); ++i) {
        const img::Layer& l = s->doc().layer(i);
        if (!l.smart || l.smart->filters.empty()) continue;
        bool missing = false;
        // Les données des filtres inconnus restent dans le fichier, sans copie dans le cache de calcul.
        for (const img::SmartFilter& f : l.smart->filters)
            if (f.command != "psd.unsupportedFilter" && (f.name.empty() || (!f.fn && !f.mockup && !f.displacement))) {
                missing = true;
                break;
            }
        if (!missing) continue;
        auto sm = std::make_shared<img::SmartObject>(*l.smart);
        for (img::SmartFilter& f : sm->filters) {
            if (f.command == "psd.unsupportedFilter") continue;
            if (f.name.empty()) f.name = filterLabel(fromStd(f.command)).toStdString(); // lu dans un PSD
            if (f.fn || f.mockup || f.displacement) continue;
            const QString key = cacheKey(f);
            if (!smartFilterCache_.contains(key)) {
                auto fn = rebuildSmartFilter(s, i, f);
                if (!fn && f.command == kPluginFilter) { // installé plus tard, il se retrouvera
                    if (const QString name = fromStd(f.name); !absent.contains(name)) absent << name;
                    continue;
                }
                smartFilterCache_.insert(key, std::move(fn));
            }
            f.fn = smartFilterCache_.value(key);
        }
        // Les pixels lus dans le fichier sont déjà le rendu : seul le calcul est ajouté
        s->doc().layer(i).smart = std::move(sm);
    }
    if (absent.isEmpty()) return;
    const QString note = tr("Module externe absent, désactivé ou incompatible : %1. L'image enregistrée est montrée ; le filtre est ignoré dès que l'objet dynamique est recalculé.").arg(absent.join(QStringLiteral(", ")));
    const QString already = statusBar()->currentMessage();
    if (already.contains(note)) return;
    statusBar()->showMessage(already.isEmpty() ? note : already + QLatin1Char(' ') + note, 15000);
}

void MainWindow::editSmartFilter(int layer, int index)
{
    Session* s = idleSession();
    if (!s || layer < 0 || layer >= s->doc().layerCount()) return;
    const img::Layer& l = s->doc().layer(layer);
    if (!l.smart || index < 0 || index >= static_cast<int>(l.smart->filters.size())) return;
    if (l.allLocks() & img::LockAll) { // le sien ou celui de son groupe (PhotoCraft #31333)
        statusBar()->showMessage(tr("Ce filtre dynamique ne peut pas être modifié : le calque « %1 » est verrouillé.").arg(QString::fromStdString(l.name)), 5000);
        return;
    }
    const img::SmartFilter f = l.smart->filters[static_cast<size_t>(index)];
    if (f.mockup) { // Paramètres de la maquette
        if (layer != s->doc().activeOrNone()) s->setActiveLayer(layer);
        mockupSettings(layer, index);
        return;
    }
    if (img::isWarpFilter(f)) { // ses épingles ou ses plans, sur l'image
        CanvasWidget* c = currentCanvas();
        if (!c || c->isTransforming() || c->isStroking()) return;
        if (layer != s->doc().activeOrNone()) s->setActiveLayer(layer);
        s->setEditingFilterMask(false);
        s->setEditingMask(false);
        const bool puppet = f.command == img::kPuppetFilter;
        if (!s->canPuppetWarp()) {
            statusBar()->showMessage(tr("Ce filtre dynamique ne peut pas être modifié : le calque est masqué, vide ou verrouillé, ou plusieurs calques sont sélectionnés."), 5000);
            return;
        }
        if (puppet) c->beginPuppetWarp(index);
        else c->beginPerspectiveWarp(index);
        return;
    }
    if (f.command == kPluginFilter) {
        if (layer != s->doc().activeOrNone()) s->setActiveLayer(layer);
        s->setEditingFilterMask(false);
        s->setEditingMask(false);
        const auto recorded = recordedPlugin(f.values);
        if (recorded && s->smartFilterTarget()) runSmartPlugin(fromStd(recorded->id), index, recorded->params);
        return;
    }
    const bool chooseMap = img::psd::pendingDisplacement(f).has_value();
    auto linked = chooseMap ? std::nullopt : img::psd::pendingGallery(f);
    const QString id = chooseMap ? QStringLiteral("filter.distort.displace")
                                 : linked ? QStringLiteral("filter.filterGallery") : fromStd(f.command);
    if (!smartFilterAllowed(id)) return;
    if (linked) {
        const auto source = l.smart;
        if (!chooseGalleryTextures(this, *linked) || s != idleSession() || layer >= s->doc().layerCount() ||
            s->doc().layer(layer).smart != source) return;
    }
    // Un filtre sans boîte de dialogue (Nuages, Facettes…) n'a rien à modifier
    if (!chooseMap && !linked && !f.displacement && std::none_of(f.values.begin(), f.values.end(), [](const std::string& v) { return !v.starts_with("x:"); })) return;
    if (layer != s->doc().activeOrNone()) s->setActiveLayer(layer);
    s->setEditingFilterMask(false);
    s->setEditingMask(false);
    // La carte et ses réglages suffisent. L’ancien numéro d’onglet n’a plus de sens.
    if (linked) runSmartFilter(id, index, linked->fields);
    else runSmartFilter(id, index, (chooseMap || f.displacement) ? std::vector<std::string>{} : img::smartFilterValues(s->doc().layer(layer), index));
}

// Un module externe sur un objet dynamique : un filtre dynamique qui garde son identifiant et ses réglages (PhotoCraft). Une
// extension d'Imagine qui crée un calque n'a pas de sens ici
void MainWindow::runSmartPlugin(const QString& id, int replace, const std::optional<img::json::Value>& stored)
{
    Session* s = idleSession();
    const auto plugin = img::plugin::registry::get(id.toStdString());
    if (!plugin) {
        QMessageBox::warning(this, tr("Modules externes"),
                             fromStd(img::plugin::Error{img::plugin::Error::Kind::NotFound, id.toStdString()}.text()));
        return;
    }
    if (!s || plugin->manifest().layerCopy || s->keptFilterStays(s->doc().active(), nullptr, replace)) return;
    const bool dialog = !plugin->manifest().params.empty();
    if (!dialog && replace >= 0) return; // rien à modifier
    QString name = pluginMenuName(*plugin);
    if (name.endsWith(QStringLiteral("…"))) name.chop(1);
    const uint64_t before = s->history().currentId();
    if (replace >= 0) s->setLaterFilters(laterFilters(s, s->doc().active(), replace));
    s->beginSmartFilter(QLatin1String(kPluginFilter), replace, name);
    std::vector<std::string> values{pluginFilterValue(*plugin, img::json::Value::object())};
    std::optional<LastFilter> done;
    if (dialog) {
        done = runPluginFilter(this, s, plugin, stored);
        values = s->smartFilterValues();
        if (done && pluginFailed(s, before, done->pluginError)) done.reset();
    } else {
        s->setSmartFilterValues(values);
        auto error = std::make_shared<std::optional<img::plugin::Error>>();
        LastFilter quick{pluginMenuName(*plugin), pluginFilterFn(plugin, img::json::Value::object(), QSize(s->doc().width(), s->doc().height()), error), error, false,
                         plugin->manifest().overlap};
        repeatingSmart_ = true; // les réglages sont déjà posés
        applyQuickFilter(quick);
        repeatingSmart_ = false;
        if (s->history().currentId() != before) done = std::move(quick);
    }
    s->endSmartFilter();
    if (done) rememberPlugin(std::move(*done), std::move(values));
    updateActions();
}

void MainWindow::rememberPlugin(LastFilter done, std::vector<std::string> values)
{
    lastFilter_ = std::move(done);
    lastFilterName_ = lastFilter_->name;
    lastFilterCommand_ = QLatin1String(kPluginFilter);
    lastFilterValues_ = std::move(values);
}

bool MainWindow::canEditLastFilter() const
{
    if (!lastFilter_ || lastFilter_->name != lastFilterName_ || !smartFilterAllowed(lastFilterCommand_)) return false;
    if (lastFilterCommand_ == QLatin1String(kPluginFilter)) { // un module encore installé, et qui a une boîte
        const auto recorded = recordedPlugin(lastFilterValues_);
        const auto plugin = recorded ? img::plugin::registry::get(recorded->id) : nullptr;
        return plugin && !plugin->manifest().params.empty();
    }
    const auto* command = commands_.value(lastFilterCommand_);
    if (!command || !command->isEnabled()) return false;
    if (lastFilterCommand_ == QLatin1String("filter.distort.displace")) return lastFilter_->displacement != nullptr;
    // Les filtres sans boîte ont seulement des valeurs auxiliaires (graine ou couleurs).
    return std::any_of(lastFilterValues_.begin(), lastFilterValues_.end(),
                       [](const std::string& field) { return !field.starts_with("x:"); });
}

void MainWindow::reopenLastPlugin()
{
    Session* s = idleSession();
    const auto recorded = recordedPlugin(lastFilterValues_);
    if (!s || !recorded) return;
    // La boîte d'un calque s'ouvre d'elle-même sur les derniers réglages ; celle d'un filtre dynamique les reçoit
    if (s->takesSmartFilter()) runSmartPlugin(fromStd(recorded->id), -1, recorded->params);
    else runPlugin(fromStd(recorded->id));
}

void MainWindow::runFilterCommand(const QString& id, const std::function<void()>& run, const std::vector<std::string>& values)
{
    Session* s = idleSession();
    if (s && s->takesSmartFilter() && smartFilterAllowed(id)) {
        runSmartFilter(id, -1, values);
        return;
    }
    const auto inputs = useFilterInputs(tools_, values);
    // Filtre ordinaire : sa commande et ses réglages gardés, pour Filtre › Dernier filtre sur un objet dynamique
    const uint64_t before = s ? s->history().currentId() : 0;
    clearFilterSeed();
    std::vector<std::string> fields, details;
    {
        FilterDialogWatcher watcher(values, false, [&](const std::vector<std::string>& v, const std::vector<std::string>& shown) { fields = v, details = shown; });
        run();
    }
    if (!s || s != idleSession() || s->history().currentId() == before || !lastFilter_ || drawsArt(id)) return;
    lastFilterCommand_ = id;
    lastFilterValues_ = fields;
    const auto more = smartFilterExtras();
    lastFilterValues_.insert(lastFilterValues_.end(), more.begin(), more.end());
    lastFilterName_ = lastFilter_->name;
    keepFilterStep(id, fields, details);
}

// L'étape que Filtre › Dernier filtre enregistre : le filtre qu'il reprend et ses réglages, pas « Dernier filtre », qui
// rejouerait celui du moment (PhotoCraft #3091)
void MainWindow::keepFilterStep(const QString& id, const std::vector<std::string>& values, const std::vector<std::string>& details)
{
    lastFilterStep_ = {};
    if (id == QLatin1String("filter.cameraRawFilter")) return; // ses réglages ne sont pas ceux des champs
    lastFilterStep_.command = id.toStdString();
    lastFilterStep_.label = filterLabel(id).toStdString();
    lastFilterStep_.hasDialog = !values.empty();
    lastFilterStep_.values = values;
    lastFilterStep_.details = details;
}

bool MainWindow::repeatSmartFilter()
{
    Session* s = idleSession();
    if (!s || !s->takesSmartFilter() || !lastFilter_) return false;
    if (lastFilter_->name != lastFilterName_ || !smartFilterAllowed(lastFilterCommand_)) return false;
    if (lastFilterCommand_ == QLatin1String("filter.distort.displace") && !lastFilter_->fn.displacement) {
        QMessageBox::warning(this, tr("Imagine"), QObject::tr("La carte de déplacement dépasse la limite de 16 777 216 pixels des filtres dynamiques."));
        return false;
    }
    if (s->keptFilterStays(s->doc().active())) return true;
    s->beginSmartFilter(lastFilterCommand_);
    s->setSmartFilterValues(lastFilterValues_);
    repeatingSmart_ = true;
    applyQuickFilter(*lastFilter_);
    repeatingSmart_ = false;
    s->endSmartFilter();
    return true;
}

bool MainWindow::smartFilterBlendingOptions(int layer, int index)
{
    Session* s = idleSession();
    if (!s || layer < 0 || layer >= s->doc().layerCount()) return false;
    img::Layer& l = s->doc().layer(layer);
    if (!l.smart || l.smart->filters.empty()) return false;
    if (index < 0 || index >= static_cast<int>(l.smart->filters.size())) index = static_cast<int>(l.smart->filters.size()) - 1;
    const img::SmartFilter f = l.smart->filters[static_cast<size_t>(index)];
    // La boîte de Photoshop : « Options de fusion (Flou gaussien) », Mode, Opacité, Aperçu
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("smartFilterBlending"));
    dlg.setWindowTitle(tr("Options de fusion (%1)").arg(fromStd(f.name)));
    auto* form = new QFormLayout(&dlg);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("smartFilterMode"));
    fillBlendModes(mode);
    selectBlendMode(mode, f.blend);
    // Les listes relevées : Lab et Niveaux de gris 8 bits, RVB 32 bits ; ailleurs, tous les modes (PhotoCraft #26619)
    if (const img::PixelFormat format = s->doc().color.format;
        format.sample == img::SampleType::U8 ? format.mode == img::ColorMode::Lab || format.mode == img::ColorMode::Grayscale
                                            : format.sample == img::SampleType::F32 && format.mode == img::ColorMode::Rgb)
        greyBlendModes(mode, img::greyedModes(format));
    auto* opacityRow = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 100);
    auto* opacity = new QSpinBox;
    opacity->setObjectName(QStringLiteral("smartFilterOpacity"));
    opacity->setRange(0, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue((f.opacity * 100 + 127) / 255);
    slider->setValue(opacity->value());
    opacityRow->addWidget(slider, 1);
    opacityRow->addWidget(opacity);
    connect(slider, &QSlider::valueChanged, opacity, &QSpinBox::setValue);
    connect(opacity, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(tr("Mode :"), mode);
    form->addRow(tr("Opacité :"), opacityRow);
    form->addRow(QString(), preview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Aperçu : l'objet refait avec ces options, sans état d'historique ; Annuler rend l'objet d'avant. Un grand document est
    // calculé dans un autre fil, et OK attend le dernier résultat sans bloquer l'interface
    LivePreview live(&dlg, s, nullptr);
    live.setTarget({});
    const auto made = std::make_shared<std::optional<img::Layer>>(); // le dernier résultat montré
    bool closing = false;
    const img::Layer before = l;
    const auto savedSmart = l.smart;
    const img::TileBuffer savedPixels = l.pixels;
    const int savedX = l.x, savedY = l.y;
    const auto restore = [&] {
        made->reset();
        img::Layer& t = s->doc().layer(layer);
        const QRect was(t.bounds().x, t.bounds().y, t.bounds().w, t.bounds().h);
        t.smart = savedSmart;
        t.pixels = savedPixels;
        t.x = savedX;
        t.y = savedY;
        const img::Rect b = t.bounds();
        emit s->pixelsChanged(was.united(QRect(b.x, b.y, b.w, b.h)));
    };
    // Les filtres du dessus ne paraissent pas dans l'aperçu ; ils reviennent à la fermeture, et la boîte le dit (PhotoCraft #26617)
    const bool above = l.smart->filtersEnabled &&
                       std::any_of(l.smart->filters.begin() + index + 1, l.smart->filters.end(), [](const img::SmartFilter& g) { return g.visible; });
    const auto opacityOf = [&] { return static_cast<uint8_t>((opacity->value() * 255 + 50) / 100); };
    const auto settingsOf = [&](img::SmartObject& sm) {
        img::SmartFilter& g = sm.filters[static_cast<size_t>(index)];
        g.blend = blendModeOf(mode);
        g.opacity = opacityOf();
    };
    const auto show = [s, layer, made](const img::Layer& next) {
        img::Layer& t = s->doc().layer(layer);
        const img::Rect was = t.bounds();
        t.smart = next.smart;
        t.pixels = next.pixels;
        t.x = next.x;
        t.y = next.y;
        *made = next;
        emit s->pixelsChanged(toQRect(was.united(t.bounds())));
    };
    // Rend faux si l'aperçu doit se calculer ici
    const auto request = [&] {
        const auto render = s->smartEditRender(before, [index, blend = blendModeOf(mode), opacity = opacityOf()](img::SmartObject& sm) {
            img::SmartFilter& g = sm.filters[static_cast<size_t>(index)];
            g.blend = blend;
            g.opacity = opacity;
            for (size_t k = static_cast<size_t>(index) + 1; k < sm.filters.size(); ++k) sm.filters[k].visible = false;
        });
        if (!render) return false;
        LiveFilter all;
        all.whole = [render, show](const std::vector<img::Rect>&) -> std::function<void()> { return [show, next = render()] { show(next); }; };
        return live.request(std::move(all));
    };
    const auto update = [&] {
        if (closing) return;
        if (!preview->isChecked()) {
            live.stop();
            restore();
            return;
        }
        if (request()) return;
        restore();
        img::Layer next = s->doc().layer(layer);
        img::editSmartFilters(next, s->doc().bounds(), [&](img::SmartObject& sm) {
            settingsOf(sm);
            for (size_t k = static_cast<size_t>(index) + 1; k < sm.filters.size(); ++k) sm.filters[k].visible = false;
        });
        show(next);
    };
    const auto changed = [&] { return blendModeOf(mode) != f.blend || opacityOf() != f.opacity; };
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (!changed() || (!made->has_value() && !live.started())) return dlg.accept();
        if (!closing && !preview->isChecked() && !request()) return dlg.accept();
        if (live.settled()) return dlg.accept();
        if (!std::exchange(closing, true)) {
            dlg.setCursor(Qt::BusyCursor);
            mode->setEnabled(false);
            slider->setEnabled(false);
            opacity->setEnabled(false);
            preview->setEnabled(false);
            connect(&live, &LivePreview::idle, &dlg, &QDialog::accept);
        }
        live.hurry();
    });
    connect(opacity, &QSpinBox::valueChanged, &dlg, update);
    connect(mode, &QComboBox::currentIndexChanged, &dlg, update);
    connect(preview, &QCheckBox::toggled, &dlg, update);
    if (above) {
        update();
        QTimer::singleShot(0, &dlg, [&dlg] {
            const QString key = QStringLiteral("dialogs/smartFiltersAboveSkip");
            if (QSettings().value(key).toBool()) return;
            QMessageBox box(QMessageBox::Information, tr("Imagine"), tr("Les filtres dynamiques placés au-dessus de celui-ci n'apparaissent pas dans l'aperçu. Ils seront appliqués à la fermeture de la boîte."),
                            QMessageBox::Ok, &dlg);
            box.setObjectName(QStringLiteral("smartFiltersAboveBox"));
            auto* skip = new QCheckBox(tr("Ne plus afficher"));
            box.setCheckBox(skip);
            box.exec();
            if (skip->isChecked()) QSettings().setValue(key, true);
        });
    }
    const bool ok = dlg.exec() == QDialog::Accepted;
    // L'aperçu des derniers réglages est le résultat ; sinon (petite image, filtres au-dessus) il se calcule ici
    const auto result = !above && live.started() && live.settled() ? *made : std::optional<img::Layer>();
    live.stop();
    if (!ok || !changed()) {
        restore();
        return false;
    }
    const auto& now = result ? result->smart->filters[static_cast<size_t>(index)] : f;
    if (result && now.blend == blendModeOf(mode) && now.opacity == opacityOf()) return s->keepSmartFilters(layer, tr("Options de fusion du filtre dynamique"), *result);
    restore();
    return s->editSmartFilters(layer, tr("Options de fusion du filtre dynamique"), settingsOf);
}

void MainWindow::setSmartFilterVisible(int layer, int index, bool visible)
{
    Session* s = idleSession();
    if (!s || layer < 0 || layer >= s->doc().layerCount() || !s->doc().layer(layer).smart) return;
    const img::SmartObject& sm = *s->doc().layer(layer).smart;
    // Un filtre lu dans un PSD et non pris en charge ne peut pas être calculé : il ne s'active pas (PhotoCraft 172075ac56)
    const auto refused = [&](const img::SmartFilter& f) {
        if (f.command != "psd.unsupportedFilter") return false;
        s->refused(tr("Le filtre dynamique « %1 » n'est pas pris en charge : Imagine ne peut pas le calculer.").arg(QString::fromStdString(f.name)));
        emit s->layersChanged(); // l'œil du panneau revient
        return true;
    };
    if (index < 0) { // « Filtres dynamiques » : tous
        if (sm.filtersEnabled == visible) return;
        if (visible)
            for (const img::SmartFilter& f : sm.filters)
                if (f.visible && refused(f)) return;
        s->editSmartFilters(layer, Session::filtersEyeLabel(visible),
                            [visible](img::SmartObject& o) { o.filtersEnabled = visible; });
        return;
    }
    if (index >= static_cast<int>(sm.filters.size()) || sm.filters[static_cast<size_t>(index)].visible == visible) return;
    if (visible && sm.filtersEnabled && refused(sm.filters[static_cast<size_t>(index)])) return;
    s->editSmartFilters(layer, Session::filterEyeLabel(sm.filters[static_cast<size_t>(index)], visible),
                        [index, visible](img::SmartObject& o) { o.filters[static_cast<size_t>(index)].visible = visible; });
}

void MainWindow::deleteSmartFilter(int layer, int index)
{
    Session* s = idleSession();
    if (!s || layer < 0 || layer >= s->doc().layerCount() || !s->doc().layer(layer).smart) return;
    if (index < 0 || index >= static_cast<int>(s->doc().layer(layer).smart->filters.size())) return;
    const Session::Later later(s);
    s->editSmartFilters(layer, tr("Supprimer le filtre dynamique"), [index](img::SmartObject& o) {
        o.filters.erase(o.filters.begin() + index);
    });
}
