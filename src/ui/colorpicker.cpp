#include "colorpicker.h"

#include "core/adjust.h"
#include "colorpanel.h"
#include "icons.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kField = 256, kStripW = 20;

std::array<int, 3> hsbToRgb(double h, double s, double v)
{
    const QColor c = QColor::fromHsvF(std::fmod(h, 360.0) / 360.0, std::clamp(s, 0.0, 1.0), std::clamp(v, 0.0, 1.0));
    return {c.red(), c.green(), c.blue()};
}

std::array<float, 3> labOf(const QColor& c)
{
    const float f[3] = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
    return img::srgbToLab(f);
}

QColor fromLab(double l, double a, double b)
{
    const float lab[3] = {static_cast<float>(l), static_cast<float>(a), static_cast<float>(b)};
    const auto c = img::labToSrgb(lab);
    const auto to8 = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
    return QColor(to8(c[0]), to8(c[1]), to8(c[2]));
}

std::shared_ptr<const img::CmykSpace>& documentInks()
{
    static std::shared_ptr<const img::CmykSpace> space;
    return space;
}
const img::CmykSpace* inkSpace() { return documentInks() ? documentInks().get() : img::workingCmyk(); }

std::array<float, 3> floats(const QColor& c) { return {c.redF(), c.greenF(), c.blueF()}; }
std::array<int, 3> to8(const std::array<float, 3>& c)
{
    std::array<int, 3> o;
    for (size_t i = 0; i < 3; ++i) o[i] = static_cast<int>(std::lround(std::clamp(c[i], 0.f, 1.f) * 255));
    return o;
}
std::array<int, 3> inksToRgb(const std::array<double, 4>& k)
{
    return to8(img::cmykToRgb({float(k[0] / 100), float(k[1] / 100), float(k[2] / 100), float(k[3] / 100)}, inkSpace()));
}

} // namespace

// Grand carré : les deux composantes que la bande ne porte pas
class PickerField : public QWidget {
public:
    explicit PickerField(ColorPickerDialog* d) : d_(d) { setFixedSize(kField, kField); setCursor(Qt::CrossCursor); }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QImage img(kField, kField, QImage::Format_RGB32);
        for (int y = 0; y < kField; ++y) {
            auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < kField; ++x) line[x] = d_->colorAtField((x + 0.5) / kField, (y + 0.5) / kField).rgb();
        }
        QPainter p(this);
        p.drawImage(0, 0, img);
        const QPointF at = d_->fieldPosition();
        const QPointF c(at.x() * kField, at.y() * kField);
        const QColor now = d_->color();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(now.lightnessF() > 0.6 ? Qt::black : Qt::white, 1.2));
        p.drawEllipse(c, 5, 5);
    }
    void mousePressEvent(QMouseEvent* e) override { pick(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) pick(e->position());
    }
private:
    void pick(QPointF p) { d_->pickField(std::clamp(p.x() / kField, 0.0, 1.0), std::clamp(p.y() / kField, 0.0, 1.0)); }
    ColorPickerDialog* d_;
};

// Bande verticale de la composante choisie, avec ses deux triangles
class PickerStrip : public QWidget {
public:
    explicit PickerStrip(ColorPickerDialog* d) : d_(d) { setFixedSize(kStripW + 14, kField + 8); }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        for (int y = 0; y < kField; ++y) {
            p.setPen(d_->colorAtStrip((y + 0.5) / kField));
            p.drawLine(7, y + 4, 7 + kStripW - 1, y + 4);
        }
        const double y = 4 + d_->stripPosition() * kField;
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xe0, 0xe0, 0xe0));
        p.drawPolygon(QPolygonF{{0, y - 5}, {6, y}, {0, y + 5}});
        p.drawPolygon(QPolygonF{{width() - 0.0, y - 5}, {width() - 6.0, y}, {width() - 0.0, y + 5}});
    }
    void mousePressEvent(QMouseEvent* e) override { pick(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) pick(e->position());
    }
