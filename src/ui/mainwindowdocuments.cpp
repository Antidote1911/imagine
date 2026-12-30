// Vues des documents, transformations, panneau Informations et barre d'état.
#include "mainwindow.h"
#include "filebands.h"
#include "mainwindow_p.h"

#include "actionspanel.h"
#include "brushespanel.h"
#include "brushsettingspanel.h"
#include "canvaswidget.h"
#include "channeldialogs.h"
#include "actionrecorder.h"
#include "channelspanel.h"
#include "clonesourcepanel.h"
#include "colordialogs.h"
#include "colorpanel.h"
#include "colorpicker.h"
#include "core/artboard.h"
#include "core/colormode.h"
#include "core/lens.h"
#include "core/psd/atn.h"
#include "core/smartobject.h"
#include "diagnostics.h"
#include "documentarea.h"
#include "findreplace.h"
#include "histogrampanel.h"
#include "historypanel.h"
#include "imagedialogs.h"
#include "imageio.h"
#include "infopanel.h"
#include "jpegreader.h"
#include "layercompspanel.h"
#include "layerspanel.h"
#include "measurementlogpanel.h"
#include "navigatorpanel.h"
#include "notespanel.h"
#include "optionsbar.h"
#include "propertiespanel.h"
#include "recovery.h"
#include "scratchdisk.h"
#include "session.h"
#include "textrender.h"
#include "textstylespanel.h"
#include "timelinepanel.h"
#include "typefields.h"

#include <DockWidget.h>

#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QIODevice>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QLineF>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QObject>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointF>
#include <QRegularExpression>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QRect>
#include <QRectF>
#include <QSaveFile>
#include <QScrollBar>
#include <QSettings>
#include <QSize>
#include <QSizeF>
#include <QSizePolicy>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

// Taille du texte de paragraphe : tout se tape. Au-delà de la plage, la borne la plus proche ; ce qui n'est pas un nombre rend la
// valeur d'avant ; un champ vidé garde la sienne. Une alerte le dit et la boîte reste ouverte (PhotoCraft #29450)
class SizeField final : public QDoubleSpinBox {
public:
    explicit SizeField(double value)
    {
        setRange(0, 300000);
        setDecimals(1);
        setSuffix(MainWindow::tr(" px"));
        setSingleStep(100); // les flèches, depuis la valeur telle quelle ; 1000 avec Maj (PhotoCraft #29457)
        setKeyboardTracking(false); // la valeur reste celle d'avant la saisie jusqu'à sa validation
        setValue(value);
    }
    bool alerting() const { return alerting_; }

    QValidator::State validate(QString& text, int& pos) const override
    {
        return QDoubleSpinBox::validate(text, pos) == QValidator::Acceptable ? QValidator::Acceptable : QValidator::Intermediate;
    }
    void fixup(QString& text) const override
    {
        QString typed = text.trimmed();
        if (typed.endsWith(suffix().trimmed())) typed = typed.chopped(suffix().trimmed().size()).trimmed();
        const bool percent = typed.endsWith(QLatin1Char('%'));
        if (percent) typed = typed.chopped(1).trimmed();
        bool number = false;
        const double read = locale().toDouble(typed, &number);
        number = number && std::isfinite(read);
        const double kept = number ? std::clamp(read, minimum(), maximum()) : value();
        const QString low = QStringLiteral("0") + suffix(), high = QStringLiteral("300000") + suffix();
        if ((!number && !typed.isEmpty()) || percent)
            alert(QCoreApplication::translate("TypeFields", "Saisie numérique incorrecte. Un nombre compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.")
                      .arg(low, high));
        else if (!number || kept != read)
            alert(TypeFields::rangeWarning(low, high));
        text = textFromValue(kept) + suffix();
    }

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->modifiers().testFlag(Qt::ShiftModifier) && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down)) stepBy(e->key() == Qt::Key_Up ? 10 : -10);
        else QDoubleSpinBox::keyPressEvent(e);
    }

private:
    void alert(const QString& message) const
    {
        if (alerting_) return;
        alerting_ = true;
        auto* box = const_cast<SizeField*>(this);
        QTimer::singleShot(0, box, [box, message] {
            auto* shown = new QMessageBox(QMessageBox::Warning, box->window()->windowTitle(), message, QMessageBox::Ok, box->window());
            shown->setAttribute(Qt::WA_DeleteOnClose);
            shown->setObjectName(QStringLiteral("emptiedFieldAlert"));
            connect(shown, &QDialog::finished, box, [box] {
                box->alerting_ = false;
                box->setFocus();
                box->selectAll();
            });
            shown->open();
        });
    }
    mutable bool alerting_ = false;
};

} // namespace

void MainWindow::matchViews(bool zoom, bool location, bool rotation)
{
    CanvasWidget* src = currentCanvas();
    if (!src) return;
    const QSize srcSize(src->session()->doc().width(), src->session()->doc().height());
    const QPointF srcCenter = src->toDoc(QPointF(src->viewRect().center()));
    for (int i = 0; i < tabs_->count(); ++i) {
        auto* c = canvasAt(i);
        if (!c || c == src) continue;
        c->takeStackSize(); // PhotoCraft #20532
        if (zoom) c->zoomToShown(src->shownZoom(), QPointF(c->viewRect().center()));
        if (location) {
            // Le même point relatif : le centre de la vue mis à l'échelle de chaque document
            const QSize size(c->session()->doc().width(), c->session()->doc().height());
            const auto axis = [](double center, int from, int to) { return from == to || from == 0 || to == 0 ? center : center / from * to; };
            c->centerOn({axis(srcCenter.x(), srcSize.width(), size.width()), axis(srcCenter.y(), srcSize.height(), size.height())});
            c->keepInEdges(); // PhotoCraft
        }
        if (!rotation) continue;
        if (location) {
            c->setViewAngle(src->viewAngle());
            continue;
        }
        // Rotation seule : la vue tourne autour du centre de son image, qui reste à sa place à l'écran. Hors de vue, il
        // vient au milieu, même quand l'angle est déjà le bon (PhotoCraft #28288)
        const QPointF image(c->session()->doc().width() / 2.0, c->session()->doc().height() / 2.0);
        const auto onScreen = [&] { return c->viewRotation().map(c->fromDoc(image)); };
        const QPointF before = onScreen();
        const bool visible = !c->awaitsFit() && QRectF(c->rect()).contains(before);
        if (visible && c->viewAngle() == src->viewAngle()) continue;
        c->setViewAngle(src->viewAngle());
        if (visible) c->panBy(before - onScreen());
        else c->centerOn(image);
    }
}

void MainWindow::fitOnScreen(CanvasWidget* canvas, bool fill)
{
    QWidget* top = area_->floatingFrame(canvas);
    if (!top || !top->isVisible() || !canvas->isVisibleTo(top)) { // ou sous un autre onglet de sa fenêtre
        fill ? canvas->fillScreen() : canvas->fitOnScreen();
        return;
    }
    // Fenêtre flottante (PhotoCraft #21055) : Ajuster et Remplir l'écran prennent toute la zone des documents ; Remplir
    // y étend la fenêtre, Ajuster l'enroule autour de l'image au zoom trouvé. Le coin supérieur gauche reste tant que
    // la fenêtre tient, et ne bouge que de ce qu'il faut sinon.
    const QPoint corner = area_->placeOf(top).topLeft();
    const QSize area = area_->size();
    area_->setPlace(top, QRect(QPoint(0, 0), area));
    if (QLayout* l = top->layout()) l->activate();
    fill ? canvas->fillScreen() : canvas->fitOnScreen();
    QSize size = area;
    if (!fill) {
        const QRect shown = canvas->fittedArea(); // avec la boîte de transformation (PhotoCraft #27773)
        const int room = canvas->shownTransformBox() ? qCeil(36 / canvas->devicePixelRatioF()) : 0;
        const QSizeF extent = canvas->viewRotation().mapRect(QRectF(shown)).size() * canvas->zoom();
        const QSize want = room ? QSize(qCeil(extent.width()) + room, qCeil(extent.height()) + room) : canvas->displayedDocumentSize();
        size = (top->size() + (want - canvas->size())).boundedTo(area).expandedTo(top->minimumSizeHint()).expandedTo(QSize(200, 150)).boundedTo(area);
    }
    const QPoint at(std::max(0, std::min(corner.x(), area.width() - size.width())), std::max(0, std::min(corner.y(), area.height() - size.height())));
    area_->setPlace(top, QRect(at, size));
    if (QLayout* l = top->layout()) l->activate();
    if (!fill) canvas->centerOn(QRectF(canvas->fittedArea()).center());
}

void MainWindow::fitWindowToZoom(CanvasWidget* canvas)
{
    QWidget* top = area_->floatingFrame(canvas);
    if (!top || !top->isVisible() || !canvas->isVisibleTo(top)) return; // onglet de la fenêtre principale : comme Photoshop, rien ne change
    const QSize want = canvas->displayedDocumentSize();
    QSize size = top->size() + (want - canvas->size());
    size = size.boundedTo(area_->size());
    top->resize(size.expandedTo(top->minimumSizeHint()).expandedTo(QSize(200, 150)));
    // La vue prend sa nouvelle taille un peu plus tard : l'image y est alors recentrée
    QTimer::singleShot(50, canvas, [canvas] {
        const img::Document& d = canvas->session()->doc();
        canvas->centerOn(QPointF(d.width() / 2.0, d.height() / 2.0));
    });
}

const std::vector<std::pair<const char*, DocumentArea::Layout>>& MainWindow::arrangeLayouts()
{
    using L = DocumentArea::Layout;
    static const std::vector<std::pair<const char*, L>> layouts{
        {"window.arrange.tileAllVertically", L::TileAllVertically}, {"window.arrange.tileAllHorizontally", L::TileAllHorizontally},
        {"window.arrange.twoUpHorizontal", L::TwoUpHorizontal},     {"window.arrange.twoUpVertical", L::TwoUpVertical},
        {"window.arrange.threeUpHorizontal", L::ThreeUpHorizontal}, {"window.arrange.threeUpVertical", L::ThreeUpVertical},
        {"window.arrange.threeUpStacked", L::ThreeUpStacked},       {"window.arrange.fourUp", L::FourUp},
        {"window.arrange.sixUp", L::SixUp},                         {"window.arrange.consolidateAllToTabs", L::Tabs},
        {"window.arrange.tile", L::Tile},
    };
    return layouts;
}

CanvasWidget* MainWindow::canvasAt(int index) const
{
    return static_cast<CanvasWidget*>(area_->documentAt(index));
}

CanvasWidget* MainWindow::currentCanvas() const
{
    CanvasWidget* c = canvasAt(tabs_->currentIndex());
    return std::ranges::find(outOfPlay_, c) == outOfPlay_.end() ? c : nullptr;
}

Session* MainWindow::currentSession() const
{
    if (forcedSession_) return forcedSession_;
    CanvasWidget* c = currentCanvas();
    return c ? c->session() : nullptr;
}

