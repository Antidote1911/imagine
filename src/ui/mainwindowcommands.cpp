// Commandes des menus et raccourcis sans ligne de menu.
#include "mainwindow.h"
#include "mainwindow_p.h"
#include "mainwindowmenus_p.h"
#include "mainwindowaspects_p.h"

#include "actionrecorder.h"
#include "actionspanel.h"
#include "adjustdialogs.h"
#include "aligndialogs.h"
#include "analysisdialogs.h"
#include "artboardexport.h"
#include "batchdialog.h"
#include "camerarawdialog.h"
#include "canvaswidget.h"
#include "channeldialogs.h"
#include "colorrangedialog.h"
#include "contactsheet.h"
#include "contentawarefilldialog.h"
#include "core/artboard.h"
#include "core/frame.h"
#include "core/frequency.h"
#include "core/layercss.h"
#include "core/layersvg.h"
#include "core/mockup.h"
#include "core/pdfimport.h"
#include "core/psd/atn.h"
#include "core/selectmodify.h"
#include "core/smartobject.h"
#include "dicom.h"
#include "exportdialog.h"
#include "fileinfodialog.h"
#include "filtergallery.h"
#include "findreplace.h"
#include "guidedialogs.h"
#include "homescreen.h"
#include "imagedialogs.h"
#include "i18n.h"
#include "imageio.h"
#include "imageprocessor.h"
#include "layercompspanel.h"
#include "layerspanel.h"
#include "layerstyledialog.h"
#include "lensbatch.h"
#include "lensdialog.h"
#include "liquifydialog.h"
#include "matchfontdialog.h"
#include "measurementlogpanel.h"
#include "optionsbar.h"
#include "pathdialogs.h"
#include "printdialog.h"
#include "propertylinkdialog.h"
#include "psdfiles.h"
#include "rawbytes.h"
#include "rawopen.h"
#include "renderdialogs.h"
#include "saveformats.h"
#include "savewebdialog.h"
#include "scriptevents.h"
#include "session.h"
#include "smartlink.h"
#include "shapepicker.h"
#include "spellingdialog.h"
#include "startfolder.h"
#include "textrender.h"
#include "textstylespanel.h"
#include "toolbardialog.h"
#include "vanishingdialog.h"
#include "warptextdialog.h"
#include "wideangledialog.h"

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QObject>
#include <QProgressDialog>
#include <QPushButton>
#include <QRectF>
#include <QScopeGuard>
#include <QSettings>
#include <QSize>
#include <QSizeF>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

namespace {
// Un paragraphe de faux texte, celui de PhotoCraft
constexpr const char* kLoremIpsum =
    "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. "
    "Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. "
    "Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur. "
    "Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum. "
    "Neque porro quisquam est qui dolorem ipsum quia dolor sit amet, consectetur, adipisci velit. "
    "Dum verba in pagina disponuntur, lector ordinem litterarum et spatium inter lineas considerat. "
    "Scriptor idem initium retinet et diversas sententias addit, ut forma paginae sine imagine clarius appareat. "
    "Alia verba brevia sunt, alia longiora, et finis cuiusque lineae pro latitudine spatii mutatur. "
    "Interdum pagina amplior plures litteras recipit, interdum angusta paucis verbis impletur. "
    "Utraque forma exemplum praebet, dum verba suo ordine manent.";

constexpr int kMaxSide = 30000;

// Ce que les filtres sans boîte reçoivent d'un document 16 ou 32 bits, CMJN, Lab ou gris
const img::FilterExact kChannelFilter{img::FilterSamples::Channels, {}, {}}, kRgbFilter{img::FilterSamples::Rgb, {}, {}};
} // namespace

QString MainWindow::filterLayerCommand(img::FilterLayer::Kind kind)
{
    for (const auto& entry : filterLayers)
        if (entry.kind == kind) return QStringLiteral("filter.") + QLatin1String(entry.suffix);
    return {};
}

