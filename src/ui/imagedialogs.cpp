#include "imagedialogs.h"

#include "blendcombo.h"
#include "icons.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QMessageBox>
#include <QLineEdit>
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QRadioButton>
#include <QSpinBox>
#include <QToolButton>

#include <cmath>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("ImageDialogs", text);
}

QDialogButtonBox* okCancel(QDialog* dlg)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return buttons;
}

// Poids en mémoire d'une image RVB 8 bits aplatie, comme l'affiche Photoshop.
QString megabytes(double width, double height)
{
    return tr("%1 Mo").arg(QLocale().toString(width * height * 3 / (1024.0 * 1024.0), 'f', 1));
}

} // namespace

std::optional<ImageSizeChoice> askImageSize(QWidget* parent, int width, int height, int maxSide)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Taille de l'image"));
    auto* grid = new QGridLayout(&dlg);
    auto* size = new QLabel;
    auto* dims = new QLabel;
    auto* w = new QDoubleSpinBox;
    auto* h = new QDoubleSpinBox;
    auto* wUnit = new QComboBox;
    auto* hUnit = new QComboBox;
    for (QComboBox* u : {wUnit, hUnit}) u->addItems({tr("Pixels"), tr("Pourcentage")});
    auto* link = new QToolButton;
    link->setIcon(icons::get(QStringLiteral("link")));
    link->setToolTip(tr("Conserver les proportions"));
    link->setCheckable(true);
    link->setChecked(true);
    auto* resolution = new QDoubleSpinBox;
    resolution->setRange(1, 9999);
    resolution->setValue(72);
    resolution->setEnabled(false); // la résolution du document n'est pas encore gérée
    auto* resolutionUnit = new QComboBox;
    resolutionUnit->addItems({tr("Pixels/pouce"), tr("Pixels/centimètre")});
    resolutionUnit->setEnabled(false);
    auto* resample = new QCheckBox(tr("Rééchantillonnage :"));
    resample->setChecked(true);
    resample->setEnabled(false); // sans rééchantillonnage, seule la résolution change
    auto* method = new QComboBox;
    method->addItem(tr("Automatique"), static_cast<int>(img::Resample::Bicubic));
    method->insertSeparator(1);
    method->addItem(tr("Bicubique (dégradés lisses)"), static_cast<int>(img::Resample::Bicubic));
    method->addItem(tr("Au plus proche (contours nets)"), static_cast<int>(img::Resample::Nearest));
    method->addItem(tr("Bilinéaire"), static_cast<int>(img::Resample::Bilinear));

    grid->addWidget(new QLabel(tr("Taille de l'image :")), 0, 0);
    grid->addWidget(size, 0, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Dimensions :")), 1, 0);
    grid->addWidget(dims, 1, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Largeur :")), 2, 0);
    grid->addWidget(w, 2, 1);
    grid->addWidget(wUnit, 2, 2);
    grid->addWidget(link, 2, 3, 2, 1);
    grid->addWidget(new QLabel(tr("Hauteur :")), 3, 0);
    grid->addWidget(h, 3, 1);
    grid->addWidget(hUnit, 3, 2);
    grid->addWidget(new QLabel(tr("Résolution :")), 4, 0);
    grid->addWidget(resolution, 4, 1);
    grid->addWidget(resolutionUnit, 4, 2);
    grid->addWidget(resample, 5, 0);
    grid->addWidget(method, 5, 1, 1, 2);
    grid->addWidget(okCancel(&dlg), 6, 0, 1, 4);

    // Taille demandée en pixels ; les champs la montrent dans l'unité choisie
    double pw = width, ph = height;
    bool syncing = false;
    const auto show = [&] {
        syncing = true;
        const bool percent = wUnit->currentIndex() == 1;
        for (QDoubleSpinBox* s : {w, h}) {
            s->setDecimals(percent ? 2 : 0);
            s->setRange(percent ? 0.01 : 1, percent ? 100.0 * maxSide / std::min(width, height) : maxSide);
        }
        w->setValue(percent ? pw * 100 / width : pw);
        h->setValue(percent ? ph * 100 / height : ph);
        size->setText(pw == width && ph == height ? megabytes(pw, ph) : tr("%1 (était %2)").arg(megabytes(pw, ph), megabytes(width, height)));
        dims->setText(tr("%1 px × %2 px").arg(std::lround(pw)).arg(std::lround(ph)));
        syncing = false;
    };
    const auto edited = [&](bool widthEdited) {
        if (syncing) return;
        const bool percent = wUnit->currentIndex() == 1;
        const double limit = maxSide;
        if (widthEdited) {
            pw = std::clamp(percent ? w->value() * width / 100 : w->value(), 1.0, limit);
            if (link->isChecked()) ph = std::clamp(pw * height / width, 1.0, limit);
        } else {
            ph = std::clamp(percent ? h->value() * height / 100 : h->value(), 1.0, limit);
            if (link->isChecked()) pw = std::clamp(ph * width / height, 1.0, limit);
        }
        show();
    };
    QObject::connect(w, &QDoubleSpinBox::valueChanged, &dlg, [&] { edited(true); });
    QObject::connect(h, &QDoubleSpinBox::valueChanged, &dlg, [&] { edited(false); });
    const auto unitChanged = [&](int index) {
        syncing = true;
        wUnit->setCurrentIndex(index);
        hUnit->setCurrentIndex(index);
        syncing = false;
        show();
    };
    QObject::connect(wUnit, &QComboBox::currentIndexChanged, &dlg, unitChanged);
    QObject::connect(hUnit, &QComboBox::currentIndexChanged, &dlg, unitChanged);
    show();

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return ImageSizeChoice{static_cast<int>(std::lround(pw)), static_cast<int>(std::lround(ph)), static_cast<img::Resample>(method->currentData().toInt())};
}

std::optional<CanvasChoice> askCanvasSize(QWidget* parent, int width, int height, int maxSide, bool hasBackground)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Taille de la zone de travail"));
    auto* layout = new QVBoxLayout(&dlg);

    auto* current = new QGroupBox(tr("Taille actuelle : %1").arg(megabytes(width, height)));
    auto* currentGrid = new QGridLayout(current);
    currentGrid->addWidget(new QLabel(tr("Largeur :")), 0, 0);
    currentGrid->addWidget(new QLabel(tr("%1 pixels").arg(width)), 0, 1);
    currentGrid->addWidget(new QLabel(tr("Hauteur :")), 1, 0);
    currentGrid->addWidget(new QLabel(tr("%1 pixels").arg(height)), 1, 1);
    layout->addWidget(current);

    auto* next = new QGroupBox;
    auto* grid = new QGridLayout(next);
    auto* w = new QSpinBox;
    auto* h = new QSpinBox;
    auto* relative = new QCheckBox(tr("Relative"));
    grid->addWidget(new QLabel(tr("Largeur :")), 0, 0);
    grid->addWidget(w, 0, 1);
    grid->addWidget(new QLabel(tr("pixels")), 0, 2);
    grid->addWidget(new QLabel(tr("Hauteur :")), 1, 0);
    grid->addWidget(h, 1, 1);
    grid->addWidget(new QLabel(tr("pixels")), 1, 2);
    grid->addWidget(relative, 2, 1);
    // Position : neuf cases, celle qui est cochée reste fixe et la zone de travail grandit autour
    grid->addWidget(new QLabel(tr("Position :")), 3, 0, Qt::AlignTop);
    auto* anchors = new QButtonGroup(&dlg);
    auto* anchorGrid = new QGridLayout;
    anchorGrid->setSpacing(1);
    for (int i = 0; i < 9; ++i) {
        auto* b = new QToolButton;
        b->setCheckable(true);
        b->setFixedSize(22, 22);
        anchors->addButton(b, i);
        anchorGrid->addWidget(b, i / 3, i % 3);
    }
    anchors->button(4)->setChecked(true);
    const auto markAnchor = [anchors] {
        for (int i = 0; i < 9; ++i) anchors->button(i)->setIcon(i == anchors->checkedId() ? icons::get(QStringLiteral("circle-dot")) : QIcon());
    };
    QObject::connect(anchors, &QButtonGroup::idClicked, &dlg, markAnchor);
    markAnchor();
    grid->addLayout(anchorGrid, 3, 1, Qt::AlignLeft);
    layout->addWidget(next);

    auto* colorRow = new QHBoxLayout;
    colorRow->addWidget(new QLabel(tr("Couleur d'arrière-plan de la zone de travail :")));
    auto* color = new QComboBox;
    color->addItems({tr("Premier plan"), tr("Arrière-plan"), tr("Blanc"), tr("Noir"), tr("Gris"), tr("Autre…")});
    color->setCurrentIndex(static_cast<int>(CanvasColor::Background));
    color->setEnabled(hasBackground); // sans calque Arrière-plan, la zone ajoutée est transparente
    colorRow->addWidget(color);
    layout->addLayout(colorRow);
    layout->addWidget(okCancel(&dlg));

    const auto newSize = [&] { return relative->isChecked() ? QSize(width + w->value(), height + h->value()) : QSize(w->value(), h->value()); };
    w->setRange(1, maxSide);
    h->setRange(1, maxSide);
    w->setValue(width);
    h->setValue(height);
    const auto retitle = [&] { next->setTitle(tr("Nouvelle taille : %1").arg(megabytes(newSize().width(), newSize().height()))); };
    QObject::connect(w, &QSpinBox::valueChanged, &dlg, retitle);
    QObject::connect(h, &QSpinBox::valueChanged, &dlg, retitle);
    QObject::connect(relative, &QCheckBox::toggled, &dlg, [&](bool rel) {
        // Les valeurs gardent la même taille finale en changeant de mode
        const QSize keep = rel ? QSize(w->value(), h->value()) : QSize(width + w->value(), height + h->value());
        w->setRange(rel ? 1 - width : 1, rel ? maxSide - width : maxSide);
        h->setRange(rel ? 1 - height : 1, rel ? maxSide - height : maxSide);
        w->setValue(rel ? keep.width() - width : keep.width());
        h->setValue(rel ? keep.height() - height : keep.height());
        retitle();
    });
    retitle();

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const QSize s = newSize();
    // Case de gauche, du milieu ou de droite : toute la différence va à droite, des deux côtés ou à gauche
    const int col = anchors->checkedId() % 3, row = anchors->checkedId() / 3;
    const int dx = width - s.width(), dy = height - s.height(); // ce qui est retiré (négatif : ajouté)
    const int left = col == 0 ? 0 : col == 1 ? dx / 2 : dx;
    const int top = row == 0 ? 0 : row == 1 ? dy / 2 : dy;
    return CanvasChoice{QRect(left, top, s.width(), s.height()), static_cast<CanvasColor>(color->currentIndex())};
}