CanvasWidget* MainWindow::addCanvas(Session* session, const CanvasWidget* after)
{
    session->setLegacyUndo(legacyUndo_);
    if (!session->property("openRank").isValid()) session->setProperty("openRank", ++openedDocuments_);
    setHomeVisible(false);
    // Options d'affichage du masque de fusion : un document sans les siennes prend les dernières choisies (PhotoCraft)
    if (session->doc().maskOverlayColor == std::array<uint8_t, 3>{255, 0, 0} && session->doc().maskOverlayOpacity == 50) {
        const QSettings settings;
        const QColor c(settings.value(QStringLiteral("masks/overlayColor"), QStringLiteral("#ff0000")).toString());
        const int op = std::clamp(settings.value(QStringLiteral("masks/overlayOpacity"), 50).toInt(), 0, 100);
        if (c.isValid()) {
            session->doc().maskOverlayColor = {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
            session->doc().maskOverlayOpacity = static_cast<uint8_t>(op);
        }
    }
    if (session->statusItem < 0) session->statusItem = static_cast<int>(statusInfo_);
    auto* canvas = new CanvasWidget(session, &tools_);
    // Toutes les vues du document suivent le rapport enregistré et son historique.
    // La correction reste un choix d’affichage, sans effet sur les pixels enregistrés.
    const auto syncAspect = [this, canvas, session] {
        const double before = canvas->viewStretch();
        canvas->setPixelAspect(session->doc().pixelAspect.ratio, aspectCorrection_);
        if (canvas->viewStretch() != before) updateTabTitle(canvas);
        if (canvas == currentCanvas()) layersPanel_->setPixelStretch(canvas->viewStretch());
    };
    syncAspect();
    connect(session, &Session::historyChanged, canvas, syncAspect);
    diagnostics::record("document.created", session, &tools_);
    connect(session, &Session::layersChanged, canvas, [this, session] {
        diagnostics::record("target.changed", session, &tools_);
    });
    canvas->addAction(commands_[QStringLiteral("type.togglePointParagraph")]); // raccourci admis pendant la saisie
    // Fenêtre › Disposition › Nouvelle fenêtre : une deuxième vue du même document garde la session de la première
    if (!qobject_cast<CanvasWidget*>(session->parent())) {
        session->setParent(canvas);
        if (recovery_) recovery_->watch(session);
        if (scratch_) scratch_->watch(session);
        if (!property("linksNotWatched").toBool()) watchLinks(session); // le pilotage sans écran ne lit que ses dossiers (src/remote)
        logHistory(QString::fromStdString(session->history().label(0)), true, session);
        connect(session, &Session::committed, this, [this, session](const QString& label) { logHistory(label, false, session); });
    }
    connect(session, &Session::titleChanged, canvas, [this, canvas] {
        updateTabTitle(canvas);
        updateSaveAll();
    });
    // Les commandes d'un calque vidéo dépendent de l'image montrée ; pendant la lecture, dix fois par seconde au plus
    auto* onFrame = new QTimer(canvas);
    onFrame->setSingleShot(true);
    onFrame->setInterval(100);
    connect(onFrame, &QTimer::timeout, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(session, &Session::timelineChanged, onFrame, [session, onFrame] {
        const img::Layer* l = session->doc().activeLayer();
        if (l && img::isVideo(*l) && !onFrame->isActive()) onFrame->start();
    });
    connect(session, &Session::historyChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas() && tools_.textUnits.dpi != canvas->session()->doc().resolution) syncTextOptions(); // le même texte fait d'autres points
        updateActions();
        if (canvas == currentCanvas()) symmetryChanged();
        if (canvas == currentCanvas()) updateProperties(); // bornes du calque, taille du document
    });
    connect(session, &Session::selectionChanged, this, &MainWindow::updateActions);
    connect(session, &Session::pathsChanged, this, &MainWindow::updateActions); // Créer une forme personnalisée, Tracé sélectionné
    connect(session, &Session::pathsChanged, canvas, [this, canvas] {
        if (canvas != currentCanvas()) return;
        symmetryChanged();
        syncShapeOptions(); // L et H suivent le tracé
        if (tools_.tool == Tool::PathSelection) updateProperties();
    });
    connect(session, &Session::layersChanged, canvas, [this, canvas] {
        updateTabTitle(canvas);
        updateActions();
        updateProperties();
        if (canvas == currentCanvas() || area_->frameCount() > 0) updateStatus(); // tailles du document, nombre de calques
    });
    connect(canvas, &CanvasWidget::viewColorChanged, this, [this, canvas] { updateTabTitle(canvas); });
    connect(canvas, &CanvasWidget::zoomChanged, this, [this, canvas] {
        if (canvas == currentCanvas() && ToolState::typeTool(tools_.tool) && !canvas->textTarget()) syncTextOptions(); // corps d'un nouveau texte
        updateTabTitle(canvas);
        updateStatus();
        if (canvas == currentCanvas() && canvas->zoomFull() != zoomFull_) updateActions();
    });
    // Outil Zoom, « Redimensionner les fenêtres » : la fenêtre flottante suit
    connect(canvas, &CanvasWidget::zoomToolUsed, this, [this, canvas] {
        if (tools_.zoomResizeWindows && !tools_.zoomAllWindows) fitWindowToZoom(canvas);
    });
    // « Zoom toutes fenêtres » : les autres vues, onglets cachés compris, sont multipliées par le facteur de celle-ci, chacune
    // autour de son centre et dans ses bornes, sans changer la taille d'aucune fenêtre (PhotoCraft #27191, #27192, #28537).
    // Celle qui n'a pas encore été montrée s'ouvrira ajustée ; celles que le plein écran range ne bougent pas.
    const auto others = [this, canvas] {
        std::vector<CanvasWidget*> out;
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i); c && c != canvas && !c->awaitsFit() && !(area_->isFloating(c) && !area_->floatingFrame(c))) out.push_back(c);
        return out;
    };
    connect(canvas, &CanvasWidget::zoomScaled, this, [others](double factor) {
        for (CanvasWidget* c : others()) c->zoomTo(c->zoom() * factor, QPointF(c->viewRect().center()));
    });
    connect(canvas, &CanvasWidget::zoomScrubbed, this, [this, others](double factor, bool first) {
        const auto views = others();
        if (first) {
            zoomsBefore_.clear();
            for (CanvasWidget* c : views) zoomsBefore_.insert(c, c->zoom());
            return;
        }
        for (CanvasWidget* c : views)
            if (const auto it = zoomsBefore_.constFind(c); it != zoomsBefore_.cend()) c->zoomTo(*it * factor, QPointF(c->viewRect().center()));
    });
    connect(canvas, &CanvasWidget::zoomFramed, this, [canvas, others](const QRectF& part, bool fill) { // la même part de chaque document
        const img::Document& from = canvas->session()->doc();
        for (CanvasWidget* c : others()) {
            const img::Document& to = c->session()->doc();
            const double x = static_cast<double>(to.width()) / from.width(), y = static_cast<double>(to.height()) / from.height();
            c->zoomToRect(QRectF(part.x() * x, part.y() * y, part.width() * x, part.height() * y), fill);
        }
    });
    // Main : « Défilement de toutes les fenêtres » (ou Maj) fait défiler les autres documents d'autant
    connect(canvas, &CanvasWidget::panned, this, [this, canvas](QPointF delta) {
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i); c && c != canvas && c->isVisible()) c->scrollBy(delta);
    });
    connect(canvas, &CanvasWidget::transformChanged, this, &MainWindow::transformStateChanged);
    connect(canvas, &CanvasWidget::rolloverChanged, this, [this, canvas](int layer) {
        if (canvas == currentCanvas()) layersPanel_->setRollover(layer);
    });
    connect(canvas, &CanvasWidget::transformChanged, this, [this, canvas] {
        if (!canvas->isTransforming() && canvas->session()->hasPendingPlaces())
            QTimer::singleShot(0, this, &MainWindow::placeNextFile);
    });
    connect(canvas, &CanvasWidget::rulerChanged, this, &MainWindow::rulerChanged);
    connect(canvas, &CanvasWidget::penDraftChanged, this, [this, canvas] {
        if (canvas == currentCanvas()) optionsBar_->setPenDraftSize(tools_.penShape ? canvas->penDraftSize() : std::nullopt);
    });
    connect(canvas, &CanvasWidget::rulerMenuRequested, this, [this](QPoint at) {
        QMenu menu(this);
        addRulerUnits(&menu);
        menu.exec(at);
    });
    connect(session, &Session::layersChanged, canvas, [this, canvas] {
        if (canvas != currentCanvas()) return;
        syncTextOptions();
        syncShapeOptions();
        // Pinceau de réglage : la liste suit le calque de réglage devenu actif
        if (tools_.tool == Tool::AdjustmentBrush && followAdjustmentLayer(tools_, canvas->session()->doc().activeLayer(), canvas->session()->doc().color.format)) optionsBar_->refresh();
    });
    connect(canvas, &CanvasWidget::layerOpacityTyped, layersPanel_, &LayersPanel::typeOpacity);
    connect(canvas, &CanvasWidget::toolColorsChanged, this, &MainWindow::colorsChanged);
    connect(canvas, &CanvasWidget::textCaretMoved, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        syncTextOptions();
        updateOpenTypeActions();
        if (canvas->isEditingText())
            for (const char* id : {"edit.cut", "edit.copy"}) commands_[QLatin1String(id)]->setEnabled(canvas->hasTextSelection());
    });
    connect(canvas, &CanvasWidget::textEditChanged, this, [this, canvas] {
        returnTextTool(canvas);
        watchTextKeys(canvas);
        if (canvas != currentCanvas()) return;
        updateInfoHint();
        syncTextOptions();
        optionsBar_->setTextEditing(canvas->isEditingText());
        updateAdjustmentButtons();
        propertiesPanel_->refreshText(canvas->isEditingText());
        updateActions();
        updateTaskBar();
    });
    connect(canvas, &CanvasWidget::gradientPickerRequested, optionsBar_, &OptionsBar::popupGradientPreset);
    connect(canvas, &CanvasWidget::pasteboardColorPicked, this, [this](const QColor& color) {
        prefs_.pasteboardCustom[static_cast<size_t>(pasteboardSlot(currentSession()))] = color;
        setPasteboardChoice(5);
    });
    connect(canvas, &CanvasWidget::toolOpacityRequested, optionsBar_, &OptionsBar::focusToolOpacity);
    connect(canvas, &CanvasWidget::showCountsRequested, this, [this] { command(QStringLiteral("view.show.count"))->setChecked(true); });
    connect(canvas->session(), &Session::gradientSelectionChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateTaskBar();
    });
    for (auto signal : {&CanvasWidget::textLayoutChanged, &CanvasWidget::viewChanged, &CanvasWidget::transformChanged, &CanvasWidget::cropMoved,
                        &CanvasWidget::gradientGestureChanged})
        connect(canvas, signal, this, [this, canvas] {
            if (canvas == currentCanvas()) updateTaskBar();
        });
    connect(canvas, &CanvasWidget::shapeDialogRequested, this, [this, canvas](QPointF at) {
        // Clic sans glisser : la taille dans une boîte de dialogue, la forme posée au point cliqué
        const Tool tool = tools_.tool;
        if (tool == Tool::Line) {
            ToolState::ShapeSettings& settings = tools_.shape;
            LineSizeChoice initial;
            initial.weight = settings.weight;
            const auto* l = canvas->session()->doc().activeLayer();
            if (const auto* line = l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr) {
                if (const auto size = img::lineFrameSize(*line)) {
                    initial.length = size->first;
                    initial.angle = img::lineAngle(*line);
                }
            }
            const auto choice = askLineSize(this, initial);
            if (!choice) return;
            settings.weight = choice->weight;
            optionsBar_->refresh();
            // QLineF compte les angles positifs vers le haut, le document vers le bas.
            QPointF delta = QLineF::fromPolar(choice->length, -choice->angle).p2();
            if (std::abs(choice->angle) == 90) delta.setX(0);
            if (choice->angle == 0 || std::abs(choice->angle) == 180) delta.setY(0);
            const QPointF start = choice->fromCenter ? at - delta / 2 : at;
            canvas->commitShape(ToolState::shapePath(tool, settings, start.x(), start.y(), delta.x(), delta.y()),
                                ToolState::shapeLive(tool, settings, start.x(), start.y(), delta.x(), delta.y()));
            return;
        }
        const int kind = tool == Tool::Rectangle ? 0 : tool == Tool::EllipseShape ? 1 : tool == Tool::Triangle ? 2 : tool == Tool::Polygon ? 3 : tool == Tool::Star ? 4 : -1;
        if (kind < 0) return;
        ToolState::ShapeSettings& s = tools_.shape;
        ShapeSizeChoice last = shapeSize_;
        // Créer un rectangle repart de 100 × 100 à chaque fois ; une largeur de 0 ne crée rien (PhotoCraft)
        if (kind == 0) last.width = last.height = 100, last.fromCenter = false;
        // Créer une ellipse : la taille de l'ellipse active, ou 100 × 100 sur un calque de pixels ou sans calque
        // (PhotoCraft #13229) ; Créer un triangle : le cadre du contour du triangle actif (#24004). Une autre forme
        // active garde les valeurs retenues.
        if (const img::Layer* l = canvas->session()->doc().activeLayer(); kind >= 1 && kind <= 3) {
            const img::LiveShape* live = l && l->shape && l->vmask ? img::liveShape(*l->vmask) : nullptr;
            if (kind == 1 && live && live->kind == img::LiveShape::Kind::Ellipse) {
                if (live->rect[2] >= 1 && live->rect[3] >= 1) last.width = live->rect[2], last.height = live->rect[3];
            } else if (kind == 3 && live && live->kind == img::LiveShape::Kind::Polygon) {
                // Le contour du polygone, courbes comprises ; hors des limites, 100 × 100 (PhotoCraft)
                std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
                for (const img::Subpath& sp : l->vmask->path.subpaths) {
                    const auto sb = img::subpathBounds(sp);
                    b = {std::min(b[0], sb[0]), std::min(b[1], sb[1]), std::max(b[2], sb[2]), std::max(b[3], sb[3])};
                }
                const double pw = b[2] - b[0], ph = b[3] - b[1];
                const bool fits = pw >= 1 && ph >= 1 && pw <= 300000 && ph <= 300000;
                last.width = fits ? pw : 100, last.height = fits ? ph : 100;
            } else if (kind == 3 && !(l && l->shape)) {
                last.width = last.height = 100;
            } else if (kind == 1 && !(l && l->shape)) {
                last.width = last.height = 100;
            } else if (kind == 2 && live && live->kind == img::LiveShape::Kind::Triangle) {
                std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
                for (const img::Subpath& sp : l->vmask->path.subpaths) {
                    const auto sb = img::subpathBounds(sp);
                    b = {std::min(b[0], sb[0]), std::min(b[1], sb[1]), std::max(b[2], sb[2]), std::max(b[3], sb[3])};
                }
                if (b[0] <= b[2]) last.width = std::clamp(b[2] - b[0], 1.0, 300000.0), last.height = std::clamp(b[3] - b[1], 1.0, 300000.0);
            }
        }
        if (kind == 1) last.fromCenter = s.ellipse.fromCenter; // celui de l'outil, qu'un OK coché allume (PhotoCraft #13233)
        last.radius = kind == 0 || kind == 4 ? s.radii[0] : kind == 2 ? s.triangleRadius : kind == 3 ? s.polygonRadius : 0;
        last.sides = kind == 4 ? s.starPoints : s.sides;
        last.starIndent = s.starIndent;
        const img::Document& doc = canvas->session()->doc();
        const auto c = askShapeSize(this, kind, last, QSize(doc.width(), doc.height()), doc.resolution, prefs_.rulerUnit);
        if (!c || c->width <= 0) return;
        if (kind != 0) shapeSize_ = *c;
        if (kind == 1 && c->fromCenter) s.ellipse.fromCenter = true;
        if (kind == 0 || kind == 4) s.radii = {c->radius, c->radius, c->radius, c->radius};
        if (kind == 4) s.starPoints = c->sides;
        else if (kind == 2) s.triangleRadius = c->radius;
        else if (kind == 3) {
            s.polygonRadius = c->radius;
            s.sides = c->sides;
            s.starIndent = c->starIndent;
        }
        optionsBar_->refresh();
        const double x = c->fromCenter ? at.x() - c->width / 2 : at.x(), y = c->fromCenter ? at.y() - c->height / 2 : at.y();
        canvas->commitShape(ToolState::shapePath(tool, s, x, y, c->width, c->height), ToolState::shapeLive(tool, s, x, y, c->width, c->height));
    });
    connect(canvas, &CanvasWidget::paragraphSizeRequested, this, [this, canvas](QRectF box) {
        QDialog dlg(this);
        dlg.setObjectName(QStringLiteral("paragraphSizeDialog"));
        dlg.setWindowTitle(tr("Taille du texte de paragraphe"));
        auto* form = new QFormLayout(&dlg);
        const auto field = [&](const QString& label, double value) {
            auto* f = new SizeField(value);
            form->addRow(label, f);
            return f;
        };
        SizeField* width = field(tr("Largeur :"), box.width());
        SizeField* height = field(tr("Hauteur :"), box.height());
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, [&dlg, width, height] {
            width->interpretText();
            height->interpretText();
            if (!width->alerting() && !height->alerting()) dlg.accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(buttons);
        width->selectAll();
        if (dlg.exec() != QDialog::Accepted) return;
        if (width->value() <= 0 || height->value() <= 0) {
            statusBar()->showMessage(tr("Impossible de créer un cadre de texte sans largeur ou sans hauteur."), 4000);
            return;
        }
        canvas->newParagraph(QRectF(box.topLeft(), QSizeF(width->value(), height->value())));
    });
    connect(canvas, &CanvasWidget::shapeChosen, this, [this, canvas](const img::ShapePreset& shape) {
        if (canvas != currentCanvas()) return;
        tools_.shape.custom = shape;
        setTool(Tool::CustomShape);
        optionsBar_->refresh();
    });
    connect(canvas, &CanvasWidget::moveToolRequested, this, [this, canvas] {
        if (canvas == currentCanvas()) setTool(Tool::Move);
    });
    connect(canvas, &CanvasWidget::artboardToolRequested, this, [this, canvas] {
        if (canvas == currentCanvas()) setTool(Tool::Artboard);
    });
    connect(canvas, &CanvasWidget::toolOptionsChanged, optionsBar_, &OptionsBar::refresh);
    connect(canvas, &CanvasWidget::shiftAddsChanged, optionsBar_, &OptionsBar::showShiftAdds);
    connect(canvas, &CanvasWidget::toolModeKey, optionsBar_, &OptionsBar::pickBlendMode);
    connect(canvas, &CanvasWidget::contentMoveBoxChanged, this, &MainWindow::transformStateChanged);
    connect(canvas, &CanvasWidget::removeWaitingChanged, this, [this](int strokes) {
        optionsBar_->setRemoveWaiting(strokes > 0);
        updateActions();
    });
    canvas->setShowCounts(showCounts_ && extrasOn_);
    canvas->setShowNotes(showNotes_ && extrasOn_);
    // Un document prend à son ouverture ce que montre le document courant, et le garde
    if (session != shownSession_ && !session->property("showFlags").isValid()) session->setProperty("showFlags", showOf(session));
    canvas->setPatternPreview(showOf(session) & ShowPattern);
    canvas->setPixelArtPreview(pixelArtPreview_);
    canvas->setShowSlices(showOf(session) & ShowSlices && extrasOn_);
    ViewExtras extras = shownExtras(session);
    extras.selectionEdges = selectionEdgesShown(session);
    canvas->setExtras(extras);
    connect(canvas, &CanvasWidget::rulerPreferencesRequested, this,
            [this] { openPreferences(int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.unitsAndRulers")))); }, Qt::QueuedConnection);
    connect(canvas, &CanvasWidget::guidePlaced, this, [this, canvas](const img::Guide& g, bool fromRuler) {
        if (canvas != currentCanvas()) return;
        if (fromRuler) command(QStringLiteral("view.extras"))->setChecked(true);
        revealGuides({g});
    });
    connect(canvas, &CanvasWidget::guideSelectionChanged, this, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(canvas->session(), &Session::guidesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    connect(canvas, &CanvasWidget::sliceOptionsRequested, this, &MainWindow::editSliceOptions);
    connect(canvas, &CanvasWidget::pathSelectionChanged, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        updateActions();
        if (tools_.tool == Tool::PathSelection) updateProperties();
    });
    canvas->layerDragOut = [this, canvas](QPoint global, bool released, Qt::KeyboardModifiers mods) { return layerDragOut(canvas, global, released, mods); };
    connect(canvas, &CanvasWidget::convertBackgroundRequested, this, [this, canvas] {
        if (canvas != currentCanvas()) return;
        QMessageBox box(QMessageBox::Question, tr("Imagine"),
                        tr("Un Arrière-plan ne peut pas être déplacé ni réorganisé, et son mode de fusion et son opacité ne changent pas. Convertissez-le en "
                           "calque normal pour le faire."),
                        QMessageBox::Cancel, this);
        QPushButton* convert = box.addButton(tr("Convertir en calque normal"), QMessageBox::AcceptRole);
        box.setDefaultButton(convert);
        box.exec();
        if (box.clickedButton() == convert) canvas->session()->layerFromBackground(tr("Calque 0"));
    });
    // La Baguette magique et le mode Masque ont le même message, mais deux préférences distinctes.
    const auto warnNoPixels = [this](const QString& name, const QString& key) {
        if (QSettings().value(key).toBool() || findChild<QMessageBox*>(name)) return;
        auto* box = new QMessageBox(QMessageBox::Warning, tr("Avertissement"), tr("Aucun pixel n'est sélectionné."), QMessageBox::Ok, this);
        box->setObjectName(name);
        box->setAttribute(Qt::WA_DeleteOnClose);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box->setCheckBox(skip);
        connect(box, &QDialog::finished, this, [skip, key] {
            if (skip->isChecked()) QSettings().setValue(key, true);
        });
        box->open();
    };
    connect(canvas, &CanvasWidget::lineFoundNothing, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("polygonNoPixels"), QStringLiteral("polygonLasso/skipNoPixels"));
    });
    connect(canvas, &CanvasWidget::lassoFoundNothing, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("lassoNoPixels"), QStringLiteral("lasso/skipNoPixels"));
    });
    connect(canvas, &CanvasWidget::marqueeFoundNothing, this, [this, warnNoPixels] {
        const QString tool = tools_.tool == Tool::EllipseMarquee ? QStringLiteral("ellipseMarquee") : tools_.tool == Tool::RectMarquee ? QStringLiteral("rectMarquee") : QStringLiteral("lineMarquee");
        warnNoPixels(tool + QStringLiteral("NoPixels"), tool + QStringLiteral("/skipNoPixels"));
    });
    connect(canvas, &CanvasWidget::wandFoundNothing, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("wandNoPixels"), QStringLiteral("magicWand/skipNoPixels"));
    });
    connect(canvas->session(), &Session::refused, this, [this](const QString& why) { statusBar()->showMessage(why, 8000); });
    connect(canvas->session(), &Session::wholeStarted, this, [this, session = canvas->session()](const QString& label) { showWholeProgress(session, label); });
    // Une étape jouée ou enregistrée attend son résultat ; sans fenêtre, tout se fait sur place
    canvas->session()->waitAside = [this](const QString& label, const std::function<void()>& work) -> std::optional<bool> {
        if (!isVisible() || !(actionsPanel_->playing() || recorder::on())) return std::nullopt;
        bool cancelled = false;
        QString error;
        if (awaitAside(label, work, cancelled, error)) return true;
        statusBar()->showMessage(cancelled ? tr("Opération annulée.") : error, 10000);
        return false;
    };
    canvas->session()->waitHistory = [this, session = canvas->session()](const std::function<bool()>& ended, std::atomic<bool>& stop) {
        // Un menu ouvert prend la souris : la boîte n'y répondrait pas
        if (isVisible() && !QApplication::activePopupWidget()) waitWithBox(tr("Lecture de l'historique de « %1 »…").arg(session->title()), ended, stop);
    };
    connect(canvas->session(), &Session::historyLost, this, [this, session = canvas->session()](const QString& why) {
        auto* told = new QMessageBox(QMessageBox::Warning, tr("Historique perdu"),
                                     tr("L'historique enregistré avec « %1 » n'a pas pu être relu. Le document lui-même est entier.").arg(session->title()) + QStringLiteral("\n\n") +
                                         (why.isEmpty() ? QString() : why + QStringLiteral("\n\n")) + tr("Le prochain enregistrement le remplacera par celui qui commence maintenant."),
                                     QMessageBox::Ok, this);
        told->setObjectName(QStringLiteral("historyLost"));
        told->setTextFormat(Qt::PlainText);
        told->setAttribute(Qt::WA_DeleteOnClose);
        told->open();
    });
    connect(canvas->session(), &Session::quickMaskEmptied, this, [warnNoPixels] {
        warnNoPixels(QStringLiteral("quickMaskNoPixels"), QStringLiteral("quickMask/skipNoPixels"));
    });
    connect(canvas, &CanvasWidget::compareEndRequested, this, [this] { endCompare(); });
    // Une retouche, d'où qu'elle vienne, finit la comparaison
    connect(canvas->session(), &Session::committed, canvas, [this, canvas] {
        if (compareCanvas_ == canvas) endCompare();
    });
    connect(canvas, &CanvasWidget::standardScreenRequested, this, [this] { setScreenMode(0); });
    connect(canvas, &CanvasWidget::filterNoticeRequested, this, &MainWindow::showFilterNotice);
    connect(canvas, &CanvasWidget::freeTransformRequested, this, [this] { startTransform(int(CanvasWidget::TransformMode::Free), true); });
    connect(canvas, &CanvasWidget::editMissingFontsRequested, this, [this, canvas](int layer, QPointF at, const QStringList& missing) {
        if (canvas != currentCanvas()) return;
        Session* s = canvas->session();
        const auto text = s->doc().layer(layer).text;
        const uint64_t uid = s->doc().layer(layer).uid;
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), {}, QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("missingFontEdit"));
        box.setTextFormat(Qt::PlainText);
        box.setText(tr("Ce calque de texte utilise des polices qui ne sont pas installées.") + QStringLiteral("\n\n") + missing.join(QLatin1Char('\n')));
        box.setInformativeText(tr("Remplacer utilise la police par défaut pour modifier ce calque. Gérer ouvre la liste des polices manquantes de tout le document."));
        auto* replace = box.addButton(tr("Remplacer"), QMessageBox::AcceptRole);
        auto* manage = box.addButton(tr("Gérer"), QMessageBox::ActionRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.setEscapeButton(QMessageBox::Cancel);
        box.exec();
        if (canvas != currentCanvas() || s != currentSession()) return;
        if (box.clickedButton() == manage) return commands_[QStringLiteral("type.resolveMissingFonts")]->trigger();
        if (box.clickedButton() != replace || canvas->isEditingText() || layer >= s->doc().layerCount()) return;
        const img::Layer& target = s->doc().layer(layer);
        if (target.uid != uid || target.text != text) return;
        s->setActiveLayer(layer);
        if (s->doc().layer(layer).allLocks() & img::LockAll) {
            emit canvas->refused(tr("Impossible d'utiliser l'outil Texte, car le calque est verrouillé."));
            return;
        }
        // Le remplacement fait partie de la saisie : une seule validation ou une seule annulation pour les deux.
        const std::string fallback = defaultFontFamily().toStdString();
        img::TextContent changed = *text;
        changed.restyle([&](img::CharStyle& c) {
            if (missing.contains(missingTextFont(c))) replaceTextFamily(c, fallback);
        });
        s->setLayerText(layer, changed);
        canvas->editTextLayer(layer, at);
    });
    connect(canvas, &CanvasWidget::editTextRequested, this, [this, canvas](int layer, QPointF at) {
        editTextFrom(canvas, layer, at);
    });
    connect(canvas, &CanvasWidget::contextMenuRequested, this, [this, canvas](QPointF at, QPoint global) {
        if (canvas != currentCanvas()) return;
        if (heldViewTool()) { // le menu de la Main ou du Zoom, pas celui de l'outil choisi (PhotoCraft #11271)
            execContextMenu(canvasContextItems(at), global);
            return;
        }
        // Outils de peinture : le sélecteur de formes prédéfinies, comme dans Photoshop
        const Tool t = tools_.tool;
        const bool shiftMenu = canvas->menuModifiers == Qt::ShiftModifier;
        // Maj + clic droit : le mode de l'outil de peinture (PhotoCraft 28185d6dc3)
        if (!canvas->isTransforming() && !pasteboardMenuAt(at) && shiftMenu && optionsBar_->popupPaintModes(global)) return;
        if (canvas->menuPicksLayers()) {
            const bool alt = canvas->menuModifiers & Qt::AltModifier;
            if (t == Tool::Gradient && alt) return; // rien (PhotoCraft #17509)
            std::vector<ContextItem> items = layerPickItems(at);
            if (items.empty()) return;
            // Dégradé, rectangles de sélection et lassos : Isoler les calques finit la liste (PhotoCraft #17509)
            if (!alt && (t == Tool::Gradient || tools_.marquee() || t == Tool::Lasso || t == Tool::PolygonLasso || t == Tool::MagneticLasso)) {
                items.push_back({});
                items.push_back({QStringLiteral("select.isolateLayers"), {}});
            }
            updateActions();
            execContextMenu(items, global);
            return;
        }
        // Outil Dégradé : ses paramètres prédéfinis, dans l'image et autour ; sinon rien dans l'image (PhotoCraft #12013, #17508, #32952)
        if (t == Tool::Gradient && !canvas->isTransforming()) {
            if (gradientRightClickPicks()) {
                optionsBar_->popupGradientPreset(global);
                return;
            }
            if (!pasteboardMenuAt(at)) return;
        }
        if (pasteboardMenuAt(at)) {
            execContextMenu(canvasContextItems(at), global);
            return;
        }
        // Alt seul sur l'image, avec une sélection : rien pour les rectangles et les lassos (PhotoCraft #19567)
        if (!canvas->isTransforming() && canvas->menuModifiers == Qt::AltModifier && canvas->session()->doc().hasSelection() &&
            (tools_.marquee() || tools_.lasso() || t == Tool::MagneticLasso)) return;
        if (!canvas->isTransforming() && (t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::MixerBrush || t == Tool::ColorReplacement
                                          || t == Tool::CloneStamp || t == Tool::PatternStamp || t == Tool::HistoryBrush || t == Tool::ArtHistoryBrush
                                          || t == Tool::BackgroundEraser || t == Tool::Blur || t == Tool::Sharpen || t == Tool::Smudge || t == Tool::Dodge
                                          || t == Tool::Burn || t == Tool::Sponge || t == Tool::SpotHealing || t == Tool::Healing)) {
            // Un pavé n'a ni taille ni dureté : la Gomme en Carré montre ses modes (PhotoCraft #11937)
            if (t == Tool::Eraser && tools_.eraserMode == EraserMode::Block && optionsBar_->popupPaintModes(global)) return;
            optionsBar_->popupBrushPreset(global);
            return;
        }
        // Pot de peinture : ses modes, aucun coché (PhotoCraft #12530)
        if (!canvas->isTransforming() && t == Tool::PaintBucket && !canvas->menuModifiers && optionsBar_->popupPaintModes(global, false)) return;
        if (!canvas->isTransforming() && t == Tool::CustomShape) { // le sélecteur de formes, jamais un menu (PhotoCraft)
            optionsBar_->popupShapePicker(global);
            return;
        }
        // Après Échap dans le menu, la touche suivante doit encore atteindre la transformation en cours.
        // Le menu du placement d'un objet dynamique incorporé s'ouvre vers le haut, dans la Déformation aussi (PhotoCraft #27208)
        const auto items = canvasContextItems(at);
        const bool placement = canvas->isTransforming() && !items.empty() && items.front().label == tr("Placer");
        if (!execContextMenu(items, global, nullptr, placement) && currentCanvas() == canvas && canvas->isTransforming() && tools_.transform.contentAware)
            canvas->setFocus(Qt::PopupFocusReason);
    });
    connect(canvas->session(), &Session::slicesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateActions();
    });
    canvas->setShowTargetPath(showOf(canvas->session()) & ShowTargetPath && extrasOn_);
    connect(canvas, &CanvasWidget::cropMoved, this, &MainWindow::syncCropPreview);
    connect(canvas, &CanvasWidget::deleteNoteRequested, this, &MainWindow::askDeleteNote);
    connect(canvas, &CanvasWidget::cloneSourceChanged, this, [this] { cloneSourcePanel_->refresh(); });
    connect(canvas, &CanvasWidget::noteCreated, this, [this] {
        showPanel(QStringLiteral("notes"));
        notesPanel_->editor()->setFocus();
    });
    connect(canvas->session(), &Session::notesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) showSelectedNote(), updateShowAllNone();
    });
    connect(canvas->session(), &Session::countsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) optionsBar_->showCount(&canvas->session()->doc()), updateShowAllNone();
    });
    connect(canvas->session(), &Session::guidesChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateShowAllNone(), updateInfo(); // le point zéro des règles aussi
    });
    connect(canvas, &CanvasWidget::pictureChanged, this, [this, canvas] {
        if (canvas == currentCanvas() && !canvas->session()->samplers().empty() && !canvas->readingWaits() && canvas->session()->doc().readsWholeImage()) updateInfo();
    });
    connect(canvas, &CanvasWidget::hoverChanged, this, [this, canvas](std::optional<QPointF> at) {
        if (canvas == currentCanvas()) updateInfoPointer(at);
    });
    for (auto signal : {&CanvasWidget::cropMoved, &CanvasWidget::layerMarqueeChanged})
        connect(canvas, signal, this, [this, canvas] {
            if (canvas == currentCanvas()) updateInfoSize();
        });
    // La boîte de transformation a sa propre aide : elle suit aussi son ouverture et sa fermeture au clavier
    for (auto signal : {&CanvasWidget::infoHintChanged, &CanvasWidget::transformChanged})
        connect(canvas, signal, this, [this, canvas] {
            if (canvas != currentCanvas()) return;
            updateInfoHint();
            if (tools_.tool != Tool::PerspectiveCrop) return;
            optionsBar_->setPerspectivePending(canvas->perspectiveCropPending());
            updateInfoMeasure();
            updateInfoSize();
        });
    connect(session, &Session::samplersChanged, this, [this] { updateInfo(); });
    connect(session, &Session::selectionChanged, this, [this] { updateInfo(); });
    connect(session, &Session::selectionMade, this, [this, session] {
        if (extrasOn_ || session->property("selectionOverExtras").toBool()) return;
        session->setProperty("selectionOverExtras", true);
        applyExtras();
    });
    connect(session, &Session::pixelsChanged, canvas, [this, canvas] {
        if (canvas == currentCanvas()) updateInfo();
    });
    connect(canvas, &CanvasWidget::penEndChanged, this, &MainWindow::penEndChanged);
    connect(canvas, &CanvasWidget::canvasPressed, this, [this, canvas] {
        if (heldTool_ && heldTool_->canvas == canvas) heldTool_->used = true;
    });
    connect(canvas, &CanvasWidget::canvasReleased, this, [this, canvas] {
        if (heldTool_ && heldTool_->canvas == canvas && heldTool_->keys.isEmpty()) finishToolHold();
    });
    connect(canvas, &CanvasWidget::viewAngleChanged, this, [this, canvas](double degrees) {
        if (canvas != currentCanvas()) return;
        optionsBar_->setViewAngle(degrees);
        // « Pivoter toutes les fenêtres » : le geste sur un document tourne aussi les autres
        if (tools_.rotateAll)
            for (int i = 0; i < tabs_->count(); ++i)
                if (auto* c = canvasAt(i); c && c != canvas) c->setViewAngle(degrees);
    });
    connect(canvas, &CanvasWidget::objectLayerHint, this, [this, canvas](bool show) {
        const auto hint = tr("Le calque actif ne contient aucun pixel ici. Cochez « Échantillonner tous les calques » ou sélectionnez un calque contenant des pixels.");
        if (show && canvas == currentCanvas()) statusBar()->showMessage(hint);
        else if (!show && statusBar()->currentMessage() == hint) statusBar()->clearMessage();
    });
    connect(canvas, &CanvasWidget::message, this, [this](const QString& text) { statusBar()->showMessage(text, 5000); });
    // Un point posé ouvre le panneau Informations s'il est fermé ; ouvert, rien ne bouge (PhotoCraft #11745)
    connect(canvas, &CanvasWidget::samplerPlaced, this, [this] {
        if (const QAction* info = commands_.value(QStringLiteral("window.panel.info")); info && !info->isChecked()) showPanel(QStringLiteral("info"));
    });
    connect(canvas, &CanvasWidget::deletePressed, this, &MainWindow::deleteKey);
    connect(canvas, &CanvasWidget::brushResized, this, [this] {
        optionsBar_->refresh();
        if (brushSettingsPanel_) brushSettingsPanel_->refresh();
        if (brushesPanel_) brushesPanel_->refresh();
    });
    connect(canvas, &CanvasWidget::brushRasterizationRequested, this, [this, canvas] { canPaint(canvas->session(), false, true); });
    connect(canvas, &CanvasWidget::activeLayerRevealed, this, [this, canvas](bool openGroups) {
        if (canvas == currentCanvas() && layersPanel_) layersPanel_->revealActive(openGroups);
    });
    canvas->refuseHiddenPick = [this, canvas] { return canvas == currentCanvas() && layersPanel_ && layersPanel_->refuseHiddenPick(); };
    connect(canvas, &CanvasWidget::refused, this, [this](const QString& text, bool help) {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Imagine"), text, QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        if (help) connect(box->addButton(tr("En savoir plus"), QMessageBox::HelpRole), &QAbstractButton::clicked, this, [] { mainwindow::openHelpPage(); });
        box->open(); // sans boucle : l'appui de la souris se termine
    });
    connect(canvas, &CanvasWidget::colorPicked, this, [this](const QColor& c, bool background) {
        (background ? tools_.background : tools_.foreground) = c;
        colorsChanged();
    });
    canvas->setPasteboard(prefs_.pasteboardColor(pasteboardSlot(session)));
    canvas->setBorder(static_cast<CanvasWidget::Border>(prefs_.canvasBorder[static_cast<size_t>(pasteboardSlot(session))]));
    if (prefs_.openAsTabs || after) canvas->openOnZoomStop(); // une fenêtre flottante garde le zoom exact (PhotoCraft #17927)
    area_->addDocument(canvas, after, !prefs_.openAsTabs && !after); // les documents déjà ouverts restent où ils sont (PhotoCraft)
    for (CanvasWidget* view : viewsOf(session)) updateTabTitle(view); // « :1 », « :2 » dès la deuxième
    resolveSmartFilters(session); // filtres dynamiques lus dans un fichier : leur calcul
    session->refreshLinks(); // les cartes de Dispersion qu'une copie de secours n'a pas eu le temps de refaire
    session->setLateLinks(true);
    return canvas;
}