QHash<QString, MainWindow::Handler> MainWindow::handlers()
{
    const auto onSession = [this](void (Session::*slot)()) {
        return [this, slot] {
            CanvasWidget* c = currentCanvas();
            if (c && !c->isStroking()) (c->session()->*slot)();
        };
    };
    const auto onCanvas = [this](std::function<void(CanvasWidget*)> run) {
        return [this, run] {
            if (CanvasWidget* c = currentCanvas()) run(c);
        };
    };
    const auto navigate = [this](LayersPanel::Step step, bool add = false) {
        return [this, step, add] { if (idleSession()) layersPanel_->navigate(step, add); };
    };
    QHash<QString, Handler> h{
        {QStringLiteral("file.new"), {[this] { newDialog(); }, false}},
        {QStringLiteral("file.newFromClipboard"), {[this] {
             if (!pasteAsDocument()) statusBar()->showMessage(tr("Le Presse-papiers ne contient aucune image."), 5000);
         }, false}},
        // Image › Réglages
        {QStringLiteral("edit.fade"), {[this] { fadeDialog(); }}},
        {QStringLiteral("image.autoTone"), {[this] { if (Session* s = idleSession()) s->autoAdjust(img::AutoLevels::Tone); }}},
        {QStringLiteral("image.autoContrast"), {[this] { if (Session* s = idleSession()) s->autoAdjust(img::AutoLevels::Contrast); }}},
        {QStringLiteral("image.autoColor"), {[this] { if (Session* s = idleSession()) s->autoAdjust(img::AutoLevels::Color); }}},
        {QStringLiteral("image.adjustments.invert"), {[this] { adjustNow(img::Adjustment::Kind::Invert, tr("Négatif")); }}},
        {QStringLiteral("image.adjustments.desaturate"), {[this] { adjustNow(img::Adjustment::Kind::Desaturate, tr("Désaturation")); }}},
        {QStringLiteral("image.adjustments.equalize"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             // Sur un objet dynamique, la sélection devient le masque filtrant : rien à demander
             const img::Layer* layer = s->doc().activeLayer();
             if (!s->doc().hasSelection() || s->smartFilterPending() || (layer && layer->smart)) {
                 s->equalize(true);
             } else if (const auto whole = askEqualize(this)) {
                 s->equalize(*whole);
             }
         }}},
        {QStringLiteral("image.adjustments.brightnessContrast"), {[this] { adjustDialog(runBrightnessContrast); }}},
        {QStringLiteral("image.adjustments.posterize"), {[this] { adjustDialog(runPosterize); }}},
        {QStringLiteral("image.adjustments.threshold"), {[this] { adjustDialog(runThreshold); }}},
        {QStringLiteral("image.adjustments.exposure"), {[this] { adjustDialog(runExposure); }}},
        {QStringLiteral("image.adjustments.hueSaturation"), {[this] { adjustDialog(runHueSaturation); }}},
        {QStringLiteral("image.adjustments.levels"), {[this] { adjustDialog(runLevels); }}},
        {QStringLiteral("image.adjustments.curves"), {[this] { adjustDialog(runCurves); }}},
        {QStringLiteral("image.adjustments.vibrance"), {[this] { adjustDialog(runVibrance); }}},
        {QStringLiteral("image.adjustments.colorBalance"), {[this] { adjustDialog(runColorBalance); }}},
        {QStringLiteral("image.adjustments.blackWhite"), {[this] { adjustDialog(runBlackWhite); }}},
        {QStringLiteral("image.adjustments.photoFilter"), {[this] { adjustDialog(runPhotoFilter); }}},
        {QStringLiteral("image.adjustments.channelMixer"), {[this] { adjustDialog(runChannelMixer); }}},
        {QStringLiteral("image.adjustments.selectiveColor"), {[this] { adjustDialog(runSelectiveColor); }}},
        {QStringLiteral("image.adjustments.shadowsHighlights"), {[this] { adjustDialog(runShadowsHighlights); }}},
        // Filtres (règles de PhotoCraft : Flou = flou gaussien 0,6 ; Renforcement, Plus net, Contours plus nets =
        // accentuations fixes ; Flou intérieur = flou de surface 2 / 12)
        {QStringLiteral("filter.lastFilter"), {[this] { repeatFilter(); }}},
        // Modules externes (« Panneau Modules externes » et « Parcourir les modules externes… » servent aux modules
        // UXP et à la boutique d'Adobe : grisés)
        {QStringLiteral("plugins.manage"), {[this] { managePluginsDialog(); }, false}},
        {QStringLiteral("filter.blur.average"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             // La moyenne pondérée par la sélection, posée sur la sélection
             const img::Mask sel = s->doc().selection();
             quickFilter(tr("Moyenne"), {[sel](img::FloatImage& px, int w, int h, int x0, int y0) {
                 if (sel.empty()) return img::averageColor(px, w, h, nullptr);
                 std::vector<uint8_t> weights(static_cast<size_t>(w) * h);
                 for (int y = 0; y < h; ++y) sel.readRow(y0 + y, x0, w, &weights[static_cast<size_t>(y) * w]);
                 img::averageColor(px, w, h, &weights);
             }, img::FilterReach::Canvas, kChannelFilter}); // CMJN et Lab : la moyenne de leurs propres couches (PhotoCraft #30049)
         }}},
        {QStringLiteral("filter.blur.blur"), {[this] {
             LastFilter blur{.name = tr("Flou"), .fn = {}};
             // Les pixels transparents verrouillés ou non : d'après le calque où il s'applique
             blur.renew = [](Session* s) {
                 const bool locked = s->filterKeepsAlpha();
                 return FilterFn([locked](img::FloatImage& px, int w, int h, int, int) { img::basicBlur(px, nullptr, w, h, {}, locked); }, img::FilterReach::Layer,
                                 {img::FilterSamples::Together, [locked](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                                      img::basicBlur(px, &black, w, h, c.format, locked);
                                  }, {}});
             };
             applyQuickFilter(std::move(blur));
         }}},
        {QStringLiteral("filter.blur.blurMore"), {[this] { quickFilter(tr("Plus flou"), {[](img::FloatImage& px, int w, int h, int, int) { img::blurMore(px, w, h); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.blur.boxBlur"), {[this] { filterDialog(runBoxBlur); }}},
        {QStringLiteral("filter.blur.gaussianBlur"), {[this] { filterDialog(runGaussianBlur); }}},
        {QStringLiteral("filter.blur.surfaceBlur"), {[this] { filterDialog(runSurfaceBlur); }}},
        {QStringLiteral("filter.noise.addNoise"), {[this] { filterDialog(runAddNoise); }}},
        {QStringLiteral("filter.noise.despeckle"), {[this] { quickFilter(tr("Flou intérieur"), {[](img::FloatImage& px, int w, int h, int, int) { img::surfaceBlur(px, w, h, 2, 12); }, img::FilterReach::Layer,
             {img::FilterSamples::Together, [](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                  for (img::FloatImage* p : {&px, &black})
                      if (!p->empty()) img::surfaceBlur(*p, w, h, 2, 12, c.format.sample != img::SampleType::U8);
              }, {}}}); }}},
        {QStringLiteral("filter.noise.dustAndScratches"), {[this] { filterDialog(runDustAndScratches); }}},
        {QStringLiteral("filter.noise.median"), {[this] { filterDialog(runMedian); }}},
        {QStringLiteral("filter.sharpen.sharpen"), {[this] { quickFilter(tr("Renforcement"), {[](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 60, 0.5f, 0, true); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.sharpen.sharpenMore"), {[this] { quickFilter(tr("Plus net"), {[](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 150, 0.6f, 0, true); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.sharpen.sharpenEdges"), {[this] { quickFilter(tr("Contours plus nets"), {[](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, 100, 0.8f, 6, true); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.sharpen.unsharpMask"), {[this] { filterDialog(runUnsharpMask); }}},
        {QStringLiteral("filter.other.highPass"), {[this] { filterDialog(runHighPass); }}},
        {QStringLiteral("layer.frequencySeparation"), {[this] {
             if (Session* s = idleSession(); s && s->canSeparateFrequencies()) runFrequencySeparation(this, s);
         }}},
        {QStringLiteral("layer.switchFrequency"), {[this] {
             if (Session* s = idleSession())
                 if (const int other = img::otherFrequency(s->doc()); other >= 0) s->setActiveLayer(other, true);
         }}},
        {QStringLiteral("filter.other.minimum"), {[this] { filterDialog(runMinimum); }}},
        {QStringLiteral("filter.other.maximum"), {[this] { filterDialog(runMaximum); }}},
        {QStringLiteral("filter.other.offset"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             if (auto done = runOffset(this, s, [this] { return tools_.background; })) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.pixelate.mosaic"), {[this] { filterDialog(runMosaic); }}},
        {QStringLiteral("filter.blur.motionBlur"), {[this] { filterDialog(runMotionBlur); }}},
        {QStringLiteral("filter.blur.radialBlur"), {[this] { filterDialog(runRadialBlur); }}},
        {QStringLiteral("filter.distort.twirl"), {[this] { filterDialog(runTwirl); }}},
        {QStringLiteral("filter.distort.pinch"), {[this] { filterDialog(runPinch); }}},
        {QStringLiteral("filter.distort.spherize"), {[this] { filterDialog(runSpherize); }}},
        {QStringLiteral("filter.distort.ripple"), {[this] { filterDialog(runRipple); }}},
        {QStringLiteral("filter.distort.wave"), {[this] { filterDialog(runWave); }}},
        {QStringLiteral("filter.distort.polarCoordinates"), {[this] { filterDialog(runPolarCoordinates); }}},
        {QStringLiteral("filter.stylize.diffuse"), {[this] { filterDialog(runDiffuse); }}},
        {QStringLiteral("filter.stylize.traceContour"), {[this] { filterDialog(runTraceContour); }}},
        {QStringLiteral("filter.stylize.wind"), {[this] { filterDialog(runWind); }}},
        {QStringLiteral("filter.stylize.oilPaint"), {[this] { filterDialog(runOilPaint); }}},
        {QStringLiteral("filter.stylize.extrude"), {[this] { filterDialog(runExtrude); }}},
        {QStringLiteral("filter.noise.reduceNoise"), {[this] { filterDialog(runReduceNoise); }}},
        {QStringLiteral("filter.render.lensFlare"), {[this] { filterDialog(runLensFlare); }}},
        // Rendu › Flamme, Cadre photo, Arbre : sur le calque de pixels actif, sinon sur un nouveau calque
        {QStringLiteral("filter.render.flame"), {[this] { renderArt(runFlame); }}},
        {QStringLiteral("filter.liquify"), {[this] { filterDialog(runLiquify); }}},
        {QStringLiteral("filter.lensCorrection"), {[this] { filterDialog(runLensCorrection); }}},
        {QStringLiteral("filter.adaptiveWideAngle"), {[this] { filterDialog(runAdaptiveWideAngle); }}},
        {QStringLiteral("filter.vanishingPoint"), {[this] { filterDialog(runVanishingPoint); }}},
        {QStringLiteral("filter.cameraRaw"), {[this] { filterDialog(runCameraRawFilter); }}},
        {QStringLiteral("layer.blendIntoScene"), {[this] {
             // PhotoCraft n'a pas encore de lien vers la couche d'IA partagée : aucun service ne prend le travail
             if (!blendIntoSceneAllowed()) return;
             QMessageBox::information(this, tr("Fondre dans la scène (IA)"),
                                      tr("Aucun service d'IA n'est configuré pour fondre un calque dans la scène (fonction image.harmonize) ; le document n'a pas changé."));
         }}},
        {QStringLiteral("filter.render.pictureFrame"), {[this] { renderArt(runPictureFrame); }}},
        {QStringLiteral("filter.render.tree"), {[this] { renderArt(runTree); }}},
        {QStringLiteral("filter.blur.shapeBlur"), {[this] { filterDialog(runShapeBlur); }}},
        {QStringLiteral("filter.render.lightingEffects"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runLightingEffects(p, s, currentCanvas()); }); }}},
        {QStringLiteral("filter.blur.lensBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runLensBlur(p, s, currentCanvas()); }); }}},
        // Edition › Purger : comme Photoshop, une confirmation (l'opération ne s'annule pas)
        // Calque › Combiner les formes
        {QStringLiteral("layer.combineShapes.unite"), {[this] { combineShapes(int(img::PathOp::Combine)); }}},
        {QStringLiteral("layer.combineShapes.subtractFrontShape"), {[this] { combineShapes(int(img::PathOp::Subtract)); }}},
        {QStringLiteral("layer.combineShapes.intersectShapeAreas"), {[this] { combineShapes(int(img::PathOp::Intersect)); }}},
        {QStringLiteral("layer.combineShapes.excludeOverlappingShapes"), {[this] { combineShapes(int(img::PathOp::Exclude)); }}},
        {QStringLiteral("shape.roundCorners"), {[this] { roundCornersDialog(this, idleSession()); }}},
        {QStringLiteral("edit.purge.undo"), {[this] { purge(0); }}},
        {QStringLiteral("edit.purge.clipboard"), {[this] { purge(1); }}},
        {QStringLiteral("edit.purge.histories"), {[this] { purge(2); }}},
        {QStringLiteral("edit.purge.all"), {[this] { purge(3); }}},
        {QStringLiteral("edit.purge.videoCache"), {[this] { purge(4); }}}, // pas de vidéo : rien à libérer (PhotoCraft)
        {QStringLiteral("filter.distort.displace"), {[this] { displaceWith(); }}},
        {QStringLiteral("filter.blurGallery.fieldBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 0); }); }}},
        {QStringLiteral("filter.blurGallery.irisBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 1); }); }}},
        {QStringLiteral("filter.blurGallery.tiltShift"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 2); }); }}},
        {QStringLiteral("filter.blurGallery.pathBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 3); }); }}},
        {QStringLiteral("filter.blurGallery.spinBlur"), {[this] { filterDialog([this](QWidget* p, Session* s) { return runBlurGallery(p, s, currentCanvas(), 4); }); }}},
        {QStringLiteral("filter.pixelate.facet"), {[this] { quickFilter(tr("Facettes"), {[](img::FloatImage& px, int w, int h, int, int) { img::facet(px, w, h); }, img::FilterReach::Layer,
             img::byLuma([](img::FloatImage& px, const std::vector<float>& luma, int w, int h, int, int) { img::facet(px, luma, w, h); })}); }}},
        {QStringLiteral("filter.pixelate.fragment"), {[this] { quickFilter(tr("Fragmentation"), {[](img::FloatImage& px, int w, int h, int, int) { img::fragment(px, w, h); }, img::FilterReach::Layer, kChannelFilter}); }}},
        {QStringLiteral("filter.render.clouds"), {[this] { renderClouds(false); }}},
        {QStringLiteral("filter.video.deInterlace"), {[this] { filterDialog(runDeinterlace); }}},
        {QStringLiteral("filter.video.ntscColors"), {[this] { quickFilter(tr("Couleurs NTSC"), {[](img::FloatImage& px, int w, int h, int, int) { img::ntscColors(px, w, h); }, img::FilterReach::Layer, kRgbFilter}); }}},
        {QStringLiteral("filter.other.custom"), {[this] { filterDialog(runCustom); }}},
        {QStringLiteral("filter.other.colorToAlpha"), {[this] { filterDialog(runColorToAlpha); }}},
        {QStringLiteral("filter.render.relight"), {[this] { filterDialog(runRelight); }}},
        {QStringLiteral("filter.other.hsbHsl"), {[this] { filterDialog(runHsbHsl); }}},
        {QStringLiteral("filter.pixelate.crystallize"), {[this] { filterDialog(runCrystallize); }}},
        {QStringLiteral("filter.pixelate.pointillize"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             if (auto done = runPointillize(this, s, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.pixelate.mezzotint"), {[this] { filterDialog(runMezzotint); }}},
        {QStringLiteral("filter.pixelate.colorHalftone"), {[this] { filterDialog(runColorHalftone); }}},
        {QStringLiteral("filter.distort.shear"), {[this] { filterDialog(runShear); }}},
        {QStringLiteral("filter.distort.zigZag"), {[this] { filterDialog(runZigZag); }}},
        {QStringLiteral("filter.blur.smartBlur"), {[this] { filterDialog(runSmartBlur); }}},
        {QStringLiteral("filter.sharpen.smartSharpen"), {[this] { filterDialog(runSmartSharpen); }}},
        {QStringLiteral("filter.stylize.tiles"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             if (auto done = runTiles(this, s, tools_.foreground, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.render.fibers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->refusedBeforeClip()) return;
             if (auto done = runFibers(this, s, tools_.foreground, tools_.background)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.render.differenceClouds"), {[this] { renderClouds(true); }}},
        {QStringLiteral("filter.filterGallery"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             if (auto done = runFilterGallery(this, s, tools_.foreground, tools_.background, initialGalleryFilter_)) {
                 lastFilter_ = std::move(done);
                 updateActions();
             }
         }}},
        {QStringLiteral("filter.stylize.emboss"), {[this] { filterDialog(runEmboss); }}},
        {QStringLiteral("filter.stylize.findEdges"), {[this] { quickFilter(tr("Tracé des contours"), {[](img::FloatImage& px, int w, int h, int, int) { img::findEdges(px, w, h); }, img::FilterReach::Layer,
             img::perChannel([](img::FloatImage& px, int w, int h, int, int, int) { img::findEdges(px, w, h); }, true)}); }}},
        {QStringLiteral("filter.stylize.solarize"), {[this] { quickFilter(tr("Solarisation"), {[](img::FloatImage& px, int w, int h, int, int) { img::solarize(px, w, h); }, img::FilterReach::Layer,
             img::perChannel([](img::FloatImage& px, int w, int h, int, int, int) { img::solarize(px, w, h); }, true)}); }}},
        {QStringLiteral("image.adjustments.colorLookup"), {[this] { adjustDialog(runColorLookup); }}},
        {QStringLiteral("image.adjustments.hdrToning"), {[this] {
             // Sur toute l'image : grisé avec une sélection (comme Photoshop)
             Session* s = idleSession();
             const AdjustDialog::AtLast last(wantsLastAdjustment());
             if (s && !s->doc().hasSelection()) runHdrToning(this, s);
         }}},
        {QStringLiteral("image.adjustments.replaceColor"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             const AdjustDialog::AtLast last(wantsLastAdjustment());
             // La Pipette se montre le temps de la boîte ; l'outil choisi ne change pas (PhotoCraft #26058)
             lendTool(Tool::Eyedropper);
             const auto back = qScopeGuard([this] { lendTool({}); });
             runReplaceColor(this, s, tools_.foreground, [this](QColor c) {
                 tools_.foreground = c;
                 colorsChanged();
             });
         }}},
        {QStringLiteral("image.adjustments.matchColor"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canAdjust() || s->filterMaskKept()) return;
             // Les autres documents ouverts peuvent servir de source (le document cible aussi, comme dans Photoshop)
             std::vector<std::pair<QString, Session*>> docs;
             for (int i = 0; i < tabs_->count(); ++i)
                 if (auto* c = canvasAt(i)) docs.emplace_back(c->session()->title(), c->session());
             const AdjustDialog::AtLast last(wantsLastAdjustment());
             runMatchColor(this, s, docs);
         }}},
        {QStringLiteral("image.adjustments.gradientMap"), {[this] {
             Session* s = idleSession();
             const auto colors = tools_.pairColors(ToolState::ColorPair::Pixels);
             const AdjustDialog::AtLast last(wantsLastAdjustment());
             if (s && s->canAdjust() && !s->filterMaskKept()) runGradientMap(this, s, colors[0], colors[1]);
         }}},
        {QStringLiteral("layer.createClippingMask"), {[this] { if (Session* s = idleSession()) s->toggleClipping(); }}},
        // Calque de forme : seul le fond devient des pixels, la forme reste en masque vectoriel
        {QStringLiteral("layer.rasterize.fillContent"), {[this] { if (Session* s = idleSession()) s->rasterizeSelected(Session::RasterizeKind::FillContent); }}},
        {QStringLiteral("layer.rasterize.layer"), {[this] { if (Session* s = idleSession()) s->rasterizeSelected(Session::RasterizeKind::Layer); }}},
        {QStringLiteral("layer.rasterize.shape"), {[this] { if (Session* s = idleSession()) s->rasterizeSelected(Session::RasterizeKind::Shape); }}},
        {QStringLiteral("layer.rasterize.type"), {[this] { if (Session* s = idleSession()) s->rasterizeSelected(Session::RasterizeKind::Type); }}},
        {QStringLiteral("type.rasterizeTypeLayer"), {[this] { if (Session* s = idleSession(); s && !textsLocked(textCommandLayers(), true)) s->rasterizeTexts(textCommandLayers()); }}},
        {QStringLiteral("type.antiAlias.none"), {[this] { setTextAntialias(img::TextContent::AntiAlias::None); }}},
        {QStringLiteral("type.antiAlias.sharp"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Sharp); }}},
        {QStringLiteral("type.antiAlias.crisp"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Crisp); }}},
        {QStringLiteral("type.antiAlias.strong"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Strong); }}},
        {QStringLiteral("type.antiAlias.smooth"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Smooth); }}},
        {QStringLiteral("type.antiAlias.windowsLcd"), {[this] { setTextAntialias(img::TextContent::AntiAlias::WindowsLcd); }}},
        {QStringLiteral("type.antiAlias.windows"), {[this] { setTextAntialias(img::TextContent::AntiAlias::Windows); }}},
        {QStringLiteral("type.orientation.horizontal"), {[this] { setTextVertical(false); }}},
        {QStringLiteral("type.orientation.vertical"), {[this] { setTextVertical(true); }}},
        {QStringLiteral("type.createWorkPath"), {[this] {
             Session* s = idleSession();
             // Un masque de texte en cours de saisie donne le tracé de ses lettres et reste ouvert (PhotoCraft #28145)
             if (const CanvasWidget* c = currentCanvas(); s && c && c->isTypingMask()) {
                 s->workPathFromPath(textOutline(*c->editedContent()), tr("Créer un tracé de travail"), true);
                 return;
             }
             const std::vector<int> layers = s ? textCommandLayers() : std::vector<int>();
             if (layers.size() == 1) s->workPathFromPath(textOutline(*s->doc().layer(layers.front()).text), tr("Créer un tracé de travail"), true);
         }}},
        {QStringLiteral("select.subject"), {[this] { selectSubject(true); }}},
        {QStringLiteral("layer.align.topEdges"), {[this] { alignLayers(0); }}},
        {QStringLiteral("layer.align.verticalCenters"), {[this] { alignLayers(1); }}},
        {QStringLiteral("layer.align.bottomEdges"), {[this] { alignLayers(2); }}},
        {QStringLiteral("layer.align.leftEdges"), {[this] { alignLayers(3); }}},
        {QStringLiteral("layer.align.horizontalCenters"), {[this] { alignLayers(4); }}},
        {QStringLiteral("layer.align.rightEdges"), {[this] { alignLayers(5); }}},
        {QStringLiteral("layer.distribute.topEdges"), {[this] { distributeLayers(0); }}},
        {QStringLiteral("layer.distribute.verticalCenters"), {[this] { distributeLayers(1); }}},
        {QStringLiteral("layer.distribute.bottomEdges"), {[this] { distributeLayers(2); }}},
        {QStringLiteral("layer.distribute.leftEdges"), {[this] { distributeLayers(3); }}},
        {QStringLiteral("layer.distribute.horizontalCenters"), {[this] { distributeLayers(4); }}},
        {QStringLiteral("layer.distribute.rightEdges"), {[this] { distributeLayers(5); }}},
        {QStringLiteral("layer.distribute.horizontally"), {[this] { distributeLayers(6); }}},
        {QStringLiteral("layer.distribute.vertically"), {[this] { distributeLayers(7); }}},

        {QStringLiteral("view.snapTo.all"), {[this] { setSnapTargets(true); }}},
        {QStringLiteral("view.snapTo.none"), {[this] { setSnapTargets(false); }}},
        {QStringLiteral("view.show.patternPreviewTileBounds"), {[this] {
             // Le cadre du document parmi les copies de l'Aperçu du motif ; l'afficher rallume les Extras (PhotoCraft)
             Session* s = currentSession();
             if (!s || !patternPreview_) return;
             const bool on = s->property("tileBoundsHidden").toBool();
             s->setProperty("tileBoundsHidden", !on);
             if (on) commands_[QStringLiteral("view.extras")]->setChecked(true);
             applyExtras();
         }}},
        {QStringLiteral("view.show.all"), {[this] {
             // Afficher › Tout (PhotoCraft all_shown) : chaque élément du sous-menu affiché sauf les Tranches, et les Extras
             if (Session* s = currentSession()) s->setProperty("tileBoundsHidden", false);
             for (QAction* a : showItems()) a->setChecked(a != commands_.value(QStringLiteral("view.show.slices")));
             commands_[QStringLiteral("view.extras")]->setChecked(true);
             applyExtras();
         }}},
        {QStringLiteral("view.show.none"), {[this] {
             // Afficher › Aucun : tous les extras masqués, grille et repères compris (PhotoCraft #18527)
             if (Session* s = currentSession()) s->setProperty("tileBoundsHidden", true);
             for (const MenuEntry& m : menusForRun())
                 if (QLatin1String(m.pathEn).endsWith(QLatin1String("View/Show")))
                     if (QAction* a = commands_.value(QLatin1String(m.id)); a && a->isCheckable()) a->setChecked(false);
             applyExtras();
         }}},
        {QStringLiteral("view.show.showExtrasOptions"), {[this] {
             // Les extras que montre Affichage › Extras (liste de PhotoCraft) ; ceux pas encore faits restent grisés
             static const std::pair<const char*, const char*> items[] = {
                 {"view.show.layerEdges", QT_TR_NOOP("Contours du calque")},
                 {"view.show.selectionEdges", QT_TR_NOOP("Contours de la sélection")},
                 {"view.show.targetPath", QT_TR_NOOP("Tracé cible")},
                 {"view.show.notes", QT_TR_NOOP("Annotations")},
                 {"view.show.pixelGrid", QT_TR_NOOP("Grille de pixels")},
                 {"view.show.slices", QT_TR_NOOP("Tranches")},
                 {"view.show.count", QT_TR_NOOP("Comptage")},
                 {"view.show.smartGuides", QT_TR_NOOP("Repères commentés")},
                 {"view.show.brushPreview", QT_TR_NOOP("Aperçu de la forme")},
                 {"view.show.mesh", QT_TR_NOOP("Filet")},
                 {"view.show.editPins", QT_TR_NOOP("Modifier les épingles")},
                 {"view.show.canvasGuides", QT_TR_NOOP("Repères de la zone de travail")},
                 {"view.show.artboardGuides", QT_TR_NOOP("Repères de plan de travail")},
             };
             QDialog dlg(this);
             dlg.setObjectName(QStringLiteral("extrasOptionsDialog"));
             dlg.setWindowTitle(tr("Options d'affichage des extras"));
             auto* layout = new QVBoxLayout(&dlg);
             std::vector<std::pair<QAction*, QCheckBox*>> boxes;
             for (const auto& [id, label] : items) {
                 QAction* a = commands_.value(QLatin1String(id));
                 auto* box = new QCheckBox(tr(label));
                 box->setObjectName(QStringLiteral("extras_") + QLatin1String(id).mid(10));
                 box->setEnabled(a && a->isCheckable() && done_.contains(QLatin1String(id))); // même sans rien à montrer pour le moment
                 box->setChecked(a && a->isChecked());
                 layout->addWidget(box);
                 boxes.emplace_back(a, box);
             }
             auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
             connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
             connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
             layout->addWidget(buttons);
             if (dlg.exec() != QDialog::Accepted) return;
             for (const auto& [a, box] : boxes)
                 if (a && box->isEnabled() && a->isChecked() != box->isChecked()) a->setChecked(box->isChecked());
             updateActions();
         }}},
        {QStringLiteral("view.newGuide"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGuide(this, prefs_.guideColor, GuidePage{double(s->doc().width()), double(s->doc().height()), s->doc().resolution, prefs_.rulerUnit})) {
                 const bool visible = guidesVisible();
                 s->addGuide(*g, tr("Nouveau repère"));
                 if (visible) revealGuides({*g}); // tous masqués, ils le restent
             }
         }}},
        {QStringLiteral("view.newGuideLayout"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const std::vector<img::Guide> before = s->doc().guides;
             std::string why;
             // Les plans de travail choisis, eux-mêmes ou par un de leurs calques
             std::vector<img::Rect> boards;
             std::vector<int> seen;
             for (const int i : s->doc().selectedLayers())
                 if (const int b = img::artboardOf(s->doc(), i); b >= 0 && !std::ranges::count(seen, b)) {
                     seen.push_back(b);
                     boards.push_back(s->doc().layer(b).artboard->rect);
                 }
             const auto laid = [s, &before, &why, &boards](const img::GuideLayout& l) {
                 return l.artboards && !boards.empty() ? img::layoutGuidesOn(l, boards, before, why) : img::layoutGuides(l, s->doc().bounds(), before, why);
             };
             const auto layout = askGuideLayout(this, [s, &before, &laid](const std::optional<img::GuideLayout>& l) {
                 // Aperçu : les repères de la disposition, sans état d'historique
                 std::vector<img::Guide> shown = before;
                 if (l)
                     if (auto next = laid(*l)) shown = std::move(*next);
                 s->setGuides(std::move(shown), QString());
             }, GuidePage{double(s->doc().width()), double(s->doc().height()), s->doc().resolution, prefs_.rulerUnit, boards.empty() ? 0.0 : boards[0].w, boards.empty() ? 0.0 : boards[0].h}, prefs_.guideColor);
             s->setGuides(before, QString());
             if (!layout) return;
             if (auto next = laid(*layout)) {
                 // Elle reste visible comme son aperçu, même repères masqués
                 const std::vector<img::Guide> placed(next->begin() + std::ptrdiff_t(layout->clear ? 0 : std::min(before.size(), next->size())), next->end());
                 s->setGuides(std::move(*next), tr("Nouvelle disposition de repères"));
                 // Sa couleur devient celle des repères à venir (PhotoCraft guide_layout_ui apply)
                 if (const auto& c = layout->color) {
                     prefs_.guideColor = QColor(c->r, c->g, c->b);
                     prefs_.save();
                     applyPreferences();
                 }
                 command(QStringLiteral("view.extras"))->setChecked(true);
                 revealGuides(placed);
             } else QMessageBox::information(this, tr("Imagine"), QString::fromStdString(why));
         }}},
        {QStringLiteral("view.newGuidesFromShape"), {[this] {
             // Les bords de la courbe de chaque forme choisie, sans les tangentes ni le centre ; un groupe donne ses propres formes
             // (PhotoCraft #30852)
             Session* s = idleSession();
             if (!s) return;
             const std::vector<int> shapes = s->guideShapes();
             if (shapes.empty()) return;
             std::vector<img::Guide> guides = s->doc().guides;
             const auto add = [&](bool vertical, double v) {
                 for (const img::Guide& g : guides)
                     if (g.vertical == vertical && std::abs(g.position - v) < 0.01) return;
                 guides.push_back({vertical, v, std::nullopt});
             };
             for (const int i : shapes) {
                 const auto [x0, y0, x1, y1] = *s->doc().layer(i).vmask->path.curveBounds();
                 for (const double x : {x0, x1}) add(true, x);
                 for (const double y : {y0, y1}) add(false, y);
             }
             const std::vector<img::Guide> placed(guides.begin() + std::ptrdiff_t(s->doc().guides.size()), guides.end());
             const bool visible = guidesVisible();
             if (placed.empty()) return s->commit(tr("Nouveaux repères d'après la forme")); // l'étape vient quand même (PhotoCraft #30850)
             s->setGuides(std::move(guides), tr("Nouveaux repères d'après la forme"));
             if (visible) revealGuides(placed);
         }}},
        {QStringLiteral("view.clearGuides"), {[this] {
             if (Session* s = idleSession()) s->setGuides({}, tr("Effacer tous les repères")); // PhotoCraft #30843
         }}},
        {QStringLiteral("view.clearCanvasGuides"), {[this] {
             // Sans plan de travail, tous les repères sont des repères de la zone de travail
             if (Session* s = idleSession()) s->setGuides({}, tr("Effacer les repères de la zone de travail"));
         }}},
        {QStringLiteral("view.clearSelectedGuides"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || !idleSession()) return;
             const std::vector<int> sel = c->selectedGuides();
             c->clearSelectedGuides();
             c->session()->removeGuides(sel, tr("Effacer les repères sélectionnés"));
         }}},
        {QStringLiteral("view.editSelectedGuides"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || !idleSession() || c->selectedGuides().empty()) return;
             std::vector<img::Guide> guides = c->session()->doc().guides, chosen;
             for (const int i : c->selectedGuides()) chosen.push_back(guides[static_cast<size_t>(i)]);
             const img::Document& d = c->session()->doc();
             const auto edit = askEditGuides(this, chosen, prefs_.guideColor, GuidePage{double(d.width()), double(d.height()), d.resolution, prefs_.rulerUnit});
             if (!edit) return;
             chosen.clear();
             for (const int i : c->selectedGuides()) {
                 img::Guide& g = guides[static_cast<size_t>(i)];
                 if (edit->position) g.position = *edit->position;
                 g.color = edit->color;
                 chosen.push_back(g);
             }
             c->session()->setGuides(std::move(guides), tr("Modifier les repères"));
             if (edit->position) revealGuides(chosen);
         }}},
        {QStringLiteral("view.clearSlices"), {[this] {
             if (Session* s = idleSession()) {
                 s->clearSlices();
                 s->selectSlices({});
             }
         }}},
        {QStringLiteral("layer.layerStyle.blendingOptions"), {[this] { openLayerStyle(std::nullopt); }}},
        {QStringLiteral("layer.layerStyle.bevelEmboss"), {[this] { openLayerStyle(img::FxKind::BevelEmboss); }}},
        {QStringLiteral("layer.layerStyle.stroke"), {[this] { openLayerStyle(img::FxKind::Stroke); }}},
        {QStringLiteral("layer.layerStyle.innerShadow"), {[this] { openLayerStyle(img::FxKind::InnerShadow); }}},
        {QStringLiteral("layer.layerStyle.innerGlow"), {[this] { openLayerStyle(img::FxKind::InnerGlow); }}},
        {QStringLiteral("layer.layerStyle.satin"), {[this] { openLayerStyle(img::FxKind::Satin); }}},
        {QStringLiteral("layer.layerStyle.colorOverlay"), {[this] { openLayerStyle(img::FxKind::ColorOverlay); }}},
        {QStringLiteral("layer.layerStyle.gradientOverlay"), {[this] { openLayerStyle(img::FxKind::GradientOverlay); }}},
        {QStringLiteral("layer.layerStyle.patternOverlay"), {[this] { openLayerStyle(img::FxKind::PatternOverlay); }}},
        {QStringLiteral("layer.layerStyle.outerGlow"), {[this] { openLayerStyle(img::FxKind::OuterGlow); }}},
        {QStringLiteral("layer.layerStyle.dropShadow"), {[this] { openLayerStyle(img::FxKind::DropShadow); }}},
        {QStringLiteral("layer.layerStyle.copyLayerStyle"), {[this] {
             // Le style et les Options de fusion du calque actif (presse-papiers des styles, commun aux documents)
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l) return;
             CopiedStyle c;
             if (l->style && !l->style->items.empty()) c.style = *l->style;
             c.blend = l->blend;
             c.opacity = (l->opacity * 100 + 127) / 255;
             c.fill = (l->fillOpacity * 100 + 127) / 255;
             c.advanced = l->advanced;
             c.mode = s->doc().color.format.mode;
             c.resolution = s->doc().resolution;
             styleClipboard_ = c;
             s->noteStep(tr("Copier le style")); // un état, sans changer le document (PhotoCraft #30535)
             updateActions();
         }}},
        {QStringLiteral("layer.layerStyle.pasteLayerStyle"), {[this] {
             Session* s = idleSession();
             if (!s || !styleClipboard_) return;
             CopiedStyle c = *styleClipboard_;
             if (c.mode != s->doc().color.format.mode) { // d'un autre mode : seul le Gris de Fusion si garde un sens (PhotoCraft)
                 c.advanced.excluded = 0;
                 for (size_t i = 1; i < c.advanced.blendIf.size(); ++i) c.advanced.blendIf[i] = {};
                 c.advanced.curves = c.advanced.curves.without(false, true);
             }
             if (c.style)
                 if (const double percent = img::printedPercent(c.resolution, s->doc().resolution); percent != 100) c.style = img::scaleStyleRounded(*c.style, percent);
             bool any = false;
             for (int i : s->doc().selectedLayers()) {
                 if (!s->canStyle(i)) continue;
                 // Passe-transmission est le mode d'un groupe : collé sur un autre calque, il devient Normal
                 const bool group = s->doc().layer(i).group;
                 const img::BlendMode blend = c.blend == img::BlendMode::PassThrough && !group ? img::BlendMode::Normal : c.blend;
                 s->setStyleState(i, c.style, blend, c.opacity, c.fill, s->doc().light, c.advanced);
                 any = true;
             }
             if (any) s->commit(tr("Coller le style"));
         }}},
        {QStringLiteral("layer.layerStyle.clear"), {[this] {
             if (Session* s = idleSession()) s->clearLayerStyles(s->doc().selectedLayers());
         }}},
        {QStringLiteral("layer.layerStyle.hideAllEffects"), {[this] {
             // Masquer tous les effets / Afficher tous les effets : l'interrupteur des styles de tous les calques
             Session* s = idleSession();
             if (!s) return;
             bool anyShown = false;
             for (int i = 0; i < s->doc().layerCount(); ++i)
                 if (const auto& st = s->doc().layer(i).style; st && st->enabled) anyShown = true;
             for (int i = 0; i < s->doc().layerCount(); ++i)
                 if (const auto& st = s->doc().layer(i).style) {
                     img::LayerStyle copy = *st;
                     copy.enabled = !anyShown;
                     s->setLayerStyle(i, copy, QString());
                 }
             s->commit(anyShown ? tr("Masquer tous les effets") : tr("Afficher tous les effets"));
         }}},
        {QStringLiteral("layer.layerStyle.globalLight"), {[this] {
             Session* s = idleSession();
             if (!s) { // sans document : l'éclairage des prochains nouveaux documents (PhotoCraft 1ebb6513be)
                 if (currentSession()) return;
                 if (const auto l = askGlobalLight(this, newDocumentLight(), {})) {
                     QSettings().setValue(QStringLiteral("layerStyle/lightAngle"), l->angle);
                     QSettings().setValue(QStringLiteral("layerStyle/lightAltitude"), l->altitude);
                 }
                 return;
             }
             if (const auto l = askGlobalLight(this, s->doc().light, [s](img::GlobalLight x) { s->setGlobalLight(x, QString()); }))
                 s->setGlobalLight(*l, tr("Éclairage global"));
         }}},
        {QStringLiteral("layer.layerStyle.scaleEffects"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !l->style) return;
             const int i = s->doc().active();
             const img::LayerStyle before = *l->style;
             const auto scale = askScaleEffects(this, [s, i, before](double f) { s->setLayerStyle(i, img::scaleStyleRounded(before, f), QString()); });
             const bool scaled = scale && *scale != 100; // à 100 %, aucune étape (PhotoCraft #14991)
             s->setLayerStyle(i, scaled ? img::scaleStyleRounded(before, *scale) : before, scaled ? tr("Mise à l'échelle des effets") : QString());
         }}},
        {QStringLiteral("layer.layerStyle.createLayer"), {[this] {
             if (Session* s = idleSession()) s->createStyleLayers();
         }}},
        {QStringLiteral("layer.rasterize.layerStyle"), {[this] {
             if (Session* s = idleSession()) s->rasterizeStyle();
         }}},
        {QStringLiteral("layer.newLayerBasedSlice"), {[this] {
             if (Session* s = idleSession())
                 if (const uint32_t id = s->layerBasedSlice()) {
                     s->selectSlices({id});
                     // Une seule des deux cases les cache : les deux se cochent (PhotoCraft #30830)
                     if (extrasOn_ != showSlices_)
                         for (const char* box : {"view.show.slices", "view.extras"}) commands_[QLatin1String(box)]->setChecked(true);
                 }
         }}},
        {QStringLiteral("type.convertToShape"), {[this] { if (Session* s = idleSession(); s && !textsLocked(textCommandLayers())) s->convertTextsToShapes(textCommandLayers()); }}},
        {QStringLiteral("type.updateAllTextLayers"), {[this] {
             // Redessine tous les calques de texte d'après leur texte (police installée depuis, par exemple)
             Session* s = idleSession();
             if (!s) return;
             bool any = false;
             for (const img::Layer& l : s->doc().layers()) any = any || l.text;
             if (!any) return;
             s->renderTextLayers(true);
             emit s->pixelsChanged(s->docRect());
             s->commitText(tr("Mettre à jour tous les calques de texte"));
         }}},
        {QStringLiteral("type.convertToParagraphText"), {[this] { convertText(TextConversion::Paragraph); }}},
        {QStringLiteral("type.convertToPointText"), {[this] { convertText(TextConversion::Point); }}},
        {QStringLiteral("type.dynamicText.block"), {[this] { switchDynamicText(true); }}},
        {QStringLiteral("type.dynamicText.off"), {[this] { switchDynamicText(false); }}},
        {QStringLiteral("type.togglePointParagraph"), {[this] { convertText(TextConversion::Toggle); }}},
        {QStringLiteral("type.detachFromPath"), {[this] { releaseTextFromPath(); }}},
        {QStringLiteral("layer.rasterize.vectorMask"), {[this] { if (Session* s = idleSession()) s->rasterizePart(Session::RasterizePart::VectorMask); }}},
        {QStringLiteral("layer.vectorMask.revealAll"), {[this] { if (Session* s = idleSession()) s->addVectorMask(0); }}},
        {QStringLiteral("layer.vectorMask.hideAll"), {[this] { if (Session* s = idleSession()) s->addVectorMask(1); }}},
        {QStringLiteral("layer.vectorMask.currentPath"), {[this] {
             const auto values = actionsPanel_->playing() ? actionsPanel_->takeStepValues() : std::nullopt;
             const bool hide = values && !values->empty() && values->front() == "s:hide"; // Alt sur le bouton du panneau Calques
             if (Session* s = idleSession()) s->addVectorMask(hide ? 3 : 2);
         }}},
        {QStringLiteral("layer.vectorMask.delete"), {[this] { if (Session* s = idleSession()) s->deleteVectorMask(); }}},
        {QStringLiteral("layer.vectorMask.enabled"), {[this] {
             if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->vmask)
                 s->setVectorMaskEnabled(!s->doc().activeLayer()->vmask->enabled);
         }}},
        {QStringLiteral("layer.vectorMask.linked"), {[this] {
             if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->vmask)
                 s->setVectorMaskLinked(!s->doc().activeLayer()->vmask->linked);
         }}},
        {QStringLiteral("layer.rasterize.allLayers"), {[this] { if (Session* s = idleSession()) s->rasterize(true); }}},
        {QStringLiteral("layer.newFillLayer.solidColor"), {[this] { newFillLayer(img::FillContent::Kind::Solid, true); }}},
        {QStringLiteral("layer.newFillLayer.gradient"), {[this] { newFillLayer(img::FillContent::Kind::Gradient, true); }}},
        {QStringLiteral("layer.newFillLayer.pattern"), {[this] { newFillLayer(img::FillContent::Kind::Pattern, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.light"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Light, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.brightnessContrast"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::BrightnessContrast, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.levels"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Levels, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.curves"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Curves, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.exposure"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Exposure, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.clarityDehaze"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ClarityDehaze, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.grain"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Grain, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.rawDevelop"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::CameraRaw, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.vibrance"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Vibrance, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.hueSaturation"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::HueSaturation, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.colorBalance"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ColorBalance, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.blackWhite"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::BlackWhite, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.photoFilter"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::PhotoFilter, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.channelMixer"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ChannelMixer, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.colorLookup"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::ColorLookup, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.invert"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Invert, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.posterize"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Posterize, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.threshold"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::Threshold, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.gradientMap"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::GradientMap, true); }}},
        {QStringLiteral("layer.newAdjustmentLayer.selectiveColor"), {[this] { newAdjustmentLayer(img::Adjustment::Kind::SelectiveColor, true); }}},
        {QStringLiteral("file.open"), {[this] { openDialog(); }, false}},
        {QStringLiteral("file.close"), {[this] { closeTab(tabs_->currentIndex()); }}},
        {QStringLiteral("file.closeAll"), {[this] { closeAll(); }}},
        {QStringLiteral("file.closeOthers"), {[this] { closeOthers(); }}},
        {QStringLiteral("image.analysis.rulerTool"), {[this] { setTool(Tool::Ruler); }, false}},
        {QStringLiteral("image.analysis.countTool"), {[this] { setTool(Tool::Count); }, false}},
        {QStringLiteral("file.export.quickExportAsPng"), {[this] { quickExportPng(currentCanvas()); }}},
        {QStringLiteral("file.export.exportPreferences"), {[this] { openPreferences(int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.export")))); }, false}},
        {QStringLiteral("edit.search"), {[this] {
             // Le volet s'ouvre et se ferme ; depuis l'accueil, il s'ouvre dans l'espace de travail (PhotoCraft #26535)
             const bool home = pages_->currentWidget() == home_;
             if (home) setHomeVisible(false);
             showSearch(home || !searchOpen_);
         }, false}},
        {QStringLiteral("edit.checkSpelling"), {[this] {
             // Aussi pendant la saisie d'un texte : ce texte seul
             std::optional<bool> all;
             if (const auto step = actionsPanel_->takeSettings(); !step.empty()) all = step[0] == "x:allLayers=1";
             else if (const auto quiet = actionsPanel_->takeStepValues(); quiet && !quiet->empty() && quiet->front().starts_with("x:")) return; // sans sa boîte, l'étape ne corrige rien
             if (CanvasWidget* c = currentCanvas(); c && !c->isStroking()) runSpelling(this, c->session(), c, all);
         }}},
        {QStringLiteral("edit.findAndReplaceText"), {[this] {
             // Aussi pendant la saisie d'un texte : ce texte seul
             CanvasWidget* c = currentCanvas();
             if (!c || c->isStroking()) return;
             if (findReplace_ && findReplace_->isVisible()) {
                 findReplace_->activateWindow();
                 findReplace_->focusFind();
             } else findReplace_ = openFindReplace(this, c, [this, view = QPointer(c)](int layer) {
                 if (view) editTextFrom(view, layer);
                 return view && view->isEditingText();
             });
         }}},
        {QStringLiteral("file.scripts.imageProcessor"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             ImageProcessorDialog dlg(this, tabs_->count() > 0, actionsPanel_->sets());
             if (dlg.exec() != QDialog::Accepted) return;
             const ImageProcessorSettings st = dlg.settings();
             QStringList written, errors;
             const auto report = processImages(st, processorSources(st), written, errors, processorAction(st), this);
             statusBar()->showMessage(report.summary(), 8000);
             if (!report.cancelled) showProcessorReport(this, report);
         }, false}},
        {QStringLiteral("file.automate.batch"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             BatchDialog dlg(this, actionsPanel_->sets(), tabs_->count() > 0);
             if (const auto values = actionsPanel_->takeStepValues()) // une étape dont la boîte est activée
                 if (const auto o = img::atn::op(*values); const auto step = o ? img::atn::batch(*o) : std::nullopt) dlg.apply(*step);
             if (dlg.exec() != QDialog::Accepted) return;
             QStringList errors;
             const BatchSettings st = dlg.settings();
             if (st.source == BatchSettings::Source::Folder && !st.logErrors) { // l'étape rejoue ce lot (PhotoCraft #17198)
                 const img::ActionSet& set = actionsPanel_->sets()[static_cast<size_t>(st.set)];
                 actionsPanel_->recordSettings({img::atn::value(img::atn::batchOp(
                     {.input = st.inputDir.toStdString(), .output = st.destination == BatchSettings::Destination::Folder ? st.outputDir.toStdString() : std::string(),
                      .action = set.actions[static_cast<size_t>(st.action)].name, .set = set.name, .subfolders = st.subfolders, .overrideOpen = st.overrideOpen,
                      .overrideSave = st.overrideSave, .quietOpen = st.suppressOpenDialogs, .quietProfiles = st.suppressProfileWarnings,
                      .to = static_cast<img::atn::BatchStep::To>(st.destination), .naming = st.naming, .startSerial = st.startSerial, .compat = st.compat}))});
             }
             const int done = runBatch(st, &errors, true);
             // Arrêter pour les erreurs : l'erreur qui a arrêté le traitement
             if (!errors.isEmpty() && !st.logErrors) QMessageBox::warning(this, tr("Traitement par lots"), errors.join(QLatin1Char('\n')));
             statusBar()->showMessage(tr("Traitement par lots : %n document(s) traité(s).", nullptr, done), 6000);
         }, false}},
        {QStringLiteral("file.automate.lensCorrection"), {[this] {
             const auto st = askLensBatch(this);
             if (!st) return;
             QStringList written, errors;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             runLensBatch(*st, written, errors);
             if (errors.isEmpty() || !written.isEmpty()) st->save(); // pas après un traitement refusé
             QApplication::restoreOverrideCursor();
             if (!errors.isEmpty())
                 QMessageBox::warning(this, tr("Correction de l'objectif"), tr("Certaines images n'ont pas été traitées :\n%1").arg(errors.join(QLatin1Char('\n'))));
             statusBar()->showMessage(tr("Correction de l'objectif : %n fichier(s) écrit(s).", nullptr, int(written.size())), 6000);
         }, false}},
        {QStringLiteral("file.scripts.loadMultipleDicomFiles"), {[this] {
             if (currentCanvas() && !idleSession()) return;
             const QString folder = QFileDialog::getExistingDirectory(this, tr("Sélectionnez le dossier des fichiers DICOM à importer"));
             if (folder.isEmpty()) return;
             QProgressDialog wait(tr("Chargement des images DICOM…"), tr("Annuler"), 0, 1000, this);
             wait.setWindowModality(Qt::WindowModal);
             wait.setMinimumDuration(500);
             img::Document doc;
             QString error;
             const bool ok = dicom::readFolder(folder, doc, error, [&wait](double fraction) {
                 wait.setValue(std::min(999, int(1000 * fraction)));
                 return !wait.wasCanceled();
             });
             wait.reset();
             if (!ok) {
                 if (!error.isEmpty()) QMessageBox::warning(this, tr("Ouverture impossible"), error);
                 return;
             }
             auto* session = new Session(std::move(doc), tr("Chargement des fichiers DICOM"));
             session->setUntitledName(tr("Fichiers DICOM %1").arg(++untitledCounter_));
             addCanvas(session);
         }, false}},
        {QStringLiteral("file.scripts.loadFilesIntoStack"), {[this] {
             if (idleSession() || !currentCanvas()) loadFilesIntoStackDialog();
         }, false}},
        {QStringLiteral("file.package"), {[this] {
             CanvasWidget* canvas = currentCanvas();
             if (!canvas || !idleSession()) return;
             Session* s = canvas->session();
             // Comme Photoshop : le document doit être enregistré avant l'assemblage
             if (s->path().isEmpty() || s->isModified()) {
                 if (QMessageBox::question(this, tr("Assemblage"), tr("Le document doit être enregistré avant l'assemblage. Enregistrer ?"),
                                           QMessageBox::Save | QMessageBox::Cancel) != QMessageBox::Save ||
                     !save(canvas))
                     return;
             }
             const QString dir = QFileDialog::getExistingDirectory(this, tr("Sélectionner un dossier pour l'assemblage"), QFileInfo(s->path()).path());
             if (!dir.isEmpty() && packageTo(canvas, dir)) statusBar()->showMessage(tr("Assemblage terminé."), 6000);
         }}},
        {QStringLiteral("file.fileInfo"), {[this] {
             if (Session* s = idleSession()) runFileInfo(this, s);
         }}},
        {QStringLiteral("file.print"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             s->setProperty("printTitle", tabTitle(currentCanvas(), true));
             const auto done = qScopeGuard([s] { s->setProperty("printTitle", {}); });
             if (runPrint(this, s)) {
                 statusBar()->showMessage(tr("Imprimé."), 6000);
                 fireScriptEvent(QStringLiteral("print"));
             }
         }}},
        {QStringLiteral("file.printOneCopy"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             s->setProperty("printTitle", tabTitle(currentCanvas(), true));
             const auto done = qScopeGuard([s] { s->setProperty("printTitle", {}); });
             if (printOneCopy(this, s)) {
                 const QString inks = lastPrintInkNote(s);
                 statusBar()->showMessage(inks.isEmpty() ? tr("Imprimé.") : tr("Imprimé.") + QLatin1Char(' ') + QString(inks).replace(QLatin1Char('\n'), QLatin1Char(' ')), 6000);
                 fireScriptEvent(QStringLiteral("print"));
             }
         }}},
        {QStringLiteral("layer.copyCSS"), {[this] {
             // Calque › Copier CSS : le texte va dans le presse-papiers
             if (Session* s = idleSession()) {
                 const std::string css = img::layerCss(s->doc(), defaultFontFamily().toStdString(), textCssInk);
                 if (css.empty()) return;
                 QGuiApplication::clipboard()->setText(QString::fromStdString(css));
                 statusBar()->showMessage(tr("CSS copiée."), 6000);
             }
         }}},
        {QStringLiteral("layer.copySvg"), {[this] {
             // Calque › Copier le SVG : le texte va dans le presse-papiers
             if (Session* s = idleSession()) {
                 std::vector<std::string> omitted;
                 const std::string svg = img::layerSvg(s->doc(), defaultFontFamily().toStdString(), textLines, &omitted);
                 if (svg.empty()) return;
                 QGuiApplication::clipboard()->setText(QString::fromStdString(svg));
                 QStringList warnings;
                 for (const auto& name : omitted) warnings << tr("Le calque de filtre « %1 » a été omis du SVG.").arg(QString::fromStdString(name));
                 if (!warnings.empty()) QMessageBox::information(this, tr("Copier le SVG"), warnings.join(QLatin1Char('\n')));
                 statusBar()->showMessage(tr("SVG copié."), 6000);
             }
         }}},
        {QStringLiteral("layer.exportAs"), {[this] {
             if (Session* s = idleSession(); s && runExportAs(this, s, true)) {
                 statusBar()->showMessage(tr("Exporté."), 6000);
                 fireScriptEvent(QStringLiteral("export"));
             }
         }}},
        {QStringLiteral("file.export.exportAs"), {[this] {
             if (Session* s = idleSession(); s && runExportAs(this, s)) {
                 statusBar()->showMessage(tr("Exporté."), 6000);
                 fireScriptEvent(QStringLiteral("export"));
             }
         }}},
        {QStringLiteral("layer.quickExportAsPng"), {[this] { if (idleSession()) quickExportPng(currentCanvas(), QString(), true); }}},
        {QStringLiteral("file.scripts.deleteAllEmptyLayers"), {[this] {
             if (Session* s = idleSession()) {
                 const int n = s->deleteEmptyLayers();
                 statusBar()->showMessage(n ? tr("%n calque(s) vide(s) supprimé(s).", nullptr, n) : tr("Aucun calque vide."), 6000);
             }
         }}},
        {QStringLiteral("file.scripts.flattenAllLayerEffects"), {[this] {
             if (Session* s = idleSession()) {
                 int kept = 0;
                 const int n = s->flattenAllEffects(&kept);
                 QString text = n || kept ? tr("%n calque(s) aplati(s).", nullptr, n) : tr("Aucun effet de calque à aplatir.");
                 if (kept) text += QLatin1Char(' ') + tr("%n base(s) d'écrêtage laissée(s) telle(s) quelle(s).", nullptr, kept);
                 statusBar()->showMessage(text, 6000);
             }
         }}},
        {QStringLiteral("file.scripts.flattenAllMasks"), {[this] {
             if (Session* s = idleSession()) {
                 const int n = s->flattenAllMasks();
                 statusBar()->showMessage(n ? tr("%n masque(s) aplati(s).", nullptr, n) : tr("Aucun masque à aplatir."), 6000);
             }
         }}},
        {QStringLiteral("file.saveACopy"), {[this] { runSave([this] { return saveACopy(currentCanvas()); }); }}},
        {QStringLiteral("file.revert"), {[this] { revert(); }}},
        {QStringLiteral("edit.toggleLastState"), {onSession(&Session::toggleLastState)}},
        {QStringLiteral("history.stepForward"), {onSession(&Session::stepForward)}},
        {QStringLiteral("history.stepBackward"), {onSession(&Session::stepBack)}},
        {QStringLiteral("file.save"), {[this] { runSave([this] { return save(currentCanvas()); }); }}},
        {QStringLiteral("file.saveAll"), {[this] { saveAll(); }}},
        {QStringLiteral("file.saveAs"), {[this] { runSave([this] { return saveAs(currentCanvas()); }); }}},
        {QStringLiteral("edit.customizeSaveFormats"), {[this] { saveformats::ask(this); }, false}},
        {QStringLiteral("file.exit"), {[this] { close(); }, false}},
        {QStringLiteral("edit.undo"), {onSession(&Session::undo)}},
        {QStringLiteral("edit.redo"), {onSession(&Session::redo)}},
        {QStringLiteral("edit.cut"), {[this] { cut(); }}},
        {QStringLiteral("edit.copy"), {[this] { copy(false); }}},
        {QStringLiteral("edit.copyMerged"), {[this] { copy(true); }}},
        {QStringLiteral("edit.paste"), {[this] { paste(false); }}},
        {QStringLiteral("edit.pasteSpecial.pasteInPlace"), {[this] { paste(true); }}},
        {QStringLiteral("edit.pasteSpecial.pasteWithoutFormatting"), {[this] {
             if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->pastePlainText();
         }}},
        {QStringLiteral("type.pasteTextAttributes"), {[this] { // PhotoCraft #29697
             if (CanvasWidget* c = currentCanvas(); c && c->canPasteTextAttributes() && !c->isTypingMask()) c->pasteTextAttributes(), c->setFocus();
         }}},
        {QStringLiteral("edit.pasteSpecial.pasteInto"), {[this] { paste(false, 1); }}},
        {QStringLiteral("edit.pasteSpecial.pasteOutside"), {[this] { paste(false, -1); }}},
        {QStringLiteral("edit.clear"), {[this] {
             Session* s = currentSession();
             // Outil Annotation avec une note choisie : Suppr supprime la note, pas les pixels (règle de PhotoCraft)
             if (s && tools_.tool == Tool::Note && s->selectedNote() >= 0) {
                 askDeleteNote(s->selectedNote());
                 return;
             }
             if (s && currentCanvas()->clearsWorkPath()) { // le tracé, pas les pixels du calque (PhotoCraft #29600)
                 if (currentCanvas()->isTransforming()) statusBar()->showMessage(tr("Terminez d'abord la transformation en cours."), 5000);
                 else if (!currentCanvas()->deleteDrawnPath()) s->deletePath(s->chosenPath(), tr("Supprimer la sélection"));
                 return;
             }
             if (s && !currentCanvas()->isStroking() && canPaint(s, true)) s->clearSelected(tr("Effacer"), s->docColor(toToolColor(tools_.background)));
         }}},
        {QStringLiteral("edit.fill"), {[this] { fillDialog(); }}},
        {QStringLiteral("edit.contentAwareFill"), {[this] {
             Session* s = idleSession();
             if (!s || !s->contentAwareFillUnavailable().isEmpty()) return;
             std::vector<img::atn::Op> fills;
             runContentAwareFill(this, s, img::atn::op(actionsPanel_->takeSettings()), &fills);
             if (fills.empty()) return;
             // L'étape garde les réglages, pas l'état des champs ; une par Appliquer, même si l'espace se ferme par Annuler
             std::vector<std::string> values, details;
             for (const img::atn::Op& op : fills) {
                 values.push_back(img::atn::value(op));
                 for (const QString& d : contentFillDetails(op)) details.push_back(d.toStdString());
             }
             actionsPanel_->recordValues(std::move(values), std::move(details));
             actionsPanel_->keepCommand();
         }}},
        {QStringLiteral("edit.deleteAndFillSelection"), {[this] {
             QString error;
             if (Session* s = idleSession(); s && !s->deleteAndFillSelection(&error)) QMessageBox::information(this, tr("Imagine"), error);
         }}},
        {QStringLiteral("edit.stroke"), {[this] { strokeDialog(); }}},
        {QStringLiteral("image.duplicate"), {[this] { duplicateImage(); }}},
        {QStringLiteral("history.newDocument"), {[this] {
             if (Session* s = idleSession()) newHistoryDocument(s->history().index(), false);
         }}},
        {QStringLiteral("file.automate.cropAndStraightenPhotos"), {[this] { cropAndStraightenPhotos(); }}},
        {QStringLiteral("file.export.layersToFiles"), {[this] { layersToFiles(); }}},
        {QStringLiteral("file.export.artboardsToFiles"), {[this] {
             if (Session* s = idleSession()) runArtboardsToFiles(this, s);
         }}},
        {QStringLiteral("file.export.layerCompsToFiles"), {[this] {
             if (Session* s = idleSession()) runLayerCompsToFiles(this, s, layerCompsPanel_->selectedComp());
         }}},
        {QStringLiteral("file.export.artboardsToPdf"), {[this] {
             if (Session* s = idleSession()) runArtboardsToPdf(this, s);
         }}},
        {QStringLiteral("view.clearSelectedArtboardGuides"), {[this] {
             // Affichage › Repères › Effacer les repères du plan de travail sélectionné (PhotoCraft)
             Session* s = idleSession();
             if (!s) return;
             const int b = img::artboardOf(s->doc(), s->doc().active());
             std::vector<img::Guide> kept = img::withoutArtboardGuides(s->doc(), b);
             if (kept.size() != s->doc().guides.size()) s->setGuides(std::move(kept), tr("Effacer les repères du plan de travail sélectionné"));
         }}},
        {QStringLiteral("view.fitArtboardOnScreen"), {[this] {
             if (CanvasWidget* c = currentCanvas()) c->fitArtboardToWindow();
         }}},
        {QStringLiteral("image.applyImage"), {[this] { applyImageDialog(); }}},
        {QStringLiteral("image.calculations"), {[this] { calculationsDialog(); }}},
        {QStringLiteral("select.colorRange"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const std::optional<img::ColorRangeOptions> o = askColorRange(this, currentCanvas(), tools_.foreground);
             if (o && !s->colorRangeSelect(*o))
                 QMessageBox::warning(this, tr("Imagine"), tr("Aucun pixel n'est sélectionné."));
         }}},
        {QStringLiteral("layer.renameLayer"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (s->doc().selectedLayers().size() > 1) return renameLayersDialog(*s); // un seul : sur place, dans le panneau
             showPanel(QStringLiteral("layers")); // derrière un onglet, réduit ou masqué par Tab, il se montre (PhotoCraft #28438)
             layersPanel_->editActiveName();
         }}},
        {QStringLiteral("layer.matting.removeBlackMatte"), {[this] { if (Session* s = idleSession()) s->removeMatte(false); }}},
        {QStringLiteral("layer.matting.removeWhiteMatte"), {[this] { if (Session* s = idleSession()) s->removeMatte(true); }}},
        {QStringLiteral("layer.matting.defringe"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canMatte()) return;
             QInputDialog dlg(this);
             dlg.setWindowTitle(tr("Supprimer la frange"));
             dlg.setLabelText(tr("Largeur (pixels) :"));
             dlg.setInputMode(QInputDialog::IntInput);
             dlg.setIntRange(1, 200);
             dlg.setIntValue(1); // toujours 1 à l'ouverture (PhotoCraft #30573)
             if (auto* field = dlg.findChild<QSpinBox*>()) { // ses limites, en bulle (PhotoCraft #30577)
                 const QString range = AdjustDialog::tr("Minimum : %1, Maximum : %2").arg(field->minimum()).arg(field->maximum());
                 field->setToolTip(range);
                 field->setAccessibleDescription(range);
             }
             if (dlg.exec() == QDialog::Accepted) s->defringe(dlg.intValue());
         }}},
        {QStringLiteral("image.trap"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canTrap()) return;
             static int lastWidth = 1;
             bool ok = false;
             const int width = QInputDialog::getInt(this, tr("Recouvrement"), tr("Largeur (pixels) :"), lastWidth, 1, 32767, 1, &ok);
             if (!ok) return;
             lastWidth = width;
             s->trap(width);
         }}},
        {QStringLiteral("layer.matting.colorDecontaminate"), {[this] { colorDecontaminate(); }}},
        {QStringLiteral("edit.definePattern"), {[this] { definePattern(); }}},
        {QStringLiteral("edit.defineBrushPreset"), {[this] { defineBrushPreset(); }}},
        {QStringLiteral("edit.presets.presetManager"), {[this] { presetManager(); }, false}},
        {QStringLiteral("file.openExrParts"), {[this] { openExrParts(); }, false}},
        {QStringLiteral("file.import.notes"), {[this] { importNotes(); }}},
        {QStringLiteral("file.scripts.browse"), {[this] { browseScript(); }, false}},
        {QStringLiteral("file.automate.createDroplet"), {[this] { createDroplet(); }, false}},
        {QStringLiteral("file.import.videoFramesToLayers"), {[this] { videoFramesToLayers(); }}},
        {QStringLiteral("file.scripts.scriptEventsManager"), {[this] {
             ScriptEventsDialog dlg(this, actionsPanel_->sets());
             dlg.exec();
         }, false}},
        {QStringLiteral("file.export.saveForWebLegacy"), {[this] {
             if (Session* s = currentSession(); s && runSaveForWeb(this, s)) fireScriptEvent(QStringLiteral("export"));
         }}},
        {QStringLiteral("edit.presets.migratePresets"), {[this] { migratePresets(); }, false}},
        {QStringLiteral("edit.defineCustomShape"), {[this] {
             // D'après le tracé choisi, sinon la forme ou le masque vectoriel du calque actif
             Session* s = idleSession();
             const img::Path* p = customShapePath(s);
             if (!p) return;
             // Un tracé du panneau s'enregistre avec celui du calque actif (PhotoCraft)
             std::optional<img::Path> whole = *p;
             if (const img::Layer* l = s->doc().activeLayer(); s->activePath() >= 0 && p == s->pathAt(s->activePath()) && l && l->vmask && !l->vmask->path.empty()) {
                 whole = l->vmask->inverted ? std::nullopt : img::withLayerPath(l->vmask->path, *p);
                 if (!whole) {
                     QMessageBox::warning(this, tr("Imagine"), tr("Impossible de réunir le tracé choisi et celui du calque actif en une seule forme : les deux "
                                                                  "découpent, l'un est inversé, ou leurs règles de remplissage diffèrent."));
                     return;
                 }
             }
             const img::Path path = img::plainOutlines(*whole);
             const img::ShapeRefusal refusal = img::shapeRefusal(path);
             if (refusal == img::ShapeRefusal::Empty)
                 QMessageBox::warning(this, tr("Imagine"), tr("Impossible de définir la forme personnalisée : le tracé est vide."));
             if (refusal != img::ShapeRefusal::None) return;
             const auto name = askShapeName(this, ShapeLibrary::instance().nextName(), path);
             if (name) ShapeLibrary::instance().add({name->toStdString(), path});
         }}},
        {QStringLiteral("image.imageRotation.180"), {[this] { if (Session* s = sessionToTurn()) s->turn(img::Turn::Rotate180); }}},
        {QStringLiteral("image.imageRotation.90cw"), {[this] { if (Session* s = sessionToTurn()) s->turn(img::Turn::Rotate90Cw); }}},
        {QStringLiteral("image.imageRotation.90ccw"), {[this] { if (Session* s = sessionToTurn()) s->turn(img::Turn::Rotate90Ccw); }}},
        {QStringLiteral("image.imageRotation.flipCanvasHorizontal"), {[this] { if (Session* s = sessionToTurn()) s->turn(img::Turn::FlipHorizontal); }}},
        {QStringLiteral("image.imageRotation.flipCanvasVertical"), {[this] { if (Session* s = sessionToTurn()) s->turn(img::Turn::FlipVertical); }}},
        {QStringLiteral("edit.transform.rotate180"), {[this] { turnLayerOrBox(img::Turn::Rotate180); }}},
        {QStringLiteral("edit.transform.rotate90Cw"), {[this] { turnLayerOrBox(img::Turn::Rotate90Cw); }}},
        {QStringLiteral("edit.transform.rotate90Ccw"), {[this] { turnLayerOrBox(img::Turn::Rotate90Ccw); }}},
        {QStringLiteral("edit.transform.flipHorizontal"), {[this] { turnLayerOrBox(img::Turn::FlipHorizontal); }}},
        {QStringLiteral("edit.transform.flipVertical"), {[this] { turnLayerOrBox(img::Turn::FlipVertical); }}},
        {QStringLiteral("image.imageSize"), {[this] { imageSizeDialog(); }}},
        {QStringLiteral("layer.lockLayers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().activeLayer()) return;
             if (lockByKey_) { // le raccourci bascule sans la boîte (PhotoCraft #30765)
                 if (const auto locks = s->lockToggle()) {
                     s->setSelectedLocks(locks->first, locks->second);
                     recorder::add({.kind = recorder::Kind::Lock, .v = {double(locks->first), double(locks->second)}});
                 }
                 return;
             }
             if (const auto locks = askLocks(this, s->doc())) s->setSelectedLocks(0xff, *locks);
         }}},
        {QStringLiteral("layer.layerMask.revealAll"), {[this] { addMask(int(Session::MaskKind::RevealAll)); }}},
        {QStringLiteral("layer.layerMask.hideAll"), {[this] { addMask(int(Session::MaskKind::HideAll)); }}},
        {QStringLiteral("layer.layerMask.revealSelection"), {[this] { addMask(int(Session::MaskKind::RevealSelection)); }}},
        {QStringLiteral("layer.layerMask.hideSelection"), {[this] { addMask(int(Session::MaskKind::HideSelection)); }}},
        {QStringLiteral("layer.layerMask.fromTransparency"), {[this] { addMask(int(Session::MaskKind::FromTransparency)); }}},
        {QStringLiteral("layer.layerMask.addAnother"), {[this] { if (Session* s = idleSession()) s->addExtraMask(); }}},
        {QStringLiteral("layer.layerMask.dynamicLuminosity"), {[this] { addDynamicMask(int(img::DynamicMask::Kind::Luminosity)); }}},
        {QStringLiteral("layer.layerMask.dynamicHue"), {[this] { addDynamicMask(int(img::DynamicMask::Kind::Hue)); }}},
        {QStringLiteral("layer.layerMask.dynamicBand"), {[this] { addDynamicMask(int(img::DynamicMask::Kind::Band)); }}},
        {QStringLiteral("layer.layerMask.paintDynamic"), {[this] { if (Session* s = idleSession()) s->paintDynamicMask(); }}},
        {QStringLiteral("layer.layerMask.delete"), {[this] { if (Session* s = idleSession()) s->deleteMask(); }}},
        {QStringLiteral("layer.vectorMask.apply"), {[this] { if (Session* s = idleSession()) s->applyVectorMask(); }}},
        {QStringLiteral("layer.layerMask.apply"), {[this] { if (Session* s = idleSession()) s->applyMask(); }}},
        {QStringLiteral("layer.layerMask.enabled"), {[this] {
             if (Session* s = idleSession(); s && s->hasMask()) s->setMaskEnabled(!s->chosenMask()->enabled);
         }}},
        {QStringLiteral("layer.layerMask.linked"), {[this] {
             if (Session* s = idleSession(); s && s->hasMask()) s->setMaskLinked(!s->chosenMask()->linked);
         }}},
        {QStringLiteral("image.rotation.arbitrary"), {[this] { rotateDialog(); }}},
        {QStringLiteral("edit.freeTransform"), {[this] { startTransform(int(CanvasWidget::TransformMode::Free)); }}},
        {QStringLiteral("select.transformSelection"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || c->isStroking() || c->isTransforming() || !c->session()->doc().hasSelection()) return;
             c->beginTransform(CanvasWidget::TransformMode::Free, true);
         }}},
        {QStringLiteral("edit.transform.scale"), {[this] { startTransform(int(CanvasWidget::TransformMode::Scale)); }}},
        {QStringLiteral("edit.transform.rotate"), {[this] { startTransform(int(CanvasWidget::TransformMode::Rotate)); }}},
        {QStringLiteral("edit.transform.skew"), {[this] { startTransform(int(CanvasWidget::TransformMode::Skew)); }}},
        {QStringLiteral("edit.transform.distort"), {[this] { startTransform(int(CanvasWidget::TransformMode::Distort)); }}},
        {QStringLiteral("edit.transform.perspective"), {[this] { startTransform(int(CanvasWidget::TransformMode::Perspective)); }}},
        {QStringLiteral("edit.transform.warp"), {[this] { startTransform(int(CanvasWidget::TransformMode::Warp)); }}},
        {QStringLiteral("edit.contentAwareScale"), {[this] { startContentAwareScale(); }}},
        {QStringLiteral("edit.autoAlignLayers"), {[this] { autoAlignLayers(); }}},
        {QStringLiteral("edit.autoBlendLayers"), {[this] { autoBlendLayers(); }}},
        {QStringLiteral("edit.puppetWarp"), {[this] {
             CanvasWidget* c = currentCanvas();
             Session* s = idleSession();
             if (!c || !s || c->isStroking() || (s->puppetWarpNeedsPixels() ? !rasterizeForPuppet(*s) : !s->canPuppetWarp())) return;
             c->beginPuppetWarp();
         }}},
        {QStringLiteral("edit.perspectiveWarp"), {[this] {
             CanvasWidget* c = currentCanvas();
             Session* s = idleSession();
             if (!c || !s || c->isStroking() || !s->canPuppetWarp(true)) return;
             c->beginPerspectiveWarp();
         }}},
        {QStringLiteral("edit.transform.splitWarpHorizontally"), {[this] { splitWarp(int(img::WarpSplit::Horizontal)); }}},
        {QStringLiteral("edit.transform.splitWarpVertically"), {[this] { splitWarp(int(img::WarpSplit::Vertical)); }}},
        {QStringLiteral("edit.transform.splitWarpCrosswise"), {[this] { splitWarp(int(img::WarpSplit::Crosswise)); }}},
        {QStringLiteral("edit.transform.removeWarpSplit"), {[this] { splitWarp(int(img::WarpSplit::Remove)); }}},
        {QStringLiteral("edit.transform.convertWarpAnchorPoint"), {[this] {
            if (CanvasWidget* c = currentCanvas(); c && c->convertWarpAnchor()) updateActions();
        }}},
        {QStringLiteral("edit.transform.toggleWarpGuides"), {[this] {
             CanvasWidget* c = currentCanvas();
             const auto& warp = tools_.transform.warp;
             if (!c || !c->isTransforming() || !warp || warp->style == img::WarpStyle::Cylinder) {
                 statusBar()->showMessage(tr("Les repères se montrent sur la grille d'une déformation ouverte."), 5000);
                 return;
             }
             tools_.warpGuides.toggle();
             tools_.warpGuides.save();
             optionsBar_->refresh();
             c->update();
         }}},
        {QStringLiteral("edit.transform.again"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (refusesHiddenTransform()) return;
             const bool turned = c && tools_.turnFor(c->session(), c->session()->docRect().size());
             if (c && (turned || tools_.lastTransform) && idleSession() && (c->pathTransformTarget() || canTransform(c->session(), true)) && !(turned ? c->repeatTurn() : c->repeatTransform(*tools_.lastTransform)))
                 statusBar()->showMessage(tr("Rien à transformer : le calque ou la sélection est vide."), 5000);
         }}},
        {QStringLiteral("image.canvasSize"), {[this] { canvasSizeDialog(); }}},
        {QStringLiteral("image.crop"), {[this] { cropToSelection(); }}},
        {QStringLiteral("image.trim"), {[this] { trimDialog(); }}},
        {QStringLiteral("image.revealAll"), {[this] { if (Session* s = idleSession()) s->revealAll(); }}},
        {QStringLiteral("select.all"), {onSession(&Session::selectAll)}},
        {QStringLiteral("select.deselect"), {onSession(&Session::deselect)}},
        {QStringLiteral("select.reselect"), {onSession(&Session::reselect)}},
        {QStringLiteral("select.saveSelection"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().hasSelection()) return;
             QStringList names;
             for (const img::AlphaChannel& c : s->doc().channels) names << QString::fromStdString(c.name);
             if (const auto a = askSaveSelection(this, names, s->nextChannelName())) s->saveSelection(a->into, a->name, a->op);
         }}},
        {QStringLiteral("select.loadSelection"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             // Garder en tête les sélections enregistrées, puis les sources du calque actif.
             QStringList sources;
             std::vector<std::pair<Session::SelectionSource, int>> kinds;
             int quick = -1; // la couche du mode Masque finit la liste et s'y trouve choisie (PhotoCraft #30738)
             // Seulement sans calque actif ou sur l'arrière-plan sans masque ; ailleurs elle n'est pas proposée (d0631c75e2)
             const img::Layer* active = s->doc().activeLayer();
             const bool offered = !active || (active->background && !active->mask);
             for (size_t k = 0; k < s->doc().channels.size(); ++k) {
                 if (s->doc().channels[k].quickMask) {
                     if (offered) quick = static_cast<int>(k);
                     continue;
                 }
                 sources << QString::fromStdString(s->doc().channels[k].name);
                 kinds.push_back({Session::SelectionSource::Channel, static_cast<int>(k)});
             }
             if (const img::Layer* l = s->doc().activeLayer()) {
                 const QString name = QString::fromStdString(l->name);
                 if (l->hasPixels() && !l->background) {
                     sources << tr("%1 Transparence").arg(name);
                     kinds.push_back({Session::SelectionSource::Transparency, -1});
                 }
                 if (l->mask) {
                     sources << tr("%1 Masque").arg(name);
                     kinds.push_back({Session::SelectionSource::LayerMask, -1});
                 }
             }
             // La composite et ses couleurs restent disponibles même sans calque ciblé.
             const auto& doc = s->doc();
             if (img::hasComposite(doc)) {
                 sources << compositeChannelName(doc.color.format.mode);
                 kinds.push_back({Session::SelectionSource::Color, -1});
                 const auto colors = colorChannelNames(doc.color.format.mode);
                 for (int c = 0; c < img::panelColors(doc); ++c) {
                     sources << colors[c];
                     kinds.push_back({Session::SelectionSource::Color, c});
                 }
             }
             if (quick >= 0) {
                 sources << QString::fromStdString(s->doc().channels[static_cast<size_t>(quick)].name);
                 kinds.push_back({Session::SelectionSource::Channel, quick});
             }
             if (sources.isEmpty()) return;
             if (const auto a = askLoadSelection(this, sources, quick >= 0 ? static_cast<int>(sources.size()) - 1 : 0)) {
                 const auto [kind, k] = kinds[static_cast<size_t>(a->source)];
                 s->loadSelection(kind, k, a->invert, a->op);
             }
         }}},
        {QStringLiteral("select.inverse"), {onSession(&Session::invertSelection)}},
        {QStringLiteral("select.modify.border"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Border), "border", tr("Cadre de la sélection"), tr("Largeur :"), 1, 200, 0, false); }}},
        {QStringLiteral("select.modify.smooth"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Smooth), "smooth", tr("Lisser la sélection"), tr("Rayon d'échantillonnage :"), 1, 500, 0, true); }}},
        {QStringLiteral("select.modify.expand"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Expand), "expand", tr("Dilater la sélection"), tr("Dilater de :"), 1, 500, 0, true); }}},
        {QStringLiteral("select.modify.contract"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Contract), "contract", tr("Contracter la sélection"), tr("Contracter de :"), 1, 500, 0, true); }}},
        {QStringLiteral("select.selectAndMask"), {[this] { selectAndMask(true); }}},
        {QStringLiteral("select.modify.feather"),
         {[this] { modifySelection(static_cast<int>(Session::Modify::Feather), "feather", tr("Contour progressif de la sélection"), tr("Rayon du contour progressif :"), 0.1, 1000, 1, true); }}},
        {QStringLiteral("select.grow"),
         {[this] { if (Session* s = idleSession()) s->growSelection(tools_.wand.tolerance, tools_.wand.allLayers, true); }}},
        {QStringLiteral("select.similar"),
         {[this] { if (Session* s = idleSession()) s->growSelection(tools_.wand.tolerance, tools_.wand.allLayers, false); }}},
        {QStringLiteral("layer.new.layer"), {[this] { newLayerDialog(); }}},
        {QStringLiteral("layer.new.layerViaCopy"), {[this] { layerVia(false); }}},
        {QStringLiteral("layer.new.layerViaCut"), {[this] { layerVia(true); }}},
        {QStringLiteral("layer.duplicate"), {[this] { duplicateLayerDialog(); }}},
        {QStringLiteral("layer.delete"), {[this] { deleteLayers(); }}},
        {QStringLiteral("layer.new.group"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), false, s->doc().color.format)) {
                 s->newGroup(g->name, g->mode, g->opacity);
                 s->amendLayerColor(g->color);
             }
         }}},
        {QStringLiteral("layer.new.groupFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             if (const auto g = askNewGroup(this, s->nextGroupName(), true, s->doc().color.format)) {
                 s->groupSelected(g->name, g->mode, g->opacity, true);
                 s->amendLayerColor(g->color);
             }
         }}},
        {QStringLiteral("layer.new.artboard"), {[this] {
             // Calque › Nouveau › Plan de travail… : à la taille du canevas, à droite du dernier plan (PhotoCraft)
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             const QString name = QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString()));
             QSize size(d.width(), d.height()); // celle du plan le plus haut de la pile, sinon celle du document
             for (const img::Layer& l : d.layers())
                 if (l.artboard) size = QSize(l.artboard->rect.w, l.artboard->rect.h);
             auto c = askArtboard(this, tr("Nouveau plan de travail"), name, size);
             if (!c) return;
             c->board.color = s->keptColor(c->board.color);
             const std::string n = c->name.toStdString();
             s->editLayers([&](img::Document& doc) {
                 img::makeArtboard(doc, img::newArtboardRect(doc, c->width, c->height), c->board, n, false, true);
                 return true;
             }, tr("Nouveau plan de travail"));
         }}},
        {QStringLiteral("layer.new.artboardFromGroup"), {[this] {
             Session* s = idleSession();
             if (s && s->editLayers([](img::Document& doc) { return img::artboardFromGroup(doc, doc.active(), img::Artboard{}) >= 0; },
                                    tr("Plan de travail d'après un groupe")))
                 setTool(Tool::Artboard); // PhotoCraft : l'outil Plan de travail devient l'outil courant
         }}},
        {QStringLiteral("layer.new.artboardFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             img::Rect b;
             for (int k : d.selectedBlocks()) b = b.united(img::shownBounds(d, k));
             if (b.empty()) b = d.bounds();
             const QString name = QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString()));
             auto c = askArtboard(this, tr("Plan de travail d'après des calques"), name, QSize(b.w, b.h));
             if (!c) return;
             c->board.color = s->keptColor(c->board.color);
             const std::string n = c->name.toStdString();
             if (s->editLayers([&](img::Document& doc) { return img::artboardFromLayers(doc, n, c->width, c->height, c->board) >= 0; },
                               tr("Nouveau plan de travail d'après des calques")))
                 setTool(Tool::Artboard); // PhotoCraft #14579
         }}},
        {QStringLiteral("layer.new.frameFromLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const img::Document& d = s->doc();
             img::Rect b;
             for (int k : d.selectedBlocks()) b = b.united(img::shownBounds(d, k));
             if (b.empty()) b = d.bounds();
             // « Cadre n » : le premier numéro libre
             int n = 1;
             const auto used = [&](int k) {
                 return std::any_of(d.layers().begin(), d.layers().end(), [&](const img::Layer& l) { return QString::fromStdString(l.name) == tr("Cadre") + QLatin1Char(' ') + QString::number(k); });
             };
             while (used(n)) ++n;
             const auto c = askFrame(this, tr("Cadre") + QLatin1Char(' ') + QString::number(n), QSizeF(b.w, b.h), d.resolution, true); // une taille laissée suit les calques, aussi dans une action (PhotoCraft #21724)
             if (!c) return;
             const std::string name = c->name.toStdString();
             s->editLayers([&](img::Document& doc) { return img::frameFromLayers(doc, name, c->width, c->height) >= 0; },
                           tr("Ajouter un cadre aux calques"));
         }}},
        // Calque › Calques vidéo (videolayers.cpp)
        {QStringLiteral("layer.videoLayers.newBlankVideoLayer"), {[this] {
             editVideo(tr("Nouveau calque vidéo vide"), [this](img::Document& d) { return img::addBlankVideoLayer(d, tr("Calque vidéo").toStdString()); });
         }}},
        {QStringLiteral("layer.videoLayers.newVideoLayerFromFile"), {[this] { newVideoLayerFromFile(); }}},
        {QStringLiteral("layer.videoLayers.insertBlankFrame"), {[this] { videoCommand(tr("Insérer une image vide"), img::VideoCommand::InsertBlank); }}},
        {QStringLiteral("layer.videoLayers.duplicateFrame"), {[this] { videoCommand(tr("Dupliquer l'image"), img::VideoCommand::Duplicate); }}},
        {QStringLiteral("layer.videoLayers.deleteFrame"), {[this] { videoCommand(tr("Supprimer l'image"), img::VideoCommand::Delete); }}},
        {QStringLiteral("layer.videoLayers.replaceFootage"), {[this] { replaceFootage(); }}},
        {QStringLiteral("layer.videoLayers.interpretFootage"), {[this] { interpretFootageDialog(); }}},
        {QStringLiteral("layer.videoLayers.showAlteredVideo"), {[this] {
             const Session* s = currentSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             const bool shown = l && img::isVideo(*l) && l->video->showAltered;
             if (l && img::isVideo(*l)) recorder::instead({{.kind = recorder::Kind::AlteredVideo, .v = {double(!shown)}}});
             videoCommand(shown ? tr("Masquer la vidéo modifiée") : tr("Afficher la vidéo modifiée"), img::VideoCommand::ShowAltered);
         }}},
        {QStringLiteral("layer.videoLayers.restoreFrame"), {[this] { videoCommand(tr("Restaurer l'image"), img::VideoCommand::Restore); }}},
        {QStringLiteral("layer.videoLayers.restoreAllFrames"), {[this] { videoCommand(tr("Restaurer toutes les images"), img::VideoCommand::RestoreAll); }}},
        {QStringLiteral("layer.videoLayers.reloadFrame"), {[this] { reloadVideoFrame(); }}},
        {QStringLiteral("layer.videoLayers.rasterize"), {[this] { rasterizeVideo(); }}},
        {QStringLiteral("layer.rasterize.video"), {[this] { rasterizeVideo(); }}},
        {QStringLiteral("file.export.renderVideo"), {[this] { renderVideo(); }}},
        // Calque › Objets dynamiques (smartobjects.cpp)
        {QStringLiteral("layer.smartObjects.convertToSmartObject"), {[this] { convertToSmartObject(); }}},
        {QStringLiteral("layer.convertToMockup"), {[this] { convertToMockup(); }}},
        {QStringLiteral("layer.fillBehind"), {[this] {
             if (Session* s = idleSession())
                 s->fillBehind(toolRgb(tools_.foreground, true),
                               nextLayerName(s->doc(), tr("Arrière-plan")));
         }}},
        // Pinceau mélangeur (PhotoCraft #11959, #13056)
        // Touches des formes, que Raccourcis clavier range avec les outils (PhotoCraft #626). « [ » et « ] » : la taille ; avec Maj, la
        // dureté, par quarts ; « , » et « . » : forme prédéfinie précédente et suivante ; avec Maj, la première et la dernière
        {QStringLiteral("tools.decreaseBrushSize"), {[this] { resizeBrush(false); }, false}},
        {QStringLiteral("tools.increaseBrushSize"), {[this] { resizeBrush(true); }, false}},
        {QStringLiteral("tools.decreaseBrushHardness"), {[this] { hardenBrush(false); }, false}},
        {QStringLiteral("tools.increaseBrushHardness"), {[this] { hardenBrush(true); }, false}},
        {QStringLiteral("tools.previousBrush"), {[this] { stepBrushPreset(false, false); }, false}},
        {QStringLiteral("tools.nextBrush"), {[this] { stepBrushPreset(false, true); }, false}},
        {QStringLiteral("tools.firstBrush"), {[this] { stepBrushPreset(true, false); }, false}},
        {QStringLiteral("tools.lastBrush"), {[this] { stepBrushPreset(true, true); }, false}},
        {QStringLiteral("brush.mixer.load"), {[this] { optionsBar_->loadMixer(false); }, false}},
        {QStringLiteral("brush.mixer.clean"), {[this] { optionsBar_->loadMixer(true); }, false}},
        {QStringLiteral("brush.mixer.autoLoad"), {[this] { toggleMixer(tools_.mixer.loadAfterStroke); }, false}},
        {QStringLiteral("brush.mixer.autoClean"), {[this] { toggleMixer(tools_.mixer.cleanAfterStroke); }, false}},
        {QStringLiteral("brush.mixer.sampleAllLayers"), {[this] { toggleMixer(tools_.mixerSampleAll); }, false}},
        {QStringLiteral("filter.convertForSmartFilters"), {[this] {
             bool hush = false; // « Ne plus afficher » n'est retenu qu'une fois la conversion faite (PhotoCraft #30216)
             // L'avertissement de Photoshop, avec « Ne plus afficher »
             if (!QSettings().value(QStringLiteral("smartObjects/skipFilterNotice")).toBool()) {
                 QMessageBox box(QMessageBox::Information, tr("Imagine"),
                                 tr("Pour activer les filtres dynamiques, le calque sélectionné va être converti en objet dynamique."),
                                 QMessageBox::Ok | QMessageBox::Cancel, this);
                 auto* skip = new QCheckBox(tr("Ne plus afficher"));
                 box.setCheckBox(skip);
                 if (box.exec() != QMessageBox::Ok) return;
                 hush = skip->isChecked();
             }
             if (convertToSmartObject() && hush) QSettings().setValue(QStringLiteral("smartObjects/skipFilterNotice"), true);
         }}},
        {QStringLiteral("layer.smartObjects.newSmartObjectViaCopy"), {[this] { newSmartObjectViaCopy(); }}},
        // Calque › Options de contenu de calque… : la boîte du calque de réglage ou de remplissage actif
        {QStringLiteral("layer.layerContentOptions"), {[this] {
             if (Session* s = idleSession()) editAdjustmentLayer(s->doc().active());
         }}},
        {QStringLiteral("layer.maskAllObjects"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             const bool found = s->maskAllObjects();
             QApplication::restoreOverrideCursor();
             if (!found) QMessageBox::information(this, tr("Imagine"), tr("Aucun objet n'a été trouvé dans le calque."));
         }}},
        // Sans ligne de menu : barre des tâches et Actions rapides de Propriétés
        {QStringLiteral("layer.removeBackground"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             QApplication::setOverrideCursor(Qt::WaitCursor);
             const bool found = s->removeBackground();
             QApplication::restoreOverrideCursor();
             if (!found) statusBar()->showMessage(tr("Aucun sujet trouvé."), 5000);
         }}},
        // Calque › Filtre dynamique (smartfilters.cpp) : sur l'objet dynamique actif, le filtre du haut pour les options
        {QStringLiteral("layer.smartFilter.disableSmartFilters"), {[this] {
             if (Session* s = idleSession(); s && s->doc().activeLayer() && s->doc().activeLayer()->smart)
                 setSmartFilterVisible(s->doc().active(), -1, !s->doc().activeLayer()->smart->filtersEnabled);
         }}},
        {QStringLiteral("layer.smartFilter.addFilterMask"), {[this] {
             if (Session* s = idleSession()) s->addFilterMask(s->doc().active());
         }}},
        {QStringLiteral("layer.smartFilter.deleteFilterMask"), {[this] {
             if (Session* s = idleSession())
                 s->editSmartFilters(s->doc().active(), tr("Supprimer le masque filtrant"), [](img::SmartObject& sm) { sm.filterMask.reset(); });
         }}},
        {QStringLiteral("layer.smartFilter.disableFilterMask"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !l->smart || !l->smart->filterMask) return;
             const bool on = !l->smart->filterMask->enabled;
             s->editSmartFilters(s->doc().active(), on ? tr("Activer le masque filtrant") : tr("Désactiver le masque filtrant"),
                                 [on](img::SmartObject& sm) { sm.filterMask->enabled = on; });
         }}},
        {QStringLiteral("layer.smartFilter.blendingOptions"), {[this] {
             if (Session* s = idleSession()) smartFilterBlendingOptions(s->doc().active(), -1);
         }}},
        {QStringLiteral("layer.smartFilter.clearSmartFilters"), {[this] {
             if (Session* s = idleSession())
                 s->editSmartFilters(s->doc().active(), Session::clearFiltersLabel(), [](img::SmartObject& sm) {
                     sm.filters.clear();
                     sm.filterMask.reset();
                 });
         }}},
        {QStringLiteral("layer.smartObjects.revealInFinder"), {[this] { revealLinkedFile(); }}},
        {QStringLiteral("layer.smartObjects.updateModifiedContent"), {[this] { updateLinkedContent(false); }}},
        {QStringLiteral("layer.smartObjects.updateAllModifiedContent"), {[this] { updateLinkedContent(true); }}},
        {QStringLiteral("layer.smartObjects.editContents"), {[this] { editSmartContents(); }}},
        {QStringLiteral("layer.smartObjects.resetTransform"), {[this] { resetSmartTransform(); }}},
        {QStringLiteral("layer.smartObjects.relinkToFile"), {[this] { relinkSmartObject(); }}},
        {QStringLiteral("layer.smartObjects.replaceContents"), {[this] { replaceSmartContents(); }}},
        {QStringLiteral("layer.smartObjects.exportContents"), {[this] { exportSmartContents(); }}},
        {QStringLiteral("layer.smartObjects.convertToEmbedded"), {[this] { embedLinked(false); }}},
        {QStringLiteral("layer.smartObjects.embedAllLinked"), {[this] { embedLinked(true); }}},
        {QStringLiteral("layer.smartObjects.convertToLinked"), {[this] { convertToLinked(); }}},
        {QStringLiteral("layer.smartObjects.convertToLayers"), {[this] { convertSmartToLayers(); }}},
        {QStringLiteral("layer.smartObjects.rasterize"), {[this] {
             if (Session* s = idleSession()) s->rasterizeSmartObjects(smartPick(s->doc()).smart);
         }}},
        {QStringLiteral("layer.rasterize.smartObject"), {[this] {
             if (Session* s = idleSession()) s->rasterizeSmartObjects(smartPick(s->doc()).smart);
         }}},
        {QStringLiteral("file.openAsSmartObject"), {[this] { openAsSmartObject(); }, false}},
        {QStringLiteral("file.placeEmbedded"), {[this] { placeFile(false); }}},
        {QStringLiteral("file.placeLinked"), {[this] { placeFile(true); }}},
        {QStringLiteral("layer.frame.convert"), {[this] {
             Session* s = idleSession();
             const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
             if (!l || !(l->shape || l->text)) return;
             const img::Path letters = l->text ? textOutline(*l->text) : img::Path{};
             const auto size = img::convertSize(*l, letters);
             const auto c = askFrame(this, QString::fromStdString(l->name), size ? QSizeF((*size)[0], (*size)[1]) : QSizeF(100, 100), s->doc().resolution, true);
             if (!c) return;
             const std::string name = c->name.toStdString();
             s->editLayers([&](img::Document& doc) { return img::convertToFrame(doc, doc.active(), name, c->width, c->height, letters) >= 0; },
                           tr("Convertir en cadre"));
         }}},
        {QStringLiteral("layer.new.layerFromBackground"), {[this] {
             Session* s = idleSession();
             if (!s || !s->activeIsBackground()) return;
             if (const auto l = askNewLayer(this, tr("Calque 0"), 0, s->doc().color.format)) {
                 s->layerFromBackground(l->name, l->mode, l->opacity);
                 s->amendLayerColor(l->color);
             }
         }}},
        {QStringLiteral("layer.new.backgroundFromLayer"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             // Le masque du calque pour cible : ses pixels prennent quand même la couleur de l'image (PhotoCraft #20647, #27149)
             const img::Layer* l = s->doc().activeLayer();
             const bool pixels = tools_.colorPair == ToolState::ColorPair::Mask && s->editingMask() && l && l->mask && l->mask->enabled &&
                                 !l->group && !l->text && !l->smart && !l->adjustment;
             s->backgroundFromLayer(s->docColor(toRgba8(pixels ? tools_.pairColors(ToolState::ColorPair::Pixels)[1] : tools_.background)));
         }}},
        {QStringLiteral("layer.groupLayers"), {[this] {
             if (Session* s = idleSession()) s->groupSelected(s->nextGroupName());
         }}},
        {QStringLiteral("layer.ungroupLayers"), {[this] {
             if (Session* s = idleSession()) s->ungroupLayers();
         }}},
        {QStringLiteral("layer.selectAbove"), {navigate(LayersPanel::Step::Above)}},
        {QStringLiteral("layer.selectBelow"), {navigate(LayersPanel::Step::Below)}},
        {QStringLiteral("layer.selectTop"), {navigate(LayersPanel::Step::Top)}},
        {QStringLiteral("layer.selectBottom"), {navigate(LayersPanel::Step::Bottom)}},
        {QStringLiteral("layer.addAboveToSelection"), {navigate(LayersPanel::Step::Above, true)}},
        {QStringLiteral("layer.addBelowToSelection"), {navigate(LayersPanel::Step::Below, true)}},
        {QStringLiteral("layer.arrange.bringToFront"), {onSession(&Session::moveLayerToFront)}},
        {QStringLiteral("layer.arrange.bringForward"), {onSession(&Session::moveLayerUp)}},
        {QStringLiteral("layer.arrange.sendBackward"), {onSession(&Session::moveLayerDown)}},
        {QStringLiteral("layer.arrange.sendToBack"), {onSession(&Session::moveLayerToBack)}},
        {QStringLiteral("layer.arrange.reverse"), {onSession(&Session::reverseLayers)}},
        {QStringLiteral("layer.delete.hiddenLayers"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canRemoveHiddenLayers()) return;
             // Photoshop demande confirmation
             if (!actionsPanel_->playing() && !askMenuDelete(this, tr("Supprimer les calques masqués ?"))) return;
             s->removeHiddenLayers();
         }}},
        {QStringLiteral("layer.mergeLayers"), {onSession(&Session::mergeDown)}},
        {QStringLiteral("layer.flattenImage"), {[this] { flattenImage(); }}},
        {QStringLiteral("layer.mergeVisible"), {[this] {
             Session* s = idleSession();
             if (s && !s->mergeVisible())
                 QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible de fusionner les calques visibles : il n'y a pas assez de calques visibles."));
         }}},
        // Tous les calques : ceux que le panneau Calques liste quand son filtre agit, sur le filtre du document actif
        // (PhotoCraft #27747) ; le contenu d'un cadre n'a pas de ligne
        {QStringLiteral("select.allLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             layersPanel_->setSession(s);
             if (!layersPanel_->filtering()) return s->selectAllLayers();
             const std::vector<int> listed = layersPanel_->listedLayers();
             s->selectAllLayers(&listed);
         }}},
        {QStringLiteral("select.deselectLayers"), {onSession(&Session::deselectLayers)}},
        {QStringLiteral("select.focusArea"), {[this] { focusArea(); }}},
        // Sélection › Convertir en forme (règle de PhotoCraft) : le contour de la sélection, tracé à la tolérance demandée
        // (2 px d'abord, #214), devient un calque de forme « Forme n » rempli de la couleur de premier plan
        {QStringLiteral("select.convertToShape"), {[this] {
             Session* s = idleSession();
             if (!s || !s->doc().hasSelection()) return;
             // À la lecture, la tolérance de l'étape, sans boîte ; 2 px si elle n'en dit pas (enregistrée avant la boîte)
             double tolerance = 2;
             const bool playing = actionsPanel_->playing();
             if (!playing || actionsPanel_->stepAsks()) {
                 const auto chosen = askWorkPathTolerance(this, playing ? tolerance : shapeTolerance_, tr("Convertir en forme"));
                 if (!chosen) return;
                 tolerance = *chosen;
                 if (!playing) shapeTolerance_ = tolerance;
             } else if (const auto values = actionsPanel_->takeStepValues(); values && !values->empty() && values->front().starts_with("s:")) {
                 bool ok = false;
                 if (const double v = QString::fromStdString(values->front()).mid(2).toDouble(&ok); ok && std::isfinite(v)) tolerance = std::clamp(v, 0.5, 10.0);
             }
             const img::Path path = img::traceSelection(s->doc().selection(), tolerance);
             if (s->newShapeLayer(path, s->docColor(toToolColor(tools_.foreground)), tr("Forme"), std::nullopt, tr("Convertir en forme")) < 0)
                 statusBar()->showMessage(tr("La sélection n'a pas de contour à convertir."), 5000);
         }}},
        {QStringLiteral("select.sky"), {[this] { selectSky(true); }}},
        {QStringLiteral("type.panels.glyphs"), {[this] {
             togglePanel(QStringLiteral("glyphs"));
         },
                                                false}},
        {QStringLiteral("type.panels.characterStyles"), {[this] {
             togglePanel(QStringLiteral("characterStyles"));
         },
                                                         false}},
        {QStringLiteral("type.panels.paragraphStyles"), {[this] {
             togglePanel(QStringLiteral("paragraphStyles"));
         },
                                                         false}},
        {QStringLiteral("type.panels.paragraph"), {[this] {
             togglePanel(QStringLiteral("paragraph"));
         },
                                                   false}},
        // Texte › Panneaux › Panneau Caractère : ouvre ou ferme le panneau
        {QStringLiteral("type.panels.character"), {[this] {
             togglePanel(QStringLiteral("character"));
         },
                                                   false}},
        // Texte › Taille de l'aperçu de la police (réglage gardé, Grande par défaut, PhotoCraft #32327)
        // Texte › Options de langue : un choix retenu, sans autre effet (comme PhotoCraft)
        {QStringLiteral("image.variables.define"), {[this] { variablesDialog(false); }}},
        {QStringLiteral("image.variables.dataSets"), {[this] { variablesDialog(true); }}},
        {QStringLiteral("image.applyDataSet"), {[this] { applyDataSetDialog(); }}},
        {QStringLiteral("file.import.variableDataSets"), {[this] { importDataSets(); }}},
        {QStringLiteral("file.export.dataSetsAsFiles"), {[this] { exportDataSets(); }}},
        {QStringLiteral("type.matchFont"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || c->isEditingText()) return;
             if (MatchFontDialog* d = currentMatchFontDialog()) {
                 d->raise();
                 d->activateWindow();
                 return;
             }
             auto* d = new MatchFontDialog(this, c, [this](const QString& family, const QString& style) {
                 // La police choisie devient celle de l'outil Texte
                 tools_.textDefault.family = tools_.text.family = family.toStdString();
                 tools_.textDefault.style = tools_.text.style = style.toStdString();
                 syncTextOptions();
             });
             d->show();
         }}},
        {QStringLiteral("type.languageOptions.defaultFeatures"), {[] { QSettings().remove(QStringLiteral("type/languageFeatures")); }, false}},
        {QStringLiteral("type.languageOptions.eastAsianFeatures"), {[] { QSettings().setValue(QStringLiteral("type/languageFeatures"), 1); }, false}},
        {QStringLiteral("type.languageOptions.middleEasternFeatures"), {[] { QSettings().setValue(QStringLiteral("type/languageFeatures"), 2); }, false}},
        // Sur les calques de texte choisis, le texte en cours de saisie ou le prochain texte, comme le panneau Caractère (PhotoCraft
        // #32323)
        {QStringLiteral("type.languageOptions.standardVerticalRomanAlignment"), {[this] {
             tools_.text.openType ^= img::CharStyle::RotateRoman;
             applyTextOptions();
         }}},
        {QStringLiteral("type.languageOptions.ltrArabicDigits"), {[this] { chooseDigits(img::CharStyle::Digits::Western); }}},
        {QStringLiteral("type.languageOptions.hindiDigits"), {[this] { chooseDigits(img::CharStyle::Digits::ArabicIndic); }}},
        {QStringLiteral("type.languageOptions.farsiDigits"), {[this] { chooseDigits(img::CharStyle::Digits::Persian); }}},
        {QStringLiteral("type.fontPreviewSize.off"), {[this] { setFontPreviewSize(-1); }, false}}, // PhotoCraft #32324
        {QStringLiteral("type.fontPreviewSize.small"), {[this] { setFontPreviewSize(0); }, false}},
        {QStringLiteral("type.fontPreviewSize.medium"), {[this] { setFontPreviewSize(1); }, false}},
        {QStringLiteral("type.fontPreviewSize.large"), {[this] { setFontPreviewSize(2); }, false}},
        {QStringLiteral("type.fontPreviewSize.extraLarge"), {[this] { setFontPreviewSize(3); }, false}},
        {QStringLiteral("type.fontPreviewSize.huge"), {[this] { setFontPreviewSize(4); }, false}},
        // Texte › Coller le texte Lorem Ipsum : au curseur du texte en cours de saisie (texte de PhotoCraft)
        {QStringLiteral("type.pasteLoremIpsum"), {[this] {
             if (CanvasWidget* c = currentCanvas(); c && c->isEditingText()) c->pasteText(QString::fromUtf8(kLoremIpsum));
         }}},
        // Rechercher les calques : filtre Nom du panneau Calques ; Isoler les calques : filtre Sélectionné
        {QStringLiteral("select.findLayers"), {[this] {
             showPanel(QStringLiteral("layers"));
             layersPanel_->findLayers();
         }}},
        {QStringLiteral("select.isolateLayers"), {[this] {
             showPanel(QStringLiteral("layers"));
             layersPanel_->toggleIsolate();
             updateActions();
         }}},
        {QStringLiteral("layer.hideLayers"), {onSession(&Session::toggleSelectedLayersVisible)}},
        {QStringLiteral("layer.linkLayers"), {[this] {
             Session* s = idleSession();
             if (!s) return;
             const bool on = !s->selectedLayersLinked(); // l'étape dit l'état voulu, pas une bascule
             if (s->linkLayers(on)) recorder::instead({{.kind = recorder::Kind::LinkState, .v = {double(on)}}});
         }}},
        {QStringLiteral("layer.selectLinkedLayers"), {onSession(&Session::selectLinkedLayers)}},
        {QStringLiteral("layer.linkByProperty"), {[this] {
             Session* s = idleSession();
             if (!s || !s->canLinkByProperty()) return;
             PropertyLinkDialog dialog(*s, this);
             const int result = dialog.exec();
             const uint16_t parts = result == PropertyLinkDialog::Link ? dialog.parts() : uint16_t(0);
             bool done = false;
             if (result == PropertyLinkDialog::LeaveLink) done = s->leavePropertyLink();
             else if (result == PropertyLinkDialog::Link || result == PropertyLinkDialog::UnlinkAll) done = s->linkByProperty(parts);
             if (done) recorder::instead({{.kind = recorder::Kind::PropertyLink, .v = {result == PropertyLinkDialog::LeaveLink ? -1. : double(parts)}}});
         }}},
        {QStringLiteral("select.editInQuickMaskMode"), {[this] {
             CanvasWidget* c = currentCanvas();
             if (!c || c->isStroking()) return;
             Session* s = c->session();
             if (c->isTransforming()) { // Q attend la fin de la transformation (PhotoCraft #17799)
                 commands_[QStringLiteral("select.editInQuickMaskMode")]->setChecked(s->inQuickMask());
                 toolBox_->quickMaskButton()->setChecked(s->inQuickMask());
                 return;
             }
             // Un document Bitmap n'a pas de couches : on n'y entre pas, l'alerte le dit ; en sortir reste permis (PhotoCraft #25432)
             if (!s->inQuickMask() && s->doc().color.format.mode == img::ColorMode::Bitmap) {
                 QMessageBox box(QMessageBox::Warning, tr("Imagine"), tr("Le mode Masque demande des couches, et les documents Bitmap n'en ont pas."), QMessageBox::Ok, this);
                 box.setObjectName(QStringLiteral("quickMaskBitmap"));
                 box.exec();
                 commands_[QStringLiteral("select.editInQuickMaskMode")]->setChecked(false); // l'action cochable s'était cochée
                 toolBox_->quickMaskButton()->setChecked(false);
                 return;
             }
             s->toggleQuickMask(&tools_.quickMaskOptions);
         }}},
        {QStringLiteral("view.zoomIn"), {onCanvas([this](CanvasWidget* c) {
             c->gliding([c] { c->zoomStep(true); });
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.zoomOut"), {onCanvas([this](CanvasWidget* c) {
             c->gliding([c] { c->zoomStep(false); });
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.fitOnScreen"), {onCanvas([this](CanvasWidget* c) { fitOnScreen(c, false); })}},
        {QStringLiteral("view.actualPixels"), {onCanvas([this](CanvasWidget* c) {
             c->gliding([c] { c->zoomActual(); });
             if (tools_.zoomResizesWindows) fitWindowToZoom(c); // comme Zoom avant et Zoom arrière (PhotoCraft #18194)
         })}},
        // Taille réelle utilise les dimensions physiques de l'écran. Les coordonnées de Qt sont en
        // pixels logiques. PhotoCraft garde la partie entière des ppp de l'écran, sans toucher au document.
        {QStringLiteral("view.actualSize"), {onCanvas([this](CanvasWidget* c) {
             double ppi = prefs_.screenPpi();
             if (const auto* screen = c->screen()) {
                 const double mm = screen->physicalSize().width();
                 const double px = screen->geometry().width() * screen->devicePixelRatio();
                 if (mm > 0 && std::isfinite(mm) && px * 25.4 >= mm) ppi = px * 25.4 / mm;
             }
             c->zoomToShown(std::floor(ppi) / std::max(1.0, c->session()->doc().resolution), QRectF(c->viewRect()).center());
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.printSize"), {onCanvas([this](CanvasWidget* c) {
             c->zoomToShown(std::floor(prefs_.screenPpi()) / std::max(1.0, c->session()->doc().resolution), QRectF(c->viewRect()).center());
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
        {QStringLiteral("view.fitLayersOnScreen"), {onCanvas([](CanvasWidget* c) { c->fitLayersToWindow(); })}},
        {QStringLiteral("view.twoHundredPercent"), {onCanvas([this](CanvasWidget* c) {
             c->zoomToShown(2, c->viewRect().center());
             if (tools_.zoomResizesWindows) fitWindowToZoom(c);
         })}},
    };
    // Fichiers récents, préférences, raccourcis : sans document
    h.insert(QStringLiteral("file.openRecent.clear"), {[this] { storeRecent({}); }, false});
    // Ctrl+Tab et Ctrl+Maj+Tab : le document suivant ou précédent dans l'ordre d'ouverture, où que soient les onglets (PhotoCraft #27775)
    h.insert(QStringLiteral("window.nextDocument"), {[this] { cycleDocuments(1); }});
    h.insert(QStringLiteral("window.previousDocument"), {[this] { cycleDocuments(-1); }});
    h.insert(QStringLiteral("window.home"), {[this] { setHomeVisible(tabs_->count() == 0 || pages_->currentWidget() != home_); }, false});
    h.insert(QStringLiteral("edit.preferences.rawDefaults"), {[this] {
                 QList<Session*> open;
                 for (int i = 0; i < tabs_->count(); ++i)
                     if (CanvasWidget* c = canvasAt(i)) open << c->session();
                 rawio::preferences(this, rawio::openCameras(open));
             }, false});
    const QStringList pages = preferencePageIds();
    for (int k = 0; k < pages.size(); ++k) h.insert(pages[k], {[this, k] { openPreferences(k); }, false});
    h.insert(QStringLiteral("edit.keyboardShortcuts"), {[this] { editShortcuts(); }, false});
    h.insert(QStringLiteral("edit.menus"), {[this] { editShortcuts(1); }, false});
    // Texte › Convertir le texte de point et de paragraphe : une seule entrée, dont le libellé suit le calque actif (PhotoCraft #18338)
    h.insert(QStringLiteral("type.convertTextShape"), {[this] { convertText(TextConversion::Toggle); }, false});
    // Texte › Remplacer toutes les polices manquantes : par la police par défaut (règle de PhotoCraft)
    h.insert(QStringLiteral("type.replaceAllMissingFonts"), {[this] {
                 if (missingFonts(currentSession()).isEmpty()) return;
                 replaceFonts([fallback = defaultFontFamily().toStdString()](const img::CharStyle& c) { return missingTextFont(c).isEmpty() ? std::nullopt : std::optional(fallback); },
                              tr("Remplacer toutes les polices manquantes"));
             }});
    // Texte › Gérer les polices manquantes… (PhotoCraft #18322) : une ligne par face manquante (famille et style), qui
    // garde la face ou prend la police par défaut ou une police installée que le document utilise déjà ; la case
    // remplace tout par la police par défaut. Rien n'est retenu d'une ouverture à l'autre.
    h.insert(QStringLiteral("type.resolveMissingFonts"), {[this] {
                 Session* s = currentSession();
                 const std::vector<std::pair<std::string, std::string>> faces = missingFaces(s);
                 if (faces.empty()) return;
                 const QString fallback = defaultFontFamily();
                 QStringList used;
                 for (const img::Layer& l : s->doc().layers()) {
                     if (!l.text) continue;
                     for (const img::CharRun& r : l.text->charRuns())
                         if (const QString f = QString::fromStdString(r.style.family); !f.isEmpty() && QFontDatabase::hasFamily(f) && f != fallback && !used.contains(f)) used << f;
                 }
                 used.sort();
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("resolveFontsDialog"));
                 dlg.setWindowTitle(tr("Gérer les polices manquantes"));
                 auto* root = new QVBoxLayout(&dlg);
                 auto* about = new QLabel(tr("Certaines polices de ce document sont manquantes. Remplacez chacune par la police par défaut ou par une "
                                             "police que le document utilise déjà, ou remplacez-les toutes par la police par défaut. Les "
                                             "changements s'appliquent à tout le document."));
                 about->setWordWrap(true);
                 root->addWidget(about);
                 auto* form = new QFormLayout;
                 std::vector<QComboBox*> boxes;
                 for (size_t r = 0; r < faces.size(); ++r) {
                     auto* box = new QComboBox;
                     box->setObjectName(QStringLiteral("resolveFont%1").arg(r));
                     box->addItem(tr("Ne pas remplacer"));
                     box->addItem(fallback, fallback);
                     for (const QString& f : used) box->addItem(f, f);
                     box->insertSeparator(2);
                     const QString family = QString::fromStdString(faces[r].first), style = QString::fromStdString(faces[r].second);
                     const bool regular = style.isEmpty() || style.compare(QLatin1String("Regular"), Qt::CaseInsensitive) == 0;
                     form->addRow(regular ? family : family + QLatin1Char(' ') + style, box);
                     boxes.push_back(box);
                 }
                 root->addLayout(form);
                 auto* all = new QCheckBox(tr("Remplacer toutes les polices manquantes par la police par défaut"));
                 all->setObjectName(QStringLiteral("resolveFontsAll"));
                 connect(all, &QCheckBox::toggled, &dlg, [&boxes](bool on) {
                     for (QComboBox* box : boxes) box->setEnabled(!on);
                 });
                 root->addWidget(all);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 root->addWidget(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 if (all->isChecked()) {
                     commands_[QStringLiteral("type.replaceAllMissingFonts")]->trigger();
                     return;
                 }
                 std::map<std::pair<std::string, std::string>, std::string> chosen;
                 for (size_t r = 0; r < faces.size(); ++r)
                     if (const QString to = boxes[r]->currentData().toString(); !to.isEmpty()) chosen[faces[r]] = to.toStdString();
                 if (chosen.empty()) return;
                 replaceFonts(
                     [&chosen](const img::CharStyle& c) -> std::optional<std::string> {
                         const auto it = chosen.find({c.family, c.style});
                         return it == chosen.end() ? std::nullopt : std::optional(it->second);
                     },
                     tr("Remplacer les polices"));
             }});
    // Texte › Enregistrer / Charger les styles de texte par défaut (PhotoCraft #27923) : les styles nommés du document, gardés
    // d'un lancement à l'autre, puis ajoutés à un autre. Aucun calque ne change, il n'y a pas d'étape d'historique et une
    // saisie en cours continue. Le texte à venir et les nouveaux documents n'en dépendent pas
    h.insert(QStringLiteral("type.saveDefaultTypeStyles"), {[this] {
                 const Session* s = idleSession();
                 if (!s) return;
                 defaultTypeStyles_ = s->doc().textStyles;
                 defaultTypeStyles_.basic = {}; // ce style n'a pas de nom à ajouter
                 const std::vector<uint8_t> kept = img::encodeTextStyles(defaultTypeStyles_); // et au prochain lancement (PhotoCraft #28284)
                 QSettings().setValue(QStringLiteral("type/defaultStyles"), QByteArray(reinterpret_cast<const char*>(kept.data()), static_cast<qsizetype>(kept.size())));
             }});
    h.insert(QStringLiteral("type.loadDefaultTypeStyles"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 if (const QByteArray kept = QSettings().value(QStringLiteral("type/defaultStyles")).toByteArray(); !kept.isEmpty())
                     if (auto styles = img::decodeTextStyles(reinterpret_cast<const uint8_t*>(kept.constData()), static_cast<size_t>(kept.size()))) defaultTypeStyles_ = std::move(*styles);
                 const int saved = static_cast<int>(defaultTypeStyles_.character.size() + defaultTypeStyles_.paragraph.size());
                 QString text;
                 if (saved == 0) {
                     text = tr("Aucun style de texte chargé : aucun style de texte par défaut n'est enregistré.");
                 } else if (std::ranges::none_of(s->doc().layers(), [](const img::Layer& l) { return l.text != nullptr; })) {
                     text = tr("Aucun style de texte chargé : le document n'a pas de calque de texte.");
                 } else {
                     // Des noms que le document a déjà : une question pour les paragraphes, puis une pour les caractères (PhotoCraft
                     // #28285). Une action qui joue garde ceux du document, sans rien demander
                     using D = TextStylesPanel::Duplicates;
                     const QPointer<Session> kept = s;
                     img::TextStyles fresh;
                     std::array<std::vector<img::TextStyle>, 2> replaced;
                     int left = 0, cancelled = 0;
                     for (const bool paragraph : {true, false}) {
                         std::vector<img::TextStyle> known, others;
                         for (const img::TextStyle& style : paragraph ? defaultTypeStyles_.paragraph : defaultTypeStyles_.character)
                             if (!paragraph || (!style.name.empty() && style.name != "Basic Paragraph")) (img::findTextStyle(s->doc().textStyles, paragraph, style.name) ? known : others).push_back(style);
                         D choice = D::Skip;
                         if (!known.empty() && !actionsPanel_->playing()) {
                             const int n = static_cast<int>(known.size());
                             choice = TextStylesPanel::askDuplicates(this, tr("Charger les styles de texte par défaut"),
                                                                     paragraph ? tr("%n style(s) de paragraphe enregistré(s) existe(nt) déjà sous ce nom dans le document.", nullptr, n)
                                                                               : tr("%n style(s) de caractère enregistré(s) existe(nt) déjà sous ce nom dans le document.", nullptr, n),
                                                                     static_cast<int>(others.size()),
                                                                     tr("Remplacer donne aux styles du document les réglages enregistrés. Ignorer les laisse comme ils sont. Annuler ne charge aucun de ces styles."));
                             if (!kept) return; // le document s'est fermé pendant la question
                         }
                         if (choice == D::Cancel) {
                             ++cancelled;
                             continue;
                         }
                         (paragraph ? fresh.paragraph : fresh.character) = std::move(others);
                         if (choice == D::Replace) replaced[paragraph ? 0 : 1] = std::move(known);
                         else left += static_cast<int>(known.size());
                     }
                     const img::TextStyles added = s->loadTextStyles(fresh);
                     if (!replaced[0].empty()) TextStylesPanel::replaceStyles(*s, true, replaced[0], tr("Modifier le style de paragraphe nommé"));
                     if (!replaced[1].empty()) TextStylesPanel::replaceStyles(*s, false, replaced[1], tr("Modifier le style de caractère nommé"));
                     const int n = static_cast<int>(added.character.size() + added.paragraph.size() + replaced[0].size() + replaced[1].size());
                     if (n == 0) {
                         if (cancelled) return;
                         text = tr("Aucun style de texte chargé : le document a déjà des styles de ces noms.");
                     } else {
                         text = tr("%n style(s) de texte chargé(s).", nullptr, n);
                         if (left > 0) text += QLatin1Char(' ') + tr("%n resté(s) comme dans le document.", nullptr, left);
                     }
                 }
                 statusBar()->showMessage(text, 8000);
             }});
    // Texte › Déformer le texte… : sur le calque de texte actif, avec aperçu en direct
    h.insert(QStringLiteral("type.warpText"), {[this] {
                 Session* s = idleSession();
                 const int i = s ? s->doc().active() : -1;
                 if (i < 0 || !s->doc().layer(i).text) return;
                 img::TextContent t = *s->doc().layer(i).text;
                 // Tous les calques de texte choisis prennent la déformation ; un seul à la position verrouillée la refuse
                 // (PhotoCraft #32434)
                 std::vector<std::pair<int, img::TextContent>> texts;
                 for (const int k : textCommandLayers()) texts.emplace_back(k, *s->doc().layer(k).text);
                 if (std::ranges::none_of(texts, [i](const auto& l) { return l.first == i; })) texts.assign(1, {i, t});
                 if (std::ranges::any_of(texts, [s](const auto& l) { return (s->doc().layer(l.first).locks & img::LockPosition) != 0; })) {
                     updateActions(); // le clic a changé la coche
                     QMessageBox::warning(this, QStringLiteral("Imagine"),
                                          texts.size() == 1 ? tr("Impossible de déformer le texte, car le calque est verrouillé.")
                                                            : tr("Impossible de déformer le texte, car l'un des calques est verrouillé."));
                     return;
                 }
                 const auto put = [s, &texts](const img::TextContent& p) {
                     bool changed = false;
                     for (const auto& [k, was] : texts) {
                         img::TextContent n = was;
                         if (p.cylindrical()) { // la boîte garde les cylindres, elle n'en fait pas (PhotoCraft #28577)
                             s->setLayerText(k, n);
                             continue;
                         }
                         n.cylinder.reset();
                         n.warpStyle = p.warpStyle;
                         n.warpVertical = p.warpVertical;
                         n.warpBend = p.warpBend;
                         n.warpHDistort = p.warpHDistort;
                         n.warpVDistort = p.warpVDistort;
                         changed = changed || n != was;
                         s->setLayerText(k, n);
                     }
                     return changed;
                 };
                 // Comme Photoshop : pas de déformation d'un texte en faux gras
                 if (std::ranges::any_of(texts, [](const auto& l) { return l.second.has(img::TextContent::FauxBold); })) {
                     QMessageBox::warning(this, QStringLiteral("Imagine"),
                                          tr("Impossible de terminer votre requête, car le calque de texte utilise un style Faux gras."));
                     return;
                 }
                 if (!askWarpText(this, t, put)) {
                     s->cancelText(); // retour au texte d'avant l'aperçu
                     updateActions(); // le clic a changé la coche
                     return;
                 }
                 if (put(t)) s->commitText(tr("Déformer le texte"));
                 else s->cancelText();
                 updateActions();
             }});
    // Affichage › Format des pixels : la largeur des pixels du document actif ; Correction : étirés à l'écran
    for (const auto& [id, ratio] : kPixelAspects)
        h.insert(QLatin1String(id), {[this, r = ratio, id = QString::fromLatin1(id)] {
                     if (CanvasWidget* c = currentCanvas()) c->session()->setPixelAspect(r, AspectList::load().renamed.value(id).toString(), tr("Format des pixels"));
                     updateActions();
                 }});
    h.insert(QStringLiteral("view.pixelAspectRatio.custom"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("pixelAspectDialog"));
                 dlg.setWindowTitle(tr("Enregistrer le format des pixels"));
                 auto* form = new QFormLayout(&dlg);
                 // Chaque ouverture repart de « Sans titre » et de 1, le nom choisi pour être remplacé (PhotoCraft #27905)
                 auto* name = new QLineEdit(tr("Sans titre"));
                 name->setObjectName(QStringLiteral("pixelAspectName"));
                 name->setMaxLength(1024);
                 name->selectAll();
                 // Rien ne retient OK : une décimale de trop s'arrondit, hors de la plage la limite la plus proche, un champ
                 // vide la plus petite (PhotoCraft #27906)
                 QDoubleSpinBox* factor = AdjustDialog::numberField();
                 factor->setProperty("roundsTyped", true);
                 factor->setCorrectionMode(QAbstractSpinBox::CorrectToNearestValue);
                 factor->setObjectName(QStringLiteral("pixelAspectFactor"));
                 factor->setRange(0.1, 10);
                 factor->setDecimals(3);
                 factor->setSingleStep(0.1);
                 factor->setValue(1);
                 form->addRow(tr("Nom :"), name);
                 form->addRow(tr("Facteur :"), factor);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 // Un nom vide convient, un nom fait d'espaces non
                 connect(name, &QLineEdit::textChanged, buttons, [ok = buttons->button(QDialogButtonBox::Ok)](const QString& t) { ok->setEnabled(t.isEmpty() || !t.trimmed().isEmpty()); });
                 form->addRow(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString n = name->text().trimmed();
                 c->session()->setPixelAspect(factor->value(), n, tr("Format des pixels"));
                 AspectList aspects = AspectList::load(); // rejoint le sous-menu (PhotoCraft)
                 aspects.keep(n, factor->value());
                 aspects.store();
                 fillPixelAspectMenu();
                 updateActions();
             }});
    // Supprimer le format des pixels… (PhotoCraft) : un préréglage ou un format enregistré quitte le sous-menu, Pixels
    // carrés jamais ; les documents ne changent pas. Rien n'est retenu d'une ouverture à l'autre.
    h.insert(QStringLiteral("view.pixelAspectRatio.delete"), {[this] {
                 AspectList aspects = AspectList::load();
                 QDialog dlg(this);
                 dlg.setObjectName(QStringLiteral("deletePixelAspectDialog"));
                 dlg.setWindowTitle(tr("Supprimer le format des pixels"));
                 auto* root = new QHBoxLayout(&dlg);
                 auto* field = new QVBoxLayout;
                 field->addWidget(new QLabel(tr("Paramètre prédéfini :")));
                 root->addLayout(field, 1);
                 auto* preset = new QComboBox;
                 preset->setObjectName(QStringLiteral("pixelAspectPreset"));
                 for (const auto& [id, ratio] : kPixelAspects)
                     if (aspects.shows(id))
                         preset->addItem(QLatin1String(id) == QLatin1String(kSquareAspect)       ? tr("Pixels carrés")
                                         : aspects.renamed.contains(QLatin1String(id)) ? AspectList::label(aspects.renamed.value(QLatin1String(id)).toString(), ratio)
                                                                                       : commands_[QLatin1String(id)]->text().remove(QLatin1Char('&')),
                                         QLatin1String(id));
                 for (qsizetype i = 0; i < aspects.saved.size(); ++i)
                     preset->addItem(AspectList::label(aspects.saved[i].first, aspects.saved[i].second), QStringLiteral("saved.") + QString::number(i));
                 if (auto* model = qobject_cast<QStandardItemModel*>(preset->model())) model->item(0)->setEnabled(false); // Pixels carrés
                 if (preset->count() < 2) return;
                 preset->setCurrentIndex(1);
                 field->addWidget(preset);
                 field->addStretch();
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
                 buttons->button(QDialogButtonBox::Ok)->setText(tr("Supprimer"));
                 buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 root->addWidget(buttons);
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString key = preset->currentData().toString();
                 if (key.startsWith(QLatin1String("saved."))) {
                     aspects.saved.removeAt(key.mid(6).toLongLong());
                 } else if (key != QLatin1String(kSquareAspect)) {
                     aspects.deleted << key;
                     aspects.renamed.remove(key);
                 }
                 aspects.store();
                 fillPixelAspectMenu();
                 updateActions();
             }});
    // Réinitialiser les formats des pixels… (PhotoCraft) : OK remet la liste d'usine seule ; Ajouter la remet et garde
    // les formats enregistrés que la liste d'usine ne donne pas déjà ; ni le format affiché ni les documents ne changent
    h.insert(QStringLiteral("view.pixelAspectRatio.reset"), {[this] {
                 QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), tr("Remplacer les formats des pixels actuels par les valeurs par défaut ?"), QMessageBox::NoButton, this);
                 box.setObjectName(QStringLiteral("resetPixelAspectBox"));
                 QPushButton* ok = box.addButton(tr("OK"), QMessageBox::AcceptRole);
                 box.addButton(tr("Annuler"), QMessageBox::RejectRole);
                 QPushButton* append = box.addButton(tr("Ajouter"), QMessageBox::ActionRole);
                 box.setDefaultButton(ok);
                 box.exec();
                 if (box.clickedButton() != ok && box.clickedButton() != append) return;
                 AspectList aspects = AspectList::load();
                 aspects.deleted.clear();
                 aspects.renamed.clear();
                 if (box.clickedButton() == ok) aspects.saved.clear();
                 else
                     aspects.saved.removeIf([](const auto& e) {
                         return std::any_of(std::begin(kPixelAspects), std::end(kPixelAspects), [&e](const auto& f) { return sameAspect(f.second, e.second); });
                     });
                 aspects.store();
                 fillPixelAspectMenu();
                 updateActions();
             }, false});
    // Format d'épreuve : choisir une épreuve allume aussi Couleurs d'épreuve (règle de PhotoCraft)
    static const std::pair<const char*, img::ProofKind> proofs[] = {
        {"view.proofSetup.workingCmyk", img::ProofKind::WorkingCmyk},
        {"view.proofSetup.workingCyanPlate", img::ProofKind::CyanPlate},
        {"view.proofSetup.workingMagentaPlate", img::ProofKind::MagentaPlate},
        {"view.proofSetup.workingYellowPlate", img::ProofKind::YellowPlate},
        {"view.proofSetup.workingBlackPlate", img::ProofKind::BlackPlate},
        {"view.proofSetup.workingCmyPlate", img::ProofKind::CmyPlate},
        {"view.proofSetup.legacyMacintoshRgb", img::ProofKind::LegacyMacRgb},
        {"view.proofSetup.internetStandardRgb", img::ProofKind::InternetSrgb},
        {"view.proofSetup.monitorRgb", img::ProofKind::MonitorRgb},
        {"view.proofSetup.colorBlindnessProtanopia", img::ProofKind::Protanopia},
        {"view.proofSetup.colorBlindnessDeuteranopia", img::ProofKind::Deuteranopia},
    };
    for (const auto& [id, kind] : proofs)
        h.insert(QLatin1String(id), {[this, kind] {
                     if (CanvasWidget* c = currentCanvas()) c->setProof(kind, true);
                     updateActions();
                 }});
    h.insert(QStringLiteral("view.proofColors"), {[this] {
                 if (CanvasWidget* c = currentCanvas()) c->setProof(c->proofKind(), !c->proofColors());
                 updateActions();
             }});
    h.insert(QStringLiteral("window.arrange.newWindowForDocument"), {[this] {
                 CanvasWidget* c = currentCanvas();
                 if (!c) return;
                 // Un onglet juste après la première, dans le même cadre ou la même fenêtre flottante, à 100 % (PhotoCraft
                 // #28420)
                 CanvasWidget* view = addCanvas(c->session(), c);
                 view->openAtActualSize();
                 view->setViewColor(c->viewColor());
                 updateActions();
             }});
    h.insert(QStringLiteral("view.pixelArtPreview"), {[this] {
                 pixelArtPreview_ = !pixelArtPreview_;
                 for (CanvasWidget* c : findChildren<CanvasWidget*>()) c->setPixelArtPreview(pixelArtPreview_);
                 updateActions();
             }});
    h.insert(QStringLiteral("view.showActiveLayerOnly"), {[this] {
                 if (CanvasWidget* c = currentCanvas()) c->session()->setActiveLayerOnly(!c->session()->activeLayerOnly());
                 updateActions();
             }});
    h.insert(QStringLiteral("view.patternPreview"), {[this] {
                 if (!patternPreview_ && patternPreviewRefused()) return;
                 patternPreview_ = !patternPreview_;
                 if (patternPreview_) notePatternPreview();
                 for (CanvasWidget* c : findChildren<CanvasWidget*>())
                     if (c->session() == currentSession()) c->setPatternPreview(patternPreview_); // ses autres fenêtres aussi
                 updateActions();
             }});
    h.insert(QStringLiteral("view.compareWithOriginal"), {[this] {
                 if (comparing()) endCompare();
                 else startCompare();
             }});
    h.insert(QStringLiteral("view.flipHorizontal"), {[this] {
                 if (CanvasWidget* c = currentCanvas()) c->setViewFlipped(!c->viewFlipped());
                 updateActions();
             }});
    // Un pas de 15° depuis l'angle courant, vers le côté vu à l'écran même en symétrie ; la fenêtre active seule (PhotoCraft #4911)
    const auto turnView = [this](int by) {
        if (CanvasWidget* c = currentCanvas()) c->setViewAngle(c->viewAngle() + (c->viewFlipped() ? -by : by));
    };
    h.insert(QStringLiteral("view.rotateLeft"), {[turnView] { turnView(-15); }});
    h.insert(QStringLiteral("view.rotateRight"), {[turnView] { turnView(15); }});
    h.insert(QStringLiteral("view.resetView"), {[this] {
                 if (CanvasWidget* c = currentCanvas()) c->setViewAngle(0);
             }});
    h.insert(QStringLiteral("view.pixelAspectRatioCorrection"), {[this] {
                 aspectCorrection_ = !aspectCorrection_;
                 for (int i = 0; i < area_->count(); ++i)
                     if (CanvasWidget* c = canvasAt(i)) {
                         c->setPixelAspect(c->pixelAspect(), aspectCorrection_);
                         updateTabTitle(c);
                     }
                 if (CanvasWidget* c = currentCanvas()) layersPanel_->setPixelStretch(c->viewStretch());
                 updateActions();
                 // Remise à la main : l'étirement n'est qu'un aperçu. Rien pour des pixels carrés ni pour un script (PhotoCraft #27928)
                 const CanvasWidget* c = currentCanvas();
                 const QString skipKey = QStringLiteral("dialogs/pixelCorrectionSkip");
                 if (!aspectCorrection_ || !c || c->pixelAspect() == 1 || actionsPanel_->playing() || QSettings().value(skipKey).toBool()) return;
                 QMessageBox box(QMessageBox::Information, tr("Imagine"),
                                 tr("La correction du format des pixels étire l'affichage, en aperçu seulement. Désactivez-la pour voir l'image dans sa meilleure qualité."),
                                 QMessageBox::Ok, this);
                 box.setObjectName(QStringLiteral("pixelCorrectionNote"));
                 auto* skip = new QCheckBox(tr("Ne plus afficher"));
                 box.setCheckBox(skip);
                 box.exec();
                 if (skip->isChecked()) QSettings().setValue(skipKey, true);
             }});
    // Texte › OpenType : bascules, Chiffres (un choix parmi neuf), Jeux stylistiques
    for (const auto& [id, bit] : kOpenTypeToggles)
        h.insert(QLatin1String(id), {[this, bit] {
                     bool on = !(tools_.text.openType & bit);
                     // Sur des calques entiers, un seul sans la fonction à son premier caractère l'active partout (PhotoCraft #32340)
                     if (const CanvasWidget* c = currentCanvas(); c && !c->isEditingText()) {
                         if (const auto targets = openTypeTargets(); !targets.empty()) {
                             on = std::ranges::any_of(targets, [bit](const auto& one) { return !(std::get<0>(one)->openType & bit); });
                             tools_.textShown.openType = on ? tools_.textShown.openType & ~bit : tools_.textShown.openType | bit; // toujours un changement
                         }
                     }
                     toggleTextFeature(bit, 0, on);
                 }});
    // Kana et Italiques romains : dans le texte japonais seulement ; le sens suit sa première plage visée (PhotoCraft)
    for (const auto& [id, bit, tag] : kJapaneseToggles)
        h.insert(QLatin1String(id), {[this, bit, tag] {
                     if (!japaneseFeatureOffered(tag)) return;
                     const bool on = !japaneseFeature(bit).value_or(false);
                     tools_.textShown.openType = on ? tools_.textShown.openType & ~bit : tools_.textShown.openType | bit; // toujours un changement
                     toggleTextFeature(bit, 0, on);
                 }});
    // Formes japonaises : une au plus ; choisir celle en place revient à la forme par défaut
    for (const auto& [id, bit, tag] : kJapaneseForms)
        h.insert(QLatin1String(id), {[this, bit] {
                     const uint32_t form = (tools_.text.openType & OT::JapaneseForms) == bit ? 0 : bit;
                     tools_.textShown.openType = (tools_.textShown.openType & ~OT::JapaneseForms) | (~form & OT::JapaneseForms);
                     img::CharPatch set;
                     set.openType = OT::JapaneseForms, set.value.openType = form;
                     changeTextFeatures([form](img::TextContent& t) { t.openType = (t.openType & ~OT::JapaneseForms) | form; }, set);
                 }});
    for (int i = 0; i < 9; ++i)
        h.insert(QLatin1String(kNumeralIds[i]), {[this, bits = kNumeralBits[i]] {
                     changeTextFeatures([bits](img::TextContent& t) { t.openType = (t.openType & ~kNumeralMask) | bits; });
                 }});
    for (int n = 0; n < 20; ++n)
        h.insert(QStringLiteral("type.openType.stylisticSets.set%1").arg(n + 1), {[this, bit = 1u << n] {
                     const bool on = !(tools_.text.stylisticSets & bit);
                     toggleTextFeature(0, bit, on);
                 }});
    // Fichier › Ouvrir sous… : le fichier lu dans le format choisi, quelle que soit son extension
    h.insert(QStringLiteral("file.openAs"), {[this] {
                 QStringList filters{tr("Imagine (*)")};
                 QStringList formats{QLatin1String(kNativeSuffix)};
                 if (img::pdfImportAvailable()) {
                     filters << QStringLiteral("PDF (*)") << QStringLiteral("EPS (*)") << QStringLiteral("Adobe Illustrator (*)");
                     formats << QStringLiteral("pdf") << QStringLiteral("eps") << QStringLiteral("ai");
                 }
                 filters << QStringLiteral("Photoshop (*)") << tr("Format de document volumineux (*)");
                 formats << QStringLiteral("psd") << QStringLiteral("psb");
                 filters << QStringLiteral("OpenRaster (*)") << QStringLiteral("Krita (*)") << QStringLiteral("GIMP (*)") << QStringLiteral("Paint.NET (*)");
                 formats << QStringLiteral("ora") << QStringLiteral("kra") << QStringLiteral("xcf") << QStringLiteral("pdn");
                 filters << QStringLiteral("Affinity (*)");
                 formats << QStringLiteral("af");
                 filters << QStringLiteral("Photoshop Raw (*)");
                 formats << QLatin1String(rawbytes::kFormat);
                 for (const QString& f : imageio::readableSuffixes()) {
                     if (f == QLatin1String("pdf") || f == QLatin1String("eps") || psdfiles::isSuffix(f)) continue;
                     filters << QStringLiteral("%1 (*)").arg(f.toUpper());
                     formats << f;
                 }
                 QFileDialog dlg(this, tr("Ouvrir sous"), lastFolder());
                 dlg.setFileMode(QFileDialog::ExistingFile);
                 dlg.setNameFilters(filters);
                 dlg.setObjectName(QStringLiteral("openAsDialog"));
                 if (dlg.exec() != QDialog::Accepted || dlg.selectedFiles().isEmpty()) return actionsPanel_->dropCommand();
                 const qsizetype k = filters.indexOf(dlg.selectedNameFilter());
                 const QString path = dlg.selectedFiles().first();
                 QString format = formats.value(k < 0 ? 0 : k);
                 if (format == QLatin1String(rawbytes::kFormat)) { // rien dans le fichier ne dit sa taille
                     const auto layout = rawbytes::ask(this, path);
                     if (!layout) return actionsPanel_->dropCommand();
                     format = layout->text();
                 }
                 recordOpen(openFile(path, format) ? QStringList{path} : QStringList(), format);
             },
                                             false});
    // Fichier › Automatisation › Adapter l'image… : l'image ramenée dans une boîte, proportions gardées
    h.insert(QStringLiteral("file.automate.fitImage"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Adapter l'image"));
                 auto* form = new QFormLayout(&dlg);
                 auto* box = new QGroupBox(tr("Contrainte dans"));
                 auto* bl = new QFormLayout(box);
                 const QSettings st;
                 const auto field = [&](const char* name, int value) {
                     auto* spin = new QSpinBox;
                     spin->setObjectName(QLatin1String(name));
                     spin->setRange(0, kMaxSide); // 0 : ce côté ne contraint pas (PhotoCraft #6766)
                     spin->setSuffix(tr(" pixels"));
                     spin->setValue(value);
                     return spin;
                 };
                 auto* width = field("fitWidth", st.value(QStringLiteral("fitImage/width"), s->doc().width()).toInt());
                 auto* height = field("fitHeight", st.value(QStringLiteral("fitImage/height"), s->doc().height()).toInt());
                 bl->addRow(tr("Largeur :"), width);
                 bl->addRow(tr("Hauteur :"), height);
                 form->addRow(box);
                 auto* noEnlarge = new QCheckBox(tr("Ne pas agrandir"));
                 noEnlarge->setObjectName(QStringLiteral("fitNoEnlarge"));
                 noEnlarge->setChecked(st.value(QStringLiteral("fitImage/noEnlarge"), false).toBool());
                 form->addRow(noEnlarge);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 if (dlg.exec() != QDialog::Accepted) return;
                 QSettings out;
                 out.setValue(QStringLiteral("fitImage/width"), width->value());
                 out.setValue(QStringLiteral("fitImage/height"), height->value());
                 out.setValue(QStringLiteral("fitImage/noEnlarge"), noEnlarge->isChecked());
                 const auto [fw, fh] = img::fitSize(s->doc().width(), s->doc().height(), width->value(), height->value(), !noEnlarge->isChecked());
                 if (fw != s->doc().width() || fh != s->doc().height()) s->resizeImage(fw, fh, img::Resample::Bicubic);
             }});
    h.insert(QStringLiteral("file.automate.photomerge"), {[this] {
                 if (!idleSession() && currentCanvas()) return;
                 const auto choice = askPhotomerge(this, tabs_->count());
                 if (!choice) return;
                 QString error, warning;
                 QApplication::setOverrideCursor(Qt::WaitCursor);
                 const bool ok = photomerge(*choice, error, &warning);
                 QApplication::restoreOverrideCursor();
                 if (!ok || !warning.isEmpty()) QMessageBox::warning(this, tr("Photomerge"), ok ? warning : error);
             },
                                                         false});
    h.insert(QStringLiteral("file.automate.mergeToHdrPro"), {[this] { mergeToHdrPro(); }, false});
    h.insert(QStringLiteral("file.automate.contactSheetII"), {[this] {
                 ContactSheetDialog dlg(ContactSheetSettings::load(), tabs_->count() > 0, this);
                 if (dlg.exec() != QDialog::Accepted) return;
                 dlg.settings().save();
                 QApplication::setOverrideCursor(Qt::WaitCursor);
                 const int pages = contactSheet(dlg.settings());
                 QApplication::restoreOverrideCursor();
                 if (pages == 0) QMessageBox::information(this, tr("Planche contact II"), tr("Aucune image à placer."));
             },
                                                              false});
    h.insert(QStringLiteral("file.export.pathsToIllustrator"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 // La boîte « Exporter les tracés vers un fichier » de Photoshop, puis l'emplacement du fichier
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Exporter les tracés vers un fichier"));
                 auto* form = new QFormLayout(&dlg);
                 auto* which = new QComboBox;
                 which->setObjectName(QStringLiteral("illustratorPath"));
                 // Un filet sous Limites du document et sous Tous les tracés (PhotoCraft #13776) : la donnée porte le rang du choix
                 const QStringList choices = illustratorPathChoices();
                 for (int i = 0; i < choices.size(); ++i) {
                     if (i == 1 || i == 2) which->insertSeparator(which->count());
                     which->addItem(choices[i], i);
                 }
                 which->setCurrentIndex(which->findData(std::min(illustratorPathChoice(), int(choices.size()) - 1)));
                 form->addRow(tr("Tracé :"), which);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString dir = lastFolder();
                 const QString file = QFileDialog::getSaveFileName(this, tr("Exporter les tracés vers un fichier"),
                                                                   QDir(dir).filePath(QFileInfo(s->title()).completeBaseName() + QStringLiteral(".ai")),
                                                                   tr("Adobe Illustrator (*.ai)"));
                 if (file.isEmpty()) return;
                 if (!exportPathsToIllustrator(which->currentData().toInt(), file))
                     QMessageBox::warning(this, tr("Imagine"), tr("Impossible d'enregistrer « %1 ».").arg(QFileInfo(file).fileName()));
             }});
    h.insert(QStringLiteral("file.export.colorLookupTables"), {[this] { exportColorLookupDialog(); }});
    h.insert(QStringLiteral("edit.toolbar"), {[this] {
                 ToolbarDialog dlg(toolBox_->toolbarLayout(), this);
                 for (const QString& id : std::as_const(done_))
                     if (const QString k = commands_.value(id) ? commands_.value(id)->shortcut().toString(QKeySequence::PortableText) : QString(); k.size() == 1)
                         dlg.taken.insert(k[0].toLatin1(), labels_.value(id));
                 // La barre montre ou cache ses boutons pendant que la boîte est ouverte ; sans Terminé, elle revient (PhotoCraft #28257)
                 const ToolbarLayout::Shown before = toolBox_->toolbarLayout().shown;
                 connect(&dlg, &ToolbarDialog::shownChanged, toolBox_, &ToolBox::setShown);
                 if (dlg.exec() != QDialog::Accepted) return toolBox_->setShown(before);
                 setToolKeys(dlg.letters());
                 setToolbarLayout(dlg.toolbarLayout());
             },
                                              false});
    h.insert(QStringLiteral("file.scripts.statistics"), {[this] { loadFilesIntoStackDialog(true); }, false});
    // Fenêtre › Disposition › Faire correspondre
    h.insert(QStringLiteral("window.arrange.matchZoom"), {[this] { matchViews(true, false, false); }});
    h.insert(QStringLiteral("window.arrange.matchLocation"), {[this] { matchViews(false, true, false); }});
    h.insert(QStringLiteral("window.arrange.matchRotation"), {[this] { matchViews(false, false, true); }});
    h.insert(QStringLiteral("window.arrange.matchAll"), {[this] { matchViews(true, true, true); }});
    // Fenêtre › Disposition : mosaïques, onglets, fenêtres flottantes
    for (const auto& [id, layout] : arrangeLayouts())
        h.insert(QLatin1String(id), {[this, layout] {
                                             area_->arrange(layout); // chaque vue garde son centre et son zoom (PhotoCraft #16885)
                                             updateActions();
                                         }});
    h.insert(QStringLiteral("window.arrange.floatInWindow"), {[this] {
                 area_->floatDocument(currentCanvas());
                 updateActions();
             }});
    h.insert(QStringLiteral("window.arrange.floatAllInWindows"), {[this] {
                 area_->floatAll();
                 updateActions();
             }});
    h.insert(QStringLiteral("window.arrange.cascade"), {[this] {
                 area_->cascade();
                 updateActions();
             }});
    // Espaces de travail
    h.insert(QStringLiteral("workspace.reset"), {[this] { resetWorkspace(); }, false});
    h.insert(QStringLiteral("workspace.new"), {[this] {
                 // La boîte « Nouvel espace de travail » de Photoshop
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Nouvel espace de travail"));
                 auto* form = new QFormLayout(&dlg);
                 int number = 1; // le premier nom libre (PhotoCraft #29128)
                 while (customWorkspaces().contains(tr("Espace de travail %1").arg(number), Qt::CaseInsensitive)) ++number;
                 auto* name = new QLineEdit(tr("Espace de travail %1").arg(number));
                 name->setObjectName(QStringLiteral("workspaceName"));
                 name->selectAll();
                 form->addRow(tr("Nom :"), name);
                 auto* capture = new QGroupBox(tr("Capturer"));
                 auto* cl = new QVBoxLayout(capture);
                 auto* note = new QLabel(tr("Les positions des panneaux seront enregistrées dans cet espace de travail.\n"
                                            "Les raccourcis clavier, les menus et la barre d'outils sont facultatifs."));
                 note->setWordWrap(true);
                 cl->addWidget(note);
                 const auto option = [&](const QString& label, const char* id) {
                     auto* box = new QCheckBox(label);
                     box->setObjectName(QLatin1String(id));
                     cl->addWidget(box);
                     return box;
                 };
                 auto* shortcuts = option(tr("Raccourcis clavier"), "workspaceShortcuts");
                 auto* menus = option(tr("Menus"), "workspaceMenus");
                 auto* toolbar = option(tr("Barre d'outils"), "workspaceToolbar");
                 form->addRow(capture);
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Ok)->setText(tr("Enregistrer"));
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 connect(name, &QLineEdit::textChanged, buttons, [this, buttons](const QString& t) {
                     // Le nom d'un espace prédéfini, même supprimé, reste pris (PhotoCraft #26020)
                     const QString wanted = t.trimmed();
                     const bool taken = std::ranges::any_of(kBuiltinWorkspaces, [&](const QString& id) {
                         return !wanted.compare(id, Qt::CaseInsensitive) || !wanted.compare(workspaceTitle(id), Qt::CaseInsensitive);
                     });
                     buttons->button(QDialogButtonBox::Ok)->setEnabled(!wanted.isEmpty() && !taken);
                 });
                 if (dlg.exec() != QDialog::Accepted) return;
                 const QString n = name->text().trimmed();
                 if (customWorkspaces().contains(n) &&
                     QMessageBox::question(this, tr("Imagine"), tr("Un espace de travail nommé « %1 » existe déjà. Voulez-vous le remplacer ?").arg(n)) != QMessageBox::Yes)
                     return;
                 newWorkspace(n, {shortcuts->isChecked(), menus->isChecked(), toolbar->isChecked()});
             },
                                                  false});
    h.insert(QStringLiteral("workspace.delete"), {[this] {
                 // Ceux de l'utilisateur, puis les prédéfinis (PhotoCraft #26020), sans l'espace actif
                 std::vector<std::pair<QString, QString>> spaces, builtin; // titre, et nom ou identifiant
                 for (const QString& name : customWorkspaces())
                     if (workspace_ != QStringLiteral("custom:") + name) spaces.emplace_back(name, name);
                 const QStringList deleted = deletedWorkspaces();
                 for (const QString& id : kBuiltinWorkspaces)
                     if (id != workspace_ && !deleted.contains(id)) builtin.emplace_back(workspaceTitle(id), id);
                 std::ranges::sort(builtin, {}, [](const auto& b) { return b.first.toLower(); });
                 const size_t own = spaces.size();
                 spaces.insert(spaces.end(), builtin.begin(), builtin.end());
                 if (spaces.empty()) {
                     QMessageBox::information(this, tr("Imagine"), tr("Il n'y a aucun espace de travail à supprimer. L'espace de travail actif ne peut pas être supprimé."));
                     return;
                 }
                 QDialog dlg(this);
                 dlg.setWindowTitle(tr("Supprimer l'espace de travail"));
                 auto* form = new QFormLayout(&dlg);
                 auto* list = new QComboBox;
                 list->setObjectName(QStringLiteral("workspaceList"));
                 for (const auto& [title, name] : spaces) list->addItem(title, name);
                 form->addRow(i18n::withAccessKey(tr("Espace de travail :"), 'E', 'W'), list); // PhotoCraft #30180
                 auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                 buttons->button(QDialogButtonBox::Ok)->setText(i18n::withAccessKey(tr("Supprimer"), 'S', 'D'));
                 form->addRow(buttons);
                 connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                 connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                 // Non revient à la liste, au même espace (PhotoCraft #28119)
                 while (dlg.exec() == QDialog::Accepted) {
                     const QString question = static_cast<size_t>(list->currentIndex()) < own
                                                  ? tr("Supprimer l'espace de travail « %1 » ? Cette opération est irréversible.")
                                                  : tr("Supprimer l'espace de travail « %1 » ? Les changements de sa disposition sont perdus. Restaurer les espaces de travail par défaut, dans Préférences › Espace de travail, le rétablit.");
                     if (QMessageBox::question(this, tr("Supprimer l'espace de travail"), question.arg(list->currentText())) != QMessageBox::Yes) continue;
                     deleteWorkspace(list->currentData().toString());
                     return;
                 }
             },
                                                     false});
    // Image › Analyse
    h.insert(QStringLiteral("image.analysis.setMeasurementScale.default"), {[this] {
                 if (Session* s = idleSession()) s->setMeasurementScale({}, tr("Échelle de mesure par défaut"));
                 updateStatus();
             }});
    h.insert(QStringLiteral("image.analysis.setMeasurementScale.custom"), {[this] {
                 auto* canvas = currentCanvas();
                 if (!canvas || !idleSession()) return;
                 if (!scaleDialog_ || !scaleDialog_->isVisible()) {
                     scaleDialog_ = measurementScaleDialog(canvas, [this, canvas](const img::MeasurementScale& scale) {
                         if (currentCanvas() != canvas || !idleSession()) return;
                         canvas->session()->setMeasurementScale(scale, tr("Échelle de mesure personnalisée"));
                         updateStatus();
                     });
                     scaleDialog_->show();
                 }
                 scaleDialog_->raise();
                 scaleDialog_->activateWindow();
             }});
    h.insert(QStringLiteral("image.analysis.selectDataPoints"), {[this] {
                 if (!askDataPoints(this, measureLog_.dataPoints)) return;
                 saveMeasurementPoints(measureLog_.dataPoints);
                 if (measureLogPanel_) measureLogPanel_->refresh(); // ses colonnes (PhotoCraft #30793)
             },
                                                              false});
    h.insert(QStringLiteral("image.analysis.recordMeasurements"), {[this] { recordMeasurements(); }});
    h.insert(QStringLiteral("image.analysis.placeScaleMarker"), {[this] {
                 Session* s = idleSession();
                 if (!s) return;
                 static ScaleMarkerOptions last;
                 last.length = 0; // longueur proposée d'après l'image, comme dans Photoshop
                 const auto o = askScaleMarker(this, s->doc(), last);
                 if (!o) return;
                 last = *o;
                 const img::Document& d = s->doc();
                 const double fontPx = o->fontSize * d.resolution / 72;
                 const auto bar = img::scaleBarRect(d, o->length, fontPx, o->showText, o->textTop);
                 if (!bar) return;
                 const uint8_t v = o->white ? 255 : 0;
                 std::optional<img::TextContent> label;
                 if (o->showText) {
                     img::TextContent t;
                     t.text = (QLocale().toString(o->length, 'g', 10) + QLatin1Char(' ') + QString::fromStdString(d.scale.units)).toStdString();
                     if (QFontDatabase::hasFamily(o->family)) t.family = o->family.toStdString(); // sinon la police par défaut
                     t.size = static_cast<float>(fontPx);
                     t.color = {v / 255.f, v / 255.f, v / 255.f};
                     // Ligne de base sous la barre (ou au-dessus), au bord gauche de la barre (règle de PhotoCraft)
                     t.m[4] = bar->x;
                     t.m[5] = static_cast<float>(img::scaleTextBaseline(d, *bar, fontPx, o->textTop));
                     label = t;
                 }
                 bool replace = false;
                 if (!s->scaleMarkers().empty()) {
                     QMessageBox ask(QMessageBox::Question, QStringLiteral("Imagine"), tr("Supprimer les marqueurs d'échelle existants ?"), QMessageBox::NoButton, this);
                     QPushButton* remove = ask.addButton(tr("Supprimer"), QMessageBox::AcceptRole);
                     QPushButton* keep = ask.addButton(tr("Conserver"), QMessageBox::NoRole);
                     ask.setDefaultButton(remove);
                     ask.setEscapeButton(ask.addButton(tr("Annuler"), QMessageBox::RejectRole));
                     ask.exec();
                     if (ask.clickedButton() != remove && ask.clickedButton() != keep) return;
                     replace = ask.clickedButton() == remove;
                 }
                 s->placeScaleMarker(*bar, {v, v, v, 255}, label, replace);
             }});
    for (const auto& entry : filterLayers) {
        const QString suffix = QString::fromLatin1(entry.suffix);
        h.insert(QStringLiteral("layer.newFilterLayer.") + suffix, {[this, suffix, kind = entry.kind] {
                     Session* s = idleSession();
                     if (!s) return;
                     QString base = labels_.value(QStringLiteral("filter.") + suffix);
                     base.remove(QChar(0x2026)).replace(QStringLiteral("&&"), QStringLiteral("&"));
                     runFilterLayer(this, s, kind, nextLayerName(s->doc(), base), -1, tools_.background);
                 }});
    }
    // Les numéros suivent la liste du panneau sans compter le masque de fusion.
    // La touche à gauche du 1 ; avec le Pinceau et le Crayon, PhotoCraft la garde pour gommer (#29289)
    h.insert(QStringLiteral("channel.toggleColors"), {[this] {
                 if (Session* s = currentSession(); s && tools_.tool != Tool::Brush && tools_.tool != Tool::Pencil) s->toggleColorChannels();
             }});
    h.insert(QStringLiteral("channel.target.layerMask"), {[this] {
                 if (auto* s = idleSession(); s && s->hasMask()) {
                     if (s->alphaTarget() >= 0) s->selectChannel(-1, false);
                     s->setEditingMask(true);
                     s->maskChosenInChannels();
                 }
             }});
    for (int slot = 2; slot <= 11; ++slot)
        for (const bool load : {false, true})
            h.insert(channelCommand(slot, load), {[this, slot, load] {
                         auto* s = idleSession();
                         if (!s) return;
                         const auto& d = s->doc();
                         const auto c = img::channelAtSlot(d, slot);
                         if (!c) return;
                         const int k = *c - img::alphaBase(d);
                         if (!load) {
                             s->selectChannel(*c, false);
                             if (k < 0) s->setEditingMask(false);
                             return;
                         }
                         if (!s->loadSelection(k < 0 ? Session::SelectionSource::Color : Session::SelectionSource::Channel,
                                               k < 0 ? *c : k, false, img::Mask::Op::Replace))
                             return;
                         warnIfOutlineHidden(this, d.selection(), true);
                     }});
    addColorHandlers(h);
    return h;
}