private:
    void pick(QPointF p) { d_->pickStrip(std::clamp((p.y() - 4) / kField, 0.0, 1.0)); }
    ColorPickerDialog* d_;
};

// Aperçu d'une couleur ; un clic sur « actuel » la reprend
class Swatch : public QWidget {
public:
    Swatch(std::function<QColor()> color, std::function<void()> clicked) : color_(std::move(color)), clicked_(std::move(clicked)) { setFixedSize(60, 34); }
protected:
    void paintEvent(QPaintEvent*) override { QPainter(this).fillRect(rect(), color_()); }
    void mousePressEvent(QMouseEvent*) override
    {
        if (clicked_) clicked_();
    }
private:
    std::function<QColor()> color_;
    std::function<void()> clicked_;
};

ColorPickerDialog::ColorPickerDialog(const QColor& initial, QWidget* parent, const QString& title) : QDialog(parent), initial_(initial.isValid() ? initial : Qt::black)
{
    setWindowTitle(title.isEmpty() ? tr("Sélecteur de couleurs") : title);
    auto* main = new QHBoxLayout(this);
    field_ = new PickerField(this);
    field_->setObjectName(QStringLiteral("pickerField"));
    strip_ = new PickerStrip(this);
    strip_->setObjectName(QStringLiteral("pickerStrip"));
    main->addWidget(field_, 0, Qt::AlignTop);
    main->addWidget(strip_, 0, Qt::AlignTop);

    auto* right = new QVBoxLayout;
    main->addLayout(right);
    auto* top = new QHBoxLayout;
    right->addLayout(top);
    // Aperçu : « nouveau » au-dessus d'« actuel »
    auto* swatches = new QVBoxLayout;
    swatches->setSpacing(0);
    auto* nouveau = new QLabel(tr("nouveau"));
    nouveau->setAlignment(Qt::AlignCenter);
    swatches->addWidget(nouveau);
    newSwatch_ = new Swatch([this] { return color(); }, {});
    oldSwatch_ = new Swatch([this] { return initial_; }, [this] { setColor(initial_); });
    oldSwatch_->setToolTip(tr("Cliquez pour reprendre la couleur actuelle"));
    swatches->addWidget(newSwatch_);
    swatches->addWidget(oldSwatch_);
    auto* actuel = new QLabel(tr("actuel"));
    actuel->setAlignment(Qt::AlignCenter);
    swatches->addWidget(actuel);
    swatches->addStretch();
    top->addLayout(swatches);
    // Alertes à côté de l'aperçu : l'icône au-dessus de la couleur la plus proche qui passe ; un clic la prend
    auto* chips = new QVBoxLayout;
    chips->setContentsMargins(0, 14, 0, 0);
    const auto chip = [&](const char* name, const QString& tip, auto nearest) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setAutoRaise(true);
        b->setIconSize({16, 34});
        b->setToolTip(tip);
        QSizePolicy keep = b->sizePolicy();
        keep.setRetainSizeWhenHidden(true);
        b->setSizePolicy(keep);
        connect(b, &QToolButton::clicked, this, [this, nearest] {
            if (const auto c = nearest()) setColor(*c);
        });
        chips->addWidget(b);
        return b;
    };
    gamutChip_ = chip("pickerGamut", tr("Non imprimable : cliquez pour la couleur imprimable la plus proche"), [this] { return printable(); });
    webChip_ = chip("pickerNotWeb", tr("Pas une couleur Web : cliquez pour la couleur Web la plus proche"), [this] { return webColor(); });
    chips->addStretch();
    top->addLayout(chips);
    top->addSpacing(16);
    auto* buttons = new QVBoxLayout;
    auto* ok = new QPushButton(tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* addSwatch = new QPushButton(tr("Ajouter au nuancier"));
    addSwatch->setObjectName(QStringLiteral("pickerAddSwatch"));
    connect(addSwatch, &QPushButton::clicked, this, [this] {
        // La boîte « Nom du nuancier » de Photoshop
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Nom du nuancier"), tr("Nom :"), QLineEdit::Normal, SwatchStore::instance().nextName(), &ok);
        if (ok) SwatchStore::instance().add(color(), name.trimmed().isEmpty() ? SwatchStore::instance().nextName() : name.trimmed());
    });
    auto* libraries = new QPushButton(tr("Bibliothèques de couleurs"));
    libraries->setEnabled(false); // pas encore fait
    for (QPushButton* b : {ok, cancel, addSwatch, libraries}) buttons->addWidget(b);
    buttons->addStretch();
    top->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    // Champs, dans la disposition de Photoshop : TSL et RVB à gauche, Lab et CMJN à droite
    auto* grid = new QGridLayout;
    right->addLayout(grid);
    const struct {
        const char* name;
        const char* label;
        int min, max;
        const char* suffix;
        int row, col;
        int radio; // index de Channel, −1 : sans bouton
    } fields[13] = {{"pickerH", "T :", 0, 360, "°", 0, 0, 0},   {"pickerS", "S :", 0, 100, "%", 1, 0, 1},  {"pickerB", "L :", 0, 100, "%", 2, 0, 2},
                    {"pickerLabL", "L :", 0, 100, "", 0, 4, 3}, {"pickerLabA", "a :", -128, 127, "", 1, 4, 4}, {"pickerLabB", "b :", -128, 127, "", 2, 4, 5},
                    {"pickerR", "R :", 0, 255, "", 3, 0, 6},    {"pickerG", "V :", 0, 255, "", 4, 0, 7},   {"pickerBl", "B :", 0, 255, "", 5, 0, 8},
                    {"pickerC", "C :", 0, 100, "%", 3, 4, -1},  {"pickerM", "M :", 0, 100, "%", 4, 4, -1}, {"pickerY", "J :", 0, 100, "%", 5, 4, -1},
                    {"pickerK", "N :", 0, 100, "%", 6, 4, -1}};
    for (int i = 0; i < 13; ++i) {
        const auto& f = fields[i];
        auto* spin = spins_[static_cast<size_t>(i)] = new QSpinBox;
        spin->setObjectName(QLatin1String(f.name));
        spin->setRange(f.min, f.max);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setFixedWidth(52);
        if (f.radio >= 0) {
            auto* r = radios_[static_cast<size_t>(f.radio)] = new QRadioButton(tr(f.label));
            grid->addWidget(r, f.row, f.col);
            connect(r, &QRadioButton::toggled, this, [this, f](bool on) {
                if (on && !syncing_) setChannel(static_cast<Channel>(f.radio));
            });
        } else {
            grid->addWidget(new QLabel(tr(f.label)), f.row, f.col, Qt::AlignRight);
        }
        grid->addWidget(spin, f.row, f.col + 1);
        if (*f.suffix) grid->addWidget(new QLabel(QString::fromUtf8(f.suffix)), f.row, f.col + 2);
        connect(spin, &QSpinBox::valueChanged, this, [this, i] {
            if (syncing_) return;
            const auto v = [this](int k) { return spins_[static_cast<size_t>(k)]->value(); };
            if (i <= 2) {
                h_ = v(0);
                s_ = v(1) / 100.0;
                v_ = v(2) / 100.0;
                fromHsb();
            } else if (i <= 5) {
                const QColor c = fromLab(v(3), v(4), v(5));
                rgb_ = {c.red(), c.green(), c.blue()};
                fromRgb();
            } else if (i <= 8) {
                rgb_ = {v(6), v(7), v(8)};
                fromRgb();
            } else {
                inks_ = {double(v(9)), double(v(10)), double(v(11)), double(v(12))};
                rgb_ = inksToRgb(inks_);
                fromRgb();
            }
            refresh();
        });
    }
    grid->setColumnMinimumWidth(3, 18);
    auto* hexLabel = new QLabel(QStringLiteral("#"));
    grid->addWidget(hexLabel, 6, 0, Qt::AlignRight);
    hex_ = new QLineEdit;
    hex_->setObjectName(QStringLiteral("pickerHex"));
    hex_->setMaxLength(6);
    hex_->setFixedWidth(70);
    hex_->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9A-Fa-f]{0,6}")), hex_));
    grid->addWidget(hex_, 6, 1, 1, 2);
    connect(hex_, &QLineEdit::editingFinished, this, [this] {
        if (hex_->text().size() != 6) return refresh();
        const QColor c(QLatin1Char('#') + hex_->text());
        if (c.isValid()) setColor(c);
    });
    web_ = new QCheckBox(tr("Couleurs Web uniquement"));
    web_->setObjectName(QStringLiteral("pickerWeb"));
    right->addWidget(web_);
    connect(web_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) setColor(color());
    });
    right->addStretch();
    radios_[0]->setChecked(true);
    setColor(initial_);
}

