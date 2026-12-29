#include "mainwindow.h"

#include "canvaswidget.h"
#include "core/colormanage.h"
#include "core/geometry.h"
#include "core/layermask.h"
#include "core/objectselect.h"
#include "core/refineedge.h"
#include "core/selectmodify.h"
#include "icons.h"
#include "imagepick.h"
#include "selectionpreview.h"
#include "selectmaskdialog.h"
#include "session.h"
#include "undokeys.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

namespace {

using View = SelectMaskDialog::View;

// Seules les vues Pellicule et Sur les calques demandent de recomposer les calques.
class FocusPreview {
public:
    explicit FocusPreview(const img::Document& doc) : doc_(doc), step_((std::max(doc.width(), doc.height()) + 1535) / 1536) {}

    QImage render(const img::Mask& mask, View view, const img::ViewColor& color)
    {
        const auto coverage = img::reduceMask(mask, step_);
        const int w = coverage.width(), h = coverage.height();
        if (view != View::OnionSkin && view != View::OnLayers) {
            std::vector<uint8_t> values(size_t(w) * h);
            for (int y = 0; y < h; ++y) coverage.readRow(y, 0, w, values.data() + size_t(y) * w);
            const auto mode = view == View::Overlay ? SelectionPreview::Overlay : view == View::OnBlack ? SelectionPreview::Black
                              : view == View::OnWhite ? SelectionPreview::White : SelectionPreview::Gray;
            return selectionOverlay(w, h, values, mode);
        }
        if (!proxy_) {
            proxy_ = doc_;
            proxy_->clearSelection();
            if (step_ > 1) img::resizeDocument(*proxy_, w, h, img::Resample::Bilinear);
        }
        auto shown = *proxy_;
        SelectMaskDialog::maskPreviewLayers(shown, coverage, view, 0.5);
        QImage image(w, h, QImage::Format_RGBA8888_Premultiplied);
        if (image.isNull()) return {};
        shown.composite({0, 0, w, h}, image.bits(), image.bytesPerLine());
        if (const auto display = img::displayFilter(doc_.color, color)) display(image.bits(), w, h, image.bytesPerLine());
        // Le fond transparent de cette recomposition doit cacher les pixels de la vue d'origine.
        QPixmap tile(16, 16);
        tile.fill(QColor(224, 224, 224));
        QPainter checker(&tile);
        checker.fillRect(0, 0, 8, 8, QColor(176, 176, 176));
        checker.fillRect(8, 8, 8, 8, QColor(176, 176, 176));
        checker.end();
        QPainter p(&image);
        p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
        p.drawTiledPixmap(image.rect(), tile);
        p.end();
        return image;
    }

private:
    const img::Document& doc_;
    int step_;
    std::optional<img::Document> proxy_;
};

} // namespace

