#include "colorpicker.h"
#include "imagepick.h"

#include "adjustdialogs.h"
#include "core/adjust.h"
#include "icons.h"
#include "swatchespanel.h"
#include "toolcolor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScopedValueRollback>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QValidator>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace {
// Le code hexadécimal : un septième chiffre se tape, et l'alerte ramène alors à ffffff (PhotoCraft #16739) ; un code collé,
// avec ou sans #, remplace celui du champ (PhotoCraft #5398)
class HexValidator : public QValidator {
public:
    using QValidator::QValidator;
    State validate(QString& text, int& pos) const override
    {
        const qsizetype entered = text.size() - known_;
        QString code = text;
        if (const qsizetype hash = text.lastIndexOf(QLatin1Char('#')); hash >= 0) {
            code = text.mid(hash + 1, pos > hash ? pos - hash - 1 : -1).trimmed();
            if (code.size() != 6) return Invalid;
        } else if (text.size() > 6) {
            if (entered >= 6) code = text.mid(pos - entered, entered);
            code = code.trimmed();
        }
        if (code.size() > 7 || !std::ranges::all_of(code, [](QChar c) { return c.unicode() < 128 && std::isxdigit(c.unicode()); })) return Invalid;
        if (code != text) {
            text = code;
            pos = static_cast<int>(code.size());
        }
        known_ = text.size();
        return Acceptable;
    }

private:
    mutable qsizetype known_ = 0; // longueur du dernier texte admis
};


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
bool& documentLab()
{
    static bool on = false;
    return on;
}
bool& documentLight()
{
    static bool on = false;
    return on;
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

// Champ d'une composante en virgule flottante : toute valeur finie, écrite au plus court sans rien perdre
class FloatField : public QDoubleSpinBox {
public:
    explicit FloatField(bool bounded)
    {
        constexpr double most = std::numeric_limits<float>::max();
        setDecimals(50);
        setRange(bounded ? 0 : -most, bounded ? 1 : most);
        setSingleStep(bounded ? 0.01 : 1);
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setFixedWidth(84);
        setProperty("ownShiftArrows", true); // stepBy
    }
    QString textFromValue(double v) const override
    {
        char text[128];
        const float f = static_cast<float>(v);
        const auto end = std::to_chars(text, text + sizeof text, f == 0 ? 0.f : f, std::chars_format::fixed).ptr;
        return QString::fromLatin1(text, end - text).replace(QLatin1Char('.'), locale().decimalPoint());
    }
    void stepBy(int steps) override { QDoubleSpinBox::stepBy(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier ? steps * 10 : steps); }
};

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
            for (int x = 0; x < kField; ++x) line[x] = d_->banded(d_->colorAtField((x + 0.5) / kField, (y + 0.5) / kField)).rgb();
        }
        QPainter p(this);
        p.drawImage(0, 0, img);
        const QPointF at = d_->fieldPosition();
        const QPointF c(at.x() * kField, at.y() * kField);
        if (d_->held_) return; // le rond ne cache pas la couleur visée (PhotoCraft #19726)
        const QColor now = d_->color();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(now.lightnessF() > 0.6 ? Qt::black : Qt::white, 1.2));
        p.drawEllipse(c, 5, 5);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        d_->held_ = true;
        pick(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (d_->held_ && (e->buttons() & Qt::LeftButton)) pick(e->position());
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        d_->held_ = false;
        d_->field_->update();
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
            p.setPen(d_->banded(d_->colorAtStrip((y + 0.5) / kField)));
            p.drawLine(7, y + 4, 7 + kStripW - 1, y + 4);
        }
        const double y = 4 + d_->stripPosition() * kField;
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xe0, 0xe0, 0xe0));
        p.drawPolygon(QPolygonF{{0, y - 5}, {6, y}, {0, y + 5}});
        p.drawPolygon(QPolygonF{{width() - 0.0, y - 5}, {width() - 6.0, y}, {width() - 0.0, y + 5}});
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        d_->held_ = true;
        pick(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (d_->held_ && (e->buttons() & Qt::LeftButton)) pick(e->position());
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        d_->held_ = false;
        d_->field_->update();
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

namespace {

// Le style de Qt teinte l'icône de la ligne sélectionnée avec la couleur de surbrillance.
class BookColorDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (option->state & QStyle::State_Selected)
            option->icon.addPixmap(option->icon.pixmap(option->decorationSize), QIcon::Selected);
    }
};