void ColorPickerDialog::setCmyk(std::shared_ptr<const img::CmykSpace> space) { documentInks() = std::move(space); }

std::optional<QColor> ColorPickerDialog::printable() const
{
    const auto near = img::printableWarning(floats(color()), inkSpace());
    if (!near) return std::nullopt;
    const auto c = to8(*near);
    return QColor(c[0], c[1], c[2]);
}

std::optional<QColor> ColorPickerDialog::webColor() const
{
    if (web_->isChecked()) return std::nullopt;
    const auto near = img::notWebSafe(floats(color()));
    if (!near) return std::nullopt;
    const auto c = to8(*near);
    return QColor(c[0], c[1], c[2]);
}

QColor ColorPickerDialog::color() const { return QColor(rgb_[0], rgb_[1], rgb_[2]); }

void ColorPickerDialog::setColor(const QColor& c)
{
    rgb_ = {c.red(), c.green(), c.blue()};
    fromRgb();
    refresh();
}

void ColorPickerDialog::setChannel(Channel c)
{
    channel_ = c;
    syncing_ = true;
    radios_[static_cast<size_t>(c)]->setChecked(true);
    syncing_ = false;
    field_->update();
    strip_->update();
}

void ColorPickerDialog::fromHsb()
{
    rgb_ = hsbToRgb(h_, s_, v_);
}