// Sur un calque de pixels, l'arrière-plan compris, le tracé actif du panneau Tracés, touché sur le canevas ou non
// (PhotoCraft #19686, #28377)
int MainWindow::barTransformPath(const Session* s) const
{
    const img::Layer* l = s->doc().activeLayer();
    if (!l || !l->hasPixels() || l->text || l->smart) return -1;
    const int chosen = s->chosenPath();
    return chosen >= 0 && chosen < int(s->paths().size()) && s->paths()[size_t(chosen)].path.controlBounds() ? chosen : -1;
}

// La Transformation manuelle de la barre d'image est grisée quand le calque est masqué, ou retenu par Tout verrouiller ou
// Verrouiller la position, les siens ou ceux d'un groupe, sauf si un tracé, un masque délié ou une couche se transforme à
// sa place (PhotoCraft #19743, #29037). Le groupe masqué ne compte que pour une vidéo
bool MainWindow::barTransformHeld(const Session* s) const
{
    const img::Document& d = s->doc();
    const img::Layer* l = d.activeLayer();
    if (!l || barTransformPath(s) >= 0 || (currentCanvas() && currentCanvas()->pathTransformTarget())) return false;
    if (l->background) return true;
    if (l->smart && s->hiddenForTransform()) return true;
    const bool hidden = !l->visible || (img::isVideo(*l) && !d.shown(d.active()));
    if (!hidden && !s->transformLocked(d.active())) return false;
    // Un masque lié qu'une sélection sépare reste retenu avec son calque
    return s->alphaTarget() < 0 && !s->inQuickMask() && (!s->maskTransformTarget() || d.chosenMask()->linked);
}