class ColorLibraries : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(ColorLibraries)

public:
    explicit ColorLibraries(const QColor& initial, QWidget* parent) : QDialog(parent), reference_(labOf(initial))
    {
        setObjectName(QStringLiteral("colorLibraries"));
        setWindowTitle(ColorPickerDialog::tr("Bibliothèques de couleurs"));
        auto* main = new QVBoxLayout(this);
        auto* header = new QHBoxLayout;
        main->addLayout(header);
        auto* label = new QLabel(tr("Livre"));
        books_ = new QComboBox;
        books_->setObjectName(QStringLiteral("colorBook"));
        books_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        label->setBuddy(books_);
        books_->addItem(tr("Toutes les nuances"));
        header->addWidget(label);
        header->addWidget(books_, 1);

        search_ = new QLineEdit;
        search_->setObjectName(QStringLiteral("colorBookSearch"));
        search_->setPlaceholderText(tr("Rechercher un nom ou un numéro d’encre"));
        search_->setClearButtonEnabled(true);
        search_->addAction(icons::get(QStringLiteral("search")), QLineEdit::LeadingPosition);
        main->addWidget(search_);
        auto* body = new QHBoxLayout;
        main->addLayout(body, 1);
        list_ = new QListWidget;
        list_->setObjectName(QStringLiteral("bookColors"));
        list_->setItemDelegate(new BookColorDelegate(list_));
        list_->setIconSize(QSize(64, 26));
        list_->setUniformItemSizes(true);
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        body->addWidget(list_, 1);
        auto* side = new QVBoxLayout;
        body->addLayout(side);
        side->addWidget(new QLabel(ColorPickerDialog::tr("nouveau")), 0, Qt::AlignHCenter);
        preview_ = new Swatch([this] { return choice() ? choice()->rgb : palette().color(QPalette::Base); }, {});
        side->addWidget(preview_, 0, Qt::AlignHCenter);
        side->addWidget(new Swatch([initial] { return initial; }, {}), 0, Qt::AlignHCenter);
        side->addWidget(new QLabel(ColorPickerDialog::tr("actuel")), 0, Qt::AlignHCenter);
        side->addStretch();
        ok_ = new QPushButton(ColorPickerDialog::tr("OK"));
        ok_->setObjectName(QStringLiteral("useBookColor"));
        ok_->setDefault(true);
        side->addWidget(ok_);
        auto* cancel = new QPushButton(ColorPickerDialog::tr("Annuler"));
        side->addWidget(cancel);
        info_ = new QLabel;
        info_->setObjectName(QStringLiteral("bookColorInfo"));
        info_->setTextFormat(Qt::PlainText);
        info_->setWordWrap(true);
        info_->setMinimumHeight(2 * fontMetrics().lineSpacing());
        main->addWidget(info_);
        connect(ok_, &QPushButton::clicked, this, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(list_, &QListWidget::itemActivated, this, [this] { if (choice()) accept(); });
        connect(list_, &QListWidget::currentRowChanged, this, [this] { updatePreview(); });
        for (const auto& group : SwatchStore::instance().groups()) addBook(group);
        connect(books_, &QComboBox::currentIndexChanged, this, [this] { filter(); });
        connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
        filter();
        resize(480, 430);
        search_->setFocus();
    }
    struct Choice {
        int book;
        QString name;
        img::SwatchColor color;
        bool spot;
        QColor rgb;
        float distance;
    };
    const Choice* choice() const
    {
        const auto* item = list_->currentItem();
        return item ? &colors_[item->data(Qt::UserRole).toUInt()] : nullptr;
    }

private:
    void addBook(const img::SwatchGroup& group)
    {
        const int book = books_->count();
        const size_t start = colors_.size();
        const auto* space = inkSpace();
        for (const auto& entry : group.entries) {
            const auto* c = entry.colorOf();
            if (!c || c->model == img::SwatchColor::Model::Book) continue;
            const auto rgb = c->toSrgb(space);
            // ΔE76 en Lab D50. Une encre Lab hors gamut ne doit pas être ramenée au sRVB avant comparaison.
            const auto lab = c->model == img::SwatchColor::Model::Lab ? std::array<float, 3>{c->v[0], c->v[1], c->v[2]} : img::srgbToLab(rgb.data());
            const float distance = std::hypot(lab[0] - reference_[0], lab[1] - reference_[1], lab[2] - reference_[2]);
            // Même arrondi que le sélecteur pour conserver les encres CMJN à la validation.
            const auto bytes = to8(rgb);
            const QColor display(bytes[0], bytes[1], bytes[2]);
            colors_.push_back({book, QString::fromStdString(entry.name), *c, entry.kind == img::SwatchKind::Spot, display, distance});
        }
        if (colors_.size() > start) books_->addItem(QString::fromStdString(group.name));
    }
    void filter()
    {
        const int book = books_->currentIndex();
        const QString query = search_->text().trimmed();
        const QSignalBlocker guard(list_);
        list_->clear();
        QListWidgetItem* closest = nullptr;
        float best = 0;
        for (size_t i = 0; i < colors_.size(); ++i) {
            const auto& c = colors_[i];
            if (book && c.book != book) continue;
            if (!query.isEmpty() && !c.name.contains(query, Qt::CaseInsensitive)) continue;
            auto* item = new QListWidgetItem(c.name, list_);
            item->setData(Qt::UserRole, static_cast<unsigned>(i));
            item->setData(Qt::DecorationRole, c.rgb);
            if (!closest || c.distance < best) {
                best = c.distance;
                closest = item;
            }
        }
        list_->setCurrentItem(closest);
        if (closest) list_->scrollToItem(closest, QAbstractItemView::PositionAtCenter);
        updatePreview();
    }
    void updatePreview()
    {
        const auto* c = choice();
        ok_->setEnabled(c);
        preview_->update();
        if (!c) {
            info_->setText(tr("Aucune couleur trouvée"));
            return;
        }
        QString details = books_->itemText(c->book);
        if (c->spot) details += QStringLiteral(" · ") + tr("Ton direct");
        details += QStringLiteral(" · ") + c->rgb.name().toUpper();
        details += QStringLiteral(" · ΔE76 %1").arg(locale().toString(c->distance, 'f', 1));
        info_->setText(c->name + QLatin1Char('\n') + details);
    }
    std::array<float, 3> reference_;
    std::vector<Choice> colors_;
    QComboBox* books_;
    QLineEdit* search_;
    QListWidget* list_;
    Swatch* preview_;
    QPushButton* ok_;
    QLabel* info_;
};

} // namespace

