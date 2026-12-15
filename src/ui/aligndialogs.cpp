#include "aligndialogs.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

namespace {

using img::pano::Layout;

QString tr(const char* text) { return QCoreApplication::translate("AlignDialogs", text); }

struct Choice {
    const char* id;
    const char* label;
    const char* description;
};
// Dans l'ordre de la boîte, celui de img::pano::Layout
constexpr Choice kProjections[] = {
    {"auto", QT_TRANSLATE_NOOP("AlignDialogs", "Automatique"), QT_TRANSLATE_NOOP("AlignDialogs", "Choisit la meilleure projection.")},
    {"perspective", QT_TRANSLATE_NOOP("AlignDialogs", "Perspective"), QT_TRANSLATE_NOOP("AlignDialogs", "Autorise seulement une transformation en perspective des images.")},
    {"collage", QT_TRANSLATE_NOOP("AlignDialogs", "Collage"), QT_TRANSLATE_NOOP("AlignDialogs", "Autorise la rotation, la mise à l'échelle et le déplacement des images.")},
    {"cylindrical", QT_TRANSLATE_NOOP("AlignDialogs", "Cylindrique"), QT_TRANSLATE_NOOP("AlignDialogs", "Autorise seulement une transformation cylindrique des images.")},
    {"spherical", QT_TRANSLATE_NOOP("AlignDialogs", "Sphérique"), QT_TRANSLATE_NOOP("AlignDialogs", "Autorise seulement une transformation sphérique des images.")},
    {"reposition", QT_TRANSLATE_NOOP("AlignDialogs", "Repositionner"), QT_TRANSLATE_NOOP("AlignDialogs", "Autorise seulement le déplacement des images.")},
};

int projectionIndex(const QString& id)
{
    for (int i = 0; i < 6; ++i)
        if (id == QLatin1String(kProjections[i].id)) return i;
    return 0;
}

// Petit dessin sous un bouton radio ; un clic dessus ne choisit rien
class Picture : public QWidget {
public:
    Picture(QSize size, std::function<void(QPainter&, const QRectF&, const QPalette&)> draw) : draw_(std::move(draw)) { setFixedSize(size); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().base());
        p.drawRoundedRect(rect(), 3, 3);
        QColor fill = palette().highlight().color();
        fill.setAlpha(90);
        p.setPen(QPen(palette().color(QPalette::Text), 1));
        p.setBrush(fill);
        draw_(p, QRectF(rect()), palette());
    }

private:
    std::function<void(QPainter&, const QRectF&, const QPalette&)> draw_;
};

void arrow(QPainter& p, QPointF from, QPointF by)
{
    const QPointF tip = from + by;
    const double a = std::atan2(by.y(), by.x());
    p.drawLine(from, tip);
    for (const double turn : {2.6, -2.6}) p.drawLine(tip, tip + 4 * QPointF(std::cos(a + turn), std::sin(a + turn)));
}
void doubleArrow(QPainter& p, QPointF a, QPointF b)
{
    arrow(p, a, b - a);
    arrow(p, b, a - b);
}
QRectF centred(QPointF c, double w, double h) { return {c.x() - w / 2, c.y() - h / 2, w, h}; }

void drawProjection(QPainter& p, const QRectF& r, Layout layout)
{
    const QPointF c = r.center();
    const auto at = [&](double x, double y) { return c + QPointF(x, y); };
    const QRectF image = centred(c, 22, 15);
    switch (layout) {
    case Layout::Auto:
        p.drawRect(image);
        for (const double sx : {-1., 1.})
            for (const double sy : {-1., 1.}) arrow(p, at(sx * 11, sy * 7.5), QPointF(sx * 6, sy * 5));
        break;
    case Layout::Perspective:
        p.drawPolygon(QPolygonF{at(-26, -6), at(-12, -10), at(-12, 10), at(-26, 6)});
        p.drawRect(centred(c, 22, 20));
        p.drawPolygon(QPolygonF{at(12, -10), at(26, -6), at(26, 6), at(12, 10)});
        break;
    case Layout::Collage:
        p.save();
        p.translate(c);
        p.rotate(-17);
        p.drawRect(centred({0, 0}, 22, 15));
        p.restore();
        doubleArrow(p, at(10, 14), at(24, 4));
        break;
    case Layout::Cylindrical: {
        QPainterPath path(at(-18, -10));
        path.quadTo(at(0, -18), at(18, -10));
        path.lineTo(at(18, 10));
        path.quadTo(at(0, 18), at(-18, 10));
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(at(0, -14), at(0, 14));
        break;
    }
    case Layout::Spherical: {
        QPainterPath path(at(-16, -12));
        path.quadTo(at(0, -4), at(16, -12));
        path.quadTo(at(8, 0), at(16, 12));
        path.quadTo(at(0, 4), at(-16, 12));
        path.quadTo(at(-8, 0), at(-16, -12));
        p.drawPath(path);
        break;
    }
    case Layout::Reposition:
        p.drawRect(image);
        p.setBrush(Qt::NoBrush);
        for (const double sx : {-20., 20.})
            for (const double sy : {-9., 9.}) p.drawRect(centred(at(sx, sy), 10, 8));
        break;
    }
}