std::optional<TrimChoice> askTrim(QWidget* parent)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Rogner"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* basis = new QGroupBox(tr("D'après"));
    auto* basisLayout = new QVBoxLayout(basis);
    auto* transparent = new QRadioButton(tr("Pixels transparents"));
    auto* topLeft = new QRadioButton(tr("Couleur du pixel supérieur gauche"));
    auto* bottomRight = new QRadioButton(tr("Couleur du pixel inférieur droit"));
    topLeft->setChecked(true);
    for (QRadioButton* b : {transparent, topLeft, bottomRight}) basisLayout->addWidget(b);
    layout->addWidget(basis);
    auto* away = new QGroupBox(tr("Rogner"));
    auto* awayGrid = new QGridLayout(away);
    auto* top = new QCheckBox(tr("Haut"));
    auto* left = new QCheckBox(tr("Gauche"));
    auto* bottom = new QCheckBox(tr("Bas"));
    auto* right = new QCheckBox(tr("Droite"));
    for (QCheckBox* c : {top, left, bottom, right}) c->setChecked(true);
    awayGrid->addWidget(top, 0, 0);
    awayGrid->addWidget(left, 0, 1);
    awayGrid->addWidget(bottom, 1, 0);
    awayGrid->addWidget(right, 1, 1);
    layout->addWidget(away);
    layout->addWidget(okCancel(&dlg));

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    TrimChoice c;
    c.basis = transparent->isChecked() ? img::TrimBasis::Transparent : topLeft->isChecked() ? img::TrimBasis::TopLeftColor : img::TrimBasis::BottomRightColor;
    c.sides = {top->isChecked(), bottom->isChecked(), left->isChecked(), right->isChecked()};
    return c;
}