// La teinte et la saturation validées pour une couleur : un noir ou un gris les perd en RVB, et le sélecteur rouvert dessus
// les remontre. Une couleur validée autrement les oublie (PhotoCraft #19690)
struct KeptHsb {
    std::array<int, 3> rgb;
    double h, s, v;
};
static std::vector<KeptHsb>& keptHsb()
{
    static std::vector<KeptHsb> kept;
    return kept;
}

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
    newSwatch_ = new Swatch([this] { return opened_ ? shown() : color(); }, {});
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
    libraries->setObjectName(QStringLiteral("pickerLibraries"));
    connect(libraries, &QPushButton::clicked, this, [this] {
        ColorLibraries dialog(floating_ ? shown() : color(), this);
        if (dialog.exec() != QDialog::Accepted || !dialog.choice()) return;
        const auto& entry = *dialog.choice();
        if (entry.color.model == img::SwatchColor::Model::Cmyk)
            for (size_t i = 0; i < 4; ++i) inks_[i] = 100.0 * entry.color.v[i];
        inked_ = entry.color.model == img::SwatchColor::Model::Cmyk;
        labPicked_ = false;
        setColor(entry.rgb);
    });
    for (QPushButton* b : {ok, cancel, addSwatch, libraries}) buttons->addWidget(b);
    buttons->addStretch();
    top->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(this, &QDialog::accepted, this, [this] {
        auto& kept = keptHsb();
        std::erase_if(kept, [this](const KeptHsb& k) { return k.rgb == rgb_; });
        if (!hsbPicked_) return;
        if (kept.size() >= 8) kept.erase(kept.begin());
        kept.push_back({rgb_, h_, s_, v_});
    });

    // Champs, dans la disposition de Photoshop : TSL et RVB à gauche, Lab et CMJN à droite
    auto* grid = grid_ = new QGridLayout;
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
        auto* spin = spins_[static_cast<size_t>(i)] = new WholeFilterField;
        spin->setObjectName(QLatin1String(f.name));
        spin->setProperty("rangeAlert", windowTitle()); // un nombre hors plage donne le plus proche, et l'alerte le dit (PhotoCraft #16741)
        spin->installEventFilter(this);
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
            const QScopedValueRollback<QWidget*> typing(typing_, spins_[static_cast<size_t>(i)]);
            const auto v = [this](int k) { return spins_[static_cast<size_t>(k)]->value(); };
            if (i <= 2) {
                h_ = v(0);
                s_ = v(1) / 100.0;
                v_ = v(2) / 100.0;
                fromHsb();
            } else if (i <= 5) {
                pickLab({float(v(3)), float(v(4)), float(v(5))});
            } else if (i <= 8) {
                rgb_ = {v(6), v(7), v(8)};
                fromRgb();
            } else {
                inks_ = {double(v(9)), double(v(10)), double(v(11)), double(v(12))};
                rgb_ = inksToRgb(inks_);
                inked_ = true;
                labPicked_ = false;
                fromRgb();
            }
            lightFromRgb();
            refresh();
        });
        connect(spin, &QSpinBox::editingFinished, this, [this, i] {
            if (i == 0) refresh(); // 360° se lit 0 (PhotoCraft #16742)
        });
    }
    grid->setColumnMinimumWidth(3, 18);
    auto* hexLabel = new QLabel(QStringLiteral("#"));
    grid->addWidget(hexLabel, 6, 0, Qt::AlignRight);
    hex_ = new QLineEdit;
    hex_->setObjectName(QStringLiteral("pickerHex"));
    hex_->setFixedWidth(70);
    hex_->setValidator(new HexValidator(hex_));
    grid->addWidget(hex_, 6, 1, 1, 2);
    connect(hex_, &QLineEdit::editingFinished, this, [this] {
        const QString typed = hex_->text();
        if (typed.isEmpty()) return refresh();
        // Champ quitté sans saisie : la couleur garde sa précision et ce qui dépasse le blanc
        if (!hex_->isModified() && hex_->text().compare(shown().name().mid(1), Qt::CaseInsensitive) == 0) return;
        hex_->setModified(false);
        // Trois chiffres : l'écriture courte ; moins de six : des zéros devant ; plus : ffffff, et l'alerte (PhotoCraft #16739)
        QString code = typed.rightJustified(6, QLatin1Char('0'));
        if (typed.size() == 3) code = QString() + typed[0] + typed[0] + typed[1] + typed[1] + typed[2] + typed[2];
        if (typed.size() > 6) {
            code = QStringLiteral("ffffff");
            QTimer::singleShot(0, this, [this] {
                if (!isVisible()) return;
                auto* box = new QMessageBox(QMessageBox::Warning, windowTitle(),
                                            QCoreApplication::translate("OptionsBar", "Un nombre compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                                .arg(QStringLiteral("000000"), QStringLiteral("ffffff")),
                                            QMessageBox::Ok, this);
                box->setObjectName(QStringLiteral("rangeAlert"));
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->open();
            });
        }
        const QColor c(QLatin1Char('#') + code);
        if (c.isValid()) setColor(c);
    });
    hex_->installEventFilter(this);
    web_ = new QCheckBox(tr("Couleurs Web uniquement"));
    web_->setObjectName(QStringLiteral("pickerWeb"));
    right->addWidget(web_);
    connect(web_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) setColor(color());
        field_->update();
        strip_->update();
    });
    // Gardée d'un sélecteur et d'un lancement à l'autre (PhotoCraft #4995)
    const QString webKey = QStringLiteral("colorPicker/webOnly");
    web_->setChecked(QSettings().value(webKey).toBool());
    connect(web_, &QCheckBox::clicked, this, [webKey](bool on) { QSettings().setValue(webKey, on); });
    right->addStretch();
    radios_[0]->setChecked(true);
    setTabOrder(spins_[3], spins_[4]); // L, a, b à la suite
    setTabOrder(spins_[4], spins_[5]);
    setColor(initial_);
    for (const KeptHsb& k : keptHsb())
        if (k.rgb == rgb_) {
            h_ = k.h, s_ = k.s, v_ = k.v;
            hsbPicked_ = true;
            refresh();
            break;
        }
    // La couleur montrée est ramenée au Web, mais OK sans rien changer rend celle d'avant
    if (web_->isChecked()) opened_ = shown();
}