// Titre de la barre comme PhotoCraft : le nom du document, suivi d'un point s'il n'est pas enregistré
std::vector<CanvasWidget*> MainWindow::openedCanvases() const
{
    std::vector<CanvasWidget*> out;
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i)) out.push_back(c);
    std::ranges::sort(out, {}, &CanvasWidget::serial);
    return out;
}

std::vector<CanvasWidget*> MainWindow::viewsOf(const Session* session) const
{
    std::vector<CanvasWidget*> out;
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i); c && c->session() == session) out.push_back(c);
    std::ranges::sort(out, {}, &CanvasWidget::serial); // leur ordre d'ouverture, où que soient leurs onglets
    return out;
}

void MainWindow::cycleDocuments(int step)
{
    CanvasWidget* now = currentCanvas();
    if (!now || now->isStroking()) return;
    std::vector<CanvasWidget*> first; // la plus ancienne vue de chaque document
    for (int i = 0; i < area_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i); c && viewsOf(c->session()).front() == c) first.push_back(c);
    std::ranges::sort(first, {}, &CanvasWidget::serial);
    const auto at = std::ranges::find(first, now->session(), &CanvasWidget::session) - first.begin();
    const int n = static_cast<int>(first.size());
    CanvasWidget* next = first[static_cast<size_t>((static_cast<int>(at) + step + n) % n)];
    if (next->session() == now->session()) return;
    tabs_->setCurrentIndex(area_->indexOf(next)); // sa fenêtre flottante passe devant
    next->setFocus();
}

QString MainWindow::viewTitle(CanvasWidget* canvas) const
{
    const auto views = viewsOf(canvas->session());
    // Un document protégé (Informations) porte © devant son nom (PhotoCraft #13821)
    const QString title = (canvas->session()->doc().info.copyrightStatus == 1 ? QStringLiteral("© ") : QString()) + canvas->session()->title();
    return views.size() < 2 ? title : QStringLiteral("%1:%2").arg(title, QString::number(std::ranges::find(views, canvas) - views.begin() + 1));
}

void MainWindow::updateWindowTitle()
{
    Session* s = currentSession();
    // Sans le nom du fichier, que l'onglet donne déjà : l'application, © et le point restent (PhotoCraft #5037)
    const auto plain = [&] { return (s->doc().info.copyrightStatus == 1 ? QStringLiteral("© ") : QString()) + QStringLiteral("Imagine"); };
    setWindowTitle(s ? (prefs_.showFileNameInTitle ? viewTitle(currentCanvas()) : plain()) + (s->isModified() ? QStringLiteral("  \u2022") : QString()) : QStringLiteral("Imagine"));
}

// L'auteur et la couleur de la note choisie dans la barre de l'outil Annotation
void MainWindow::showSelectedNote()
{
    const Session* s = currentSession();
    const int i = s ? s->selectedNote() : -1;
    optionsBar_->showNote(i >= 0 ? &s->doc().notes[static_cast<size_t>(i)] : nullptr);
}

void MainWindow::currentChanged()
{
    if (compareCanvas_ && compareCanvas_ != currentCanvas()) endCompare();
    if (scaleDialog_ && scaleDialog_->parentWidget() != currentCanvas()) scaleDialog_->reject();
    if (findReplace_ && findReplace_->canvas() != currentCanvas()) findReplace_->reject(); // elle est à son document
    setHomeVisible(tabs_->count() == 0 && prefs_.autoShowHome);
    if (familyCanvas_) familyCanvas_->previewTextFamily({});
    familyCanvas_ = nullptr;
    if (!settleTransforms(currentCanvas())) return; // la transformation d'un autre document est validée
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i); c && c != currentCanvas()) {
            if (c->cropPending()) c->cancelCrop();
            c->dropDrafts();
        }
    Session* s = currentSession();
    // Un autre onglet : sa vue revient dans les limites du défilement, zoom et angle gardés, en mode d'affichage standard et
    // hors des mosaïques et des fenêtres flottantes (PhotoCraft #28289)
    CanvasWidget* const from = std::exchange(lastCanvas_, currentCanvas());
    if (from && from != lastCanvas_ && tools_.tool == Tool::Eraser) ++tools_.lineBreaks; // la Gomme oublie la fin de son trait
    if (from && lastCanvas_ && from != lastCanvas_ && screenMode_ == 0 && area_->frameCount() == 0 && !area_->isFloating(lastCanvas_) && lastCanvas_->isVisible())
        lastCanvas_->keepInEdges();
    for (int i = 0; i < tabs_->count(); ++i)
        if (CanvasWidget* c = canvasAt(i)) c->setCurrentView(c == lastCanvas_);
    diagnostics::record("document.activated", s, &tools_);
    if (s && s->hasPendingPlaces()) QTimer::singleShot(0, this, &MainWindow::placeNextFile);
    loadShow(s);
    layersPanel_->setSession(s);
    if (lastCanvas_) layersPanel_->setPixelStretch(lastCanvas_->viewStretch());
    channelsPanel_->setSession(s);
    historyPanel_->setSession(s);
    navigatorPanel_->setCanvas(currentCanvas());
    histogramPanel_->setSession(s);
    notesPanel_->setSession(s);
    timelinePanel_->setSession(s);
    layerCompsPanel_->setSession(s);
    characterStylesPanel_->setSession(s);
    paragraphStylesPanel_->setSession(s);
    pathsPanel_->setSession(s);
    symmetryChanged();
    optionsBar_->showCount(s ? &s->doc() : nullptr);
    showSelectedNote();
    syncArtboardOptions();
    updateProperties();
    if (CanvasWidget* c = currentCanvas()) {
        c->toolChanged();
        c->takeTextEdit();
    }
    syncTextOptions(); // le texte actif de ce document, à sa résolution
    updateWindowTitle();
    updateStatus();
    updateActions();
    updateTaskBar();
}

void MainWindow::showProperties()
{
    showPanel(QStringLiteral("properties"));
}

int MainWindow::pasteboardSlot(const Session* s) const
{
    if (s)
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).artboard) return 3; // un plan de travail : sa couleur, quel que soit l'écran
    return screenMode_;
}

void MainWindow::applyPasteboards()
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) {
            c->setPasteboard(prefs_.pasteboardColor(pasteboardSlot(c->session())));
            c->setBorder(static_cast<CanvasWidget::Border>(prefs_.canvasBorder[static_cast<size_t>(pasteboardSlot(c->session()))]));
            c->setScreenMode(screenMode_);
        }
}

void MainWindow::setPasteboardChoice(int choice)
{
    prefs_.pasteboard[static_cast<size_t>(pasteboardSlot(currentSession()))] = choice;
    prefs_.save();
    applyPasteboards();
}

// Clic droit du Dégradé dans l'image : ses paramètres prédéfinis, là où l'outil peut dessiner
bool MainWindow::gradientRightClickPicks() const
{
    const CanvasWidget* canvas = currentCanvas();
    if (!canvas) return false;
    const Session* s = canvas->session();
    const img::Document& d = s->doc();
    const img::PixelFormat& f = d.color.format;
    using M = img::ColorMode;
    const img::Layer* l = d.activeLayer();
    if ((f.mode != M::Rgb && f.mode != M::Cmyk && f.mode != M::Grayscale) || (f.sample != img::SampleType::U8 && f.sample != img::SampleType::U16) || !l) return false;
    const int at = d.active();
    const bool mask = s->editingMask() && !s->editingFilterMask();
    const bool target = s->alphaTarget() < 0 && !s->inQuickMask() && !s->editingVectorMask() && s->allColorsTargeted() && (!s->editingMask() || (mask && l->fill));
    if (target && img::artboardOf(d, at) < 0) return !canvas->liveGradientForced(); // un calque Dégradé se retouche sur l'image
    return l->hasPixels() && !l->text && !l->shape && !l->smart && !l->fill && d.shown(at) && (l->background || l->allLocks() == 0);
}

// Barre d'espace tenue : la Main, ou le Zoom avec Ctrl ou Alt. Une transformation et une saisie gardent leur menu
// (PhotoCraft #11271, #20622)
std::optional<Tool> MainWindow::heldViewTool() const
{
    const CanvasWidget* canvas = currentCanvas();
    if (!canvas || !canvas->spaceHeld() || canvas->isTransforming() || canvas->isEditingText() || canvas->isPuppetWarping() || canvas->isPerspectiveWarping()) return std::nullopt;
    return canvas->menuModifiers & (Qt::ControlModifier | Qt::AltModifier) ? Tool::Zoom : Tool::Hand;
}

// Hors de l'image, le clic droit donne les couleurs du tour (outils et règle de PhotoCraft)
bool MainWindow::pasteboardMenuAt(QPointF docPos) const
{
    const CanvasWidget* canvas = currentCanvas();
    if (!canvas || canvas->isTransforming()) return false;
    const QRectF image(canvas->session()->docRect());
    if (docPos.x() >= image.left() && docPos.y() >= image.top() && docPos.x() < image.right() && docPos.y() < image.bottom()) return false;
    switch (heldViewTool().value_or(tools_.tool)) {
    case Tool::FreeformPen: case Tool::CurvaturePen: case Tool::AddAnchorPoint: case Tool::DeleteAnchorPoint: case Tool::ConvertPoint:
    case Tool::DirectSelection: case Tool::ColorReplacement: case Tool::AdjustmentBrush: case Tool::BackgroundEraser:
    case Tool::Healing: case Tool::SelectionBrush: return false;
    default: return true;
    }
}

bool MainWindow::againNeedsPixels() const
{
    const CanvasWidget* c = currentCanvas();
    const auto& last = tools_.lastTransform;
    if (!c || !last || !last->quad || last->warp) return false;
    const Session* s = c->session();
    if (tools_.turnFor(s, s->docRect().size()) || c->pathTransformTarget() || s->maskTransformTarget() || s->alphaTarget() >= 0 || s->inQuickMask() || s->editingVectorMask())
        return false;
    const auto h = last->docProjection();
    if (!h || std::hypot(h->m[6], h->m[7]) < 1e-9) return false;
    std::vector<int> targets = s->transformMembers();
    if (targets.empty() && s->doc().activeLayer()) targets.push_back(s->doc().active());
    return std::ranges::any_of(targets, [s](int i) { return bool(s->doc().layer(i).text); });
}

QString MainWindow::greyedReason(const QString& id) const
{
    const CanvasWidget* c = currentCanvas();
    if (!c) return tr("aucun document n'est ouvert");
    QStringList steps;
    if (c->cropPending() || c->perspectiveQuad()) steps << tr("validez ou annulez d'abord le recadrage en cours");
    else if (c->isTransforming()) steps << tr("validez ou annulez d'abord la transformation en cours");
    else if (c->isEditingText()) steps << tr("terminez d'abord la saisie du texte");
    const img::Document& doc = c->session()->doc();
    if (const img::Layer* l = doc.activeLayer(); l && l->background && !doc.hasSelection() && id == QLatin1String("edit.contentAwareScale"))
        steps << tr("convertissez l'arrière-plan par Calque › Nouveau › Calque d'après l'arrière-plan");
    if (doc.color.format.mode == img::ColorMode::Bitmap && bitmapRefuses(id)) steps << tr("elle n'existe pas en mode Bitmap (convertissez l'image en niveaux de gris)");
    return steps.isEmpty() ? tr("elle ne s'applique pas à l'état actuel du document") : steps.join(tr(", puis "));
}

bool MainWindow::saysGreyed(QKeyCombination key)
{
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return false;
    const QKeySequence pressed(key);
    QString id; // deux commandes grisées de même touche : toujours la même des deux
    for (auto it = commands_.cbegin(); it != commands_.cend(); ++it)
        if (!it.value()->isEnabled() && it.value()->shortcuts().contains(pressed) && (id.isEmpty() || it.key() < id)) id = it.key();
    if (id.isEmpty()) return false;
    QString name = commands_[id]->text().remove(QLatin1Char('&'));
    while (name.endsWith(QChar(0x2026)) || name.endsWith(QLatin1Char('.'))) name.chop(1);
    statusBar()->showMessage(tr("« %1 » n'est pas disponible : %2.").arg(name, greyedReason(id)), 5000);
    return true;
}

bool MainWindow::refusesHiddenTransform()
{
    const Session* s = idleSession();
    if (!s || !s->hiddenForTransform()) return false;
    statusBar()->showMessage(tr("Cette commande n'est pas disponible : le calque visé est masqué."), 5000);
    return true;
}

// Double-clic sur un texte avec un autre outil, ou sur sa vignette : la saisie prend l'outil Texte et rend l'outil d'avant une
// fois validée ou annulée (PhotoCraft #5528, edit_active)
void MainWindow::editTextFrom(CanvasWidget* canvas, int layer, std::optional<QPointF> at)
{
    const img::Document& d = canvas->session()->doc();
    if (layer < 0 || layer >= d.layerCount() || !d.layer(layer).text) return;
    if (canvas->isEditingText()) canvas->commitText(); // rend d'abord l'outil de la saisie précédente
    if (layer >= d.layerCount() || !d.layer(layer).text) return;
    const Tool before = tools_.tool;
    setTool(d.layer(layer).text->vertical ? Tool::VerticalType : Tool::Type);
    if (!canvas->editTextLayer(layer, at)) return setTool(before);
    if (before != tools_.tool) textReturn_ = {canvas->session(), before};
}

void MainWindow::returnTextTool(const CanvasWidget* canvas)
{
    if (!textReturn_ || textReturn_->first != canvas->session()) return;
    for (int i = 0; i < tabs_->count(); ++i) // la saisie a pu passer dans une autre vue du document
        if (const CanvasWidget* c = canvasAt(i); c && c->session() == canvas->session() && c->isEditingText()) return;
    const Tool before = std::exchange(textReturn_, std::nullopt)->second;
    if (tools_.tool == Tool::Type || tools_.tool == Tool::VerticalType) setTool(before);
}

void MainWindow::turnLayerOrBox(img::Turn turn)
{
    // Pendant la transformation manuelle, la boîte tourne ou se reflète (PhotoCraft : les préréglages changent la boîte)
    if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) {
        if (tools_.transform.warp || tools_.transform.puppet || tools_.transform.perspective || tools_.transform.contentAware) return;
        tools_.transform.preset(turn);
        c->update();
        emit c->transformChanged(); // la barre d'options et la barre des tâches suivent
        return;
    }
    if (refusesHiddenTransform()) return;
    // Un tracé visé par la Sélection de tracé ou directe tourne ou se reflète seul, en un état « Transformer le tracé »
    if (CanvasWidget* c = currentCanvas(); c && !c->isStroking() && (c->pathTransformTarget() || c->session()->turnsWorkPath())) {
        if (!c->turnPathPoints(turn) && !c->turnWorkPath(turn) && c->beginTransform()) {
            tools_.transform.preset(turn);
            c->commitTransform();
        }
        return;
    }
    Session* s = idleSession();
    if (!s) return;
    if (s->backgroundAmong()) {
        const bool flip = turn == img::Turn::FlipHorizontal || turn == img::Turn::FlipVertical;
        QMessageBox::critical(this, tr("Imagine"), flip ? tr("Symétrie impossible : le calque est verrouillé.") : tr("Rotation impossible : le calque est verrouillé."));
        return;
    }
    // Un lien vers l'arrière-plan refuse la rotation de 180° et la symétrie horizontale ; les autres passent (PhotoCraft #28317)
    if ((turn == img::Turn::Rotate180 || turn == img::Turn::FlipHorizontal) && s->linkedHeld(true)) {
        QMessageBox::critical(this, tr("Imagine"), turn == img::Turn::Rotate180 ? tr("Rotation impossible : des calques liés sont verrouillés.")
                                                                             : tr("Symétrie impossible : des calques liés sont verrouillés."));
        return;
    }
    if (const auto about = s->turnLayer(turn)) {
        tools_.rememberTurn(turn, about->first, about->second, s, s->docRect().size());
        updateActions(); // À nouveau reprend cette rotation, même là où une perspective ne se répète pas
    }
}

Session* MainWindow::idleSession() const
{
    if (forcedSession_) return forcedSession_;
    CanvasWidget* c = currentCanvas();
    return c && !c->isStroking() ? c->session() : nullptr;
}

