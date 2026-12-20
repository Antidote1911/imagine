#include "colorrangedialog.h"

#include "canvaswidget.h"
#include "core/colormanage.h"
#include "icons.h"
#include "imagepick.h"
#include "session.h"
#include "selectionpreview.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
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

QImage thumbnail(const img::RangeImage& source, const img::DocumentColor& color)
{
    QImage out(source.width, source.height, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < source.height; ++y)
        for (int x = 0; x < source.width; ++x) {
            const auto& p = source.pixels[size_t(y) * source.width + x];
            out.setPixelColor(x, y, QColor::fromRgbF(p[0], p[1], p[2], std::clamp(p[3], 0.f, 1.f)));
        }
    if (const auto display = img::displayFilter(color)) display(out.bits(), out.width(), out.height(), out.bytesPerLine());
    return out;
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

using Lab = std::array<float, 3>;
struct Sample {
    Lab lab;
    bool subtract;
    QPointF position; // centre du pixel, en proportion des dimensions de l'image
};

struct Preset {
    Last settings;
    Lab foreground;
    std::vector<Sample> samples;

    QByteArray encode() const
    {
        const auto& s = settings;
        const auto& t = s.tones;
        const auto color = [](const Lab& lab) { return QJsonArray{lab[0], lab[1], lab[2]}; };
        QJsonArray picks;
        for (const auto& p : samples)
            picks.append(QJsonObject{{"lab", color(p.lab)}, {"subtract", p.subtract},
                                     {"x", p.position.x()}, {"y", p.position.y()}});
        return QJsonDocument(QJsonObject{
            {"format", "imagine.colorRange"}, {"version", 1}, {"select", int(s.select)},
            {"fuzziness", s.fuzziness}, {"localized", s.localized}, {"radius", s.rangePercent},
            {"invert", s.invert}, {"showImage", s.showImage}, {"preview", s.previewMode},
            {"toneFuzziness", t.fuzziness}, {"shadows", t.shadows}, {"highlights", t.highlights},
            {"midLow", t.midLow}, {"midHigh", t.midHigh}, {"foreground", color(foreground)},
            {"samples", picks}}).toJson();
    }

    static std::optional<Preset> decode(const QByteArray& data)
    {
        const auto obj = QJsonDocument::fromJson(data).object();
        if (obj["format"] != QStringLiteral("imagine.colorRange") || obj["version"].toInt() != 1
            || !obj["localized"].isBool() || !obj["invert"].isBool() || !obj["showImage"].isBool()
            || !obj["samples"].isArray()) return std::nullopt;
        Preset p;
        auto& s = p.settings;
        const int kind = obj["select"].toInt(-1);
        if (kind < 0 || kind > int(img::RangeSelect::OutOfGamut)) return std::nullopt;
        s.select = static_cast<img::RangeSelect>(kind);
        s.localized = obj["localized"].toBool();
        s.invert = obj["invert"].toBool();
        s.showImage = obj["showImage"].toBool();
        const auto read = [&](const QString& name, int& value, int max) {
            value = obj[name].toInt(-1);
            return value >= 0 && value <= max;
        };
        auto& t = s.tones;
        if (!read("fuzziness", s.fuzziness, 200) || !read("radius", s.rangePercent, 100)
            || !read("preview", s.previewMode, 4) || !read("toneFuzziness", t.fuzziness, 100)
            || !read("shadows", t.shadows, 255) || !read("highlights", t.highlights, 255)
            || !read("midLow", t.midLow, 255) || !read("midHigh", t.midHigh, 255)) return std::nullopt;
        const auto lab = [](const QJsonValue& value, Lab& out) {
            const auto v = value.toArray();
            if (v.size() != 3) return false;
            for (int i = 0; i < 3; ++i) {
                const double component = v[i].toDouble(10001);
                if (component < -10000 || component > 10000) return false; // laisse la place aux tons HDR
                out[i] = static_cast<float>(component);
            }
            return true;
        };
        if (!lab(obj["foreground"], p.foreground)) return std::nullopt;
        const auto picks = obj["samples"].toArray();
        for (const auto& entry : picks) {
            const auto pick = entry.toObject();
            const double x = pick["x"].toDouble(-1), y = pick["y"].toDouble(-1);
            Sample sample{{}, pick["subtract"].toBool(), {x, y}};
            if (x < 0 || x > 1 || y < 0 || y > 1 || !pick["subtract"].isBool()
                || !lab(pick["lab"], sample.lab)) return std::nullopt;
            p.samples.push_back(sample);
        }
        return p;
    }
};

} // namespace