void ColorPickerDialog::showEvent(QShowEvent* e)
{
    QDialog::showEvent(e);
    if (std::exchange(shownOnce_, true)) return;
    if (documentLab()) {
        spins_[3]->setFocus();
        spins_[3]->selectAll();
    } else {
        hex_->setFocus();
        hex_->selectAll();
    }
}

// Entrée sur un nombre hors plage pose le plus proche et laisse la boîte ouverte sous l'alerte (PhotoCraft #16739, #16741)
bool ColorPickerDialog::eventFilter(QObject* object, QEvent* e)
{
    if (e->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        holdsEnter_ = false;
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (object == hex_) holdsEnter_ = hex_->text().size() > 6;
            else if (const auto* spin = qobject_cast<QSpinBox*>(object)) {
                bool ok = false;
                const int typed = spin->locale().toInt(spin->text().trimmed(), &ok);
                holdsEnter_ = ok && (typed < spin->minimum() || typed > spin->maximum());
            }
        }
    }
    return QDialog::eventFilter(object, e);
}

void ColorPickerDialog::keyPressEvent(QKeyEvent* e)
{
    const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
    if (enter && std::exchange(holdsEnter_, false)) return;
    if (e->key() == Qt::Key_Escape && held_) return; // le glisser dans le carré continue (PhotoCraft #19724)
    QDialog::keyPressEvent(e);
}

