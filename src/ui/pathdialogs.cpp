#include "pathdialogs.h"
#include "colorpicker.h"
#include "icons.h"

#include "blendcombo.h"
#include "core/pathcorners.h"
#include "scaledslider.h"
#include "session.h"
#include "shapepicker.h"
#include "preferences.h"
#include "toolstate.h"
#include "typefields.h"

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <algorithm>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

namespace {

// Largeur ou Hauteur d'une forme à créer. warns : un nombre tapé hors des limites prend la plus proche et doit une alerte
class SizeSpin final : public QDoubleSpinBox {
public:
    bool warns = false;
    mutable bool owed = false;
    QValidator::State validate(QString& text, int& pos) const override
    {
        const auto state = QDoubleSpinBox::validate(text, pos);
        return state == QValidator::Invalid && warns && number(text) ? QValidator::Intermediate : state;
    }
    void fixup(QString& text) const override
    {
        const auto v = warns ? number(text) : std::nullopt;
        if (!v) return QDoubleSpinBox::fixup(text);
        const double kept = std::clamp(*v, minimum(), maximum());
        owed = owed || kept != *v;
        text = textFromValue(kept) + suffix();
    }

private:
    std::optional<double> number(QString text) const
    {
        text = text.trimmed();
        if (const QString unit = suffix().trimmed(); !unit.isEmpty() && text.endsWith(unit)) text = text.chopped(unit.size()).trimmed();
        bool ok = false;
        const double v = locale().toDouble(text, &ok);
        return ok && std::isfinite(v) ? std::optional(v) : std::nullopt;
    }
};

bool pathShape(const img::Layer& l) { return l.shape && l.vmask && !img::liveShape(*l.vmask); }

QDialogButtonBox* okCancel(QDialog& dlg)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    return buttons;
}

// Groupe « Rendu » : Rayon de contour progressif, Lissage
QGroupBox* renderGroup(QDoubleSpinBox*& feather, QCheckBox*& antialias, double f, bool a)
{
    auto* box = new QGroupBox(QObject::tr("Rendu"));
    auto* form = new QFormLayout(box);
    feather = new QDoubleSpinBox;
    feather->setObjectName(QStringLiteral("pathFeather"));
    feather->setRange(0, 250);
    feather->setDecimals(1);
    feather->setSuffix(QObject::tr(" pixels"));
    feather->setValue(f);
    form->addRow(QObject::tr("Rayon de contour progressif :"), feather);
    antialias = new QCheckBox(QObject::tr("Lissage"));
    antialias->setChecked(a);
    form->addRow(QString(), antialias);
    return box;
}

} // namespace

bool canRoundCorners(const Session* session)
{
    if (!session || session->isTransforming()) return false;
    const auto& d = session->doc();
    return std::ranges::any_of(d.selectedLayers(), [&](int i) { return pathShape(d.layer(i)); });
}