void ColorPickerDialog::fromRgb()
{
    if (web_ && web_->isChecked()) { // « Couleurs Web uniquement » : multiples de 51
        for (int& v : rgb_) v = static_cast<int>(std::lround(v / 51.0)) * 51;
    }
    const QColor q = color();
    const double hue = q.hsvHueF();
    if (hue >= 0) h_ = hue * 360.0; // un gris garde la teinte d'avant
    s_ = q.hsvSaturationF();
    v_ = q.valueF();
}

double ColorPickerDialog::value(Channel c) const
{
    const auto lab = labOf(color());
    switch (c) {
    case Channel::Hue: return h_ / 360.0;
    case Channel::Saturation: return s_;
    case Channel::Brightness: return v_;
    case Channel::L: return lab[0] / 100.0;
    case Channel::A: return (lab[1] + 128.0) / 255.0;
    case Channel::B: return (lab[2] + 128.0) / 255.0;
    case Channel::Red: return rgb_[0] / 255.0;
    case Channel::Green: return rgb_[1] / 255.0;
    case Channel::Blue: return rgb_[2] / 255.0;
    }
    return 0;
}

// La couleur courante avec la composante c à v (0..1)
QColor ColorPickerDialog::withValue(Channel c, double v) const
{
    v = std::clamp(v, 0.0, 1.0);
    switch (c) {
    case Channel::Hue: { const auto r = hsbToRgb(v * 360.0, s_, v_); return QColor(r[0], r[1], r[2]); }
    case Channel::Saturation: { const auto r = hsbToRgb(h_, v, v_); return QColor(r[0], r[1], r[2]); }
    case Channel::Brightness: { const auto r = hsbToRgb(h_, s_, v); return QColor(r[0], r[1], r[2]); }
    case Channel::L: case Channel::A: case Channel::B: {
        auto lab = labOf(color());
        const int k = c == Channel::L ? 0 : c == Channel::A ? 1 : 2;
        lab[static_cast<size_t>(k)] = static_cast<float>(k == 0 ? v * 100.0 : v * 255.0 - 128.0);
        return fromLab(lab[0], lab[1], lab[2]);
    }
    case Channel::Red: return QColor(static_cast<int>(std::lround(v * 255)), rgb_[1], rgb_[2]);
    case Channel::Green: return QColor(rgb_[0], static_cast<int>(std::lround(v * 255)), rgb_[2]);
    case Channel::Blue: return QColor(rgb_[0], rgb_[1], static_cast<int>(std::lround(v * 255)));
    }
    return color();
}

