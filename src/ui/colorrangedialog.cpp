#include "colorrangedialog.h"

#include "canvaswidget.h"
#include "core/adjust.h"
#include "icons.h"
#include "imagepick.h"
#include "session.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// L'aperçu cliquable : un clic y prend une couleur avec la pipette choisie
class RangePreview : public QLabel {
public:
    std::function<void(QPoint, Qt::KeyboardModifiers)> picked;
protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && picked) picked(e->position().toPoint(), e->modifiers());
    }
};

// Les touches changent temporairement la vignette ou la pipette sans modifier les boutons choisis.
class RangeKeys : public QObject {
public:
    Qt::KeyboardModifiers mods;
    std::function<void()> changed;
protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        Qt::KeyboardModifiers next = mods;
        if (e->type() == QEvent::WindowDeactivate) next = {};
        else if (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) {
            const auto* key = static_cast<QKeyEvent*>(e);
            if (key->isAutoRepeat()) return false;
            const bool down = e->type() == QEvent::KeyPress;
            if (key->key() == Qt::Key_Control) next.setFlag(Qt::ControlModifier, down);
            if (key->key() == Qt::Key_Shift) next.setFlag(Qt::ShiftModifier, down);
            if (key->key() == Qt::Key_Alt) next.setFlag(Qt::AltModifier, down);
        }
        if (mods != next) {
            mods = next;
            changed();
        }
        return false;
    }
};

QCursor pickCursor(int mode)
{
    QPixmap pm(28, 24);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.drawPixmap(0, 0, icons::pixmap(QStringLiteral("pipette"), 22, Qt::white));
    if (mode != 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawEllipse(15, 11, 12, 12);
        p.drawPixmap(15, 11, icons::pixmap(mode == 1 ? QStringLiteral("plus") : QStringLiteral("minus"), 12, Qt::white));
    }
    p.end();
    return QCursor(pm, 2, 20);
}

std::array<float, 3> labOf(const QColor& c)
{
    const float rgb[3] = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
    return img::srgbToLab(rgb);
}

// Derniers réglages : Photoshop les garde d'une ouverture à l'autre
struct Last {
    img::RangeSelect select = img::RangeSelect::Sampled;
    img::ToneLevels tones;
    int fuzziness = 40;
    bool localized = false;
    int rangePercent = 100;
    bool invert = false;
    bool showImage = false;
    int previewMode = 0;
};
Last last;

} // namespace