void ColorPickerDialog::shareToolPlace()
{
    static std::optional<QPoint> place;
    connect(this, &QDialog::finished, this, [this] { place = pos(); });
    if (!place) return;
    adjustSize();
    const QWidget* over = parentWidget() ? parentWidget()->window() : nullptr;
    const QScreen* screen = QGuiApplication::screenAt(*place);
    if (!screen) screen = over ? over->screen() : QGuiApplication::primaryScreen();
    const QRect room = screen->availableGeometry();
    move(std::clamp(place->x(), room.left(), std::max(room.left(), room.right() + 1 - width())),
         std::clamp(place->y(), room.top(), std::max(room.top(), room.bottom() + 1 - height())));
}

void ColorPickerDialog::setCmyk(std::shared_ptr<const img::CmykSpace> space) { documentInks() = std::move(space); }

void ColorPickerDialog::setLight(bool on) { documentLight() = on; }

void ColorPickerDialog::setLab(bool on) { documentLab() = on; }

void ColorPickerDialog::useLight(bool bounded)
{
    if (floating_ || !documentLight()) return;
    floating_ = true;
    if (bounded && beyondWhite(exact_)) setColor(QColor(exact_.red(), exact_.green(), exact_.blue()));
    light_ = lightOf(opened_ ? shown() : color());
    for (size_t i = 0; i < 3; ++i) {
        QSpinBox* whole = spins_[6 + i];
        auto* field = floats_[i] = new FloatField(bounded);
        field->setObjectName(whole->objectName());
        whole->setObjectName({});
        grid_->replaceWidget(whole, field);
        whole->hide();
        setTabOrder(radios_[6 + i], field);
        connect(field, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
            if (syncing_) return;
            const QScopedValueRollback<QWidget*> typing(typing_, floats_[i]);
            light_[i] = static_cast<float>(v);
            rgb_[i] = to8({img::linearToSrgb(light_[i]), 0, 0})[0];
            fromRgb();
            if (web_->isChecked()) lightFromRgb();
            refresh();
        });
    }
    refresh();
}