std::optional<double> askRotation(QWidget* parent)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Rotation de la zone de travail"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Angle :")));
    auto* angle = new QDoubleSpinBox;
    angle->setRange(-359.99, 359.99);
    angle->setDecimals(2);
    angle->setSuffix(QStringLiteral(" °"));
    row->addWidget(angle);
    auto* cw = new QRadioButton(tr("Horaire"));
    auto* ccw = new QRadioButton(tr("Antihoraire"));
    cw->setChecked(true);
    row->addWidget(cw);
    row->addWidget(ccw);
    layout->addLayout(row);
    layout->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return ccw->isChecked() ? -angle->value() : angle->value();
}

std::optional<uint8_t> askLocks(QWidget* parent, uint8_t current)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Verrouiller les calques"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* box = new QGroupBox(tr("Verrouiller :"));
    auto* grid = new QGridLayout(box);
    auto* transparency = new QCheckBox(tr("Transparence"));
    auto* image = new QCheckBox(tr("Image"));
    auto* position = new QCheckBox(tr("Position"));
    auto* nesting = new QCheckBox(tr("Imbrication automatique"));
    nesting->setEnabled(false); // pas de plans de travail
    auto* all = new QCheckBox(tr("Tout"));
    transparency->setChecked(current & img::LockTransparency);
    image->setChecked(current & img::LockPixels);
    position->setChecked(current & img::LockPosition);
    all->setChecked(current & img::LockAll);
    grid->addWidget(transparency, 0, 0);
    grid->addWidget(image, 0, 1);
    grid->addWidget(position, 1, 0);
    grid->addWidget(nesting, 1, 1);
    grid->addWidget(all, 2, 0);
    // « Tout » coche et grise les autres
    const auto sync = [=] {
        for (QCheckBox* c : {transparency, image, position}) c->setEnabled(!all->isChecked());
    };
    QObject::connect(all, &QCheckBox::toggled, &dlg, sync);
    sync();
    layout->addWidget(box);
    layout->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    uint8_t locks = 0;
    if (transparency->isChecked()) locks |= img::LockTransparency;
    if (image->isChecked()) locks |= img::LockPixels;
    if (position->isChecked()) locks |= img::LockPosition;
    if (all->isChecked()) locks |= img::LockAll;
    return locks;
}