void drawPhoto(QPainter& p, const QRectF& r)
{
    p.drawRect(r);
    p.drawPolyline(QPolygonF{{r.left() + 2, r.bottom() - 4}, {r.center().x() - 2, r.top() + r.height() * 0.45}, {r.right() - 2, r.bottom() - 5}});
}
void drawMethod(QPainter& p, const QRectF& r, const QPalette& palette, bool stack)
{
    if (!stack) {
        for (int k = 0; k < 3; ++k) drawPhoto(p, {r.left() + 14 + 23 * k, r.top() + (k == 1 ? 10 : 8), 30, 20});
        for (const double x : {37., 60.}) doubleArrow(p, {r.left() + x - 5, r.bottom() - 9}, {r.left() + x + 12, r.bottom() - 9});
        return;
    }
    for (int k = 2; k >= 0; --k) drawPhoto(p, {r.left() + 6 + 4 * k, r.top() + 18 - 4 * k, 30, 20});
    arrow(p, {r.left() + 49, r.top() + 28}, {14, 0});
    const QRectF out(r.right() - 36, r.top() + 18, 30, 20);
    drawPhoto(p, out);
    p.setPen(Qt::NoPen);
    p.setBrush(palette.highlight());
    p.drawEllipse(out.center(), 2.5, 2.5);
}

QDialogButtonBox* okCancel(QDialog& dlg, Qt::Orientation o)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, o);
    b->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    b->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    QObject::connect(b, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    return b;
}
QCheckBox* check(const QString& label, const char* name, bool on)
{
    auto* c = new QCheckBox(label);
    c->setObjectName(QLatin1String(name));
    c->setChecked(on);
    return c;
}

} // namespace

