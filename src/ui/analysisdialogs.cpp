#include "analysisdialogs.h"

#include "canvaswidget.h"
#include "rulerline.h"

#include "core/document.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QApplication>
#include <QCheckBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

// Une ligne dont la fin trop longue devient « … » : elle n'élargit jamais sa boîte (PhotoCraft #17414)
class ElidedLine final : public QLabel {
public:
    ElidedLine() { setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed); }
    QSize sizeHint() const override { return {1, fontMetrics().height()}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        style()->drawItemText(&p, rect(), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, palette(), isEnabled(),
                              fontMetrics().elidedText(text(), Qt::ElideRight, width()), foregroundRole());
    }
};

// OK et Annuler à droite, avec les boutons de Photoshop placés dessous
QVBoxLayout* buttonColumn(QDialog& dlg, QHBoxLayout* root)
{
    auto* col = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    ok->setObjectName(QStringLiteral("ok"));
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    col->addWidget(ok);
    col->addWidget(cancel);
    root->addLayout(col);
    return col;
}

enum class PresetKind { Scale, Points };

QString presetKey(PresetKind kind)
{
    return kind == PresetKind::Scale ? QStringLiteral("analysis/scalePresets") : QStringLiteral("analysis/pointPresets");
}

QStringList pointKeys(const MeasurementPoints& points)
{
    QStringList keys;
    for (size_t i = 0; i < points.size(); ++i)
        if (points[i]) keys.append(QLatin1String(img::dataPointKey(static_cast<img::DataPoint>(i))));
    return keys;
}

MeasurementPoints pointsFromKeys(const QVariant& value)
{
    MeasurementPoints points;
    const auto keys = value.toStringList();
    for (size_t i = 0; i < points.size(); ++i)
        points[i] = !value.isValid() || keys.contains(QLatin1String(img::dataPointKey(static_cast<img::DataPoint>(i))));
    return points;
}

img::MeasurementScale scaleFromValues(const QVariantMap& data)
{
    if (data.isEmpty()) return {};
    return {data.value(QStringLiteral("pixels")).toDouble(), data.value(QStringLiteral("logical")).toDouble(),
            data.value(QStringLiteral("units")).toString().trimmed().toStdString()};
}

bool validPreset(PresetKind kind, const QVariantMap& data)
{
    if (kind == PresetKind::Points) return data.value(QStringLiteral("points")).metaType().id() == QMetaType::QStringList;
    const auto length = [](double n) { return n >= 0.0001 && n <= 1e9; };
    const auto scale = scaleFromValues(data);
    return !data.isEmpty() && length(scale.pixelLength) && length(scale.logicalLength) && !scale.units.empty();
}

using NamedPresets = QList<std::pair<QString, QVariantMap>>;
NamedPresets savedPresets(PresetKind kind)
{
    bool lost = false;
    NamedPresets result;
    QStringList names{QObject::tr("Par défaut"), QObject::tr("Personnalisé")};
    for (const auto& entry : QSettings().value(presetKey(kind)).toList()) {
        auto data = entry.toMap();
        const auto name = data.take(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty() || names.contains(name) || !validPreset(kind, data)) {
            lost = true;
            continue;
        }
        names.append(name);
        result.emplaceBack(name, data);
    }
    if (lost)
        presetguard::keep(presetKey(kind), kind == PresetKind::Scale ? QCoreApplication::translate("PresetGuard", "Echelle de mesure")
                                                                     : QCoreApplication::translate("PresetGuard", "Points de données"));
    return result;
}

// Garder les commandes fixes et relire les noms à chaque ouverture du sous-menu.
void bindPresets(QAction* custom, PresetKind kind, std::function<void(const QVariantMap&)> apply)
{
    if (!custom) return;
    for (QObject* object : custom->associatedObjects()) {
        auto* menu = qobject_cast<QMenu*>(object);
        if (!menu) continue;
        QObject::connect(menu, &QMenu::aboutToShow, custom, [=, added = QList<QPointer<QAction>>{}]() mutable {
            for (const auto& item : added) delete item.data();
            added.clear();
            const auto presets = savedPresets(kind);
            if (presets.empty()) return;
            added.append(menu->addSeparator());
            for (const auto& [name, data] : presets) {
                auto* item = menu->addAction(QString(name).replace('&', QStringLiteral("&&")));
                item->setObjectName(QStringLiteral("analysisPreset"));
                item->setEnabled(custom->isEnabled());
                QObject::connect(item, &QAction::triggered, custom, [apply, data] { apply(data); });
                added.append(item);
            }
        });
    }
}

