// Options du panneau Calques. Les choix ne prennent effet qu’après validation de la boîte.
#include "layerspanel.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QPainter>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

namespace {
// Un même paysage miniature pour comparer les tailles, même sans document ouvert.
QIcon sampleIcon(int side)
{
    QPixmap pix(side, side);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setWindow(0, 0, 100, 100);
    QLinearGradient sky(0, 0, 0, 65);
    sky.setColorAt(0, QColor(117, 117, 117));
    sky.setColorAt(1, QColor(167, 167, 167));
    p.fillRect(p.window(), sky);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(85, 85, 85));
    p.drawPolygon(QPolygon{{0, 61}, {21, 35}, {46, 57}, {72, 32}, {100, 64}, {100, 100}, {0, 100}});
    p.setBrush(QColor(60, 60, 60));
    p.drawPolygon(QPolygon{{0, 50}, {45, 70}, {82, 53}, {100, 67}, {100, 100}, {0, 100}});
    p.setBrush(QColor(122, 122, 122));
    p.drawEllipse(QRect(-30, 73, 160, 62));
    p.setPen(QPen(Qt::white, 2));
    p.drawLine(41, 52, 48, 100);
    p.translate(41, 49);
    p.setBrush(Qt::white);
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 10; ++i) {
        p.drawEllipse(QRectF(-3, -19, 6, 16));
        p.rotate(36);
    }
    p.setBrush(QColor(65, 65, 65));
    p.drawEllipse(QPoint(0, 0), 6, 6);
    p.end();
    return QIcon(pix);
}
} // namespace

// Le cadre de 1 px s'ajoute à la photo. La hauteur suit celle de l'image sauf avec
// « Limites du calque », où toutes les lignes gardent la hauteur du carré (#20343, #20344).
int LayersPanel::thumbnailSide(ThumbnailSize size)
{
    using enum LayersPanel::ThumbnailSize;
    switch (size) {
    case None: return 0;
    case Small: return 30;
    case Medium: return 54;
    case Large: return 78;
    }
    return 30;
}

void LayersPanel::editOptions()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Options du panneau Calques"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* sizeBox = new QGroupBox(tr("Taille des vignettes"));
    auto* sizes = new QHBoxLayout(sizeBox);
    QButtonGroup sizeGroup(&dlg);
    const QStringList labels{tr("Aucune"), tr("Petite"), tr("Moyenne"), tr("Grande")};
    for (int i = 0; i < labels.size(); ++i) {
        auto* radio = new QRadioButton;
        sizeGroup.addButton(radio, i);
        sizes->addWidget(radio);
        radio->setObjectName(QStringLiteral("thumbnailSize%1").arg(i));
        radio->setAccessibleName(labels[i]);
        radio->setToolTip(labels[i]);
        if (i == 0) radio->setText(labels[i]);
        else {
            const int side = thumbnailSide(static_cast<ThumbnailSize>(i));
            radio->setIcon(sampleIcon(side));
            radio->setIconSize(QSize(side, side));
        }
        radio->setChecked(i == int(thumbnailSize_));
    }
    layout->addWidget(sizeBox);
    auto* contents = new QGroupBox(tr("Contenu des vignettes"));
    auto* bounds = new QHBoxLayout(contents);
    auto* layer = new QRadioButton(tr("Limites du calque"));
    auto* document = new QRadioButton(tr("Document entier"));
    layer->setObjectName(QStringLiteral("clipThumbnails"));
    bounds->addWidget(layer);
    bounds->addWidget(document);
    (clipThumbnails_ ? layer : document)->setChecked(true);
    layout->addWidget(contents);

    QSettings settings;
    const auto option = [&](const QString& name, const QString& label, bool initial = true) {
        auto* check = new QCheckBox(label);
        check->setObjectName(name);
        check->setChecked(settings.value(QStringLiteral("layers/") + name, initial).toBool());
        layout->addWidget(check);
        return check;
    };
    auto* masks = option(QStringLiteral("useDefaultMasks"), tr("Ajouter un masque par défaut aux calques de remplissage"));
    auto* expand = option(QStringLiteral("expandNewEffects"), tr("Développer les nouveaux effets"));
    auto* suffix = option(QStringLiteral("addCopy"), tr("Ajouter « copie » au nom des calques et groupes dupliqués"));
    auto* preview = option(QStringLiteral("previewReorder"), tr("Afficher un aperçu sur la toile lors du déplacement des calques"));
    auto* badges = option(QStringLiteral("showMaskBadges"), tr("Afficher les icônes de type de masque"), false);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted) return;
    for (auto* check : {masks, expand, suffix, preview, badges})
        settings.setValue(QStringLiteral("layers/") + check->objectName(), check->isChecked());
    previewReorder_ = preview->isChecked();
    if (!previewReorder_) clearDropPreview();
    const bool repaintMasks = maskBadges_ != badges->isChecked();
    maskBadges_ = badges->isChecked();
    if (sizeGroup.checkedId() != int(thumbnailSize_) || layer->isChecked() != clipThumbnails_)
        setThumbnails(static_cast<ThumbnailSize>(sizeGroup.checkedId()), layer->isChecked());
    else if (repaintMasks) rebuild();
}