// Carré : x et y portent les deux composantes que la bande ne porte pas (dispositions de Photoshop)
QColor ColorPickerDialog::colorAtField(double x, double y) const
{
    const double up = 1 - y;
    switch (channel_) {
    case Channel::Hue: { const auto r = hsbToRgb(h_, x, up); return QColor(r[0], r[1], r[2]); }
    case Channel::Saturation: { const auto r = hsbToRgb(x * 360.0, s_, up); return QColor(r[0], r[1], r[2]); }
    case Channel::Brightness: { const auto r = hsbToRgb(x * 360.0, up, v_); return QColor(r[0], r[1], r[2]); }
    case Channel::L: { const auto lab = labOf(color()); return fromLab(lab[0], x * 255 - 128, up * 255 - 128); }
    case Channel::A: { const auto lab = labOf(color()); return fromLab(up * 100, lab[1], x * 255 - 128); }
    case Channel::B: { const auto lab = labOf(color()); return fromLab(up * 100, x * 255 - 128, lab[2]); }
    case Channel::Red: return QColor(rgb_[0], static_cast<int>(std::lround(up * 255)), static_cast<int>(std::lround(x * 255)));
    case Channel::Green: return QColor(static_cast<int>(std::lround(up * 255)), rgb_[1], static_cast<int>(std::lround(x * 255)));
    case Channel::Blue: return QColor(static_cast<int>(std::lround(x * 255)), static_cast<int>(std::lround(up * 255)), rgb_[2]);
    }
    return color();
}

QColor ColorPickerDialog::colorAtStrip(double y) const
{
    // La bande de la teinte montre les teintes pures, comme dans Photoshop
    if (channel_ == Channel::Hue) {
        const auto r = hsbToRgb((1 - y) * 360.0, 1, 1);
        return QColor(r[0], r[1], r[2]);
    }
    return withValue(channel_, 1 - y);
}

QPointF ColorPickerDialog::fieldPosition() const
{
    const auto lab = labOf(color());
    const auto a = [](double v) { return (v + 128.0) / 255.0; };
    switch (channel_) {
    case Channel::Hue: return {s_, 1 - v_};
    case Channel::Saturation: return {h_ / 360.0, 1 - v_};
    case Channel::Brightness: return {h_ / 360.0, 1 - s_};
    case Channel::L: return {a(lab[1]), 1 - a(lab[2])};
    case Channel::A: return {a(lab[2]), 1 - lab[0] / 100.0};
    case Channel::B: return {a(lab[1]), 1 - lab[0] / 100.0};
    case Channel::Red: return {rgb_[2] / 255.0, 1 - rgb_[1] / 255.0};
    case Channel::Green: return {rgb_[2] / 255.0, 1 - rgb_[0] / 255.0};
    case Channel::Blue: return {rgb_[0] / 255.0, 1 - rgb_[1] / 255.0};
    }
    return {};
}