void MainWindow::focusArea()
{
    Session* s = idleSession();
    auto* canvas = currentCanvas();
    if (!s || !canvas) return;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Zone de mise au point"));
    dlg.setObjectName(QStringLiteral("focusAreaDialog"));
    auto* v = new QVBoxLayout(&dlg);
    auto* row = new QHBoxLayout;
    const auto brush = [&](const QString& name, const QString& icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(name);
        b->setIcon(icons::get(icon));
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        row->addWidget(b);
        return b;
    };
    auto* add = brush(QStringLiteral("focusAreaAdd"), QStringLiteral("plus"), tr("Outil Ajout de zone de mise au point"));
    auto* subtract = brush(QStringLiteral("focusAreaSubtract"), QStringLiteral("minus"), tr("Outil Soustraction de zone de mise au point"));
    add->setChecked(true);
    auto* size = new QSpinBox;
    size->setObjectName(QStringLiteral("focusAreaSize"));
    size->setProperty("actionSkip", true);
    size->setRange(1, 1000);
    size->setValue(30);
    size->setSuffix(tr(" px"));
    auto* label = new QLabel(tr("Diamètre :"));
    label->setBuddy(size);
    row->addWidget(label);
    row->addWidget(size);
    row->addStretch();
    auto* undo = new QToolButton;
    undo->setObjectName(QStringLiteral("focusAreaUndo"));
    undo->setIcon(icons::get(QStringLiteral("undo-2")));
    undo->setToolTip(tr("Annuler le dernier trait"));
    undo->setShortcut(QKeySequence::Undo);
    new UndoKeys(&dlg, [undo](bool back) {
        if (back) undo->click();
    });
    row->addWidget(undo);
    auto* clear = new QPushButton(tr("Effacer les traits"));
    clear->setObjectName(QStringLiteral("focusAreaClear"));
    clear->setAutoDefault(false);
    row->addWidget(clear);
    v->addLayout(row);
    auto* hint = new QLabel(tr("Peignez sur l’image. Alt inverse le pinceau."));
    hint->setWordWrap(true);
    v->addWidget(hint);
    auto* viewBox = new QGroupBox(tr("Affichage"));
    auto* viewForm = new QFormLayout(viewBox);
    auto* viewMode = new QComboBox;
    viewMode->setObjectName(QStringLiteral("focusAreaView"));
    const QStringList modes{tr("Pellicule (V)"), tr("Fourmis en marche (M)"), tr("Incrustation (O)"), tr("Sur noir (A)"), tr("Sur blanc (T)"),
                            tr("Noir et blanc (K)"), tr("Sur les calques (Y)")};
    viewMode->addItems(modes);
    const QString keys = QStringLiteral("VMOATKY");
    for (int i = 0; i < keys.size(); ++i)
        connect(new QShortcut(QKeySequence(keys.mid(i, 1)), &dlg), &QShortcut::activated, &dlg,
                [viewMode, i] { viewMode->setCurrentIndex(i); });
    viewMode->setCurrentIndex(int(View::MarchingAnts));
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setObjectName(QStringLiteral("focusAreaPreview"));
    preview->setChecked(true);
    viewForm->addRow(tr("Mode d'affichage :"), viewMode);
    viewForm->addRow(preview);
    v->addWidget(viewBox);

    auto* params = new QGroupBox(tr("Paramètres"));
    auto* pf = new QFormLayout(params);
    // Plage de mise au point : 0 à 7,5 ; Auto prend la valeur moyenne (PhotoCraft : 0,5 de la plage)
    auto* range = new QDoubleSpinBox;
    range->setObjectName(QStringLiteral("focusAreaRange"));
    range->setRange(0, 7.5);
    range->setDecimals(2);
    range->setSingleStep(0.1);
    range->setValue(3.75);
    auto* rangeAuto = new QCheckBox(tr("Auto"));
    rangeAuto->setObjectName(QStringLiteral("focusAreaRangeAuto"));
    rangeAuto->setChecked(true);
    range->setEnabled(false);
    auto* rangeRow = new QHBoxLayout;
    rangeRow->addWidget(range, 1);
    rangeRow->addWidget(rangeAuto);
    pf->addRow(tr("Plage de mise au point :"), rangeRow);
    auto* noise = new QDoubleSpinBox;
    noise->setObjectName(QStringLiteral("focusAreaNoise"));
    noise->setRange(0, 1);
    noise->setDecimals(2);
    noise->setSingleStep(0.05);
    auto* noiseAuto = new QCheckBox(tr("Auto"));
    noiseAuto->setObjectName(QStringLiteral("focusAreaNoiseAuto"));
    noiseAuto->setChecked(true);
    noise->setEnabled(false);
    auto* noiseRow = new QHBoxLayout;
    noiseRow->addWidget(noise, 1);
    noiseRow->addWidget(noiseAuto);
    auto* advanced = new QGroupBox(tr("Avancé"));
    auto* af = new QFormLayout(advanced);
    af->addRow(tr("Bruit d'image :"), noiseRow);
    pf->addRow(advanced);
    v->addWidget(params);

    auto* output = new QGroupBox(tr("Sortie"));
    auto* of = new QFormLayout(output);
    auto* soften = new QCheckBox(tr("Adoucir le contour"));
    soften->setObjectName(QStringLiteral("focusAreaSoften"));
    auto* to = new QComboBox;
    to->setObjectName(QStringLiteral("focusAreaOutput"));
    to->addItems({tr("Sélection"), tr("Masque de fusion"), tr("Nouveau calque"), tr("Nouveau calque avec masque de fusion"), tr("Nouveau document"),
                  tr("Nouveau document avec masque de fusion")});
    // Les sorties qui partent des pixels du calque actif demandent un calque de pixels
    const img::Layer* active = s->doc().activeLayer();
    const bool pixelLayer = active && !active->group && active->hasPixels();
    for (int i = 1; i < 6; ++i)
        if (!pixelLayer || (i == 1 && (active->mask || active->background))) to->setItemData(i, 0, Qt::UserRole - 1);
    to->setCurrentIndex(to->model()->flags(to->model()->index(focusAreaOutput_, 0)) & Qt::ItemIsEnabled ? focusAreaOutput_ : 0);
    of->addRow(soften);
    of->addRow(tr("Sortie vers :"), to);
    v->addWidget(output);

    auto* bottom = new QHBoxLayout;
    auto* refine = new QPushButton(tr("Sélectionner et masquer..."));
    refine->setObjectName(QStringLiteral("focusAreaSelectAndMask"));
    refine->setAutoDefault(false);
    // Comme dans Photoshop : la zone devient la sélection, puis Sélectionner et masquer s'ouvre dessus
    bool toRefine = false;
    connect(refine, &QPushButton::clicked, &dlg, [&] {
        toRefine = true;
        dlg.accept();
    });
    bottom->addWidget(refine);
    bottom->addStretch();
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    bottom->addWidget(box);
    v->addLayout(bottom);

    const img::Mask before = s->doc().selection();
    const int width = s->doc().width(), height = s->doc().height();
    FocusPreview renderer(s->doc());
    std::optional<img::FocusAnalysis> analysis;
    const bool nothing = s->focusAreaSelectsNothing();
    img::Mask detected, painted, result;
    std::vector<img::SelectionEdit> strokes;
    const auto display = [&] {
        const auto view = static_cast<View>(viewMode->currentIndex());
        const bool on = preview->isChecked();
        const bool ants = view == View::MarchingAnts;
        canvas->setSelectionPreview(on && !ants ? renderer.render(result, view, canvas->viewColor()) : QImage{});
        s->doc().setSelection(on && ants ? result : before);
        emit s->selectionChanged();
        for (auto* b : {add, subtract}) b->setEnabled(on);
        size->setEnabled(on);
        hint->setEnabled(on);
        undo->setEnabled(!strokes.empty());
        clear->setEnabled(!strokes.empty());
    };
    const auto finish = [&] {
        result = soften->isChecked() && !painted.empty() ? img::featherSelection(painted, 1.f, false) : painted;
        display();
    };
    const auto replay = [&] {
        painted = img::applyEdits(detected, strokes, width, height, {});
        finish();
    };
    const auto compute = [&] {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        if (!analysis) analysis.emplace(smartSampler(s->doc(), s->focusAreaMerged()), width, height);
        const QSignalBlocker blockRange(range), blockNoise(noise);
        if (noiseAuto->isChecked()) noise->setValue(analysis->suggestedNoise());
        const float level = float(noise->value());
        // Dans la boîte, augmenter la valeur resserre la sélection. Zéro prend toute l'image.
        if (rangeAuto->isChecked()) range->setValue(std::max(.01, 7.5 * (1. - analysis->suggestedRange(level))));
        if (nothing) {
            detected = img::Mask(width, height);
        } else if (range->value() == 0) {
            detected = img::Mask::all(width, height);
        } else {
            const auto data = analysis->coverage(float(1. - range->value() / 7.5), level);
            detected = data.empty() ? img::Mask(width, height) : img::Mask::fromBytes(width, height, data.data(), width);
        }
        QApplication::restoreOverrideCursor();
        replay();
    };
    connect(rangeAuto, &QCheckBox::toggled, range, [range](bool on) { range->setEnabled(!on); });
    connect(noiseAuto, &QCheckBox::toggled, noise, [noise](bool on) { noise->setEnabled(!on); });
    for (QCheckBox* c : {rangeAuto, noiseAuto}) connect(c, &QCheckBox::toggled, &dlg, compute);
    for (QDoubleSpinBox* sp : {range, noise}) connect(sp, &QDoubleSpinBox::valueChanged, &dlg, compute);
    connect(soften, &QCheckBox::toggled, &dlg, finish);
    connect(preview, &QCheckBox::toggled, &dlg, display);
    connect(viewMode, &QComboBox::currentIndexChanged, &dlg, display);
    connect(undo, &QToolButton::clicked, &dlg, [&] {
        if (!strokes.empty()) strokes.pop_back();
        replay();
    });
    connect(clear, &QPushButton::clicked, &dlg, [&] {
        strokes.clear();
        replay();
    });

    // Pendant le geste, tracer la forme à la taille du document. Au relâchement, calculer une
    // seule fois sa couverture, puis l'appliquer à la sélection avant Adoucir le contour.
    std::optional<img::SelectionEdit> stroke;
    QWidget* overlay = nullptr;
    const auto point = [&](QPointF p) {
        if (!stroke) return;
        const img::PointF q{float(p.x()), float(p.y())};
        if (stroke->points.empty() || stroke->points.back() != q) stroke->points.push_back(q);
        overlay->update();
    };
    const auto screen = [&](img::PointF p) { return canvas->viewRotation().map(canvas->fromDoc({p.x, p.y})); };
    overlay = imagepick::attachDrag(&dlg, {
        [&] { return preview->isChecked(); },
        [&](QPointF p, Qt::KeyboardModifiers mods) {
            stroke.emplace();
            stroke->tool = img::SelectionEdit::Tool::Brush;
            stroke->size = size->value();
            stroke->add = add->isChecked() != bool(mods & Qt::AltModifier);
            point(p);
        },
        point,
        [&](QPointF) {
            if (!stroke) return;
            painted = img::applyEdits(painted, {*stroke}, width, height, {});
            strokes.push_back(std::move(*stroke));
            stroke.reset();
            overlay->update();
            finish();
        },
        [&](QPainter& p) {
            if (!preview->isChecked() || !overlay) return;
            p.setRenderHint(QPainter::Antialiasing);
            const double diameter = std::max(1., (stroke ? stroke->size : size->value()) * canvas->zoom());
            if (stroke && !stroke->points.empty()) {
                QPainterPath path(screen(stroke->points.front()));
                for (const auto& q : stroke->points) path.lineTo(screen(q));
                const QColor tint = stroke->add ? QColor(20, 200, 150, 145) : QColor(245, 65, 65, 145);
                p.setPen(QPen(tint, diameter, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                if (stroke->points.size() == 1) p.drawPoint(path.currentPosition());
                else p.drawPath(path);
            }
            const QPointF pos = overlay->mapFromGlobal(QCursor::pos());
            if (!overlay->rect().contains(pos.toPoint())) return;
            p.setPen(QPen(Qt::black, 3));
            p.drawEllipse(pos, diameter / 2, diameter / 2);
            p.setPen(QPen(Qt::white, 1));
            p.drawEllipse(pos, diameter / 2, diameter / 2);
        },
        [](QPointF) { return Qt::CrossCursor; }});
    if (overlay) {
        connect(canvas, &CanvasWidget::viewChanged, overlay, qOverload<>(&QWidget::update));
        connect(size, &QSpinBox::valueChanged, overlay, qOverload<>(&QWidget::update));
        connect(preview, &QCheckBox::toggled, overlay, qOverload<>(&QWidget::update));
    }
    compute();
    imagepick::placeBeside(&dlg, canvas);
    const bool ok = dlg.exec() == QDialog::Accepted;
    canvas->setSelectionPreview({});
    s->doc().setSelection(before);
    emit s->selectionChanged();
    if (!ok) return;
    focusAreaOutput_ = to->currentIndex();
    // Un groupe n'a pas de pixels à lui : l'étape est notée, rien n'est sélectionné
    if (nothing && result.empty()) {
        s->focusAreaOfGroup();
        return;
    }
    if (result.empty()) {
        QMessageBox::information(this, tr("Imagine"), tr("Aucune zone nette n'a été trouvée."));
        return;
    }
    const int out = to->currentIndex();
    if (out == 0 || toRefine) {
        s->selectMask(result, tr("Zone de mise au point"));
        if (toRefine) selectAndMask(true);
        return;
    }
    if (out >= 4) {
        // Nouveau document : le calque actif seul, découpé par la zone ou masqué par elle
        img::Layer layer = *active;
        layer.background = false;
        layer.locks = 0;
        layer.depth = 0;
        layer.mask = img::maskFromSelection(result, true);
        layer.vmask.reset();
        if (out == 4) img::applyLayerMask(layer, s->doc().bounds());
        img::Document doc(s->doc().width(), s->doc().height());
        doc.restore({std::move(layer)}, 0);
        auto* session = new Session(std::move(doc), tr("Zone de mise au point"));
        session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
        session->setUntitledName(tr("Sans titre"));
        addCanvas(session);
        return;
    }
    s->selectMask(result, tr("Zone de mise au point"));
    if (out == 2) {
        layerVia(false);
    } else {
        if (out == 3) s->duplicateLayer();
        s->addMask(Session::MaskKind::RevealSelection);
    }
    if (s->doc().hasSelection() && out != 2) s->deselect();
}