// Le calcul se fait à part : la fenêtre se redessine, et rien d'autre ne touche au document avant le résultat ou Annuler (Échap)
void MainWindow::showWholeProgress(Session* session, const QString& label)
{
    QWidget* const over = QApplication::activeModalWidget(); // l'espace Remplissage d'après le contenu, qui attend
    auto* progress = new QProgressDialog(label, tr("Annuler"), 0, 0, over ? over : this);
    progress->setObjectName(QStringLiteral("wholeProgress"));
    progress->setWindowTitle(tr("Imagine"));
    progress->setWindowModality(Qt::ApplicationModal);
    connect(progress, &QProgressDialog::canceled, session, &Session::cancelLate);
    connect(progress, &QDialog::rejected, session, &Session::cancelLate); // Échap peut fermer la boîte sans passer par le bouton
    const auto end = [progress, session] {
        progress->disconnect(session);
        progress->hide();
        progress->deleteLater();
    };
    connect(session, &Session::wholeEnded, progress, end);
    connect(session, &QObject::destroyed, progress, &QObject::deleteLater);
    progress->show();
}

void MainWindow::imageSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const auto choice = askImageSize(this, s->doc(), prefs_, img::atn::imageSize(actionsPanel_->takeSettings()))) {
        actionsPanel_->recordSettings({img::atn::value(choice->asked)});
        s->resizeImage(choice->width, choice->height, choice->method, choice->resolution, choice->scaleStyles, choice->asked.noise);
    }
}

void MainWindow::canvasSizeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto given = img::atn::canvasSize(actionsPanel_->takeSettings());
    auto choice = askCanvasSize(this, s->doc(), prefs_, given);
    if (!choice) return;
    actionsPanel_->recordSettings({img::atn::value(choice->asked)});
    if (choice->rect == s->docRect()) return;
    const QRect* r = &choice->rect;
    QColor fill;
    switch (choice->color) {
    case CanvasColor::Foreground: fill = tools_.foreground; break;
    case CanvasColor::Background: fill = tools_.background; break;
    case CanvasColor::White: fill = Qt::white; break;
    case CanvasColor::Black: fill = Qt::black; break;
    case CanvasColor::Gray: fill = QColor(128, 128, 128); break;
    case CanvasColor::Other:
        fill = ColorPickerDialog::getColor(given && given->color == 'c' ? QColor::fromRgbF(given->custom[0], given->custom[1], given->custom[2]) : tools_.background, this, tr("Couleur d'arrière-plan de la zone de travail"));
        if (!fill.isValid()) return;
        choice->asked.custom = {fill.red() / 255.0f, fill.green() / 255.0f, fill.blue() / 255.0f};
        actionsPanel_->recordSettings({img::atn::value(choice->asked)});
        break;
    }
    // Comme Photoshop : prévenir avant de couper une partie de l'image
    if (r->width() < s->doc().width() || r->height() < s->doc().height()) {
        const auto answer = QMessageBox::warning(this, tr("Imagine"),
                                                 tr("La nouvelle zone de travail est plus petite que l'actuelle : l'image sera en partie rognée."),
                                                 QMessageBox::Ok | QMessageBox::Cancel);
        if (answer != QMessageBox::Ok) return;
    }
    s->resizeCanvas(*r, toRgba8(fill));
}

void MainWindow::trimDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const auto choice = askTrim(this, s->trimTransparentRefused());
    if (choice) s->trim(choice->basis, choice->sides);
}

// Aplatir abandonne les calques masqués : la commande demande d'abord, jamais un script (PhotoCraft #30584)
void MainWindow::flattenImage()
{
    Session* s = idleSession();
    if (!s) return;
    const bool played = scriptDepth_ > 0 || (actionsPanel_ && actionsPanel_->playing());
    if (s->doc().layerCount() > 1 && s->hasHiddenLayers() && !played && !QSettings().value(QStringLiteral("layers/skipFlattenHidden")).toBool()) {
        QMessageBox box(QMessageBox::Warning, tr("Aplatir l'image"), tr("Aplatir l'image abandonne ses calques masqués. L'aplatir quand même ?"),
                        QMessageBox::Ok | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("flattenHiddenAsk"));
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        if (box.exec() != QMessageBox::Ok) return;
        if (skip->isChecked()) QSettings().setValue(QStringLiteral("layers/skipFlattenHidden"), true);
    }
    s->flatten();
}

void MainWindow::stampLayers(bool visible)
{
    if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) return statusBar()->showMessage(tr("Terminez d'abord la transformation en cours."), 5000);
    else if (c && c->isEditingText()) c->commitText();
    Session* s = idleSession();
    if (!s) return;
    s->finishLate();
    QString why = tr("Impossible d'estampiller : aucun calque n'est visible.");
    if (visible ? s->stampVisible() : s->stampDown(&why)) return recorder::add({.kind = visible ? recorder::Kind::StampVisible : recorder::Kind::StampDown});
    statusBar()->showMessage(why, 5000);
}

// Rotation de l'image ne fait rien sous la boîte de transformation, qui resterait en place (PhotoCraft #30410)
Session* MainWindow::sessionToTurn()
{
    if (CanvasWidget* c = currentCanvas(); c && c->isTransforming()) {
        statusBar()->showMessage(tr("Terminez d'abord la transformation en cours."), 5000);
        return nullptr;
    }
    return idleSession();
}

void MainWindow::rotateDialog()
{
    Session* s = sessionToTurn();
    if (!s) return;
    // La boîte propose l'angle qui redresse la ligne de la Règle, au centième (PhotoCraft #660, #12035)
    double start = 0;
    if (const CanvasWidget* c = currentCanvas(); c && c->session() == s && c->ruler()) {
        const QPointF a = c->ruler()->start, b = c->ruler()->end;
        if (const double turn = img::straightenAngle({a.x(), a.y()}, {b.x(), b.y()}); std::isfinite(turn)) start = std::round(turn * 100) / 100;
    }
    if (const auto angle = askRotation(this, start)) s->rotateImage(*angle, s->docColor(toRgba8(tools_.background)), tools_.imageInterpolation);
}

void MainWindow::modifySelection(int kind, const char* key, const QString& title, const QString& label, double min, double max, int decimals,
                                 bool boundsOption)
{
    Session* s = idleSession();
    if (!s || !s->doc().hasSelection()) return;
    // Comme Photoshop, la boîte reprend les dernières valeurs
    QSettings settings;
    const QString base = QStringLiteral("select/") + QLatin1String(key);
    ModifyChoice current{settings.value(base + QStringLiteral("/value"), kind == static_cast<int>(Session::Modify::Feather) ? 2.0 : 1.0).toDouble(),
                         settings.value(base + QStringLiteral("/bounds"), false).toBool()};
    const auto choice = askSelectionModify(this, title, label, min, max, decimals, current, boundsOption);
    if (!choice) return;
    settings.setValue(base + QStringLiteral("/value"), choice->value);
    settings.setValue(base + QStringLiteral("/bounds"), choice->atCanvasBounds);
    s->modifySelection(static_cast<Session::Modify>(kind), choice->value, choice->atCanvasBounds);
    if (kind == static_cast<int>(Session::Modify::Feather)) warnIfOutlineHidden(this, s->doc().selection());
}

// ---------------------------------------------------------------- transformation manuelle

void MainWindow::startTransform(int mode, bool controls)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    // Transformation libre du tracé : le tracé choisi seul, quel que soit le calque (PhotoCraft free_transform_path)
    if (!c->isTransforming() && c->pathTransformTarget()) {
        c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode));
        return;
    }
    // Avec un autre outil, celui choisi dans le panneau Tracés ; les poignées de l'outil Déplacement gardent le calque (#29673)
    if (!controls && c->panelPathTarget()) {
        c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode), false, true);
        return;
    }
    if (!c->isTransforming() && refusesHiddenTransform()) return;
    // Un calque que seul un lien emporte est verrouillé : la Transformation manuelle refuse, Homothétie pour l'arrière-plan
    // seulement ; les autres commandes et les poignées de l'outil Déplacement s'ouvrent (PhotoCraft #28317)
    if (const auto m = static_cast<CanvasWidget::TransformMode>(mode); !c->isTransforming() && !controls &&
        (m == CanvasWidget::TransformMode::Free || m == CanvasWidget::TransformMode::Scale) && c->session()->linkedHeld(m == CanvasWidget::TransformMode::Scale)) {
        QMessageBox::critical(this, tr("Imagine"), m == CanvasWidget::TransformMode::Free ? tr("Impossible d'exécuter la commande Transformation manuelle : des calques liés sont verrouillés.")
                                                                                         : tr("Transformation impossible : des calques liés sont verrouillés."));
        return;
    }
    if (!controls && !convertVideoForTransform()) return; // les poignées transforment son image telle quelle (PhotoCraft #27189)
    // Un groupe ou plusieurs calques : tous leurs calques se transforment
    if (const std::vector<int> many = c->session()->transformMembers(); !c->isTransforming() && !many.empty()) {
        // La Déformation ne prend qu'un calque (PhotoCraft #18500, #25371) : la commande est grisée, le raccourci ne fait rien
        if (mode == int(CanvasWidget::TransformMode::Warp)) return;
        if (!canTransform(c->session(), false, mode)) return;
        if (!c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode)))
            QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : les calques sont vides."));
        else noticeSmartFilters(c);
        return;
    }
    if (mode == int(CanvasWidget::TransformMode::Warp) && !c->isTransforming() && !c->pathTransformTarget() && c->session()->linkedToBackground()) return;
    if (!c->isTransforming() && !canTransform(c->session())) return;
    const bool open = c->isTransforming();
    if (!c->beginTransform(static_cast<CanvasWidget::TransformMode>(mode)))
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : le calque ou la zone sélectionnée est vide."));
    else if (!open) noticeSmartFilters(c);
}

// Ctrl+Alt+T, sans article de menu : la boîte s'ouvre sur une copie des calques choisis ou, d'une sélection, de ses pixels ;
// Échap retire la copie, valider n'ajoute qu'un état. Un calque lié n'est pas copié : la boîte prend tous ceux du lien
// (PhotoCraft #352, #11243)
void MainWindow::startTransformCopy()
{
    CanvasWidget* c = currentCanvas();
    Session* s = idleSession();
    if (!c || !s || c->isStroking() || c->isTransforming() || !s->doc().hasActive()) return;
    if (c->pathTransformTarget() && s->toolPath() != Session::kLayerPath) return; // un tracé seul n'a pas de calque à copier
    if (!s->doc().hasSelection() && !s->maskTransformTarget() && (s->linkedToBackground() || s->movedBlocks().size() > s->doc().selectedBlocks().size()))
        return startTransform(int(CanvasWidget::TransformMode::Free));
    if (refusesHiddenTransform()) return;
    if (!s->stageCopy()) {
        if (s->doc().hasSelection())
            QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Impossible d'exécuter la commande : la zone sélectionnée est vide."));
        return;
    }
    if (!canTransform(s)) return s->finishPlacement(false);
    if (!c->beginTransform()) {
        s->finishPlacement(false);
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de transformer : le calque ou la zone sélectionnée est vide."));
        return;
    }
    noticeSmartFilters(c);
}

// Ctrl+Alt+Maj+T : la dernière transformation, répétée sur une copie, en un état ; refusée, elle ne laisse pas de copie
void MainWindow::repeatTransformCopy()
{
    CanvasWidget* c = currentCanvas();
    Session* s = idleSession();
    if (!c || !s || c->isStroking() || c->isTransforming() || !s->doc().hasActive() || c->pathTransformTarget()) return;
    const bool turned = tools_.turnFor(s, s->docRect().size()).has_value();
    if ((!turned && !tools_.lastTransform) || againNeedsPixels() || refusesHiddenTransform() || !s->stageCopy(true)) return;
    if (!canTransform(s, true)) return s->finishPlacement(false);
    if (turned ? c->repeatTurn() : c->repeatTransform(*tools_.lastTransform)) return;
    s->finishPlacement(false);
    statusBar()->showMessage(tr("Rien à transformer : le calque ou la sélection est vide."), 5000);
}

// Les filtres dynamiques sont désactivés pendant l'aperçu (PhotoCraft #17909, #21137) ; sous un bouton tenu, l'avis attend
// le relâchement
void MainWindow::noticeSmartFilters(CanvasWidget* c)
{
    const auto notice = c->session()->transformFilterNotice();
    if (!c->holdFilterNotice(int(notice))) showFilterNotice(int(notice));
}

void MainWindow::showFilterNotice(int notice)
{
    const QString key = QStringLiteral("dialogs/transformFiltersSkip");
    const auto kind = static_cast<Session::FilterNotice>(notice);
    if (kind == Session::FilterNotice::None || QSettings().value(key).toBool()) return;
    const QString text =
        kind == Session::FilterNotice::One
            ? tr("Ce calque a des filtres dynamiques. Ils sont désactivés pendant l'aperçu et appliqués à nouveau à la validation de la transformation.")
        : kind == Session::FilterNotice::Group
            ? tr("Ce groupe contient des calques avec des filtres dynamiques. Les filtres sont désactivés pendant l'aperçu et appliqués à nouveau à la validation de la transformation.")
            : tr("Certains des calques à transformer ont des filtres dynamiques. Ils sont désactivés pendant l'aperçu et appliqués à nouveau à la validation de la transformation.");
    auto* box = new QMessageBox(QMessageBox::Information, tr("Transformation manuelle"), text, QMessageBox::Ok, this);
    box->setObjectName(QStringLiteral("transformFiltersNotice"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box->setCheckBox(skip);
    connect(box, &QDialog::finished, this, [skip, key] {
        if (skip->isChecked()) QSettings().setValue(key, true);
    });
    box->open();
}

// Déformation › Grille : une autre taille remplace une grille modifiée par une grille plane, après une question
// (PhotoCraft #27835) ; une grille plane, celle d'un carreau et un style ne demandent rien et gardent leur forme
void MainWindow::changeWarpGrid(int columns, int rows)
{
    CanvasWidget* c = currentCanvas();
    if (!c || !tools_.transform.warp) return;
    const QString key = QStringLiteral("dialogs/warpGridDiscardSkip");
    if (tools_.transform.warpGridLoses(size_t(columns), size_t(rows)) && !QSettings().value(key).toBool()) {
        QMessageBox box(QMessageBox::Warning, tr("Déformation"),
                        tr("La nouvelle grille part à plat : les modifications apportées à la déformation sont perdues. Continuer ?"),
                        QMessageBox::Ok | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("warpGridDiscard"));
        box.setDefaultButton(QMessageBox::Ok);
        box.button(QMessageBox::Ok)->setText(tr("OK"));
        box.button(QMessageBox::Cancel)->setText(tr("Annuler"));
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        const QPointer<CanvasWidget> asked = c;
        const bool ok = box.exec() == QMessageBox::Ok;
        if (!ok || !asked || asked != currentCanvas() || !tools_.transform.warp) {
            optionsBar_->refresh(); // la liste montre à nouveau la grille gardée
            return;
        }
        if (skip->isChecked()) QSettings().setValue(key, true);
    }
    c->setWarpGrid(columns, rows);
}

// Edition › Echelle basée sur le contenu : une boîte de transformation sans rotation ; les pixels passent à la
// nouvelle taille par coutures à la validation (règles de PhotoCraft)
void MainWindow::startContentAwareScale()
{
    CanvasWidget* c = currentCanvas();
    Session* s = idleSession();
    if (!c || !s || c->isStroking() || !canPaint(s)) return;
    QStringList channels;
    for (const img::AlphaChannel& ch : s->doc().channels) channels << QString::fromStdString(ch.name);
    optionsBar_->setAlphaChannels(channels);
    if (!c->beginContentAwareScale())
        QMessageBox::information(this, tr("Imagine"), tr("Impossible de mettre à l'échelle : le calque ou la zone sélectionnée est vide."));
    else c->setFocus(Qt::OtherFocusReason); // Échap atteint la boîte même depuis le panneau Calques (PhotoCraft #30941)
}

// Edition › Transformation › Fractionner… : commence la déformation au besoin, puis arme le fractionnement
void MainWindow::splitWarp(int how)
{
    CanvasWidget* c = currentCanvas();
    if (!c) return;
    if (!c->isTransforming()) {
        startTransform(int(CanvasWidget::TransformMode::Warp));
        if (!c->isTransforming()) return;
    }
    c->warpSplit(static_cast<img::WarpSplit>(how));
    updateActions();
}

void MainWindow::addMask(int kind)
{
    Session* s = idleSession();
    if (s && s->addMask(static_cast<Session::MaskKind>(kind))) updateActions();
}

void MainWindow::addDynamicMask(int kind)
{
    Session* s = idleSession();
    if (s && s->addDynamicMask(static_cast<img::DynamicMask::Kind>(kind))) updateActions();
}

bool MainWindow::settleTransforms(CanvasWidget* except)
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i); c && c != except) {
            c->commitTransform();
            if (c->isTransforming()) {
                tabs_->setCurrentIndex(i);
                return false;
            }
            if (!except || c->session() != except->session()) c->commitText(false); // sinon la saisie passe dans la vue active (takeTextEdit)
            c->cancelContentMoveBox(); // la boîte de Transformer en cas de dépôt abandonne le déplacement (PhotoCraft)
        }
    return true;
}