double ColorPickerDialog::stripPosition() const { return 1 - value(channel_); }

void ColorPickerDialog::pickField(double x, double y)
{
    switch (channel_) {
    case Channel::Hue: s_ = x; v_ = 1 - y; fromHsb(); break;
    case Channel::Saturation: h_ = x * 360.0; v_ = 1 - y; fromHsb(); break;
    case Channel::Brightness: h_ = x * 360.0; s_ = 1 - y; fromHsb(); break;
    default: {
        const QColor c = colorAtField(x, y);
        rgb_ = {c.red(), c.green(), c.blue()};
        fromRgb();
    }
    }
    if (web_->isChecked()) fromRgb();
    refresh();
}

void ColorPickerDialog::pickStrip(double y)
{
    const double v = 1 - y;
    switch (channel_) {
    case Channel::Hue: h_ = v * 360.0; fromHsb(); break;
    case Channel::Saturation: s_ = v; fromHsb(); break;
    case Channel::Brightness: v_ = v; fromHsb(); break;
    default: {
        const QColor c = withValue(channel_, v);
        rgb_ = {c.red(), c.green(), c.blue()};
        fromRgb();
    }
    }
    if (web_->isChecked()) fromRgb();
    refresh();
}

void ColorPickerDialog::refresh()
{
    syncing_ = true;
    const QColor c = color();
    const auto lab = labOf(c);
    if (inksToRgb(inks_) != rgb_) { // sinon : les encres telles que saisies
        const auto k = img::rgbToCmyk(floats(c), inkSpace());
        for (size_t i = 0; i < 4; ++i) inks_[i] = double(std::clamp(k[i], 0.f, 1.f)) * 100;
    }
    std::array<int, 4> cmyk;
    for (size_t i = 0; i < 4; ++i) cmyk[i] = static_cast<int>(std::lround(inks_[i]));
    const int values[13] = {static_cast<int>(std::lround(h_)) % 360, static_cast<int>(std::lround(s_ * 100)), static_cast<int>(std::lround(v_ * 100)),
                            static_cast<int>(std::lround(lab[0])), static_cast<int>(std::lround(lab[1])), static_cast<int>(std::lround(lab[2])),
                            rgb_[0], rgb_[1], rgb_[2], cmyk[0], cmyk[1], cmyk[2], cmyk[3]};
    for (int i = 0; i < 13; ++i)
        if (!spins_[static_cast<size_t>(i)]->hasFocus()) spins_[static_cast<size_t>(i)]->setValue(values[i]); // pas le champ en cours de saisie
    if (!hex_->hasFocus()) hex_->setText(c.name().mid(1).toUpper());
    syncing_ = false;
    field_->update();
    strip_->update();
    newSwatch_->update();
    const auto chip = [this](QToolButton* b, const QString& icon, const std::optional<QColor>& near) {
        b->setVisible(near.has_value());
        if (!near) return;
        QPixmap px(QSize(16, 34) * devicePixelRatioF());
        px.setDevicePixelRatio(devicePixelRatioF());
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.drawPixmap(0, 0, icons::pixmap(icon, 16, palette().color(QPalette::WindowText)));
        p.fillRect(QRect(1, 19, 14, 14), Qt::black);
        p.fillRect(QRect(2, 20, 12, 12), *near);
        p.end();
        b->setIcon(px);
    };
    chip(gamutChip_, QStringLiteral("triangle-alert"), printable());
    chip(webChip_, QStringLiteral("box"), webColor());
    emit currentColorChanged(c);
}

QColor ColorPickerDialog::getColor(const QColor& initial, QWidget* parent, const QString& title)
{
    ColorPickerDialog dlg(initial, parent, title);
    return dlg.exec() == QDialog::Accepted ? dlg.color() : QColor();
}