std::optional<img::ColorRangeOptions> askColorRange(QWidget* parent, CanvasWidget* canvas, const QColor& first)
{
    if (!canvas) return std::nullopt;
    const auto& doc = canvas->session()->doc();
    if (doc.bounds().empty()) return std::nullopt;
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
    auto* load = new QPushButton(QObject::tr("Charger…"));
    auto* save = new QPushButton(QObject::tr("Enregistrer…"));
    load->setObjectName(QStringLiteral("rangeLoad"));
    save->setObjectName(QStringLiteral("rangeSave"));
    for (auto* b : {load, save}) {
        b->setAutoDefault(false);
        right->addWidget(b);
    }
    auto* error = new QLabel;
    error->setObjectName(QStringLiteral("rangeError"));
    error->setWordWrap(true);
    error->setTextFormat(Qt::PlainText);
    error->setMaximumWidth(185);
    error->hide();
    right->addWidget(error);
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
    const auto small = img::rangeImage(doc, 220);
    const QSize shown = QSize(doc.width(), doc.height()).scaled(220, 220, Qt::KeepAspectRatio).expandedTo({1, 1});
    const auto image = QPixmap::fromImage(thumbnail(small, doc.color).scaled(shown));
    img::ColorRangeOptions o = img::colorRangeFor(doc.color);
    const auto initial = img::rangeLab({first.redF(), first.greenF(), first.blueF()}, o);
    auto foreground = img::LabRange::point(initial);
    bool loading = false;
    std::vector<Sample> samples;
    // Une soustraction dépend de la tolérance. Rejouer les clics dans leur ordre à chaque réglage.
    const auto rebuild = [&] {
        std::optional<img::LabRange> bounds;
        o.at.clear();
        for (const Sample& s : samples) {
            if (s.subtract) bounds = bounds.value_or(foreground).subtract(s.lab, fuzziness.value());
            else {
                bounds = bounds ? bounds->grow(s.lab) : img::LabRange::point(s.lab);
                const auto pixel = [](double f, int size) { return float(std::min(int(f * size), size - 1)); };
                o.at.push_back({pixel(s.position.x(), doc.width()), pixel(s.position.y(), doc.height())});
            }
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
            r.localized = static_cast<float>(range.value()) / 100.0f * std::max(doc.width(), doc.height());
        return r;
    };
    // Comme dans PhotoCraft, deux tailles d'aperçu. La vignette reste petite, l'image peut
    // montrer un masque de 1 024 pixels sur son grand côté. Les pipettes lisent toujours l'original.
    img::RangeImage proxy;
    std::vector<uint8_t> mask;
    const auto updateCanvas = [&] {
        if (loading) return;
        const int mode = previewMode->currentIndex();
        if (mode == 0) {
            canvas->setSelectionPreview({});
            return;
        }
        if (proxy.pixels.empty()) proxy = img::rangeImage(doc, 1024);
        if (mask.empty()) mask = proxy.coverage(options());
        canvas->setSelectionPreview(selectionOverlay(proxy.width, proxy.height, mask, static_cast<SelectionPreview>(mode)));
    };
    RangeKeys keys;
    const auto updateThumbnail = [&] {
        if (loading) return;
        if (showImage->isChecked() != keys.mods.testFlag(Qt::ControlModifier)) {
            preview->setPixmap(image);
            return;
        }
        const auto cover = small.coverage(options());
        QImage gray(small.width, small.height, QImage::Format_Grayscale8);
        for (int y = 0; y < gray.height(); ++y)
            std::copy_n(cover.data() + static_cast<size_t>(y) * static_cast<size_t>(small.width), small.width, gray.scanLine(y));
        preview->setPixmap(QPixmap::fromImage(gray.scaled(shown)));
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
        if (loading) return;
        const Kind k = kind();
        const bool sampled = k == Kind::Sampled;
        const bool tonal = k == Kind::Highlights || k == Kind::Midtones || k == Kind::Shadows;
        localized->setEnabled(sampled);
        sampleCount->setEnabled(sampled);
        clear->setEnabled(sampled && (!samples.empty() || foreground.lo != initial));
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
            o.gamutDelta = img::gamutDelta(doc.color, canvas->viewColor().setup);
        const bool unavailable = k == Kind::OutOfGamut && !o.gamutDelta;
        gamutError->setVisible(unavailable);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!unavailable);
        mask.clear();
        updateThumbnail();
        updateCanvas();
    };
    // Un prélèvement au pixel (dx, dy) du document, avec l'outil choisi ou les touches
    const auto pickDoc = [&](int dx, int dy, Qt::KeyboardModifiers mods) {
        if (kind() != Kind::Sampled || !doc.bounds().contains(dx, dy)) return;
        const auto lab = img::rangeLab(img::rangeSample(doc, dx, dy), o);
        // Maj ajoute, Alt soustrait, comme les pipettes de Photoshop
        const int tool = toolFor(mods);
        if (tool == 0) {
            samples.clear();
            foreground = img::LabRange::point(initial);
        }
        samples.push_back({lab, tool == 2, {(dx + 0.5) / doc.width(), (dy + 0.5) / doc.height()}});
        rebuild();
        refresh();
    };
    preview->picked = [&](QPoint at, Qt::KeyboardModifiers mods) {
        const QPoint origin((preview->width() - shown.width()) / 2, (preview->height() - shown.height()) / 2);
        const QPoint p = at - origin;
        if (!QRect(QPoint(0, 0), shown).contains(p)) return;
        pickDoc(small.docX(int((p.x() + 0.5) * small.width / shown.width())),
                small.docY(int((p.y() + 0.5) * small.height / shown.height())), mods);
    };
    overlay = imagepick::attachPick(&dlg, [&](QPoint at, Qt::KeyboardModifiers mods) { pickDoc(at.x(), at.y(), mods); });
    QObject::connect(group, &QButtonGroup::idClicked, &dlg, updateCursor);
    QObject::connect(clear, &QPushButton::clicked, &dlg, [&] {
        samples.clear();
        foreground = img::LabRange::point(initial);
        rebuild();
        refresh();
    });
    const auto settings = [&] {
        return Last{kind(), levels(), fuzziness.value(), localized->isChecked(), range.value(),
                    invert->isChecked(), showImage->isChecked(), previewMode->currentIndex()};
    };
    const QString filter = QObject::tr("Plage de couleurs Imagine (*.json)");
    constexpr int maxBytes = 4 * 1024 * 1024;
    QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
        QFileDialog picker(&dlg, save->text(), {}, filter);
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(QStringLiteral("json"));
        if (!picker.exec()) return;
        const auto bytes = Preset{settings(), foreground.lo, samples}.encode();
        QSaveFile file(picker.selectedFiles().first());
        if (bytes.size() > maxBytes || !file.open(QIODevice::WriteOnly)
            || file.write(bytes) != bytes.size() || !file.commit()) {
            error->setText(QObject::tr("Impossible d’enregistrer la plage de couleurs."));
            error->show();
        } else error->hide();
    });
    QObject::connect(load, &QPushButton::clicked, &dlg, [&] {
        const auto path = QFileDialog::getOpenFileName(&dlg, load->text(), {}, filter);
        if (path.isEmpty()) return;
        QFile file(path);
        std::optional<Preset> p;
        if (file.open(QIODevice::ReadOnly)) {
            const auto bytes = file.read(maxBytes + 1);
            if (file.error() == QFile::NoError && bytes.size() <= maxBytes) p = Preset::decode(bytes);
        }
        if (!p) {
            error->setText(QObject::tr("Plage de couleurs illisible ou incompatible."));
            error->show();
            return;
        }
        error->hide();
        loading = true;
        const auto& s = p->settings;
        select->setCurrentIndex(select->findData(int(s.select)));
        localized->setChecked(s.localized);
        invert->setChecked(s.invert);
        (s.showImage ? showImage : showSelection)->setChecked(true);
        previewMode->setCurrentIndex(s.previewMode);
        range.box->setValue(s.rangePercent);
        fuzziness.box->setValue(s.fuzziness);
        toneFuzz.box->setValue(s.tones.fuzziness);
        shadows.box->setValue(s.tones.shadows);
        highlights.box->setValue(s.tones.highlights);
        midLow.box->setValue(s.tones.midLow);
        midHigh.box->setValue(s.tones.midHigh);
        foreground = img::LabRange::point(p->foreground);
        samples = std::move(p->samples);
        loading = false;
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
    canvas->setSelectionPreview({});
    if (!accepted) return std::nullopt;
    last = settings();
    return options();
}