std::optional<img::ColorRangeOptions> askColorRange(QWidget* parent, CanvasWidget* canvas, const QColor& first)
{
    if (!canvas) return std::nullopt;
    const auto composite = canvas->session()->render();
    if (composite.isNull()) return std::nullopt;
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Plage de couleurs"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* form = new QFormLayout;
    left->addLayout(form);
    auto* select = new QComboBox;
    select->setObjectName(QStringLiteral("rangeSelect"));
    using Kind = img::RangeSelect;
    const auto add = [&](Kind k, const QString& text, const QIcon& icon = {}) {
        select->addItem(icon, text, static_cast<int>(k));
    };
    add(Kind::Sampled, QObject::tr("Couleurs échantillonnées"), icons::get(QStringLiteral("pipette")));
    select->insertSeparator(select->count());
    add(Kind::Reds, QObject::tr("Rouges"));
    add(Kind::Yellows, QObject::tr("Jaunes"));
    add(Kind::Greens, QObject::tr("Verts"));
    add(Kind::Cyans, QObject::tr("Cyans"));
    add(Kind::Blues, QObject::tr("Bleus"));
    add(Kind::Magentas, QObject::tr("Magentas"));
    select->insertSeparator(select->count());
    add(Kind::Highlights, QObject::tr("Tons clairs"));
    add(Kind::Midtones, QObject::tr("Tons moyens"));
    add(Kind::Shadows, QObject::tr("Tons foncés"));
    select->insertSeparator(select->count());
    add(Kind::SkinTones, QObject::tr("Tons chair"));
    select->insertSeparator(select->count());
    add(Kind::OutOfGamut, QObject::tr("Couleurs non imprimables"));
    select->setCurrentIndex(select->findData(static_cast<int>(last.select)));
    const auto kind = [select] { return static_cast<Kind>(select->currentData().toInt()); };
    form->addRow(QObject::tr("Sélection :"), select);
    auto* faces = new QCheckBox(QObject::tr("Détecter les visages"));
    faces->setEnabled(false); // pas encore fait
    auto* localized = new QCheckBox(QObject::tr("Groupes de couleurs localisés"));
    localized->setObjectName(QStringLiteral("rangeLocalized"));
    localized->setChecked(last.localized);
    form->addRow(QString(), faces);
    form->addRow(QString(), localized);
    struct Control {
        QHBoxLayout* row;
        QSpinBox* box;
        QSlider* slider;
        int value() const { return box->value(); }
        void setEnabled(bool on) const { box->setEnabled(on); slider->setEnabled(on); }
    };
    const auto sliderRow = [&](const QString& name, const QString& id, int hi, int value, bool percent = false) {
        auto* row = new QHBoxLayout;
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, hi);
        slider->setValue(value);
        auto* box = new QSpinBox;
        box->setObjectName(id);
        box->setRange(0, hi);
        box->setValue(value);
        if (percent) box->setSuffix(QStringLiteral(" %"));
        QObject::connect(slider, &QSlider::valueChanged, box, &QSpinBox::setValue);
        QObject::connect(box, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        row->addWidget(slider, 1);
        row->addWidget(box);
        form->addRow(name, row);
        return Control{row, box, slider};
    };
    const auto fuzziness = sliderRow(QObject::tr("Tolérance :"), QStringLiteral("rangeFuzziness"), 200, last.fuzziness);
    const auto range = sliderRow(QObject::tr("Plage :"), QStringLiteral("rangeRadius"), 100, last.rangePercent, true);
    const auto toneFuzz = sliderRow(QObject::tr("Tolérance :"), QStringLiteral("rangeToneFuzz"), 100, last.tones.fuzziness, true);
    const auto shadows = sliderRow(QObject::tr("Tons foncés jusqu’à :"), QStringLiteral("rangeShadows"), 255, last.tones.shadows);
    const auto highlights = sliderRow(QObject::tr("Tons clairs à partir de :"), QStringLiteral("rangeHighlights"), 255, last.tones.highlights);
    const auto midLow = sliderRow(QObject::tr("Tons moyens de :"), QStringLiteral("rangeMidLow"), 255, last.tones.midLow);
    const auto midHigh = sliderRow(QObject::tr("à :"), QStringLiteral("rangeMidHigh"), 255, last.tones.midHigh);
    const auto levels = [&] { return img::ToneLevels{toneFuzz.value(), shadows.value(), highlights.value(), midLow.value(), midHigh.value()}; };
    auto* gamutError = new QLabel(QObject::tr("Le profil d’épreuve est indisponible."));
    left->addWidget(gamutError);
    // L'aperçu, Sélection ou Image
    auto* preview = new RangePreview;
    preview->setObjectName(QStringLiteral("rangePreview"));
    preview->setAlignment(Qt::AlignCenter);
    preview->setMinimumSize(220, 220);
    preview->setStyleSheet(QStringLiteral("background: #202020;"));
    left->addWidget(preview, 1);
    auto* viewRow = new QHBoxLayout;
    auto* showSelection = new QRadioButton(QObject::tr("Sélection"));
    auto* showImage = new QRadioButton(QObject::tr("Image"));
    (last.showImage ? showImage : showSelection)->setChecked(true);
    viewRow->addStretch();
    viewRow->addWidget(showSelection);
    viewRow->addWidget(showImage);
    viewRow->addStretch();
    left->addLayout(viewRow);
    auto* previewMode = new QComboBox;
    previewMode->addItems({QObject::tr("Sans"), QObject::tr("Niveaux de gris"), QObject::tr("Cache noir"), QObject::tr("Cache blanc"), QObject::tr("Masque")});
    previewMode->setObjectName(QStringLiteral("rangePreviewMode"));
    previewMode->setCurrentIndex(last.previewMode);
    auto* modeForm = new QFormLayout;
    modeForm->addRow(QObject::tr("Aperçu de la sélection :"), previewMode);
    left->addLayout(modeForm);
    // À droite : OK, Annuler, Charger, Enregistrer, pipettes, Inverser
    auto* right = new QVBoxLayout;
    root->addLayout(right);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    for (auto* b : buttons->buttons()) b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    right->addWidget(buttons, 0, Qt::AlignTop);
    for (const QString& n : {QObject::tr("Charger…"), QObject::tr("Enregistrer…")}) {
        auto* b = new QPushButton(n);
        b->setEnabled(false); // pas encore fait
        right->addWidget(b);
    }
    auto* pickers = new QHBoxLayout;
    auto* group = new QButtonGroup(&dlg);
    QToolButton* tools[3];
    const char* iconNames[3] = {"pipette", "plus", "minus"};
    const QString tips[3] = {QObject::tr("Pipette"), QObject::tr("Ajouter à l'échantillon"), QObject::tr("Soustraire de l'échantillon")};
    for (int k = 0; k < 3; ++k) {
        tools[k] = new QToolButton;
        tools[k]->setIcon(icons::get(QLatin1String(iconNames[k])));
        tools[k]->setToolTip(tips[k]);
        tools[k]->setCheckable(true);
        tools[k]->setObjectName(QStringLiteral("rangePick%1").arg(k));
        group->addButton(tools[k], k);
        pickers->addWidget(tools[k]);
    }
    tools[0]->setChecked(true);
    right->addLayout(pickers);
    auto* sampleCount = new QLabel;
    sampleCount->setObjectName(QStringLiteral("rangeSampleCount"));
    sampleCount->setAlignment(Qt::AlignCenter);
    sampleCount->setMinimumHeight(2 * sampleCount->fontMetrics().lineSpacing() + 2);
    right->addWidget(sampleCount);
    auto* clear = new QPushButton(QObject::tr("Effacer les échantillons"));
    clear->setObjectName(QStringLiteral("rangeClear"));
    clear->setAutoDefault(false);
    right->addWidget(clear);
    auto* invert = new QCheckBox(QObject::tr("Inverser"));
    invert->setObjectName(QStringLiteral("rangeInvert"));
    invert->setChecked(last.invert);
    right->addWidget(invert);
    right->addStretch();
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // L'image réduite, sur laquelle l'aperçu se calcule
    const QImage small = composite.scaled(QSize(220, 220), Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    img::ColorRangeOptions o;
    const auto foreground = img::LabRange::point(labOf(first));
    struct Sample {
        std::array<float, 3> lab;
        bool subtract;
    };
    std::vector<Sample> samples;
    // Une soustraction dépend de la tolérance. Rejouer les clics dans leur ordre à chaque réglage.
    const auto rebuild = [&] {
        std::optional<img::LabRange> bounds;
        for (const Sample& s : samples) {
            if (s.subtract) bounds = bounds.value_or(foreground).subtract(s.lab, fuzziness.value());
            else bounds = bounds ? bounds->grow(s.lab) : img::LabRange::point(s.lab);
        }
        o.range = bounds.value_or(foreground);
        const auto added = o.at.size(), removed = samples.size() - added;
        QString info = added == 1 ? QObject::tr("1 échantillon") : QObject::tr("%1 échantillons").arg(added);
        if (removed) info += QLatin1Char('\n') + (removed == 1 ? QObject::tr("1 soustrait") : QObject::tr("%1 soustraits").arg(removed));
        sampleCount->setText(samples.empty() ? QObject::tr("Premier plan") : info);
    };
    const auto options = [&] {
        img::ColorRangeOptions r = o;
        r.select = kind();
        r.tones = levels();
        r.fuzziness = static_cast<float>(fuzziness.value());
        r.invert = invert->isChecked();
        if (localized->isChecked() && r.select == img::RangeSelect::Sampled && !r.at.empty())
            r.localized = static_cast<float>(range.value()) / 100.0f * std::max(composite.width(), composite.height());
        return r;
    };
    // Comme dans PhotoCraft, deux tailles d'aperçu. La vignette reste petite, l'image peut
    // montrer un masque de 1 024 pixels sur son grand côté. Les pipettes lisent toujours l'original.
    const auto maskAt = [&](const QImage& proxy) {
        img::ColorRangeOptions r = options();
        const float sx = float(proxy.width()) / composite.width();
        const float sy = float(proxy.height()) / composite.height();
        for (auto& a : r.at) a = {a[0] * sx, a[1] * sy};
        if (r.localized) r.localized = *r.localized * std::max(proxy.width(), proxy.height()) / std::max(composite.width(), composite.height());
        auto cover = img::colorRange(proxy.constBits(), proxy.width(), proxy.height(), proxy.bytesPerLine(), r);
        const auto& doc = canvas->session()->doc();
        if (doc.hasSelection()) {
            for (int y = 0; y < proxy.height(); ++y)
                for (int x = 0; x < proxy.width(); ++x) {
                    auto& v = cover[size_t(y) * proxy.width() + x];
                    const int dx = std::min(int((x + 0.5) / sx), composite.width() - 1);
                    const int dy = std::min(int((y + 0.5) / sy), composite.height() - 1);
                    v = std::min(v, doc.selection().at(dx, dy));
                }
        }
        return cover;
    };
    QImage proxy;
    std::vector<uint8_t> mask;
    const auto updateCanvas = [&] {
        const int mode = previewMode->currentIndex();
        if (mode == 0) {
            canvas->setColorRangePreview({});
            return;
        }
        if (proxy.isNull()) {
            const int step = std::max(1, (std::max(composite.width(), composite.height()) + 1023) / 1024);
            proxy = step == 1 ? composite : composite.scaled((composite.width() + step - 1) / step, (composite.height() + step - 1) / step,
                                                             Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(composite.format());
        }
        if (mask.empty()) mask = maskAt(proxy);
        QImage overlay(proxy.size(), QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < proxy.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(overlay.scanLine(y));
            for (int x = 0; x < proxy.width(); ++x) {
                const int v = mask[size_t(y) * proxy.width() + x];
                const int a = 255 - v;
                if (mode == 1) row[x] = qRgb(v, v, v);
                else if (mode == 2) row[x] = qRgba(0, 0, 0, a);
                else if (mode == 3) row[x] = qRgba(a, a, a, a);
                else row[x] = qRgba((a + 1) / 2, 0, 0, (a + 1) / 2);
            }
        }
        canvas->setColorRangePreview(overlay);
    };
    RangeKeys keys;
    const auto updateThumbnail = [&] {
        if (showImage->isChecked() != keys.mods.testFlag(Qt::ControlModifier)) {
            preview->setPixmap(QPixmap::fromImage(small));
            return;
        }
        const auto cover = maskAt(small);
        QImage gray(small.width(), small.height(), QImage::Format_Grayscale8);
        for (int y = 0; y < gray.height(); ++y)
            std::copy_n(cover.data() + static_cast<size_t>(y) * static_cast<size_t>(small.width()), small.width(), gray.scanLine(y));
        preview->setPixmap(QPixmap::fromImage(gray));
    };
    const auto toolFor = [&](Qt::KeyboardModifiers mods) {
        if (mods & Qt::ShiftModifier) return 1;
        if (mods & Qt::AltModifier) return 2;
        return group->checkedId();
    };
    QWidget* overlay = nullptr;
    const QCursor cursors[] = {pickCursor(0), pickCursor(1), pickCursor(2)};
    const auto updateCursor = [&] {
        const QCursor cursor = kind() == Kind::Sampled ? cursors[toolFor(keys.mods)] : QCursor(Qt::ArrowCursor);
        preview->setCursor(cursor);
        if (overlay) overlay->setCursor(cursor);
    };
    const auto refresh = [&] {
        const Kind k = kind();
        const bool sampled = k == Kind::Sampled;
        const bool tonal = k == Kind::Highlights || k == Kind::Midtones || k == Kind::Shadows;
        localized->setEnabled(sampled);
        sampleCount->setEnabled(sampled);
        clear->setEnabled(sampled && !samples.empty());
        updateCursor();
        form->setRowVisible(range.row, sampled && localized->isChecked());
        form->setRowVisible(fuzziness.row, !tonal);
        form->setRowVisible(toneFuzz.row, tonal);
        form->setRowVisible(shadows.row, k == Kind::Shadows);
        form->setRowVisible(highlights.row, k == Kind::Highlights);
        form->setRowVisible(midLow.row, k == Kind::Midtones);
        form->setRowVisible(midHigh.row, k == Kind::Midtones);
        for (QToolButton* t : tools) t->setEnabled(sampled);
        fuzziness.setEnabled(sampled || k == Kind::SkinTones);
        if (k == Kind::OutOfGamut && !o.gamutDelta)
            o.gamutDelta = img::gamutDelta(canvas->session()->doc().color, canvas->viewColor().setup);
        const bool unavailable = k == Kind::OutOfGamut && !o.gamutDelta;
        gamutError->setVisible(unavailable);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!unavailable);
        mask.clear();
        updateThumbnail();
        updateCanvas();
    };
    // Un prélèvement au pixel (dx, dy) du document, avec l'outil choisi ou les touches
    const auto pickDoc = [&](int dx, int dy, Qt::KeyboardModifiers mods) {
        if (kind() != img::RangeSelect::Sampled || composite.isNull()) return;
        if (dx < 0 || dy < 0 || dx >= composite.width() || dy >= composite.height()) return;
        const QColor c = composite.pixelColor(dx, dy).toRgb();
        const auto lab = labOf(c);
        // Maj ajoute, Alt soustrait, comme les pipettes de Photoshop
        const int tool = toolFor(mods);
        if (tool == 0) {
            samples.clear();
            o.at.clear();
        }
        samples.push_back({lab, tool == 2});
        if (tool != 2) o.at.push_back({static_cast<float>(dx), static_cast<float>(dy)});
        rebuild();
        refresh();
    };
    preview->picked = [&](QPoint at, Qt::KeyboardModifiers mods) {
        if (small.isNull()) return;
        // Position dans l'image réduite (centrée dans l'aperçu), puis dans le document
        const QPoint origin((preview->width() - small.width()) / 2, (preview->height() - small.height()) / 2);
        const QPoint p = at - origin;
        if (!QRect(QPoint(0, 0), small.size()).contains(p)) return;
        pickDoc(int((p.x() + 0.5) * composite.width() / small.width()), int((p.y() + 0.5) * composite.height() / small.height()), mods);
    };
    overlay = imagepick::attachPick(&dlg, [&](QPoint at, Qt::KeyboardModifiers mods) { pickDoc(at.x(), at.y(), mods); });
    QObject::connect(group, &QButtonGroup::idClicked, &dlg, updateCursor);
    QObject::connect(clear, &QPushButton::clicked, &dlg, [&] {
        samples.clear();
        o.at.clear();
        rebuild();
        refresh();
    });
    keys.changed = [&] { updateThumbnail(); updateCursor(); };
    dlg.installEventFilter(&keys);
    for (QWidget* child : dlg.findChildren<QWidget*>()) child->installEventFilter(&keys);
    rebuild();
    QObject::connect(select, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(fuzziness.box, &QSpinBox::valueChanged, &dlg, [&] { rebuild(); refresh(); });
    for (const Control& c : {range, toneFuzz, shadows, highlights, midLow, midHigh})
        QObject::connect(c.box, &QSpinBox::valueChanged, &dlg, refresh);
    for (QCheckBox* c : {localized, invert}) QObject::connect(c, &QCheckBox::toggled, &dlg, refresh);
    QObject::connect(showImage, &QRadioButton::toggled, &dlg, updateThumbnail);
    QObject::connect(previewMode, &QComboBox::currentIndexChanged, &dlg, updateCanvas);
    refresh();
    const bool accepted = dlg.exec() == QDialog::Accepted;
    canvas->setColorRangePreview({});
    if (!accepted) return std::nullopt;
    last.select = kind();
    last.tones = levels();
    last.fuzziness = fuzziness.value();
    last.localized = localized->isChecked();
    last.rangePercent = range.value();
    last.invert = invert->isChecked();
    last.showImage = showImage->isChecked();
    last.previewMode = previewMode->currentIndex();
    return options();
}