namespace {
// Boîte « Nouveau groupe » ou « Nouveau calque » de Photoshop
std::optional<GroupChoice> askNameModeOpacity(QWidget* parent, const QString& title, const QString& name, bool group)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* nameEdit = new QLineEdit(name);
    nameEdit->selectAll();
    auto* color = new QComboBox;
    color->addItem(tr("Sans"));
    color->setEnabled(false); // couleurs des calques : pas encore faites
    auto* mode = new QComboBox;
    fillBlendModes(mode);
    setPassThroughOffered(mode, group);
    selectBlendMode(mode, group ? img::BlendMode::PassThrough : img::BlendMode::Normal);
    auto* opacity = new QSpinBox;
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setSuffix(QStringLiteral(" %"));
    form->addRow(tr("Nom :"), nameEdit);
    form->addRow(tr("Couleur :"), color);
    form->addRow(tr("Mode :"), mode);
    form->addRow(tr("Opacité :"), opacity);
    layout->addLayout(form);
    layout->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return GroupChoice{nameEdit->text().isEmpty() ? name : nameEdit->text(), blendModeOf(mode), opacity->value()};
}
} // namespace

std::optional<GroupChoice> askNewGroup(QWidget* parent, const QString& name, bool fromLayers)
{
    return askNameModeOpacity(parent, fromLayers ? tr("Nouveau groupe d'après des calques") : tr("Nouveau groupe"), name, true);
}

std::optional<GroupChoice> askNewLayer(QWidget* parent, const QString& name)
{
    return askNameModeOpacity(parent, tr("Nouveau calque"), name, false);
}

std::optional<bool> askDeleteGroup(QWidget* parent)
{
    // Même question et mêmes boutons que Photoshop
    QMessageBox box(QMessageBox::Question, tr("Imagine"), tr("Supprimer le groupe et son contenu, ou le groupe seulement ?"), QMessageBox::NoButton, parent);
    QPushButton* all = box.addButton(tr("Groupe et contenu"), QMessageBox::DestructiveRole);
    QPushButton* only = box.addButton(tr("Groupe seulement"), QMessageBox::AcceptRole);
    box.addButton(tr("Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(all);
    box.exec();
    if (box.clickedButton() == all) return true;
    if (box.clickedButton() == only) return false;
    return std::nullopt;
}