// Les deux boîtes réservent les deux premières places à Par défaut et Personnalisé.
// On garde les noms dans les valeurs, car une barre oblique délimite les groupes de QSettings.
constexpr int kCustom = 1, kFirstSaved = 2;

void presetControls(QDialog& dlg, QVBoxLayout* column, QComboBox* preset, PresetKind kind,
                    std::function<QVariantMap()> values, std::function<void(const QVariantMap&)> apply)
{
    const bool scale = kind == PresetKind::Scale;
    auto* save = new QPushButton(scale ? QObject::tr("Enregistrer l’échelle prédéfinie…") : QObject::tr("Enregistrer le paramètre prédéfini..."));
    save->setObjectName(QStringLiteral("analysisSavePreset"));
    auto* remove = new QPushButton(scale ? QObject::tr("Supprimer l’échelle prédéfinie…") : QObject::tr("Supprimer le paramètre prédéfini"));
    remove->setObjectName(QStringLiteral("analysisDeletePreset"));
    column->addWidget(save);
    column->addWidget(remove);
    column->addStretch(1);
    const auto current = values();
    for (const auto& [name, data] : savedPresets(kind)) {
        preset->addItem(name, data);
        if (data == current && preset->currentIndex() == kCustom) preset->setCurrentIndex(preset->count() - 1);
    }
    const auto persist = [preset, key = presetKey(kind)] {
        QVariantList entries;
        for (int i = kFirstSaved; i < preset->count(); ++i) {
            auto data = preset->itemData(i).toMap();
            data.insert(QStringLiteral("name"), preset->itemText(i));
            entries.append(data);
        }
        if (presetguard::mayWrite(key)) QSettings().setValue(key, entries);
    };
    remove->setEnabled(preset->currentIndex() >= kFirstSaved);
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dlg, [preset, remove, apply](int index) {
        remove->setEnabled(index >= kFirstSaved);
        if (index != kCustom && index >= 0) apply(preset->itemData(index).toMap());
    });
    QObject::connect(save, &QPushButton::clicked, &dlg, [=, &dlg] {
        const auto data = values();
        if (!validPreset(kind, data)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Indiquez des unités logiques."));
            return;
        }
        const auto initial = preset->currentIndex() >= kFirstSaved ? preset->currentText() : QString();
        const auto name = QInputDialog::getText(&dlg, save->text(), QObject::tr("Nom :"), QLineEdit::Normal, initial).trimmed();
        if (name.isEmpty()) return;
        int index = preset->findText(name);
        if (index < 0) {
            index = preset->count();
            preset->addItem(name, data);
        } else if (index < kFirstSaved) {
            QMessageBox::warning(&dlg, save->text(), QObject::tr("Ce nom est réservé. Choisissez un autre nom."));
            return;
        } else {
            if (QMessageBox::question(&dlg, save->text(), QObject::tr("Remplacer le paramètre prédéfini « %1 » ?").arg(name),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            preset->setItemData(index, data);
        }
        preset->setCurrentIndex(index);
        persist();
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [=, &dlg] {
        const int index = preset->currentIndex();
        if (index < kFirstSaved) return;
        if (QMessageBox::question(&dlg, remove->text(), QObject::tr("Supprimer le paramètre prédéfini « %1 » ?").arg(preset->currentText()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        preset->setCurrentIndex(kCustom);
        preset->removeItem(index);
        persist();
    });
}

// La règle de la boîte ne modifie ni le tracé du document ni l'outil actif.
// Ses points restent dans l'espace du document, même si la vue tourne ou change de zoom.
class ScaleRuler final : public QWidget {
public:
    ScaleRuler(CanvasWidget* canvas, QDialog* dialog, QDoubleSpinBox* pixels, QComboBox* preset)
        : QWidget(canvas), canvas_(canvas), dialog_(dialog), pixels_(pixels), preset_(preset)
    {
        setObjectName(QStringLiteral("measurementScaleRuler"));
        setCursor(Qt::CrossCursor);
        setGeometry(canvas_->rect());
        connect(canvas_, &CanvasWidget::viewChanged, this, [this] {
            setGeometry(canvas_->rect());
            update();
        });
        connect(dialog, &QDialog::finished, this, [this] {
            qApp->removeEventFilter(this);
            hide();
            deleteLater();
        });
        qApp->installEventFilter(this);
        show();
        raise();
        for (auto* bar : canvas_->findChildren<QScrollBar*>(Qt::FindDirectChildrenOnly)) bar->raise();
    }

protected:
    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (object == canvas_ && e->type() == QEvent::Resize) setGeometry(canvas_->rect());
        if (e->type() != QEvent::KeyPress || static_cast<QKeyEvent*>(e)->key() != Qt::Key_Escape) return false;
        if (dialog_ && dialog_->isVisible() && !QApplication::activeModalWidget() &&
            (dialog_->isActiveWindow() || canvas_->window()->isActiveWindow() || object == dialog_)) {
            if (dragging_) cancelDrag();
            else dialog_->reject();
            return true;
        }
        return false;
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || dragging_ || QApplication::activeModalWidget()) return;
        before_ = line_;
        oldLength_ = pixels_->value();
        oldPreset_ = preset_->currentIndex();
        start_ = e->position();
        dragging_ = true;
        const auto near = [&](QPointF p) { return QLineF(screen(p), start_).length() <= 6; };
        if (line_ && near(line_->p1())) line_ = QLineF(line_->p2(), line_->p1());
        else if (!line_ || !near(line_->p2())) line_ = QLineF(document(start_), document(start_));
        update();
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (dragging_) measure(e);
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (!dragging_ || e->button() != Qt::LeftButton) return;
        measure(e);
        if (QLineF(start_, e->position()).length() < 3 || line_->isNull()) cancelDrag();
        dragging_ = false;
        if (dialog_) dialog_->activateWindow();
    }

    void paintEvent(QPaintEvent*) override
    {
        if (!line_ || line_->isNull()) return;
        QPainter p(this);
        drawRulerLine(p, screen(line_->p1()), screen(line_->p2()));
    }

private:
    QPointF document(QPointF p) const { return canvas_->toDoc(canvas_->unrotate(p)); }
    QPointF screen(QPointF p) const { return canvas_->viewRotation().map(canvas_->fromDoc(p)); }

    void measure(QMouseEvent* e)
    {
        const auto point = document(e->position());
        line_->setP2(e->modifiers() & Qt::ShiftModifier ? constrainRulerPoint(line_->p1(), point) : point);
        if (!line_->isNull()) pixels_->setValue(std::clamp(std::round(line_->length()), 1., 1e7));
        update();
    }

    void cancelDrag()
    {
        dragging_ = false;
        line_ = before_;
        pixels_->setValue(oldLength_);
        preset_->setCurrentIndex(oldPreset_);
        update();
    }

    CanvasWidget* canvas_;
    QPointer<QDialog> dialog_;
    QDoubleSpinBox* pixels_;
    QComboBox* preset_;
    std::optional<QLineF> line_, before_;
    QPointF start_;
    double oldLength_ = 0;
    int oldPreset_ = 0;
    bool dragging_ = false;
};

} // namespace

void bindMeasurementPresets(QAction* customScale, QAction* customPoints,
                            std::function<void(const img::MeasurementScale&)> applyScale,
                            std::function<void(const MeasurementPoints&)> applyPoints)
{
    bindPresets(customScale, PresetKind::Scale, [applyScale](const QVariantMap& data) { applyScale(scaleFromValues(data)); });
    bindPresets(customPoints, PresetKind::Points, [applyPoints](const QVariantMap& data) {
        applyPoints(pointsFromKeys(data.value(QStringLiteral("points"))));
    });
}

MeasurementPoints savedMeasurementPoints()
{
    return pointsFromKeys(QSettings().value(QStringLiteral("analysis/dataPoints")));
}

void saveMeasurementPoints(const MeasurementPoints& points)
{
    QSettings().setValue(QStringLiteral("analysis/dataPoints"), pointKeys(points));
}

QDialog* measurementScaleDialog(CanvasWidget* canvas, std::function<void(const img::MeasurementScale&)> accept)
{
    const auto& current = canvas->session()->doc().scale;
    auto* dlg = new QDialog(canvas, Qt::Tool);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setObjectName(QStringLiteral("measurementScaleDialog"));
    dlg->setWindowTitle(QObject::tr("Échelle de mesure"));
    auto* root = new QHBoxLayout(dlg);
    auto* form = new QFormLayout;
    root->addLayout(form, 1);
    auto* preset = new QComboBox;
    preset->addItems({QObject::tr("Par défaut"), QObject::tr("Personnalisé")});
    preset->setCurrentIndex(current.isDefault() ? 0 : 1);
    preset->setObjectName(QStringLiteral("measurementScalePreset"));
    form->addRow(QObject::tr("Paramètres prédéfinis :"), preset);
    auto* pixels = new QDoubleSpinBox;
    pixels->setObjectName(QStringLiteral("measurementScalePixels"));
    pixels->setDecimals(4);
    pixels->setRange(0.0001, 1e9);
    pixels->setValue(current.pixelLength);
    form->addRow(QObject::tr("Longueur en pixels :"), pixels);
    auto* logical = new QDoubleSpinBox;
    logical->setObjectName(QStringLiteral("measurementScaleLogical"));
    logical->setDecimals(4);
    logical->setRange(0.0001, 1e9);
    logical->setValue(current.logicalLength);
    form->addRow(QObject::tr("Longueur logique :"), logical);
    auto* units = new QLineEdit(QString::fromStdString(current.units));
    units->setObjectName(QStringLiteral("measurementScaleUnits"));
    form->addRow(QObject::tr("Unités logiques :"), units);
    auto* ratio = new ElidedLine;
    ratio->setObjectName(QStringLiteral("measurementScaleRatio"));
    form->addRow(ratio);
    auto* note = new QLabel(QObject::tr("Tracez une ligne sur l’image pour mesurer sa longueur en pixels. Maintenez Maj pour un angle multiple de 45°."));
    note->setObjectName(QStringLiteral("measurementScaleTip"));
    note->setWordWrap(true);
    note->setMinimumSize(320, note->heightForWidth(320));
    form->addRow(note);
    auto* col = buttonColumn(*dlg, root);
    auto* ok = dlg->findChild<QPushButton*>(QStringLiteral("ok"));
    const auto update = [=] {
        ok->setEnabled(!units->text().trimmed().isEmpty());
        QLocale locale;
        locale.setNumberOptions(QLocale::OmitGroupSeparator);
        ratio->setText(QObject::tr("%1 pixel(s) = %2 %3")
                           .arg(locale.toString(pixels->value(), 'f', QLocale::FloatingPointShortest), locale.toString(logical->value(), 'f', 4), units->text()));
    };
    update();
    const auto edited = [=] {
        preset->setCurrentIndex(kCustom);
        update();
    };
    QObject::connect(pixels, &QDoubleSpinBox::valueChanged, dlg, edited);
    QObject::connect(logical, &QDoubleSpinBox::valueChanged, dlg, edited);
    QObject::connect(units, &QLineEdit::textChanged, dlg, edited);
    const auto values = [=] {
        return QVariantMap{{QStringLiteral("pixels"), pixels->value()}, {QStringLiteral("logical"), logical->value()},
                           {QStringLiteral("units"), units->text().trimmed()}};
    };
    const auto apply = [=](const QVariantMap& data) {
        const QSignalBlocker p(pixels), l(logical), u(units);
        const auto scale = scaleFromValues(data);
        pixels->setValue(scale.pixelLength);
        logical->setValue(scale.logicalLength);
        units->setText(QString::fromStdString(scale.units));
        update();
    };
    presetControls(*dlg, col, preset, PresetKind::Scale, values, apply);
    QObject::connect(dlg, &QDialog::accepted, dlg, [=] {
        if (!units->text().trimmed().isEmpty()) accept({pixels->value(), logical->value(), units->text().trimmed().toStdString()});
    });
    new ScaleRuler(canvas, dlg, pixels, preset);
    pixels->setFocus();
    return dlg;
}

bool askDataPoints(QWidget* parent, std::array<bool, img::kDataPointCount>& points)
{
    using img::DataPoint;
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("dataPointsDialog"));
    dlg.setWindowTitle(QObject::tr("Sélectionner des points de données"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* presetRow = new QHBoxLayout;
    presetRow->addWidget(new QLabel(QObject::tr("Paramètre prédéfini du point de données :")));
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("dataPointsPreset"));
    preset->addItems({QObject::tr("Par défaut"), QObject::tr("Personnalisé")});
    preset->setCurrentIndex(std::all_of(points.begin(), points.end(), [](bool on) { return on; }) ? 0 : kCustom);
    presetRow->addWidget(preset, 1);
    left->addLayout(presetRow);
    // Quatre groupes, comme dans Photoshop ; « Nombre » est partagé par les trois sources
    std::array<bool, img::kDataPointCount> next = points;
    std::vector<std::pair<DataPoint, QCheckBox*>> boxes;
    const auto group = [&](const QString& title, std::initializer_list<DataPoint> ps, QGridLayout* grid, int row, int col) {
        auto* g = new QGroupBox(title);
        auto* v = new QVBoxLayout(g);
        for (DataPoint p : ps) {
            auto* b = new QCheckBox(QString::fromStdString(img::dataPointName(p)));
            b->setObjectName(QStringLiteral("dataPoint_") + QLatin1String(img::dataPointKey(p)));
            b->setChecked(next[static_cast<size_t>(p)]);
            v->addWidget(b);
            boxes.emplace_back(p, b);
        }
        v->addStretch(1);
        grid->addWidget(g, row, col, ps.size() > 8 ? 2 : 1, 1);
    };
    auto* grid = new QGridLayout;
    group(QObject::tr("Commun"),
          {DataPoint::Label, DataPoint::DateTime, DataPoint::Document, DataPoint::Source, DataPoint::Scale, DataPoint::ScaleUnits, DataPoint::ScaleFactor},
          grid, 0, 0);
    group(QObject::tr("Sélections"),
          {DataPoint::Count, DataPoint::Area, DataPoint::Perimeter, DataPoint::Circularity, DataPoint::Height, DataPoint::Width, DataPoint::GrayMin,
           DataPoint::GrayMax, DataPoint::GrayMean, DataPoint::GrayMedian, DataPoint::IntegratedDensity, DataPoint::Histogram},
          grid, 0, 1);
    auto* right = new QVBoxLayout;
    grid->addLayout(right, 1, 0);
    {
        auto* inner = new QGridLayout;
        group(QObject::tr("Outil Règle"), {DataPoint::Count, DataPoint::Length, DataPoint::Angle}, inner, 0, 0);
        group(QObject::tr("Outil Compteur"), {DataPoint::Count}, inner, 1, 0);
        right->addLayout(inner);
    }
    left->addLayout(grid);
    // OK demande au moins un point (PhotoCraft #17406)
    const auto allow = [&] {
        if (auto* ok = dlg.findChild<QPushButton*>(QStringLiteral("ok"))) ok->setEnabled(std::ranges::find(next, true) != next.end());
    };
    // Les cases d'un même point restent d'accord
    for (auto& [p, b] : boxes)
        QObject::connect(b, &QCheckBox::toggled, &dlg, [&boxes, p, &next, preset, &allow](bool on) {
            preset->setCurrentIndex(kCustom);
            next[static_cast<size_t>(p)] = on;
            allow();
            for (auto& [q, c] : boxes)
                if (q == p && c->isChecked() != on) {
                    const QSignalBlocker block(c);
                    c->setChecked(on);
                }
        });
    const auto values = [&next] { return QVariantMap{{QStringLiteral("points"), pointKeys(next)}}; };
    const auto apply = [&](const QVariantMap& data) {
        next = pointsFromKeys(data.value(QStringLiteral("points")));
        for (auto& [p, box] : boxes) {
            const QSignalBlocker blocked(box);
            box->setChecked(next[size_t(p)]);
        }
        allow();
    };
    presetControls(dlg, buttonColumn(dlg, root), preset, PresetKind::Points, values, apply);
    allow();
    if (dlg.exec() != QDialog::Accepted) return false;
    points = next;
    return true;
}

std::optional<ScaleMarkerOptions> askScaleMarker(QWidget* parent, const img::Document& doc, ScaleMarkerOptions start)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("scaleMarkerDialog"));
    dlg.setWindowTitle(QObject::tr("Marqueur d'échelle de mesure"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* form = new QFormLayout;
    left->addLayout(form);
    auto* lengthRow = new QHBoxLayout;
    auto* length = new QDoubleSpinBox;
    length->setObjectName(QStringLiteral("scaleMarkerLength"));
    length->setDecimals(4);
    length->setRange(0.0001, 1e9);
    length->setValue(start.length > 0 ? start.length : img::niceScaleLength(doc));
    lengthRow->addWidget(length, 1);
    lengthRow->addWidget(new QLabel(QString::fromStdString(doc.scale.units)));
    form->addRow(QObject::tr("Longueur :"), lengthRow);
    // Trois polices et des tailles fixes, sans mémoire d'une fois à l'autre (PhotoCraft #25869)
    auto* font = new QComboBox;
    font->setObjectName(QStringLiteral("scaleMarkerFont"));
    font->addItems({QStringLiteral("Arial"), QStringLiteral("Courier"), QStringLiteral("Times New Roman")});
    font->setCurrentIndex(2);
    form->addRow(QObject::tr("Police :"), font);
    auto* size = new QComboBox;
    size->setObjectName(QStringLiteral("scaleMarkerSize"));
    for (int pt : {4, 6, 8, 9, 10, 11, 12, 14, 18, 24, 30, 36, 48, 60, 72}) size->addItem(QString::number(pt) + QObject::tr(" pt"), pt);
    size->setCurrentIndex(size->findData(12));
    form->addRow(QObject::tr("Taille de la police :"), size);
    auto* text = new QCheckBox(QObject::tr("Afficher le texte"));
    text->setObjectName(QStringLiteral("scaleMarkerShowText"));
    text->setChecked(start.showText);
    form->addRow(text);
    // Deux boutons côte à côte (PhotoCraft #25883) ; rend le conteneur et le second bouton
    const auto pair = [&](const char* name, const QString& label, const QString& first, const QString& second, bool other) {
        auto* box = new QWidget;
        box->setObjectName(QLatin1String(name));
        auto* row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        auto* a = new QRadioButton(first);
        auto* b = new QRadioButton(second);
        (other ? b : a)->setChecked(true);
        row->addWidget(a);
        row->addWidget(b);
        row->addStretch(1);
        form->addRow(label, box);
        return std::pair{box, b};
    };
    const auto [position, top] = pair("scaleMarkerPosition", QObject::tr("Position du texte :"), QObject::tr("Bas"), QObject::tr("Haut"), start.textTop);
    const auto [color, white] = pair("scaleMarkerColor", QObject::tr("Couleur :"), QObject::tr("Noir"), QObject::tr("Blanc"), start.white);
    QObject::connect(text, &QCheckBox::toggled, position, &QWidget::setEnabled);
    position->setEnabled(text->isChecked());
    buttonColumn(dlg, root)->addStretch(1);
    while (dlg.exec() == QDialog::Accepted) {
        ScaleMarkerOptions o{length->value(), font->currentText(), size->currentData().toDouble(), text->isChecked(), top->isChecked(),
                             white->isChecked()};
        const double fontPx = o.fontSize * doc.resolution / 72;
        if (!img::scaleBarRect(doc, o.length, fontPx, o.showText, o.textTop)) {
            QMessageBox::warning(&dlg, QObject::tr("Marqueur d'échelle de mesure"),
                                 doc.height() < 8 ? QObject::tr("L'image est trop petite pour un marqueur d'échelle (8 pixels de haut au moins).")
                                                  : QObject::tr("Le marqueur d'échelle doit tenir dans la largeur de l'image (entre 1 et %1 pixels).").arg(doc.width()));
            continue;
        }
        return o;
    }
    return std::nullopt;
}