void ColorPickerDialog::lightFromRgb()
{
    for (size_t i = 0; i < 3; ++i) light_[i] = img::srgbToLinear(static_cast<float>(rgb_[i]) / 255.f);
}

std::optional<QColor> ColorPickerDialog::printable() const
{
    const auto near = img::printableWarning(floats(shown()), inkSpace());
    if (!near) return std::nullopt;
    const auto c = to8(*near);
    return QColor(c[0], c[1], c[2]);
}

std::optional<QColor> ColorPickerDialog::webColor() const
{
    if (web_->isChecked()) return std::nullopt;
    const auto near = img::notWebSafe(floats(shown()));
    if (!near) return std::nullopt;
    const auto c = to8(*near);
    return QColor(c[0], c[1], c[2]);
}

// « Couleurs Web uniquement » : le carré et la bande montrent des aplats de couleurs Web (PhotoCraft #4138)
QColor ColorPickerDialog::banded(const QColor& c) const
{
    const auto web = [](int v) { return (v + 25) / 51 * 51; };
    return web_ && web_->isChecked() ? QColor(web(c.red()), web(c.green()), web(c.blue())) : c;
}

QColor ColorPickerDialog::shown() const { return QColor(rgb_[0], rgb_[1], rgb_[2]); }

// Une couleur reçue plus précise que les champs (document 32 bits) reste telle quelle tant qu'on n'en choisit pas une autre
QColor ColorPickerDialog::color() const
{
    if (opened_ && shown() == *opened_) return initial_;
    if (floating_) return exact_.isValid() && lightOf(exact_) == light_ ? exact_ : lightColor(light_);
    const QColor c = shown();
    return exact_.isValid() && exact_.red() == c.red() && exact_.green() == c.green() && exact_.blue() == c.blue() ? exact_ : c;
}

void ColorPickerDialog::setColor(const QColor& c)
{
    exact_ = c;
    exact_.setAlpha(255);
    rgb_ = {c.red(), c.green(), c.blue()};
    fromRgb();
    light_ = lightOf(exact_);
    if (web_->isChecked()) lightFromRgb();
    refresh();
}

std::optional<std::array<float, 4>> ColorPickerDialog::pickedInks() const
{
    if (!inked_) return std::nullopt;
    std::array<float, 4> k;
    for (size_t i = 0; i < 4; ++i) k[i] = static_cast<float>(std::clamp(inks_[i] / 100, 0.0, 1.0));
    return k;
}

void ColorPickerDialog::setPickedInks(const std::array<float, 4>& inks)
{
    for (size_t i = 0; i < 4; ++i) inks_[i] = 100.0 * inks[i];
    inked_ = true;
    labPicked_ = false;
    refresh();
}

std::optional<std::array<float, 3>> ColorPickerDialog::pickedLab() const { return labPicked_ ? std::optional(lab_) : std::nullopt; }

void ColorPickerDialog::setPickedLab(const std::array<float, 3>& lab)
{
    lab_ = lab;
    labPicked_ = true;
    inked_ = false;
    refresh();
}

void ColorPickerDialog::chooseLab(const std::array<float, 3>& lab)
{
    pickLab(lab);
    if (web_->isChecked()) return setColor(shown());
    lightFromRgb();
    refresh();
}

void ColorPickerDialog::pickLab(const std::array<float, 3>& lab)
{
    lab_ = {std::clamp(lab[0], 0.f, 100.f), std::clamp(lab[1], -128.f, 127.f), std::clamp(lab[2], -128.f, 127.f)};
    labPicked_ = true;
    inked_ = false;
    const QColor c = fromLab(lab_[0], lab_[1], lab_[2]);
    rgb_ = {c.red(), c.green(), c.blue()};
    fromRgb();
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
    hsbPicked_ = true;
}