std::optional<img::AutoAlignOptions> askAutoAlign(QWidget* parent, bool metadata)
{
    QSettings st;
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Alignement automatique des calques"));
    auto* root = new QHBoxLayout(&dlg);
    auto* main = new QVBoxLayout;
    auto* box = new QGroupBox(tr("Projection"));
    auto* grid = new QGridLayout(box);
    grid->setHorizontalSpacing(20);
    QButtonGroup group;
    for (int i = 0; i < 6; ++i) {
        auto* cell = new QVBoxLayout;
        auto* radio = new QRadioButton(tr(kProjections[i].label));
        radio->setObjectName(QStringLiteral("autoAlign_") + QLatin1String(kProjections[i].id));
        group.addButton(radio, i);
        cell->addWidget(radio);
        cell->addWidget(new Picture({64, 40}, [i](QPainter& p, const QRectF& r, const QPalette&) { drawProjection(p, r, Layout(i)); }));
        grid->addLayout(cell, i / 3, i % 3);
    }
    main->addWidget(box);
    auto* lens = new QGroupBox(tr("Correction de l'objectif"));
    auto* lensLayout = new QVBoxLayout(lens);
    auto* vignette = check(tr("Suppression du vignetage"), "autoAlignVignette", st.value(QStringLiteral("autoAlign/vignette"), false).toBool());
    auto* geometric = check(tr("Distorsion géométrique"), "autoAlignGeometric", st.value(QStringLiteral("autoAlign/geometric"), false).toBool());
    lensLayout->addWidget(vignette);
    lensLayout->addWidget(geometric);
    main->addWidget(lens);
    auto* notes = new QLabel;
    notes->setObjectName(QStringLiteral("autoAlignNotes"));
    notes->setWordWrap(true);
    notes->setMinimumWidth(340);
    main->addWidget(notes);
    main->addStretch();
    root->addLayout(main, 1);
    root->addWidget(okCancel(dlg, Qt::Vertical), 0, Qt::AlignTop);
    const auto refresh = [&] {
        const auto layout = Layout(group.checkedId());
        // Collage et Repositionner n'ont pas de correction de l'objectif : les deux cases sont décochées et grisées
        const bool allowed = layout != Layout::Collage && layout != Layout::Reposition;
        for (QCheckBox* c : {vignette, geometric}) {
            if (!allowed) c->setChecked(false);
            c->setEnabled(allowed);
        }
        QStringList text{tr(kProjections[group.checkedId()].description)};
        if (!metadata)
            text << tr("Attention : aucune donnée d'appareil photo détectée. Utilisez le script « Fichier › Scripts › Chargement des fichiers dans une pile… » "
                       "pour les garder en vue de la suppression du vignetage et de la distorsion géométrique.");
        if (vignette->isChecked())
            text << tr("Attention : la suppression du vignetage est meilleure avec des photos prises par le même appareil, avec le même objectif, la même ouverture, "
                       "la même résolution, la même orientation, la même focale et la même mise au point.");
        notes->setText(text.join(QStringLiteral("\n\n")));
    };
    group.button(projectionIndex(st.value(QStringLiteral("autoAlign/projection")).toString()))->setChecked(true);
    QObject::connect(&group, &QButtonGroup::idToggled, &dlg, [&](int, bool on) {
        if (on) refresh();
    });
    QObject::connect(vignette, &QCheckBox::toggled, &dlg, refresh);
    refresh();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    img::AutoAlignOptions o;
    o.layout = Layout(group.checkedId());
    o.vignette = vignette->isChecked();
    o.geometric = geometric->isChecked();
    st.setValue(QStringLiteral("autoAlign/projection"), QLatin1String(kProjections[group.checkedId()].id));
    st.setValue(QStringLiteral("autoAlign/vignette"), o.vignette);
    st.setValue(QStringLiteral("autoAlign/geometric"), o.geometric);
    return o;
}

std::optional<AutoBlendChoice> askAutoBlend(QWidget* parent)
{
    QSettings st;
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Fusion automatique des calques"));
    auto* root = new QHBoxLayout(&dlg);
    auto* main = new QVBoxLayout;
    auto* box = new QGroupBox(tr("Méthode de fusion"));
    auto* row = new QHBoxLayout(box);
    row->setSpacing(20);
    QRadioButton* radios[2];
    for (int i = 0; i < 2; ++i) {
        auto* cell = new QVBoxLayout;
        radios[i] = new QRadioButton(i ? tr("Empiler les images") : tr("Panorama"));
        radios[i]->setObjectName(i ? QStringLiteral("autoBlendStack") : QStringLiteral("autoBlendPanorama"));
        cell->addWidget(radios[i]);
        cell->addWidget(new Picture({104, 48}, [i](QPainter& p, const QRectF& r, const QPalette& pal) { drawMethod(p, r, pal, i == 1); }));
        row->addLayout(cell);
    }
    radios[st.value(QStringLiteral("autoBlend/stack"), false).toBool() ? 1 : 0]->setChecked(true);
    main->addWidget(box);
    auto* seamless = check(tr("Tons et couleurs continus"), "autoBlendSeamless", st.value(QStringLiteral("autoBlend/seamless"), true).toBool());
    auto* fill = check(tr("Remplissage des zones transparentes d'après le contenu"), "autoBlendFill", st.value(QStringLiteral("autoBlend/fill"), false).toBool());
    main->addWidget(seamless);
    main->addWidget(fill);
    main->addStretch();
    root->addLayout(main, 1);
    root->addWidget(okCancel(dlg, Qt::Vertical), 0, Qt::AlignTop);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    AutoBlendChoice c;
    c.options = {radios[1]->isChecked(), seamless->isChecked()};
    c.fill = fill->isChecked();
    st.setValue(QStringLiteral("autoBlend/stack"), c.options.stack);
    st.setValue(QStringLiteral("autoBlend/seamless"), c.options.seamless);
    st.setValue(QStringLiteral("autoBlend/fill"), c.fill);
    return c;
}