namespace {

// Tant qu'une transformation est ouverte, un clic dans les champs de Propriétés › Transformation, qui se lisent sans se
// modifier, garde Entrée au panneau ; Échap annule toujours. Un clic ailleurs, un autre widget ou une autre fenêtre qui
// prend le clavier, ou le panneau masqué rendent Entrée à la boîte (PhotoCraft #18645)
class EnterHold final : public QObject {
public:
    // edits : les panneaux dont une action abandonne la boîte de Transformer en cas de dépôt
    EnterHold(CanvasWidget* canvas, PropertiesPanel* panel, std::vector<QPointer<QWidget>> edits, QObject* parent)
        : QObject(parent), view_(canvas), panel_(panel), edits_(std::move(edits)) { qApp->installEventFilter(this); }
    // Le filtre voit encore passer les évènements de la vue qui se détruit : elle n'est alors plus qu'un QWidget, et ses membres ont disparu
    CanvasWidget* canvas() const { return qobject_cast<CanvasWidget*>(view_.data()); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        const QPointer<CanvasWidget> shown = canvas();
        if (!shown) return false;
        if (shown->contentMoveBoxUp() && edits(o, e)) shown->cancelContentMoveBox(); // rend les pixels d'abord
        if (!panel_) return false;
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            if (!o->isWidgetType()) return false;
            const auto* press = static_cast<QMouseEvent*>(e);
            if (!panel_->overTransformFields(static_cast<QWidget*>(o), press->globalPosition().toPoint())) {
                shown->holdEnter = false;
            } else if (press->button() == Qt::LeftButton) {
                shown->holdEnter = true;
                // Les champs sont grisés : le clavier reste au document, pour Échap
                QTimer::singleShot(0, shown, [c = shown] {
                    if (!c || !c->holdEnter) return;
                    c->activateWindow();
                    c->setFocus();
                });
            }
            return false;
        }
        case QEvent::ShortcutOverride:
        case QEvent::KeyPress: {
            // Ctrl + A, les chiffres et Tab restent aussi au panneau : derrière la boîte, ils sélectionneraient tout, changeraient
            // l'opacité ou cacheraient les panneaux (PhotoCraft #25387)
            if (o != shown || !shown->holdEnter || !shown->isTransforming()) return false;
            const auto* key = static_cast<QKeyEvent*>(e);
            const auto mods = key->modifiers() & ~Qt::KeypadModifier;
            const bool digit = key->key() >= Qt::Key_0 && key->key() <= Qt::Key_9;
            const bool held = (digit && !(mods & ~Qt::ShiftModifier)) || (key->key() == Qt::Key_Tab && mods == Qt::NoModifier) ||
                              (key->key() == Qt::Key_A && mods == Qt::ControlModifier);
            if (!held) return false;
            e->accept();
            return true;
        }
        case QEvent::FocusIn:
            if (o->isWidgetType() && o != shown && !panel_->holdsTransformFields(static_cast<QWidget*>(o))) shown->holdEnter = false;
            return false;
        case QEvent::Hide:
            if (o == panel_) shown->holdEnter = false;
            return false;
        default: return false;
        }
    }

private:
    // L'action va-t-elle changer le document, le calque choisi ou l'état ? Faire défiler, non. Une boîte de dépôt n'a rien
    // posé : PhotoCraft laisse ces panneaux clairs et l'abandonne dès que le document change (cam_transform::cancel_stale)
    bool edits(QObject* o, QEvent* e) const
    {
        if (!o->isWidgetType()) return false;
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::ContextMenu:
        case QEvent::Drop: break;
        case QEvent::Wheel:
            if (!qobject_cast<QComboBox*>(o) && !qobject_cast<QAbstractSpinBox*>(o) && !qobject_cast<QAbstractSlider*>(o)) return false;
            break;
        case QEvent::KeyPress: {
            const int key = static_cast<QKeyEvent*>(e)->key();
            if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter || (key >= Qt::Key_Shift && key <= Qt::Key_ScrollLock)) return false;
            break;
        }
        default: return false;
        }
        const auto* w = static_cast<QWidget*>(o);
        return !qobject_cast<const QScrollBar*>(w) &&
               std::ranges::any_of(edits_, [w](const QPointer<QWidget>& panel) { return panel && (panel == w || panel->isAncestorOf(w)); });
    }

    QPointer<QWidget> view_;
    QPointer<PropertiesPanel> panel_;
    std::vector<QPointer<QWidget>> edits_;
};

// Pendant la saisie d'un texte, un clic sur un contrôle ne garde pas le clavier, où les lettres choisiraient un outil : une
// fois le bouton relâché et ce qu'il a ouvert refermé, elles vont de nouveau dans le texte. Un champ qui prend des lettres
// le garde jusqu'à Entrée ou Échap, un contrôle atteint par Tab le garde aussi (PhotoCraft #33033)
class TextKeys final : public QObject {
public:
    TextKeys(CanvasWidget* canvas, QObject* parent) : QObject(parent), canvas_(canvas) { qApp->installEventFilter(this); }
    CanvasWidget* canvas() const { return canvas_; }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: pressed_ = true; break;
        case QEvent::MouseButtonRelease: later(); break;
        case QEvent::Hide:
            if (!o->isWidgetType() || !static_cast<QWidget*>(o)->isWindow()) break;
            // Une liste refermée rend le clavier, même celle d'un champ
            if (o->inherits("QComboBoxPrivateContainer")) listClosed_ = true;
            later();
            break;
        case QEvent::KeyPress: {
            const int key = static_cast<QKeyEvent*>(e)->key();
            const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
            auto* field = QApplication::focusWidget();
            if ((!enter && key != Qt::Key_Escape) || !takesLetters(field) || (enter && holdsLines(field))) break;
            leaving_ = field;
            later();
            break;
        }
        default: break;
        }
        return false;
    }

private:
    static bool holdsLines(const QWidget* w) { return qobject_cast<const QTextEdit*>(w) || qobject_cast<const QPlainTextEdit*>(w); }
    static bool takesLetters(const QWidget* w)
    {
        const auto* list = qobject_cast<const QComboBox*>(w);
        return qobject_cast<const QLineEdit*>(w) || qobject_cast<const QAbstractSpinBox*>(w) || holdsLines(w) || (list && list->isEditable());
    }
    void later()
    {
        if (!std::exchange(waiting_, true)) QTimer::singleShot(0, this, [this] {
            waiting_ = false;
            settle();
        });
    }
    void settle()
    {
        if (!canvas_ || !canvas_->isEditingText() || QApplication::mouseButtons() != Qt::NoButton) return;
        if (QApplication::activePopupWidget() || QApplication::activeModalWidget()) return; // au retour, sa fermeture le dira
        QWidget* now = QApplication::focusWidget();
        if (now && !now->isVisible()) now = nullptr; // le champ d'une boîte qui vient de se fermer
        const bool left = leaving_ && leaving_ == now, back = std::exchange(listClosed_, false);
        leaving_ = nullptr;
        if (!std::exchange(pressed_, false) && !left) return;
        if (now == canvas_ || qobject_cast<CanvasWidget*>(now)) return;
        if (now && (qobject_cast<QDialog*>(now->window()) || (takesLetters(now) && !left && !back))) return;
        if (now && now->window() != canvas_->window()) canvas_->activateWindow();
        canvas_->setFocus(Qt::OtherFocusReason);
    }
    QPointer<CanvasWidget> canvas_;
    QPointer<QWidget> leaving_; // le champ quitté par Entrée ou Échap
    bool pressed_ = false, waiting_ = false, listClosed_ = false;
};

} // namespace

void MainWindow::watchTextKeys(CanvasWidget* canvas)
{
    auto* keys = static_cast<TextKeys*>(textKeys_);
    const bool mine = keys && keys->canvas() == canvas;
    if (canvas->isEditingText()) {
        if (mine) return;
        delete keys;
        textKeys_ = new TextKeys(canvas, this);
    } else if (mine) {
        keys->deleteLater(); // l'événement en cours peut passer par lui
        textKeys_ = nullptr;
    }
}

// Pendant la transformation, la barre d'options montre ses valeurs. Le panneau Calques n'en retient qu'une partie de son en-tête
// et ses lignes, et l'historique reste clair sans changer d'état (PhotoCraft #17889, #20038). La marionnette et la déformation
// de perspective n'en retiennent rien d'autre que les lignes, et la boîte de dépôt, rien du tout : une action l'abandonne.
void MainWindow::transformStateChanged()
{
    CanvasWidget* c = currentCanvas();
    const bool on = c && (c->isTransforming() || c->contentMoveBoxUp());
    if (auto* hold = static_cast<EnterHold*>(enterHold_); hold && (!on || hold->canvas() != c)) {
        qApp->removeEventFilter(hold);
        hold->deleteLater(); // l'événement en cours peut passer par lui
        enterHold_ = nullptr;
    }
    if (on && !enterHold_)
        enterHold_ = new EnterHold(c, propertiesPanel_, {QPointer<QWidget>(layersPanel_), QPointer<QWidget>(historyPanel_), QPointer<QWidget>(channelsPanel_), QPointer<QWidget>(pathsPanel_)}, this);
    layersPanel_->transformMoved();
    historyPanel_->setEnabled(!comparing());
    optionsBar_->refresh();
    optionsBar_->setContentMoveBox(c && c->contentMoveBoxUp());
    updateActions();
    if (propertiesPanel_) updatePropertiesTransform();
}

// Image › Recadrer : le document prend le rectangle englobant de la sélection, qui disparaît (PhotoCraft).
void MainWindow::cropToSelection()
{
    Session* s = idleSession();
    if (!s || !s->doc().hasSelection()) return;
    const img::Rect b = s->doc().selection().bounds();
    Session::CropOptions o;
    o.fitArtboard = false;
    o.keepSelection = true;
    o.fill = s->docColor(toRgba8(tools_.background));
    s->cropFrame({double(b.x), double(b.y), double(b.right()), double(b.bottom())}, o);
}