void ColorPickerDialog::fromRgb()
{
    hsbPicked_ = false;
    if (web_ && web_->isChecked()) { // « Couleurs Web uniquement » : multiples de 51
        for (int& v : rgb_) v = static_cast<int>(std::lround(v / 51.0)) * 51;
    }
    const QColor q = shown();
    const double hue = q.hsvHueF();
    if (hue >= 0) h_ = hue * 360.0; // un gris garde la teinte d'avant
    s_ = q.hsvSaturationF();
    v_ = q.valueF();
}

double ColorPickerDialog::value(Channel c) const
{
    const auto& lab = lab_;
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
        auto lab = lab_;
        const int k = c == Channel::L ? 0 : c == Channel::A ? 1 : 2;
        lab[static_cast<size_t>(k)] = static_cast<float>(k == 0 ? v * 100.0 : v * 255.0 - 128.0);
        return fromLab(lab[0], lab[1], lab[2]);
    }
    case Channel::Red: return QColor(static_cast<int>(std::lround(v * 255)), rgb_[1], rgb_[2]);
    case Channel::Green: return QColor(rgb_[0], static_cast<int>(std::lround(v * 255)), rgb_[2]);
    case Channel::Blue: return QColor(rgb_[0], rgb_[1], static_cast<int>(std::lround(v * 255)));
    }
    return shown();
}

// Carré : x et y portent les deux composantes que la bande ne porte pas (dispositions de Photoshop)
QColor ColorPickerDialog::colorAtField(double x, double y) const
{
    const double up = 1 - y;
    switch (channel_) {
    case Channel::Hue: { const auto r = hsbToRgb(h_, x, up); return QColor(r[0], r[1], r[2]); }
    case Channel::Saturation: { const auto r = hsbToRgb(x * 360.0, s_, up); return QColor(r[0], r[1], r[2]); }
    case Channel::Brightness: { const auto r = hsbToRgb(x * 360.0, up, v_); return QColor(r[0], r[1], r[2]); }
    case Channel::L: { const auto& lab = lab_; return fromLab(lab[0], x * 255 - 128, up * 255 - 128); }
    case Channel::A: { const auto& lab = lab_; return fromLab(up * 100, lab[1], x * 255 - 128); }
    case Channel::B: { const auto& lab = lab_; return fromLab(up * 100, x * 255 - 128, lab[2]); }
    case Channel::Red: return QColor(rgb_[0], static_cast<int>(std::lround(up * 255)), static_cast<int>(std::lround(x * 255)));
    case Channel::Green: return QColor(static_cast<int>(std::lround(up * 255)), rgb_[1], static_cast<int>(std::lround(x * 255)));
    case Channel::Blue: return QColor(static_cast<int>(std::lround(x * 255)), static_cast<int>(std::lround(up * 255)), rgb_[2]);
    }
    return shown();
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

// « Couleurs Web uniquement » : le point cliqué, tant que le carré montre la couleur Web qu'il a donnée (PhotoCraft #19727)
QPointF ColorPickerDialog::fieldPosition() const
{
    const QPointF own = shownPosition();
    return webMark_ && web_->isChecked() && webMark_->channel == channel_ && webMark_->shown == own ? webMark_->at : own;
}

QPointF ColorPickerDialog::shownPosition() const
{
    const auto& lab = lab_;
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
    case Channel::L: pickLab({lab_[0], float(x * 255 - 128), float((1 - y) * 255 - 128)}); break;
    case Channel::A: pickLab({float((1 - y) * 100), lab_[1], float(x * 255 - 128)}); break;
    case Channel::B: pickLab({float((1 - y) * 100), float(x * 255 - 128), lab_[2]}); break;
    default: {
        const QColor c = colorAtField(x, y);
        rgb_ = {c.red(), c.green(), c.blue()};
        fromRgb();
    }
    }
    if (web_->isChecked()) fromRgb();
    // La composante que porte la bande garde sa valeur, même au-delà du blanc
    const auto before = light_;
    lightFromRgb();
    if (channel_ >= Channel::Red && !web_->isChecked()) {
        const size_t kept = static_cast<size_t>(channel_) - static_cast<size_t>(Channel::Red);
        light_[kept] = before[kept];
    }
    if (web_->isChecked()) webMark_ = WebMark{channel_, shownPosition(), {x, y}};
    refresh();
}