std::optional<PhotomergeChoice> askPhotomerge(QWidget* parent, int openDocuments)
{
    QSettings st;
    PhotomergeChoice c;
    c.folder = st.value(QStringLiteral("photomerge/folder")).toString();
    if (!QDir(c.folder).exists()) c.folder.clear();
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("Photomerge"));
    auto* root = new QVBoxLayout(&dlg);
    auto* source = new QHBoxLayout;
    source->addWidget(new QLabel(tr("Dossier source :")));
    auto* path = new QLabel;
    path->setObjectName(QStringLiteral("photomergePath"));
    path->setMinimumWidth(240);
    auto* browse = new QPushButton(tr("Choisir…"));
    browse->setObjectName(QStringLiteral("photomergeBrowse"));
    source->addWidget(path, 1);
    source->addWidget(browse);
    root->addLayout(source);
    auto* open = check(tr("Utiliser les documents ouverts"), "photomergeOpen", false);
    open->setEnabled(openDocuments > 0);
    root->addWidget(open);
    auto* layoutRow = new QHBoxLayout;
    layoutRow->addWidget(new QLabel(tr("Disposition :")));
    auto* layout = new QComboBox;
    layout->setObjectName(QStringLiteral("photomergeLayout"));
    // L'ordre de Photomerge n'est pas celui d'Alignement automatique
    for (const Layout l : {Layout::Auto, Layout::Perspective, Layout::Cylindrical, Layout::Spherical, Layout::Collage, Layout::Reposition})
        layout->addItem(tr(kProjections[int(l)].label), int(l));
    layout->setCurrentIndex(layout->findData(projectionIndex(st.value(QStringLiteral("photomerge/layout")).toString())));
    layoutRow->addWidget(layout);
    layoutRow->addStretch();
    root->addLayout(layoutRow);
    auto* blend = check(tr("Fusion des images"), "photomergeBlend", st.value(QStringLiteral("photomerge/blend"), true).toBool());
    auto* vignette = check(tr("Suppression du vignetage"), "photomergeVignette", st.value(QStringLiteral("photomerge/vignette"), false).toBool());
    auto* geometric = check(tr("Correction de la distorsion géométrique"), "photomergeGeometric", st.value(QStringLiteral("photomerge/geometric"), false).toBool());
    auto* fill = check(tr("Remplissage des zones transparentes d'après le contenu"), "photomergeFill", st.value(QStringLiteral("photomerge/fill"), false).toBool());
    for (QCheckBox* b : {blend, vignette, geometric, fill}) root->addWidget(b);
    auto* buttons = okCancel(dlg, Qt::Horizontal);
    root->addWidget(buttons);
    const auto refresh = [&] {
        path->setText(c.folder.isEmpty() ? tr("(aucun dossier)") : QDir::toNativeSeparators(c.folder));
        path->setEnabled(!open->isChecked());
        browse->setEnabled(!open->isChecked());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(open->isChecked() || !c.folder.isEmpty());
    };
    QObject::connect(open, &QCheckBox::toggled, &dlg, refresh);
    QObject::connect(browse, &QPushButton::clicked, &dlg, [&] {
        const QString dir = QFileDialog::getExistingDirectory(&dlg, tr("Choisir le dossier source"), c.folder);
        if (!dir.isEmpty()) c.folder = dir;
        refresh();
    });
    refresh();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    c.useOpen = open->isChecked();
    c.options.layout = Layout(layout->currentData().toInt());
    c.options.blend = blend->isChecked();
    c.options.vignette = vignette->isChecked();
    c.options.geometric = geometric->isChecked();
    c.options.fill = fill->isChecked();
    st.setValue(QStringLiteral("photomerge/folder"), c.folder);
    st.setValue(QStringLiteral("photomerge/layout"), QLatin1String(kProjections[int(c.options.layout)].id));
    st.setValue(QStringLiteral("photomerge/blend"), c.options.blend);
    st.setValue(QStringLiteral("photomerge/vignette"), c.options.vignette);
    st.setValue(QStringLiteral("photomerge/geometric"), c.options.geometric);
    st.setValue(QStringLiteral("photomerge/fill"), c.options.fill);
    return c;
}