void roundCornersDialog(QWidget* parent, Session* session)
{
    if (!canRoundCorners(session)) return;
    const QString title = QObject::tr("Arrondir les angles");
    std::vector<int> targets;
    for (int i : session->doc().selectedLayers()) {
        const auto& l = session->doc().layer(i);
        if (!pathShape(l)) continue;
        if (l.pixelsLocked()) {
            QMessageBox::warning(parent, title, QObject::tr("Le calque de forme « %1 » est verrouillé.").arg(QString::fromStdString(l.name)));
            return;
        }
        targets.push_back(i);
    }

    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.setObjectName(QStringLiteral("roundCornersDialog"));
    auto* form = new QFormLayout(&dlg);
    auto* radius = new QDoubleSpinBox;
    radius->setObjectName(QStringLiteral("cornerRadius"));
    radius->setRange(1, 10000);
    radius->setDecimals(2);
    radius->setSuffix(QObject::tr(" px"));
    radius->setValue(10);
    form->addRow(QObject::tr("Rayon :"), radius);
    auto* slider = new ScaledSlider(TrackScale::Log);
    slider->setRange(100, 1000000);
    slider->setValue(1000);
    slider->setMinimumWidth(250);
    form->addRow(slider);
    auto* preview = new QCheckBox(QObject::tr("Aperçu"));
    preview->setObjectName(QStringLiteral("preview"));
    preview->setChecked(true);
    form->addRow(preview);
    form->addRow(okCancel(dlg));

    // Chaque aperçu repart des courbes d'origine. Une validation de plusieurs calques ne crée qu'un état.
    const img::Document original = session->doc();
    const auto round = [&](img::Document& doc) {
        size_t count = 0;
        for (int i : targets) {
            auto& mask = *doc.layer(i).vmask;
            const size_t n = img::roundPathCorners(mask.path, radius->value());
            if (n) {
                mask.live.reset();
                mask.liveStamp = {};
                count += n;
            }
        }
        return count != 0;
    };
    const auto show = [&] {
        img::Document view = original;
        if (preview->isChecked()) round(view);
        session->previewDocument(view);
    };
    QObject::connect(slider, &QSlider::valueChanged, &dlg, [radius](int v) { radius->setValue(v / 100.); });
    QObject::connect(radius, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        const QSignalBlocker block(slider);
        slider->setValue(qRound(v * 100));
        if (preview->isChecked()) show();
    });
    QObject::connect(preview, &QCheckBox::toggled, &dlg, show);
    show();
    radius->selectAll();
    const bool accepted = dlg.exec() == QDialog::Accepted;
    session->previewDocument(original);
    if (accepted && !session->editLayers(round, title))
        QMessageBox::information(parent, title, QObject::tr("Ce tracé ne comporte aucun angle à arrondir."));
}

std::optional<QString> askPathName(QWidget* parent, const QString& title, const QString& name)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    auto* edit = new QLineEdit(name);
    edit->setObjectName(QStringLiteral("pathName"));
    edit->selectAll();
    form->addRow(QObject::tr("Nom :"), edit);
    form->addRow(okCancel(dlg));
    if (dlg.exec() != QDialog::Accepted || edit->text().trimmed().isEmpty()) return std::nullopt;
    return edit->text().trimmed();
}

std::optional<QString> askShapeName(QWidget* parent, const QString& name, const img::Path& path)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Nom de la forme"));
    auto* form = new QFormLayout(&dlg);
    if (!path.empty()) { // la forme que l'on nomme (PhotoCraft #16186)
        auto* preview = new QLabel;
        preview->setObjectName(QStringLiteral("shapePreview"));
        preview->setPixmap(shapeIcon(path, {48, 48}).pixmap({48, 48}, parent ? parent->devicePixelRatioF() : 1.));
        form->addRow(preview);
    }
    auto* edit = new QLineEdit(name);
    edit->setMaxLength(240);
    edit->setObjectName(QStringLiteral("shapeName"));
    edit->selectAll();
    form->addRow(QObject::tr("Nom :"), edit);
    form->addRow(okCancel(dlg));
    while (dlg.exec() == QDialog::Accepted) {
        if (!edit->text().trimmed().isEmpty()) return edit->text();
        QMessageBox::warning(&dlg, QObject::tr("Nom de la forme"), QObject::tr("Vous devez donner un nom à la forme."));
    }
    return std::nullopt;
}