void MainWindow::editInfoOptions()
{
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("infoOptions"));
    dialog.setWindowTitle(tr("Options du panneau Informations"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* readings = new QFormLayout;
    std::array<QComboBox*, 2> modes;
    for (int k = 0; k < 2; ++k) {
        auto* combo = modes[k] = new QComboBox;
        combo->setObjectName(QStringLiteral("infoReadout%1").arg(k + 1));
        for (int i = 0; i < InfoPanel::ReadoutCount; ++i) combo->addItem(InfoPanel::readoutName(i));
        combo->setCurrentIndex(infoPanel_->readoutMode(k));
        readings->addRow(k ? tr("Seconde lecture de couleur") : tr("Première lecture de couleur"), combo);
    }
    auto* depth = new QComboBox;
    depth->setObjectName(QStringLiteral("infoDepth"));
    for (int i = 0; i < InfoPanel::DepthCount; ++i) depth->addItem(InfoPanel::depthName(i));
    depth->setCurrentIndex(infoPanel_->depth());
    readings->addRow(tr("Échelle des valeurs"), depth);
    auto* unit = new QComboBox;
    unit->setObjectName(QStringLiteral("infoUnit"));
    unit->addItems(Preferences::unitNames());
    unit->setCurrentIndex(prefs_.rulerUnit);
    readings->addRow(tr("Unités des règles"), unit);
    layout->addLayout(readings);

    // Même liste que la barre d'état, mais plusieurs lignes peuvent être visibles ensemble.
    auto* group = new QGroupBox(tr("Informations d’état"));
    auto* rows = new QGridLayout(group);
    const auto actions = infoButton_->menu()->actions();
    const int height = (static_cast<int>(actions.size()) + 1) / 2;
    std::vector<std::pair<StatusInfo, QCheckBox*>> boxes;
    for (QAction* action : actions) {
        const auto info = static_cast<StatusInfo>(action->data().toInt());
        auto* box = new QCheckBox(action->text());
        box->setObjectName(QStringLiteral("infoRow%1").arg(static_cast<int>(info)));
        box->setEnabled(info != StatusInfo::Exposure32); // un curseur de la barre d'état, pas une ligne du panneau
        box->setChecked(box->isEnabled() && infoRow(info));
        const int i = static_cast<int>(boxes.size());
        rows->addWidget(box, i % height, i / height);
        boxes.emplace_back(info, box);
    }
    layout->addWidget(group);
    auto* hints = new QCheckBox(tr("Afficher les astuces sur les outils"));
    hints->setObjectName(QStringLiteral("infoToolHints"));
    hints->setChecked(infoHints_);
    layout->addWidget(hints);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    for (int k = 0; k < 2; ++k) infoPanel_->setReadoutMode(k, modes[k]->currentIndex());
    infoPanel_->setDepth(depth->currentIndex());
    infoHints_ = hints->isChecked();
    infoRows_ = 0;
    for (const auto& [info, box] : boxes)
        if (box->isChecked()) infoRows_ |= 1 << static_cast<int>(info);
    QSettings settings;
    settings.setValue(QStringLiteral("info/toolHints"), infoHints_);
    settings.setValue(QStringLiteral("info/statusRows"), infoRows_);
    if (prefs_.rulerUnit != unit->currentIndex()) setRulerUnit(unit->currentIndex());
    else updateInfo();
}

void MainWindow::updateInfoStatus()
{
    QStringList lines;
    if (currentCanvas() && infoButton_) {
        for (const auto* action : infoButton_->menu()->actions()) {
            const auto info = static_cast<StatusInfo>(action->data().toInt());
            if (info == StatusInfo::DocumentSizes || info == StatusInfo::DocumentProfile || !infoRow(info) || info == StatusInfo::Exposure32) continue;
            lines << statusInfoText(info, currentCanvas());
        }
    }
    infoPanel_->setStatusRows(infoRow(StatusInfo::DocumentSizes), infoRow(StatusInfo::DocumentProfile), lines);
}

void MainWindow::updateInfoHint()
{
    const auto* c = currentCanvas();
    infoPanel_->setToolHint(infoHints_ && c ? c->infoHint() : QString());
}

void MainWindow::updateInfoPointer(std::optional<QPointF> docPos)
{
    Session* s = currentSession();
    InfoPanel::Sample sample;
    // La Pipette enfoncée : ses lectures sont vides et, hors de l'image, X et Y gardent leur dernière place (PhotoCraft
    // #27174, #27175)
    const CanvasWidget* held = currentCanvas();
    const bool sampling = held && held->eyedropperHeld();
    sample.quickMask = s && s->inQuickMask();
    if (sampling && held->hoverOutside()) return;
    // Dégradé en cours de tracé : le classique montre sa ligne, sans couleur ; un nouveau calque garde les valeurs du point
    // d'appui jusqu'au relâchement (PhotoCraft #17535)
    if (held && docPos) docPos = held->gradientPress().value_or(*docPos);
    const bool noColor = sampling || (held && (held->gradientLine() || held->readingWaits()));
    if (s && docPos) {
        const QPoint px(static_cast<int>(std::floor(docPos->x())), static_cast<int>(std::floor(docPos->y())));
        sample.position = *docPos;
        if (const auto g = held->draggedGuide()) sample.guide = {g->vertical, g->position};
        if (!noColor) {
            sample.color = s->sampleValues(px, {tools_.eyedropperSize, held->shownZoom()});
            sample.mask = s->quickMaskValue(px);
            // Mode Masque d'un document RVB 32 bits : la cellule CMJN lit le masque en noir seul (PhotoCraft #28223)
            if (const auto ink = sample.color ? s->quickMaskInk(px) : std::nullopt) {
                sample.color->cmyk = {0, 0, 0, *ink};
                sample.color->printable = true;
            }
            sample.entry = img::entryAt(s->doc(), px.x(), px.y());
        }
    }
    infoPanel_->setPointer(sample);
    updateInfoMeasure();
}

void MainWindow::updateInfoMeasure()
{
    // Outil Règle avec une règle tracée : angle et distances (PhotoCraft ruler_rows, analysis ruler_info)
    Session* s = currentSession();
    std::optional<InfoPanel::Measure> m;
    if (s && tools_.tool == Tool::Ruler && s->doc().ruler) {
        const img::Document::RulerLine& r = *s->doc().ruler;
        const double dx = r.x2 - r.x1, dy = r.y2 - r.y1;
        InfoPanel::Measure out;
        out.lengths = {std::hypot(dx, dy)};
        if (!r.protractor) {
            out.angle = std::atan2(-dy, dx) * 180 / M_PI; // sens trigonométrique, y vers le haut, de −180 à 180
            out.point = QPointF(r.x1, r.y1);
            out.size = QSizeF(dx, dy);
        } else {
            const double ex = r.px - r.x1, ey = r.py - r.y1;
            double a = std::abs((std::atan2(-dy, dx) - std::atan2(-ey, ex)) * 180 / M_PI);
            if (a > 180) a = 360 - a;
            out.angle = a;
            out.lengths.push_back(std::hypot(ex, ey));
            out.point = QPointF(r.px, r.py);
        }
        m = out;
    }
    // Dégradé classique en cours de tracé : sa fin, ses écarts, son angle et sa longueur (PhotoCraft #17535)
    if (const CanvasWidget* c = currentCanvas(); s && c && c->session() == s)
        if (const auto line = c->gradientLine())
            m = InfoPanel::Measure{.angle = std::atan2(-line->dy(), line->dx()) * 180 / M_PI, .lengths = {line->length()}, .point = line->p2(),
                                   .size = QSizeF(line->dx(), line->dy())};
    // Recadrage de perspective : la pente du bord du haut, dans le sens horaire (PhotoCraft #27203)
    if (const CanvasWidget* c = currentCanvas(); s && c && c->session() == s && tools_.tool == Tool::PerspectiveCrop && c->perspectiveQuad()) {
        const img::Quad& q = *c->perspectiveQuad();
        m = InfoPanel::Measure{.angle = std::atan2(q[1][1] - q[0][1], q[1][0] - q[0][0]) * 180 / M_PI, .lengths = {}, .point = {}, .size = {}};
    }
    const bool had = infoMeasured_;
    infoMeasured_ = m && m->point;
    infoPanel_->setMeasure(m);
    if (had && !infoMeasured_) updateInfo(); // la position et la taille reviennent au pointeur et à la sélection
}

// Pendant un glissement, seules L et H changent. Inutile de recalculer la taille du document
// et les échantillons de couleur. Le cadre se mesure sur ses deux côtés avant rotation (#3145).
void MainWindow::updateInfoSize()
{
    const Session* s = currentSession();
    const CanvasWidget* c = currentCanvas();
    std::optional<QSizeF> size;
    if (tools_.tool == Tool::Crop && c && c->session() == s) {
        size = c->cropRect().size();
    } else if (tools_.tool == Tool::PerspectiveCrop && c && c->session() == s && c->perspectiveQuad()) {
        size = c->perspectiveInfoSize(); // celle que donnerait la validation
    } else if (s && s->doc().hasSelection()) {
        const img::Rect b = s->doc().selection().bounds();
        size = QSizeF(b.w, b.h);
    } else if (c && c->session() == s) {
        size = c->layerMarqueeSize(); // le cadre de l'outil Déplacement qui choisit des calques (PhotoCraft #28548)
    }
    infoPanel_->setAreaSize(size);
}

void MainWindow::updateInfo()
{
    Session* s = currentSession();
    updateInfoHint();
    // Panneau Couleur et sélecteur : les encres du document, et le curseur N pour une couche alpha
    const std::shared_ptr<const img::CmykSpace> space = s && s->doc().color.format.mode == img::ColorMode::Cmyk ? s->doc().color.cmyk : nullptr;
    ColorPickerDialog::setCmyk(space);
    ColorPickerDialog::setLight(s && img::linearLight(s->doc().color.format));
    ColorPickerDialog::setLab(s && s->doc().color.format.mode == img::ColorMode::Lab && s->doc().color.format.sample != img::SampleType::F32);
    colorPanel_->setDocument(space, s && s->alphaTarget() >= 0 && !s->spotTarget());
    if (!s) {
        infoPanel_->setPointer({});
        infoPanel_->setAreaSize({});
        infoPanel_->setDocumentSizes({});
        infoPanel_->setSamplers({});
        histogramPanel_->setSamplers({});
        infoPanel_->setDocumentColor(nullptr);
        updateInfoStatus();
        return;
    }
    infoPanel_->setUnit(prefs_.rulerUnit, QSizeF(s->doc().width(), s->doc().height()), s->doc().resolution, QPointF(s->doc().rulerZero[0], s->doc().rulerZero[1]));
    updateInfoSize();
    infoPanel_->setDocumentSizes(s->documentSizes());
    infoPanel_->setDocumentColor(&s->doc().color);
    updateInfoStatus();
    // Les échantillonneurs gardent leurs valeurs tant que l'image à lire se compose
    if (const CanvasWidget* view = currentCanvas(); !view || s->samplers().empty() || tools_.hideColorSamplers || !view->readingWaits()) {
        std::vector<std::optional<img::Readout>> colors;
        if (!tools_.hideColorSamplers)
            for (const QPoint& p : s->samplers()) colors.push_back(s->sampleValues(p, tools_.eyedropperSize));
        infoPanel_->setSamplers(colors, tools_.hideColorSamplers ? std::vector<int>{} : s->samplerModes());
        histogramPanel_->setSamplers(colors);
    }
    if (infoMeasured_ || (tools_.tool == Tool::Ruler && s->doc().ruler)) updateInfoMeasure();
}

// Nom court de l'épreuve dans le titre de l'onglet
static QString proofName(const img::ViewColor& view)
{
    using enum img::ProofKind;
    switch (view.setup.kind) {
    case WorkingCmyk: return MainWindow::tr("CMJN");
    case CyanPlate: return MainWindow::tr("Cyan");
    case MagentaPlate: return MainWindow::tr("Magenta");
    case YellowPlate: return MainWindow::tr("Jaune");
    case BlackPlate: return MainWindow::tr("Noir");
    case CmyPlate: return MainWindow::tr("CMJ");
    case LegacyMacRgb: return QStringLiteral("Macintosh");
    case InternetSrgb: case MonitorRgb: return colorui::profileLabel(QStringLiteral("srgb")); // la description du profil (PhotoCraft #27962)
    case Protanopia: return MainWindow::tr("Protanopie");
    case Deuteranopia: return MainWindow::tr("Deutéranopie");
    case Custom: break;
    }
    return colorui::profileLabel(QString::fromStdString(view.setup.profile));
}

// Onglet comme dans Photoshop : « photo.jpg @ 33,3 % (Calque 1, RVB/8) * »
// printed : l'étiquette d'une impression, sans l'épreuve ni l'étirement de la vue (PhotoCraft #14142, #27921)
QString MainWindow::tabTitle(CanvasWidget* canvas, bool printed) const
{
    Session* s = canvas->session();
    const img::Layer* layer = s->doc().activeLayer();
    QString zoom = QLocale().toString(canvas->shownZoom() * 100, 'f', 1);
    if (zoom.endsWith(QLocale().decimalPoint() + QLatin1Char('0'))) zoom.chop(2);
    // Comme dans Photoshop : « (Calque 1, RVB/8) », ou « (Calque 1, Masque de fusion/8) » quand le masque est la cible
    // Couche ciblée dans le panneau Couches : « (Calque 1, Alpha 1/8) », « (Calque 1, Rouge/8) »
    const img::DocumentColor& color = !printed && s->converting() ? *s->converting() : s->doc().color;
    const int bits = img::sampleBytes(color.format.sample) * 8;
    // Le masque filtrant d'un objet dynamique porte son nom, sauf en 32 bits ; plusieurs calques choisis, sans masque ni couche
    // ciblés, n'en nomment aucun (PhotoCraft #28512)
    QString target = s->editingFilterMask() ? (bits < 32 ? tr("Masque filtrant") : QString()) : s->editingMask() ? tr("Masque de fusion") : QString(), dots;
    const bool several = s->doc().selectedLayers().size() > 1 && !s->editingMask() && s->allColorsTargeted();
    if (s->alphaTarget() < 0 && !s->allColorsTargeted()) { // une couche : son nom ; plusieurs : leurs initiales
        const QStringList names = colorChannelNames(s->doc().color.format.mode);
        QStringList some;
        for (int c = 0; c < names.size(); ++c)
            if (s->colorTarget() & 1 << c) some << names[c];
        if (some.size() == 1) target = some[0];
        else if (!some.isEmpty()) { // la première, suivie de points (PhotoCraft #28561)
            target = some[0];
            dots = QStringLiteral("…");
        }
    }
    // « RVB/8 » ; « RVB/8* » : le profil du document n'est pas l'espace de travail
    if (color.format.mode == img::ColorMode::Multichannel && target.isEmpty() && !s->doc().channels.empty()) target = QString::fromStdString(s->doc().channels.front().name);
    const bool mask = s->editingMask();
    // Un recadrage en cours montre son aperçu, en 8 bits quelle que soit la profondeur (PhotoCraft #17662)
    const bool crop = canvas->cropPending() && !tools_.crop.classic && target.isEmpty() && !mask && !s->editingFilterMask() && s->alphaTarget() < 0
                      && s->allColorsTargeted() && (color.format.mode == img::ColorMode::Rgb || color.format.mode == img::ColorMode::Lab);
    img::DocumentColor shown = color;
    if (crop) shown.format.sample = img::SampleType::U8;
    target = target.isEmpty() ? colorui::modeAndDepth(shown) : QStringLiteral("%1/%2").arg(target).arg(bits) + dots;
    if (!mask && color.format.mode == img::ColorMode::Rgb && color.format.sample != img::SampleType::F32 && img::differsFromWorking(color)) target += QLatin1Char('*');
    // Couleurs d'épreuve : son nom suit le mode et la profondeur de l'image entière, sauf dans l'aperçu d'un recadrage
    // (PhotoCraft #27962)
    if (!printed && !crop && canvas->proofColors() && !mask && !s->editingFilterMask() && s->alphaTarget() < 0 && s->allColorsTargeted()) target += QLatin1Char('/') + proofName(canvas->viewColor());
    if (!printed && s->converting()) target += QLatin1Char('/') + tr("Aperçu");
    // L'arrière-plan n'est nommé que parmi d'autres calques, l'image entière pour cible (PhotoCraft #27816)
    const bool unnamed = layer && layer->background && !mask && !s->editingFilterMask() && (s->doc().layerCount() == 1 || !s->allColorsTargeted());
    // Seule la vue étirée porte la mention, jamais le nom du document imprimé (PhotoCraft #27921).
    QString modified;
    if (!printed && canvas->viewStretch() != 1.) modified = QLatin1Char(' ') + tr("[mis à l'échelle]");
    if (s->isModified()) modified += QStringLiteral(" *");
    if (!printed && savingLate(s)) modified += QStringLiteral(" – ") + tr("Enregistrement…"); // (PhotoCraft #3389)
    // Toutes les encres d'un document Multicouche : la première, suivie de points (PhotoCraft #28473)
    if (const int k = s->alphaTarget(); k >= 0) {
        // Le calque actif vient d'abord, sauf l'arrière-plan ; en Couleurs indexées, le Masque n'a pas de profondeur (PhotoCraft
        // #6660, #19009)
        const img::AlphaChannel& channel = s->doc().channels[static_cast<size_t>(k)];
        const QString name = QString::fromStdString(channel.name), named = layer && !layer->background ? QString::fromStdString(layer->name) + QStringLiteral(", ") : QString();
        if (channel.quickMask && color.format.mode == img::ColorMode::Indexed) return tr("%1 @ %2 % (%3)%4").arg(viewTitle(canvas), zoom, named + name, modified);
        return tr("%1 @ %2 % (%3/%4)%5").arg(viewTitle(canvas), zoom, named + name, QString::number(bits) + (s->allInks() ? QStringLiteral("…") : QString()), modified);
    }
    return !crop && (several || unnamed) ? tr("%1 @ %2 % (%3)%4").arg(viewTitle(canvas), zoom, target, modified)
                                        : tr("%1 @ %2 % (%3, %4)%5").arg(viewTitle(canvas), zoom, crop ? tr("Aperçu du recadrage") : layer ? QString::fromStdString(layer->name) : QString(), target, modified);
}

void MainWindow::updateTabTitle(CanvasWidget* canvas)
{
    if (area_->indexOf(canvas) < 0) return;
    area_->setTitle(canvas, tabTitle(canvas, false));
    if (canvas == currentCanvas()) updateWindowTitle();
}

void MainWindow::syncCropPreview()
{
    CanvasWidget* c = currentCanvas();
    optionsBar_->setPerspectivePending(c && c->perspectiveCropPending());
    optionsBar_->setCropPending(c && (c->cropPending() || c->cropTrims()), c && c->cropPending()); // PhotoCraft, commits_shown et can_reset
    const bool on = c && c->cropPending() && !tools_.crop.classic;
    const Session* s = on ? c->session() : nullptr;
    bool background = false;
    if (on && c->cropDeletes())
        for (const img::Layer& l : s->doc().layers()) background |= l.background;
    // 0 : les calques ; 1 : l'aperçu ; 2 : l'aperçu et l'arrière-plan
    const int state = !on ? 0 : background ? 2 : 1;
    if (std::exchange(cropPreviewState_, state) == state && layersPanel_->cropPreview() == on) return;
    if (on) layersPanel_->setCropPreview(true, c->session()->thumbnail(96), background ? std::optional(tools_.background) : std::nullopt);
    else layersPanel_->setCropPreview(false);
    if (c) updateTabTitle(c);
}

QMenu* MainWindow::statusMenu(QWidget* button, std::function<CanvasWidget*()> view)
{
    auto* menu = new QMenu(button);
    auto* group = new QActionGroup(menu);
    const std::pair<StatusInfo, QString> items[] = {
        {StatusInfo::DocumentSizes, tr("Tailles du document")},         {StatusInfo::DocumentProfile, tr("Profil du document")},
        {StatusInfo::DocumentDimensions, tr("Dimensions du document")}, {StatusInfo::MeasurementScale, tr("Échelle de mesure")},
        {StatusInfo::ScratchSizes, tr("Tailles du disque de travail")}, {StatusInfo::Efficiency, tr("Efficacité")},
        {StatusInfo::Timing, tr("Durée")},                              {StatusInfo::CurrentTool, tr("Outil actif")},
        {StatusInfo::Exposure32, tr("Exposition 32 bits")},             {StatusInfo::SaveProgress, tr("Progression de l'enregistrement")},
        {StatusInfo::SmartObjects, tr("Objets dynamiques")},            {StatusInfo::LayerCount, tr("Nombre de calques")}};
    for (const auto& [info, label] : items) {
        QAction* a = menu->addAction(label);
        a->setData(static_cast<int>(info));
        a->setCheckable(true);
        a->setActionGroup(group);
        connect(a, &QAction::triggered, this, [this, info, view] { setStatusInfo(info, view()); });
    }
    connect(menu, &QMenu::aboutToShow, this, [this, menu, view] {
        for (QAction* a : menu->actions()) a->setChecked(a->data().toInt() == static_cast<int>(statusInfoOf(view())));
    });
    return menu;
}

// Chaque document garde la sienne ; un nouveau document prend la dernière choisie (PhotoCraft #27867)
MainWindow::StatusInfo MainWindow::statusInfoOf(const CanvasWidget* c) const
{
    return c && c->session()->statusItem >= 0 ? static_cast<StatusInfo>(c->session()->statusItem) : statusInfo_;
}

void MainWindow::setStatusInfo(StatusInfo info, CanvasWidget* view)
{
    if (!view) view = currentCanvas();
    if (view) view->session()->statusItem = static_cast<int>(info);
    statusInfo_ = info;
    QSettings().setValue(QStringLiteral("status/info"), static_cast<int>(info));
    updateStatus();
}

namespace {
// Taille en mémoire à la façon de Photoshop : « 22,9M », « 512,0K »
QString psBytes(double bytes)
{
    if (bytes <= 0) return MainWindow::tr("0 octet");
    if (bytes >= 1024.0 * 1024 * 1024) return QLocale().toString(bytes / (1024.0 * 1024 * 1024), 'f', 2) + QStringLiteral("G");
    if (bytes >= 1024.0 * 1024) return QLocale().toString(bytes / (1024.0 * 1024), 'f', 1) + QStringLiteral("M");
    return QLocale().toString(bytes / 1024.0, 'f', 1) + QStringLiteral("K");
}

} // namespace

QString MainWindow::statusInfoText() const
{
    return statusInfoText(statusInfoOf(currentCanvas()), currentCanvas());
}

QString MainWindow::statusInfoText(StatusInfo info, const CanvasWidget* c) const
{
    if (!c) return QString();
    const img::Document& d = c->session()->doc();
    switch (info) {
    case StatusInfo::DocumentSizes: {
        const auto [flat, layered] = c->session()->documentSizes();
        return tr("Doc : %1/%2").arg(psBytes(static_cast<double>(flat)), psBytes(static_cast<double>(layered)));
    }
    case StatusInfo::DocumentProfile:
        // Lab n'a pas besoin de profil : sans lui, il n'est pas « non marqué » (PhotoCraft #27848)
        if (!d.color.profile && d.color.format.mode == img::ColorMode::Lab) return colorui::modeAndDepth(d.color);
        return QStringLiteral("%1 (%2)").arg(d.color.profile ? QString::fromStdString(d.color.profile->description()) : tr("Non marqué"), colorui::modeAndDepth(d.color));
    case StatusInfo::DocumentDimensions:
        return tr("%1 px x %2 px (%3 ppp)").arg(d.width()).arg(d.height()).arg(QLocale().toString(d.resolution, 'f', d.resolution == std::floor(d.resolution) ? 0 : 2));
    case StatusInfo::MeasurementScale: {
        const img::MeasurementScale& m = d.scale;
        const QString text = tr("%1 %2 = %3 %4")
            .arg(QLocale().toString(m.pixelLength, 'g', 10), m.pixelLength == 1 ? tr("pixel") : tr("pixels"), QLocale().toString(m.logicalLength, 'f', 4),
                 QString::fromStdString(m.units));
        return m.isDefault() ? text : tr("Personnalisée (%1)").arg(text); // (PhotoCraft #27858)
    }
    case StatusInfo::ScratchSizes: {
        double used = 0;
        for (int t = 0; t < tabs_->count(); ++t)
            if (auto* w = canvasAt(t))
                for (int i = 0; i < w->session()->doc().layerCount(); ++i) {
                    const img::Rect b = w->session()->doc().layer(i).bounds();
                    used += static_cast<double>(b.w) * b.h * 4;
                }
        const double free = static_cast<double>(imageio::availableMemory());
        return tr("Travail : %1/%2").arg(psBytes(used), free > 0 ? psBytes(used + free) : QStringLiteral("—"));
    }
    case StatusInfo::Efficiency: return tr("Efficacité : 100 %");
    case StatusInfo::Timing: return lastDuration_ < 0 ? tr("Durée : —") : tr("%1 s").arg(QLocale().toString(lastDuration_, 'f', 1));
    case StatusInfo::CurrentTool: return toolName(tools_.tool);
    case StatusInfo::Exposure32: {
        if (d.color.format.sample != img::SampleType::F32) return tr("L'exposition n'agit qu'en 32 bits");
        const float exposure = c->viewColor().hdr.exposure;
        return c->viewColor().hdr.highlights ? tr("Compression des hautes lumières")
                                             : tr("Exposition : %1").arg((exposure > 0 ? QStringLiteral("+") : QString()) + QLocale().toString(exposure, 'f', 2));
    }
    case StatusInfo::SmartObjects: {
        // Comme Photoshop : les objets liés dont le fichier manque ou a changé
        int missing = 0, changed = 0;
        for (const img::Layer& l : d.layers())
            if (l.smart) {
                const LinkState st = linkState(*l.smart, c->session());
                missing += st == LinkState::Missing;
                changed += st == LinkState::Modified;
            }
        return tr("Objets dynamiques : %1 manquant(s), %2 modifié(s)").arg(missing).arg(changed);
    }
    case StatusInfo::SaveProgress: return tr("Enregistrement : terminé");
    case StatusInfo::LayerCount: return tr("Calques : %1").arg(d.layerCount());
    }
    return QString();
}

static QString zoomPercent(double zoom) { return MainWindow::tr("%1 %").arg(QLocale().toString(zoom * 100, 'f', 2)); }

// Le zoom tapé : un pourcentage, ou un rapport a/b ou a:b. Hors de ce que le document permet, zéro et négatif compris, la borne la
// plus proche et son alerte ; illisible, le zoom reste (PhotoCraft, ZoomField)
void MainWindow::setZoomText(CanvasWidget* c, QLineEdit* field)
{
    if (!c) return;
    const QString shown = zoomPercent(c->shownZoom());
    static const QRegularExpression form(QStringLiteral(R"(^\s*(-?\d*\.?\d*)\s*(?:[/:]\s*(\d*\.?\d*)\s*)?%?\s*$)"));
    QString t = field->text();
    const bool typed = t != shown;
    t.replace(QLocale().decimalPoint(), QLatin1String(".")).replace(QLatin1Char(','), QLatin1Char('.')).remove(QLocale().groupSeparator());
    const auto match = form.match(t);
    bool ok = typed && match.hasMatch(), ratio = false;
    double v = ok ? match.captured(1).toDouble(&ok) : 0;
    if (ok && match.capturedStart(2) >= 0) {
        const double by = match.captured(2).toDouble(&ratio);
        ok = ratio && by > 0;
        if (ok) v = v / by * 100;
    }
    if (ok) {
        const double low = c->minZoom(), high = CanvasWidget::maxZoom(), zoom = std::clamp(v / 100, low, high);
        c->zoomToShown(zoom, QPointF(c->viewRect().center()));
        if (std::abs(zoom - v / 100) > 1e-9) {
            auto* alert = new QMessageBox(QMessageBox::Warning, tr("Zoom non valide"),
                                          QCoreApplication::translate("OptionsBar", "Un nombre compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                              .arg(zoomPercent(low), zoomPercent(high)),
                                          QMessageBox::Ok, this);
            alert->setAttribute(Qt::WA_DeleteOnClose);
            alert->setObjectName(QStringLiteral("invalidZoomAlert"));
            alert->open();
        }
    }
    field->setText(zoomPercent(c->shownZoom())); // la place du curseur reste au champ, qui se remet à jour seul sans elle
    updateStatus();
}

// Chaque cadre d'une mosaïque a sa barre d'état, et la fenêtre n'en a plus. Celle du document actif, ou du premier cadre
// quand il flotte, est statusBar_ : elle porte aussi les messages et les tâches en cours.
void MainWindow::placeStatusBars()
{
    const auto feet = area_->feet();
    size_t main = 0;
    for (size_t i = 0; i < feet.size(); ++i)
        if (feet[i].view && feet[i].view == currentCanvas()) main = i;
    QWidget* home = feet.empty() ? documents_ : feet[main].foot;
    // Tous les pieds ont la hauteur de statusBar_, qui passe de l'un à l'autre : changer de document actif ne redimensionne aucune
    // vue, pas même le temps de la déplacer, et l'image reste en place (PhotoCraft, pane_bar_heights)
    const int height = statusBar_->isHidden() ? 0 : statusBar_->sizeHint().height();
    for (const DocumentArea::Foot& f : feet)
        if (f.foot->minimumHeight() != height || f.foot->maximumHeight() != height) f.foot->setFixedHeight(height);
    if (statusBar_->parentWidget() != home) {
        const bool shown = !statusBar_->isHidden();
        home->layout()->addWidget(statusBar_);
        statusBar_->setVisible(shown);
    }
    for (PaneStatus& p : paneStatus_)
        if (p.bar && std::ranges::none_of(feet, [&](const DocumentArea::Foot& f) { return f.foot == p.bar->parentWidget(); })) p.bar->deleteLater();
    std::vector<PaneStatus> now(feet.size());
    for (size_t i = 0; i < feet.size(); ++i) {
        for (const PaneStatus& p : paneStatus_)
            if (p.bar && p.bar->parentWidget() == feet[i].foot) now[i] = p;
        if (i != main && !now[i].bar) {
            PaneStatus& p = now[i];
            auto* bar = new QStatusBar;
            bar->setObjectName(QStringLiteral("paneStatus"));
            bar->setSizeGripEnabled(false);
            bar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            p.bar = bar;
            p.zoom = new QLineEdit;
            p.zoom->setObjectName(QStringLiteral("paneZoom"));
            p.zoom->setFixedWidth(zoomField_->width());
            p.zoom->setFrame(false);
            p.zoom->setStyleSheet(zoomField_->styleSheet());
            connect(p.zoom, &QLineEdit::editingFinished, this, [this, foot = feet[i].foot, zoom = p.zoom] {
                for (const DocumentArea::Foot& f : area_->feet())
                    if (f.foot == foot) setZoomText(static_cast<CanvasWidget*>(f.view), zoom);
            });
            p.info = new QLabel;
            p.info->setObjectName(QStringLiteral("paneInfo"));
            auto* button = new QToolButton;
            button->setAutoRaise(true);
            button->setIcon(infoButton_->icon());
            button->setIconSize(infoButton_->iconSize());
            button->setPopupMode(QToolButton::InstantPopup);
            button->setStyleSheet(infoButton_->styleSheet());
            button->setObjectName(QStringLiteral("paneInfoMenu"));
            button->setMenu(statusMenu(button, [this, foot = feet[i].foot]() -> CanvasWidget* {
                for (const DocumentArea::Foot& f : area_->feet())
                    if (f.foot == foot) return static_cast<CanvasWidget*>(f.view);
                return nullptr;
            }));
            bar->addWidget(p.zoom);
            bar->addWidget(p.info);
            bar->addWidget(button);
            feet[i].foot->layout()->addWidget(bar);
        }
        if (now[i].bar) now[i].bar->setVisible(i != main && screenMode_ == 0);
    }
    paneStatus_ = std::move(now);
}

void MainWindow::updateStatus()
{
    CanvasWidget* c = currentCanvas();
    placeStatusBars();
    const auto percent = [](const CanvasWidget* v) { return zoomPercent(v->shownZoom()); };
    if (const auto feet = area_->feet(); feet.size() == paneStatus_.size())
        for (size_t i = 0; i < feet.size(); ++i) {
            const auto* view = static_cast<const CanvasWidget*>(feet[i].view);
            if (!paneStatus_[i].bar || paneStatus_[i].bar->isHidden() || !view) continue;
            if (!paneStatus_[i].zoom->hasFocus()) paneStatus_[i].zoom->setText(percent(view));
            paneStatus_[i].info->setText(statusInfoText(statusInfoOf(view), view));
        }
    if (!zoomField_->hasFocus()) zoomField_->setText(c ? percent(c) : QString());
    zoomField_->setEnabled(c != nullptr);
    infoLabel_->setText(statusInfoText());
    const bool exposes = c && statusInfoOf(c) == StatusInfo::Exposure32 && c->session()->doc().color.format.sample == img::SampleType::F32;
    // Pendant un message, la barre a caché ses champs : elle les remontrera elle-même après lui
    const auto place = [this](QWidget* w, bool on) {
        const bool later = on && !statusBar()->currentMessage().isEmpty();
        w->setVisible(on && !later);
        if (later) w->setAttribute(Qt::WA_WState_ExplicitShowHide, false);
    };
    place(exposureSlider_, exposes);
    if (exposes) {
        const QSignalBlocker block(exposureSlider_);
        exposureSlider_->setEnabled(!c->viewColor().hdr.highlights); // l'autre méthode n'a pas d'exposition
        exposureSlider_->setValue(static_cast<int>(std::lround(c->viewColor().hdr.exposure * 100)));
    }
    place(infoButton_, c != nullptr);
}

void MainWindow::setRulerUnit(int unit)
{
    prefs_.rulerUnit = std::clamp(unit, 0, 6);
    prefs_.save();
    applyExtras();
}

void MainWindow::addRulerUnits(QMenu* menu)
{
    const QStringList names = Preferences::unitNames();
    for (int i = 0; i < names.size(); ++i) {
        QAction* a = menu->addAction(names[i], this, [this, i] { setRulerUnit(i); });
        a->setCheckable(true);
        a->setChecked(i == prefs_.rulerUnit);
    }
}

void MainWindow::rulerChanged()
{
    updateInfoMeasure();
    CanvasWidget* c = currentCanvas();
    commands_[QStringLiteral("image.analysis.recordMeasurements")]->setEnabled(canRecordMeasurements());
    // Redresser le calque : ni l'arrière-plan, ni un groupe, ni plusieurs calques, ni un calque dont la position est verrouillée, par lui
    // ou par son groupe. Un calque masqué garde le bouton, et l'alerte dit pourquoi rien ne tourne (PhotoCraft #12033)
    bool turns = c && c->ruler() && c->session()->doc().selectedLayers().size() < 2;
    if (const img::Layer* l = turns ? c->session()->doc().activeLayer() : nullptr) turns = !l->group && !l->positionLocked();
    if (!c || !c->ruler()) {
        // Sans ligne, des zéros dans l'unité du moment et L2 vide (PhotoCraft #11989)
        optionsBar_->setRuler({QStringLiteral("0.00"), QStringLiteral("0.00"), QStringLiteral("0.00"), QStringLiteral("0.00"), QStringLiteral("0.0") + QChar(0xB0), QStringLiteral("0.00")}, false, false);
        return;
    }
    // Comme Photoshop : angle compté depuis l'horizontale, sens antihoraire ; avec le rapporteur, angle entre
    // les deux branches
    const CanvasWidget::Ruler& r = *c->ruler();
    const double dx = r.end.x() - r.start.x(), dy = r.end.y() - r.start.y();
    double angle = std::atan2(-dy, dx) * 180 / M_PI;
    std::optional<double> l2;
    if (r.protractor) {
        const double ex = r.protractor->x() - r.start.x(), ey = r.protractor->y() - r.start.y();
        l2 = std::hypot(ex, ey);
        angle = std::abs(angle - std::atan2(-ey, ex) * 180 / M_PI);
        if (angle > 180) angle = 360 - angle;
    }
    // « Utiliser l'échelle de mesure » : longueurs et positions dans les unités logiques du document
    const img::Document& doc = c->session()->doc();
    const auto fixed = [](double v, int decimals) {
        const QString t = QString::number(v, 'f', decimals);
        return t.toDouble() == 0 ? QString::number(0.0, 'f', decimals) : t; // pas de « -0 »
    };
    const auto degrees = [&](double v) { return fixed(v, 1) + QChar(0xB0); };
    if (optionsBar_->rulerUsesScale()) {
        const double f = doc.scale.factor();
        const QString unit = QLatin1Char(' ') + QString::fromStdString(doc.scale.units);
        const auto scaled = [&](double v) { return fixed(v * f, 2) + unit; };
        optionsBar_->setRuler({scaled(r.start.x()), scaled(r.start.y()), scaled(dx), scaled(dy), degrees(angle), scaled(std::hypot(dx, dy)), l2 ? scaled(*l2) : QString()}, true, turns);
        return;
    }
    // Sinon dans l'unité des règles ; en pixels quand elles sont cachées
    static const char* const suffixes[7] = {" px", " in", " cm", " mm", " pt", " pc", " %"};
    const int u = viewExtras_.rulers ? prefs_.rulerUnit : 0;
    const auto along = [&](double v, double extent) { return fixed(v / Preferences::unitPixels(u, extent, doc.resolution), Preferences::unitDecimals(u)) + QLatin1String(suffixes[u]); };
    // Une longueur en biais n'a pas de pourcentage
    const auto length = [&](double v) {
        return u == 6 ? QString() : fixed(v / Preferences::unitPixels(u, 0, doc.resolution), u == 0 ? 2 : Preferences::unitDecimals(u)) + QLatin1String(suffixes[u]);
    };
    optionsBar_->setRuler({along(r.start.x(), doc.width()), along(r.start.y(), doc.height()), along(dx, doc.width()), along(dy, doc.height()), degrees(angle), length(std::hypot(dx, dy)), l2 ? length(*l2) : QString()}, true, turns);
}

// Les outils Règle et Compteur enregistrent leurs propres mesures, et tous les autres la sélection seule :
// rien à enregistrer sans elles (règle de PhotoCraft)
bool MainWindow::canRecordMeasurements() const
{
    CanvasWidget* c = currentCanvas();
    if (!c) return false;
    const Session* s = c->session();
    switch (tools_.tool) {
    case Tool::Ruler: return c->ruler().has_value();
    case Tool::Count: return s->countTotal() > 0;
    default: return s->doc().hasSelection(); // PhotoCraft #30790
    }
}

bool MainWindow::recordMeasurements()
{
    Session* s = idleSession();
    if (!s || !canRecordMeasurements()) return false;
    std::optional<img::MeasureSource> source;
    if (tools_.tool == Tool::Ruler) source = img::MeasureSource::Ruler;
    else if (tools_.tool == Tool::Count) source = img::MeasureSource::Count;
    else source = img::MeasureSource::Selection;
    std::optional<img::RulerLine> ruler;
    if (CanvasWidget* c = currentCanvas(); c && c->ruler()) {
        const CanvasWidget::Ruler& r = *c->ruler();
        ruler = img::RulerLine{{r.start.x(), r.start.y()}, {r.end.x(), r.end.y()}, {}};
        if (r.protractor) ruler->protractor = img::RulerPoint{r.protractor->x(), r.protractor->y()};
    }
    const auto rows = static_cast<int>(measureLog_.rows.size());
    const std::string error = measureLog_.record(s->doc(), s->title().toStdString(),
                                                 QDateTime::currentDateTime().toString(Qt::ISODate).toStdString(), ruler, source);
    if (!error.empty()) {
        QMessageBox box(QMessageBox::Warning, tr("Enregistrer les mesures"), QString::fromStdString(error), QMessageBox::Ok, this);
        // Sans point de données pour cette source, l'alerte mène à leur choix (PhotoCraft #17407)
        const QAbstractButton* points = nullptr;
        if (std::ranges::none_of(img::availableDataPoints(*source), [this](img::DataPoint p) { return measureLog_.enabled(p); }))
            points = box.addButton(tr("Définir les points de données…"), QMessageBox::ActionRole);
        box.exec();
        if (points && box.clickedButton() == points) command(QStringLiteral("image.analysis.selectDataPoints"))->trigger();
        return false;
    }
    // Comme Photoshop : le panneau Journal des mesures s'ouvre et montre la nouvelle ligne
    if (ads::CDockWidget* d = docks_.value(QStringLiteral("measurementLog")); d && d->isClosed()) showPanel(QStringLiteral("measurementLog"));
    measureLogPanel_->refresh();
    measureLogPanel_->selectFrom(rows); // les nouvelles lignes seules : Exporter et Supprimer agissent sur elles (PhotoCraft #30802)
    return true;
}

bool MainWindow::exportMeasurements(const QString& path, const std::vector<uint64_t>& ids)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    const bool tabs = suffix == QStringLiteral("txt") || suffix == QStringLiteral("tsv");
    const std::string text = tabs ? measureLog_.tsv(ids) : measureLog_.csv(ids);
    QSaveFile f(path);
    const auto size = static_cast<qint64>(text.size());
    if (!f.open(QIODevice::WriteOnly) || f.write(text.data(), size) != size || !f.commit()) {
        QMessageBox::warning(this, tr("Exporter les mesures"), tr("Impossible d'écrire « %1 ».").arg(path));
        return false;
    }
    filebands::exported(path);
    return true;
}