void ColorPickerDialog::pickStrip(double y)
{
    const double v = 1 - y;
    switch (channel_) {
    case Channel::Hue: h_ = v * 360.0; fromHsb(); break;
    case Channel::Saturation: s_ = v; fromHsb(); break;
    case Channel::Brightness: v_ = v; fromHsb(); break;
    case Channel::L: pickLab({float(v * 100), lab_[1], lab_[2]}); break;
    case Channel::A: pickLab({lab_[0], float(v * 255 - 128), lab_[2]}); break;
    case Channel::B: pickLab({lab_[0], lab_[1], float(v * 255 - 128)}); break;
    default: {
        const QColor c = withValue(channel_, v);
        rgb_ = {c.red(), c.green(), c.blue()};
        fromRgb();
    }
    }
    if (web_->isChecked()) fromRgb();
    const auto before = light_;
    lightFromRgb();
    if (channel_ >= Channel::Red && !web_->isChecked()) // les deux autres gardent leur valeur
        for (size_t i = 0; i < 3; ++i)
            if (i != static_cast<size_t>(channel_) - static_cast<size_t>(Channel::Red)) light_[i] = before[i];
    refresh();
}

void ColorPickerDialog::refresh()
{
    syncing_ = true;
    const QColor c = shown();
    const QColor held = fromLab(lab_[0], lab_[1], lab_[2]);
    if (std::array{held.red(), held.green(), held.blue()} != rgb_) labPicked_ = false;
    if (!labPicked_) lab_ = labOf(c);
    const auto& lab = lab_;
    if (inksToRgb(inks_) != rgb_) { // sinon : les encres telles que saisies
        inked_ = false;
        const auto k = img::rgbToCmyk(floats(c), inkSpace());
        for (size_t i = 0; i < 4; ++i) inks_[i] = double(std::clamp(k[i], 0.f, 1.f)) * 100;
    }
    std::array<int, 4> cmyk;
    for (size_t i = 0; i < 4; ++i) cmyk[i] = static_cast<int>(std::lround(inks_[i]));
    const int values[13] = {static_cast<int>(std::lround(h_)) % 360, static_cast<int>(std::lround(s_ * 100)), static_cast<int>(std::lround(v_ * 100)),
                            static_cast<int>(std::lround(lab[0])), static_cast<int>(std::lround(lab[1])), static_cast<int>(std::lround(lab[2])),
                            rgb_[0], rgb_[1], rgb_[2], cmyk[0], cmyk[1], cmyk[2], cmyk[3]};
    for (int i = 0; i < 13; ++i)
        if (spins_[static_cast<size_t>(i)] != typing_) spins_[static_cast<size_t>(i)]->setValue(values[i]); // pas le champ en cours de saisie
    if (floating_)
        for (size_t i = 0; i < 3; ++i)
            if (floats_[i] != typing_) floats_[i]->setValue(light_[i]);
    if (const QString code = c.name().mid(1); hex_->text() != code) hex_->setText(code); // en minuscules (PhotoCraft #16740)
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
    emit currentColorChanged(color());
}

QColor ColorPickerDialog::getColor(const QColor& initial, QWidget* parent, const QString& title, Light light)
{
    return getColor(initial, parent, title, Live(), light);
}

QColor ColorPickerDialog::getColor(const QColor& initial, QWidget* parent, const QString& title, const Live& live, Light light)
{
    ColorPickerDialog dlg(initial, parent, title);
    imagepick::samplesImage(dlg); // tout sélecteur prélève aussi sur l'image, pas seulement ceux des carrés (PhotoCraft #21906)
    if (light != Light::No) dlg.useLight(light == Light::Bounded);
    const QColor start = initial; // initial peut être la couleur même que live change
    QColor last = dlg.color();
    bool moved = false;
    if (live)
        connect(&dlg, &ColorPickerDialog::currentColorChanged, &dlg, [&](const QColor& c) {
            if (c == last) return;
            last = c;
            moved = true;
            live(c);
        });
    const bool ok = dlg.exec() == QDialog::Accepted;
    const QColor chosen = dlg.color();
    if (moved) live(start);
    return ok ? chosen : QColor();
}