std::optional<PathSelectionChoice> askPathSelection(QWidget* parent, const PathSelectionChoice& last, bool hasSelection)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Définir une sélection"));
    auto* root = new QVBoxLayout(&dlg);
    QDoubleSpinBox* feather;
    QCheckBox* antialias;
    root->addWidget(renderGroup(feather, antialias, last.feather, last.antialias));
    auto* opBox = new QGroupBox(QObject::tr("Opération"));
    auto* ops = new QVBoxLayout(opBox);
    auto* group = new QButtonGroup(&dlg);
    const std::pair<QString, img::Mask::Op> items[] = {{QObject::tr("Nouvelle sélection"), img::Mask::Op::Replace},
                                                       {QObject::tr("Ajouter à la sélection"), img::Mask::Op::Add},
                                                       {QObject::tr("Soustraire de la sélection"), img::Mask::Op::Subtract},
                                                       {QObject::tr("Intersection avec la sélection"), img::Mask::Op::Intersect}};
    for (const auto& [label, op] : items) {
        auto* b = new QRadioButton(label);
        group->addButton(b, static_cast<int>(op));
        b->setEnabled(hasSelection || op == img::Mask::Op::Replace); // sans sélection, seule une nouvelle sélection a un sens
        b->setChecked(op == (hasSelection ? last.op : img::Mask::Op::Replace));
        ops->addWidget(b);
    }
    root->addWidget(opBox);
    root->addWidget(okCancel(dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return PathSelectionChoice{feather->value(), antialias->isChecked(), static_cast<img::Mask::Op>(group->checkedId())};
}

std::optional<PathFillChoice> askPathFill(QWidget* parent, const PathFillChoice& last, const PathFillLimits& limits)
{
    using C = PathFillChoice;
    QDialog dlg(parent);
    dlg.setWindowTitle(limits.subpath ? QObject::tr("Fond du sous-tracé") : QObject::tr("Fond du tracé"));
    auto* root = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* contents = new QComboBox;
    contents->setObjectName(QStringLiteral("pathFillContents"));
    contents->addItem(QObject::tr("Couleur de premier plan"), C::Foreground);
    contents->addItem(QObject::tr("Couleur d'arrière-plan"), C::Background);
    contents->addItem(QObject::tr("Couleur…"), C::Custom);
    contents->insertSeparator(contents->count());
    contents->addItem(QObject::tr("Contenu pris en compte"), C::ContentAware);
    contents->addItem(QObject::tr("Motif"), C::Pattern);
    contents->addItem(QObject::tr("Historique"), C::History);
    contents->insertSeparator(contents->count());
    contents->addItem(QObject::tr("Noir"), C::Black);
    contents->addItem(QObject::tr("50 % gris"), C::Gray);
    contents->addItem(QObject::tr("Blanc"), C::White);
    if (auto* model = qobject_cast<QStandardItemModel*>(contents->model()))
        for (const auto& [c, on] : {std::pair(C::ContentAware, false), std::pair(C::History, limits.history), std::pair(C::Gray, limits.gray)}) model->item(contents->findData(c))->setEnabled(on);
    contents->setCurrentIndex((last.contents == C::History && !limits.history) || (last.contents == C::Gray && !limits.gray) ? 0 : std::max(0, contents->findData(last.contents)));
    QColor custom = last.contents == C::Custom ? last.custom : limits.foreground;
    std::optional<ToolState::PickedValues> pick = last.contents == C::Custom ? last.pick : std::nullopt;
    QObject::connect(contents, &QComboBox::activated, &dlg, [&](int index) {
        if (contents->itemData(index).toInt() != C::Custom) return;
        ColorPickerDialog chooser(custom, &dlg, QObject::tr("Sélecteur de couleurs (couleur de remplissage)"));
        chooser.useLight();
        if (pick && pick->shown == custom) pick->showIn(chooser);
        if (chooser.exec() != QDialog::Accepted) return;
        custom = chooser.color();
        pick = ToolState::PickedValues::of(chooser);
    });
    top->addRow(QObject::tr("Contenu :"), contents);
    root->addLayout(top);
    auto* blend = new QGroupBox(QObject::tr("Options de fusion"));
    auto* bf = new QFormLayout(blend);
    auto* mode = new QComboBox;
    fillBlendModes(mode, true, true);
    mode->setObjectName(QStringLiteral("pathFillMode"));
    setPaintModesEnabled(mode, limits.transparency, !limits.single);
    selectBlendMode(mode, usableMode(last.mode, limits.transparency, !limits.single));
    greyBlendModes(mode, img::greyedModes(limits.format));
    auto* opacity = new QSpinBox;
    opacity->setRange(1, 100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setValue(last.opacity);
    auto* preserve = new QCheckBox(QObject::tr("Conserver les zones transparentes"));
    preserve->setObjectName(QStringLiteral("pathFillPreserve"));
    preserve->setChecked(last.preserve || limits.forced);
    preserve->setEnabled(!limits.forced);
    bf->addRow(QObject::tr("Mode :"), mode);
    bf->addRow(QObject::tr("Opacité :"), opacity);
    bf->addRow(QString(), preserve);
    root->addWidget(blend);
    QDoubleSpinBox* feather;
    QCheckBox* antialias;
    root->addWidget(renderGroup(feather, antialias, last.feather, last.antialias && !limits.hardEdges));
    antialias->setEnabled(!limits.hardEdges);
    root->addWidget(okCancel(dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return PathFillChoice{contents->currentData().toInt(), custom, pick, blendModeOf(mode), opacity->value(), limits.forced ? last.preserve : preserve->isChecked(),
                          feather->value(), limits.hardEdges ? last.antialias : antialias->isChecked()};
}

std::optional<PathStrokeChoice> askPathStroke(QWidget* parent, const PathStrokeChoice& last, bool oneSubpath)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(oneSubpath ? QObject::tr("Contour du sous-tracé") : QObject::tr("Contour du tracé"));
    auto* form = new QFormLayout(&dlg);
    auto* tool = new QComboBox;
    tool->setObjectName(QStringLiteral("pathStrokeTool"));
    for (auto t : PathStrokeChoice::tools) tool->addItem(icons::get(QLatin1String(toolInfo(t).icon)), toolShortName(t), static_cast<int>(t));
    tool->setCurrentIndex(std::max(0, tool->findData(static_cast<int>(last.tool))));
    auto* simulate = new QCheckBox(QObject::tr("Simuler la pression"));
    simulate->setChecked(last.simulatePressure);
    form->addRow(QObject::tr("Outil :"), tool);
    form->addRow(QString(), simulate);
    form->addRow(okCancel(dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return PathStrokeChoice{static_cast<Tool>(tool->currentData().toInt()), simulate->isChecked()};
}

std::optional<double> askWorkPathTolerance(QWidget* parent, double last, const QString& title)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title.isEmpty() ? QObject::tr("Créer un tracé de travail") : title);
    auto* form = new QFormLayout(&dlg);
    auto* tolerance = new QDoubleSpinBox;
    tolerance->setObjectName(QStringLiteral("pathTolerance"));
    tolerance->setRange(0.5, 10);
    tolerance->setDecimals(1);
    tolerance->setSingleStep(0.5);
    tolerance->setSuffix(QObject::tr(" pixels"));
    tolerance->setValue(last);
    form->addRow(QObject::tr("Tolérance :"), tolerance);
    form->addRow(okCancel(dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return tolerance->value();
}

std::optional<ClippingPathChoice> askClippingPath(QWidget* parent, const QStringList& names, int chosen, double flatness)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Tracé de détourage"));
    dlg.setObjectName(QStringLiteral("clippingPathDialog"));
    auto* form = new QFormLayout(&dlg);
    auto* path = new QComboBox;
    path->setObjectName(QStringLiteral("clippingPathName"));
    path->addItem(QObject::tr("Aucun"));
    path->addItems(names);
    path->setCurrentIndex(std::clamp(chosen + 1, 0, static_cast<int>(names.size())));
    form->addRow(QObject::tr("Tracé :"), path);
    auto* flat = new QDoubleSpinBox;
    flat->setObjectName(QStringLiteral("clippingPathFlatness"));
    flat->setRange(0, 100);
    flat->setDecimals(1);
    flat->setSingleStep(0.5);
    flat->setSuffix(QObject::tr(" pixels de périphérique"));
    flat->setValue(flatness);
    form->addRow(QObject::tr("Flèche :"), flat);
    // Sans tracé, la flèche n'a pas d'objet
    const auto sync = [path, flat] { flat->setEnabled(path->currentIndex() > 0); };
    QObject::connect(path, &QComboBox::currentIndexChanged, &dlg, sync);
    sync();
    form->addRow(okCancel(dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return ClippingPathChoice{path->currentIndex() - 1, flat->value()};
}

std::optional<ShapeSizeChoice> askShapeSize(QWidget* parent, int kind, const ShapeSizeChoice& last, QSize document, double dpi, int rulerUnit)
{
    static const char* titles[] = {QT_TRANSLATE_NOOP("QObject", "Créer un rectangle"), QT_TRANSLATE_NOOP("QObject", "Créer une ellipse"),
                                   QT_TRANSLATE_NOOP("QObject", "Créer un triangle"), QT_TRANSLATE_NOOP("QObject", "Créer un polygone"),
                                   QT_TRANSLATE_NOOP("QObject", "Créer une étoile")};
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr(titles[std::clamp(kind, 0, 4)]));
    auto* form = new QFormLayout(&dlg);
    const auto field = [&](const QString& name, double v, double lo, double hi, const QString& suffix) {
        auto* sp = new SizeSpin;
        sp->setObjectName(name);
        sp->setRange(lo, hi);
        sp->setDecimals(0);
        sp->setSuffix(suffix);
        sp->setValue(v);
        return sp;
    };
    auto* width = field(QStringLiteral("shapeWidth"), 0, 0, 1, {});
    auto* height = field(QStringLiteral("shapeHeight"), 0, 0, 1, {});
    int unit = last.unit >= 0 ? last.unit : rulerUnit;
    double pixels[2] = {last.width, last.height};
    SizeSpin* const sizes[2] = {width, height};
    const auto scale = [&](int i) { return Preferences::unitPixels(unit, i == 0 ? document.width() : document.height(), dpi); };
    const auto showUnit = [&] {
        for (int i = 0; i < 2; ++i) {
            const QSignalBlocker block(sizes[i]);
            sizes[i]->warns = true;
            sizes[i]->setDecimals(Preferences::unitDecimals(unit));
            sizes[i]->setSuffix(unit == 6 ? QObject::tr(" %") : CropSettings::unitSuffix(unit));
            sizes[i]->setRange((i == 0 && kind == 0 ? 0 : 1) / scale(i), 300000 / scale(i));
            sizes[i]->setValue(pixels[i] / scale(i));
            for (QAction* a : sizes[i]->actions()) a->setChecked(a->data().toInt() == unit);
        }
    };
    for (int i = 0; i < 2; ++i) {
        QObject::connect(sizes[i], &QDoubleSpinBox::valueChanged, &dlg, [&, i](double v) { pixels[i] = v * scale(i); });
        sizes[i]->setContextMenuPolicy(Qt::ActionsContextMenu);
        for (int u = 0; u < 6; ++u) {
            QAction* a = sizes[i]->addAction(Preferences::unitNames().at(u));
            a->setCheckable(true);
            a->setData(u);
            QObject::connect(a, &QAction::triggered, &dlg, [&, u] {
                for (QDoubleSpinBox* s : sizes) s->interpretText();
                unit = u;
                showUnit();
            });
        }
    }
    showUnit();
    form->addRow(QObject::tr("Largeur :"), width);
    form->addRow(QObject::tr("Hauteur :"), height);
    QDoubleSpinBox *radius = nullptr, *star = nullptr;
    QSpinBox* sides = nullptr;
    if (kind >= 3) {
        sides = new QSpinBox;
        sides->setObjectName(QStringLiteral("shapeSides"));
        sides->setRange(3, kind == 4 ? 20 : 100);
        sides->setValue(last.sides);
        form->addRow(QObject::tr("Nombre de côtés :"), sides);
    }
    if (kind != 1) {
        radius = field(QStringLiteral("shapeRadius"), last.radius, 0, 300000, QObject::tr(" px"));
        form->addRow(QObject::tr("Rayon des angles :"), radius);
    }
    if (kind == 3) {
        star = field(QStringLiteral("starIndent"), last.starIndent, 0, 99, QObject::tr(" %"));
        form->addRow(QObject::tr("Indentation des côtés en étoile :"), star);
    }
    auto* center = new QCheckBox(QObject::tr("À partir du centre"));
    center->setObjectName(QStringLiteral("fromCenter"));
    center->setChecked(last.fromCenter);
    form->addRow(QString(), center);
    QDialogButtonBox* buttons = okCancel(dlg);
    form->addRow(buttons);
    // L'alerte passe avant la création, et Annuler l'emporte : elle attend que la souris soit relâchée
    const auto warned = [&] {
        const bool first = std::exchange(width->owed, false), second = std::exchange(height->owed, false);
        if (!first && !second) return false;
        QLocale locale;
        locale.setNumberOptions(QLocale::OmitGroupSeparator);
        const SizeSpin* past = first ? width : height;
        const auto bound = [&](double v) { return locale.toString(v, 'f', std::max(2, past->decimals())) + past->suffix(); };
        // Créer une ellipse met son propre titre, les autres le nom de l'application (PhotoCraft #13230)
        auto* box = new QMessageBox(QMessageBox::Warning, kind == 1 ? dlg.windowTitle() : QStringLiteral("Imagine"),
                                    TypeFields::rangeWarning(bound(past->minimum()), bound(past->maximum())), QMessageBox::Ok, &dlg);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setObjectName(QStringLiteral("emptiedFieldAlert"));
        box->open();
        return true;
    };
    QObject::disconnect(buttons, &QDialogButtonBox::accepted, nullptr, nullptr);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        for (SizeSpin* s : sizes) s->interpretText();
        if (!warned()) dlg.accept();
    });
    auto* later = new QTimer(&dlg);
    later->setInterval(20);
    QObject::connect(later, &QTimer::timeout, &dlg, [&, later] {
        if (QGuiApplication::mouseButtons() != Qt::NoButton) return;
        later->stop();
        warned();
    });
    for (SizeSpin* s : sizes)
        QObject::connect(s, &QAbstractSpinBox::editingFinished, later, [s, later] {
            if (s->owed) later->start();
        });
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    ShapeSizeChoice c = last;
    c.width = pixels[0];
    c.height = pixels[1];
    c.unit = unit == rulerUnit ? -1 : unit;
    if (radius) c.radius = radius->value();
    if (sides) c.sides = sides->value();
    if (star) c.starIndent = star->value();
    c.fromCenter = center->isChecked();
    return c;
}

std::optional<LineSizeChoice> askLineSize(QWidget* parent, const LineSizeChoice& initial)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("createLineDialog"));
    dlg.setWindowTitle(QObject::tr("Créer un trait"));
    auto* form = new QFormLayout(&dlg);
    const auto field = [&](const QString& name, const QString& label, double value, double lo, double hi, const QString& suffix) {
        auto* sp = new QDoubleSpinBox;
        sp->setObjectName(name);
        sp->setDecimals(2);
        sp->setRange(lo, hi);
        sp->setValue(value);
        sp->setSuffix(suffix);
        form->addRow(label, sp);
        return sp;
    };
    auto* length = field(QStringLiteral("lineLength"), QObject::tr("Longueur :"), initial.length, 0.01, 300000, QObject::tr(" px"));
    auto* angle = field(QStringLiteral("lineAngle"), QObject::tr("Angle :"), initial.angle, -180, 180, QStringLiteral(" °"));
    auto* weight = field(QStringLiteral("lineWeight"), QObject::tr("Épaisseur :"), initial.weight, 1, 1000, QObject::tr(" px"));
    auto* center = new QCheckBox(QObject::tr("À partir du centre"));
    center->setObjectName(QStringLiteral("fromCenter"));
    center->setChecked(initial.fromCenter);
    form->addRow(QString(), center);
    form->addRow(okCancel(dlg));
    length->selectAll();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return LineSizeChoice{length->value(), angle->value(), weight->value(), center->isChecked()};
}
