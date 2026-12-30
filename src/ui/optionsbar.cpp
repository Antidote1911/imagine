#include "optionsbar.h"
#include "warptextdialog.h"
#include "angledial.h"
#include "unitspin.h"
#include "popupresize.h"
#include "dashdialog.h"
#include "actionrecorder.h"
#include "adjustdialogs.h"
#include "contexttaskbar.h"
#include "preferences.h"
#include "swatchespanel.h"
#include "session.h"
#include "valuescrub.h"
#include "typefields.h"

#include "scaledslider.h"
#include "core/artboard.h"
#include "core/fileformat.h"
#include "core/brushpresets.h"
#include "colorpicker.h"
#include "shapepicker.h"

#include "blendcombo.h"
#include "textrender.h"
#include "icons.h"
#include "theme.h"

#include <QActionGroup>
#include <QBoxLayout>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include "canvaswidget.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QStandardItemModel>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QCoreApplication>
#include <QAbstractItemView>
#include <QStyledItemDelegate>
#include <QFontDatabase>
#include <QInputDialog>
#include <QLocale>
#include <QSettings>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QFormLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QRadioButton>
#include <QRegularExpression>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QWidgetAction>

#include "toolcolor.h"
#include "toolpresets.h"
#include "brushsettingspanel.h"

#include "gradienteditor.h"
#include "gradientpicker.h"
#include "patternpicker.h"
#include "presetguard.h"
#include "presetpanel.h"

#include <bit>
#include <cmath>

void widenFields(QWidget* page)
{
    for (auto* s : page->findChildren<QAbstractSpinBox*>()) {
        auto* edit = s->findChild<QLineEdit*>();
        if (!edit || s->minimumWidth() != s->maximumWidth()) continue;
        s->ensurePolished();
        edit->ensurePolished();
        const QFontMetrics metrics = edit->fontMetrics();
        int need = metrics.horizontalAdvance(edit->text());
        const auto bound = [&](const QString& text) { need = std::max(need, metrics.horizontalAdvance(text)); };
        if (const auto* q = qobject_cast<QSpinBox*>(s))
            for (const int v : {q->minimum(), q->maximum()}) bound(q->prefix() + QString::number(v) + q->suffix());
        if (const auto* q = qobject_cast<QDoubleSpinBox*>(s))
            for (const double v : {q->minimum(), q->maximum()}) bound(q->prefix() + QString::number(v, 'f', q->decimals()) + q->suffix());
        QStyleOptionSpinBox box;
        box.initFrom(s);
        box.rect = QRect(0, 0, s->minimumWidth(), s->sizeHint().height());
        box.subControls = QStyle::SC_All;
        box.frame = true;
        box.buttonSymbols = s->buttonSymbols();
        QStyleOptionFrame line;
        line.initFrom(edit);
        line.rect = QRect(QPoint(0, 0), s->style()->subControlRect(QStyle::CC_SpinBox, &box, QStyle::SC_SpinBoxEditField, s).size());
        const int room = edit->style()->subElementRect(QStyle::SE_LineEditContents, &line, edit).width() - 4; // marges du texte dans QLineEdit
        if (need > room) s->setFixedWidth(s->minimumWidth() + need - room);
    }
}

namespace {

void showFieldAlert(QWidget* box, const QString& message)
{
    QTimer::singleShot(0, box, [box, message] {
        auto* alert = new QMessageBox(QMessageBox::Warning, QStringLiteral("Imagine"), message, QMessageBox::Ok, box->window());
        alert->setAttribute(Qt::WA_DeleteOnClose);
        alert->setObjectName(QStringLiteral("emptiedFieldAlert"));
        alert->open();
    });
}

// Les six longueurs dans l'ordre de Préférences, puis Colonnes pour L et H du Recadrage, celle du champ cochée (PhotoCraft #16812)
void popupUnits(QWidget* field, QPoint at, int unit, const std::function<void(int)>& picked, bool columns = false)
{
    auto* menu = new QMenu(field);
    menu->setObjectName(QStringLiteral("lengthUnits"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (int k = 0; k < (columns ? 7 : 6); ++k) {
        QAction* a = menu->addAction(k == CropLength::Columns ? QCoreApplication::translate("ImageDialogs", "Colonnes") : Preferences::unitNames().at(k));
        a->setCheckable(true);
        a->setChecked(k == unit);
        QObject::connect(a, &QAction::triggered, field, [picked, k] { picked(k); });
    }
    menu->popup(field->mapToGlobal(at));
}

// Des décimales au besoin, sans zéros à la fin
class ShortSpin : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;
    QString textFromValue(double v) const override
    {
        QString text = QDoubleSpinBox::textFromValue(v);
        if (decimals() == 0) return text;
        while (text.endsWith(QLatin1Char('0'))) text.chop(1);
        if (!text.isEmpty() && !text.back().isDigit()) text.chop(1);
        return text;
    }
};

// Une longueur gardée en pixels où une unité se tape (px, in, cm, mm, pt, pc) : elle reste affichée, sert au nombre nu suivant
// et n'est pas enregistrée ; la résolution est celle du document (PhotoCraft #28400)
class LengthSpin final : public ShortSpin {
public:
    LengthSpin(const TypeFields::Units* document, double low, int decimals, QString pixels)
        : document_(document), low_(low), shown_(decimals), pixels_(std::move(pixels))
    {
        connect(this, &QAbstractSpinBox::editingFinished, this, &LengthSpin::finish);
    }
    // Sans unités, un champ de pixels ordinaire
    void useUnits(bool on, int plainDecimals = 0)
    {
        units_ = on;
        if (const int d = on ? 5 : plainDecimals; decimals() != d) setDecimals(d);
        if (const QString s = on ? CropSettings::unitSuffix(unit_) : pixels_; s != suffix() || (on && !hasFocus())) setSuffix(s);
    }
    // Un clic droit propose les unités ; celle qu'on choisit ou qu'on tape reste dans `shared`, la longueur ne change pas
    // (PhotoCraft #16812)
    void offerUnits(int* shared)
    {
        shared_ = shared;
        useUnits(true);
        setContextMenuPolicy(Qt::CustomContextMenu);
        connect(this, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
            popupUnits(this, at, unit_, [this](int unit) {
                *shared_ = unit;
                follow();
            });
        });
        follow();
    }
    void follow()
    {
        if (!shared_) return;
        unit_ = std::clamp(*shared_, 0, 5);
        setSingleStep(perUnit(unit_) * (unit_ == 1 ? 0.1 : 1));
        setSuffix(CropSettings::unitSuffix(unit_)); // récrit aussi le nombre
    }
    int unit() const { return unit_; }
    QString textFromValue(double v) const override
    {
        if (!units_) return QDoubleSpinBox::textFromValue(v);
        QLocale numbers = locale();
        numbers.setNumberOptions(QLocale::OmitGroupSeparator);
        QString text = numbers.toString(v / perUnit(unit_), 'f', unit_ ? 3 : shown_);
        while (text.contains(numbers.decimalPoint()) && (text.endsWith(QLatin1Char('0')) || text.endsWith(numbers.decimalPoint()))) text.chop(1);
        return text;
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        if (!units_) return ShortSpin::validate(text, pos);
        return std::isnan(typed(text).value) ? QValidator::Intermediate : QValidator::Acceptable;
    }
    // Un texte illisible garde le nombre par lequel il commence, sinon la valeur d'avant, et l'alerte le dit (PhotoCraft #28395)
    void fixup(QString& text) const override
    {
        if (!units_ || number(text).isEmpty()) return ShortSpin::fixup(text);
        static const QRegularExpression leading(QStringLiteral("^[0-9]+([.,][0-9]+)?"));
        const QString start = leading.match(number(text)).captured();
        text = std::isnan(typed(start).value) ? textFromValue(value()) : start;
        unreadable_ = true;
    }
    double valueFromText(const QString& text) const override
    {
        if (!units_) return ShortSpin::valueFromText(text);
        const CropLength l = typed(text);
        if (std::isnan(l.value) || number(text) == textFromValue(value())) return value(); // un arrondi laissé tel quel ne change rien
        const double pixels = l.value * perUnit(l.unit);
        wanted_ = std::clamp(pixels, low_, maximum());
        outside_ = std::abs(wanted_ - pixels) > 1e-6;
        typedUnit_ = l.unit;
        return wanted_;
    }

private:
    const TypeFields::Units* document_;
    double low_;
    int shown_;
    QString pixels_;
    bool units_ = false;
    int unit_ = 0;
    int* shared_ = nullptr;
    mutable std::optional<int> typedUnit_;
    mutable double wanted_ = 0;
    mutable bool outside_ = false, unreadable_ = false;

    double perUnit(int unit) const { return Preferences::unitPixels(unit, 0, std::max(1.0, document_->dpi)); }
    QString number(const QString& text) const // sans l'unité du champ, que la sélection laisse derrière ce qui est tapé
    {
        const QString t = text.trimmed(), own = suffix().trimmed();
        return !own.isEmpty() && t.endsWith(own) ? t.chopped(own.size()).trimmed() : t;
    }
    CropLength typed(const QString& text) const { return CropSettings::parseLength(number(text), unit_); }
    void finish()
    {
        const auto unit = std::exchange(typedUnit_, std::nullopt);
        const auto end = [this](double v) { return textFromValue(v) + suffix(); };
        if (std::exchange(unreadable_, false)) {
            outside_ = false;
            return showFieldAlert(this, OptionsBar::tr("Saisie numérique incorrecte. Un nombre compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.").arg(end(low_), end(maximum())));
        }
        if (!unit) return;
        if (std::abs(value() - wanted_) < 1e-4) unit_ = *unit; // une taille refusée garde l'unité du champ
        if (shared_) *shared_ = unit_;
        setSuffix(CropSettings::unitSuffix(unit_));
        if (std::exchange(outside_, false))
            showFieldAlert(this, TypeFields::rangeWarning(end(low_), end(maximum())));
    }
};

// Liste des polices comme celle de Photoshop : le nom de la famille dans la police de l'interface, puis « Exemple »
// dans la police elle-même, à la taille choisie dans Texte › Taille de l'aperçu de la police
class FontPreviewDelegate : public QStyledItemDelegate {
public:
    FontPreviewDelegate(const int* size, QObject* parent) : QStyledItemDelegate(parent), size_(size) {}
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem o = option;
        initStyleOption(&o, index);
        const QString family = index.data(Qt::DisplayRole).toString();
        o.text.clear();
        o.icon = QIcon();
        o.widget->style()->drawControl(QStyle::CE_ItemViewItem, &o, p, o.widget);
        p->save();
        p->setPen(o.state & QStyle::State_Selected ? o.palette.highlightedText().color() : o.palette.text().color());
        const QRect r = o.rect.adjusted(6, 0, -6, 0);
        p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter, family);
        if (*size_ >= 0) {
            const QString words = QCoreApplication::translate("OptionsBar", "Exemple");
            QFont sample(family);
            sample.setPixelSize(OptionsBar::fontPreviewPixels(*size_));
            // Les lignes de pixels que l'encre touche : arrondie au plus près, elle déborderait de la dernière
            const auto inked = [&] { return QFontMetricsF(sample, p->device()).tightBoundingRect(words).toAlignedRect(); };
            QRect ink = inked();
            for (const int room = r.height() - 2; ink.height() > room && room > 0 && sample.pixelSize() > 1; ink = inked()) // hautes montantes, longues descendantes : jamais rogné
                sample.setPixelSize(std::clamp(sample.pixelSize() * room / ink.height(), 1, sample.pixelSize() - 1));
            p->setFont(sample);
            p->drawText(QPoint(r.right() - ink.right(), r.top() + (r.height() - ink.height()) / 2 - ink.top()), words);
        }
        p->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        if (*size_ < 0) return s;
        // Hauteurs mesurées : une ligne ordinaire jusqu'à Moyenne, puis à peine plus que l'exemple (PhotoCraft #32325)
        static constexpr int rows[] = {19, 19, 25, 33, 49};
        s.setHeight(s.height() * rows[std::clamp(*size_, 0, 4)] / rows[0]);
        s.setWidth(std::max(s.width() + 4 * OptionsBar::fontPreviewPixels(*size_), 320));
        return s;
    }

private:
    const int* size_;
};


QHBoxLayout* row(QWidget* page)
{
    auto* l = new QHBoxLayout(page);
    l->setContentsMargins(4, 0, 4, 0);
    l->setSpacing(6);
    return l;
}

// QToolBar écarte toute la page dès qu'elle dépasse. Dans une rangée longue, garder les contrôles
// accessibles par pas d'une demi-page. La tabulation les amène aussi dans la partie visible.
void scrollRow(QWidget* page, QWidget* content)
{
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* view = new QScrollArea;
    view->setFrameShape(QFrame::NoFrame);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    view->setFocusPolicy(Qt::NoFocus);
    view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    content->layout()->setSizeConstraint(QLayout::SetFixedSize);
    view->setWidget(content);
    auto* bar = view->horizontalScrollBar();
    const auto arrow = [&](bool next) {
        auto* button = new QToolButton;
        button->setObjectName(next ? QStringLiteral("optionsNext") : QStringLiteral("optionsPrevious"));
        button->setToolTip(next ? OptionsBar::tr("Options suivantes") : OptionsBar::tr("Options précédentes"));
        button->setArrowType(next ? Qt::RightArrow : Qt::LeftArrow);
        button->setAutoRaise(true);
        button->setAutoRepeat(true);
        button->setFixedWidth(20);
        button->setVisible(false);
        layout->addWidget(button);
        QObject::connect(button, &QToolButton::clicked, bar, [bar, next] {
            bar->setValue(bar->value() + (next ? 1 : -1) * std::max(80, bar->pageStep() / 2));
        });
        return button;
    };
    auto* left = arrow(false);
    layout->addWidget(view, 1);
    auto* right = arrow(true);
    const auto update = [=] {
        const bool overflow = content->width() > page->width();
        left->setVisible(overflow);
        right->setVisible(overflow);
        left->setEnabled(bar->value() > 0);
        right->setEnabled(bar->value() < bar->maximum());
    };
    QObject::connect(bar, &QScrollBar::rangeChanged, page, update);
    QObject::connect(bar, &QScrollBar::valueChanged, page, update);
}

QWidget* scrollableRow(QWidget* content)
{
    auto* page = new QWidget;
    scrollRow(page, content);
    return page;
}

QToolButton* iconButton(const char* icon, const QString& tip, bool enabled)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setEnabled(enabled);
    return b;
}

// Opacité et Flux des pinceaux : la virgule ou le point de la région se tape et s'arrondit (5,5 donne 6 %), l'autre signe et
// les lettres se perdent (PhotoCraft #17610, #28391)
class PercentSpin : public QSpinBox {
public:
    using QSpinBox::QSpinBox;
    QValidator::State validate(QString& text, int& pos) const override
    {
        const auto v = typed(text);
        if (!v) return QSpinBox::validate(text, pos);
        return *v >= minimum() && *v <= maximum() ? QValidator::Acceptable : QValidator::Intermediate;
    }
    int valueFromText(const QString& text) const override
    {
        const auto v = typed(text);
        return v ? *v : QSpinBox::valueFromText(text);
    }

private:
    // La valeur d'un texte qui a le signe décimal de la région et rien d'autre que des chiffres
    std::optional<int> typed(QString text) const
    {
        const QString mark = locale().decimalPoint(), unit = suffix().trimmed();
        text = text.trimmed();
        if (text.endsWith(unit)) text = text.chopped(unit.size()).trimmed();
        if (text.count(mark) != 1 || text.size() < 2) return std::nullopt;
        text.replace(mark, QLatin1String("."));
        for (const QChar c : std::as_const(text))
            if (c != QLatin1Char('.') && !(c >= QLatin1Char('0') && c <= QLatin1Char('9'))) return std::nullopt;
        return static_cast<int>(std::lround(std::min(text.toDouble(), 1e6)));
    }
};

// Échelle basée sur le contenu, Quantité : une valeur au-delà de la plage se tape, prend la plus proche et une alerte le dit
// (PhotoCraft #30926)
class AlertingPercent final : public PercentSpin {
public:
    bool alertsFraction = false; // un nombre à virgule prend aussi l'entier le plus proche avec l'alerte
    QValidator::State validate(QString& text, int& pos) const override
    {
        if (alertsFraction && text.contains(locale().decimalPoint()) && digits(text)) return QValidator::Intermediate;
        return PercentSpin::validate(text, pos) == QValidator::Invalid && digits(text) ? QValidator::Intermediate : PercentSpin::validate(text, pos);
    }
    void fixup(QString& text) const override
    {
        const auto typed = digits(text);
        if (!typed) return PercentSpin::fixup(text);
        text = textFromValue(static_cast<int>(std::lround(std::clamp(*typed, double(minimum()), double(maximum()))))) + suffix();
        showFieldAlert(const_cast<AlertingPercent*>(this),
                       QCoreApplication::translate("OptionsBar", "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.").arg(minimum()).arg(maximum()));
    }

private:
    std::optional<double> digits(QString text) const
    {
        const QString unit = suffix().trimmed();
        text = text.trimmed();
        if (text.endsWith(unit)) text = text.chopped(unit.size()).trimmed();
        // Le signe décimal d'une autre région et les lettres se perdent à la frappe (PhotoCraft #28391)
        const QString mark = locale().decimalPoint();
        for (const QChar c : std::as_const(text))
            if (!(c >= QLatin1Char('0') && c <= QLatin1Char('9')) && c != QLatin1Char('-') && !mark.contains(c)) return std::nullopt;
        bool ok = false;
        const double v = text.replace(mark, QLatin1String(".")).toDouble(&ok);
        return ok ? std::optional(v) : std::nullopt;
    }
};

// Un champ sans alerte : un nombre tapé hors des limites y prend la plus proche (PhotoCraft #19768)
template <class Box>
class ClampingSpin final : public Box {
public:
    bool emptyClears = false; // vidé puis validé, le champ revient à son minimum
    QValidator::State validate(QString& text, int& pos) const override
    {
        const auto state = Box::validate(text, pos);
        return state == QValidator::Invalid && typed(text) ? QValidator::Intermediate : state;
    }
    void fixup(QString& text) const override
    {
        if (const auto v = typed(text)) text = this->textFromValue(std::clamp(*v, this->minimum(), this->maximum())) + this->suffix();
        else if (emptyClears && bare(text).isEmpty()) text = this->textFromValue(this->minimum()) + this->suffix();
        else Box::fixup(text);
    }

private:
    using Value = decltype(std::declval<const Box&>().value());
    QString bare(const QString& text) const
    {
        const QString t = text.trimmed(), unit = this->suffix().trimmed();
        return !unit.isEmpty() && t.endsWith(unit) ? t.chopped(unit.size()).trimmed() : t;
    }
    std::optional<Value> typed(const QString& text) const
    {
        bool ok = false;
        if constexpr (std::is_same_v<Value, int>) {
            const qlonglong v = this->locale().toLongLong(bare(text), &ok);
            if (ok) return static_cast<int>(std::clamp<qlonglong>(v, INT_MIN, INT_MAX));
        } else if (const double v = this->locale().toDouble(bare(text), &ok); ok && std::isfinite(v)) {
            return v;
        }
        return std::nullopt;
    }
};

// Un champ vidé puis validé garde sa valeur, et une alerte le dit (PhotoCraft #28397). Qt rétablit la valeur sans rien dire :
// le vide se voit avant lui, à Entrée ou à la perte du clavier
class EmptiedAlert : public QObject {
public:
    bool smallest = false; // il prend plutôt sa plus petite valeur, sans alerte : l'Épaisseur du trait (PhotoCraft #28401)
    EmptiedAlert(QAbstractSpinBox* box, bool previous) : QObject(box), box_(box), previous_(previous) { box->installEventFilter(this); }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        const auto key = e->type() == QEvent::KeyPress ? static_cast<QKeyEvent*>(e)->key() : 0;
        if (key != Qt::Key_Return && key != Qt::Key_Enter && e->type() != QEvent::FocusOut) return false;
        const auto* whole = qobject_cast<QSpinBox*>(box_);
        const auto* real = qobject_cast<QDoubleSpinBox*>(box_);
        if (!box_->isVisible() || !(whole ? whole->cleanText() : real->cleanText()).trimmed().isEmpty()) return false;
        if (smallest && real) {
            const_cast<QDoubleSpinBox*>(real)->setValue(real->minimum());
            return false;
        }
        QLocale locale;
        locale.setNumberOptions(QLocale::OmitGroupSeparator);
        const auto* length = dynamic_cast<const LengthSpin*>(real);
        const auto number = [&](double v) { return length && length->unit() ? length->textFromValue(v) + length->suffix() : locale.toString(v, 'g', 12); };
        const char* text = !whole   ? "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée."
                         : previous_ ? "Saisie numérique incorrecte. Un entier compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie."
                                     : "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.";
        const QString message = QCoreApplication::translate("OptionsBar", text)
                                    .arg(number(whole ? whole->minimum() : real->minimum()), number(whole ? whole->maximum() : real->maximum()));
        showFieldAlert(box_, message);
        if (whole) const_cast<QSpinBox*>(whole)->setValue(whole->value()); // le champ montre de nouveau sa valeur : une seule alerte
        else const_cast<QDoubleSpinBox*>(real)->setValue(real->value());
        return false;
    }

private:
    QAbstractSpinBox* box_;
    bool previous_;
};

QSpinBox* percent(int value, bool enabled = true)
{
    auto* s = new PercentSpin;
    s->setRange(1, 100);
    s->setValue(value);
    s->setSuffix(QStringLiteral(" %"));
    s->setEnabled(enabled);
    s->setFixedWidth(64);
    return s;
}

// Opacité, flux, tolérance ou intensité d'un outil de peinture : hors de la plage, la valeur la plus proche et son alerte
// (PhotoCraft #16809, #11938, #11965, #12607, #11930, #12650, #12669, #12019, #12533)
QSpinBox* alertingField(int value, int min = 1, int max = 100, const QString& unit = QStringLiteral(" %"))
{
    auto* s = new AlertingPercent;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(unit);
    s->setFixedWidth(unit.isEmpty() ? 56 : 64);
    return s;
}

// Les mêmes avec la flèche qui ouvre un curseur, à la place des deux petites (PhotoCraft #16810, #12669, #17741, #18643)
QSpinBox* sliderField(int value)
{
    QSpinBox* s = alertingField(value);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    addSliderArrow(s, SliderEscape::Start);
    s->setFixedWidth(std::max(82, s->fontMetrics().horizontalAdvance(QStringLiteral("100 %")) + 54)); // la valeur en entier à côté de la flèche
    return s;
}

QComboBox* fixedCombo(const QStringList& items)
{
    auto* c = new QComboBox;
    c->addItems(items);
    c->setEnabled(false); // pas encore fait
    return c;
}

// Petit champ d'un niveau entier (Structure, Couleur, Diffusion)
QSpinBox* levelBox(const char* name, int low, int high, const QString& tip)
{
    auto* box = new QSpinBox;
    box->setObjectName(QLatin1String(name));
    box->setRange(low, high);
    box->setToolTip(tip);
    return box;
}

QCheckBox* fixedCheck(const QString& text)
{
    auto* c = new QCheckBox(text);
    c->setEnabled(false); // pas encore fait
    return c;
}

// Aperçu d'un dégradé de a vers b, pour les boutons de forme et le sélecteur de dégradé.
QIcon swatchIcon(const QColor& color)
{
    QPixmap swatch(14, 14);
    swatch.fill(color);
    return swatch;
}

QIcon gradientIcon(img::GradientType type, const QColor& a, const QColor& b, QSize size)
{
    QImage im(size, QImage::Format_RGB32);
    const img::PointF center{size.width() / 2.0f, size.height() / 2.0f};
    const bool fromCenter = type != img::GradientType::Linear;
    const img::PointF p0 = fromCenter ? center : img::PointF{1, center.y}, p1{static_cast<float>(size.width()) - 1, center.y};
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            const float t = img::gradientPosition(type, p0, p1, static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            im.setPixelColor(x, y, QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                                                    a.blueF() + (b.blueF() - a.blueF()) * t));
        }
    }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    return QIcon(QPixmap::fromImage(im));
}

QFrame* separator()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::VLine);
    f->setStyleSheet(QStringLiteral("color: #1e1e1e;"));
    return f;
}

} // namespace

QIcon artboardBackgroundIcon(const img::Artboard& shown)
{
    QPixmap swatch(16, 16);
    swatch.fill(Qt::white);
    QPainter painter(&swatch);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            if ((x + y) % 2) painter.fillRect(x * 4, y * 4, 4, 4, Qt::lightGray);
    const img::Rgba8 c = shown.background == img::Artboard::Background::Custom ? static_cast<const img::Rgba8&>(shown.color) : shown.fill();
    painter.fillRect(swatch.rect(), QColor(c.r, c.g, c.b, c.a));
    painter.end();
    return swatch;
}

QIcon gradientStyleIcon(img::GradientType type, QSize size) { return gradientIcon(type, Qt::black, Qt::white, size); }

// Le sélecteur de formes personnalisées dans un menu : ses bords l'agrandissent, sa taille est retenue (#26408)
static void addShapePicker(QMenu* menu, ShapePicker* picker)
{
    auto* frame = new QWidget;
    auto* inside = new QVBoxLayout(frame);
    inside->setContentsMargins(0, 0, PopupResizer::kEdge, PopupResizer::kEdge);
    inside->addWidget(picker);
    auto* pick = new QWidgetAction(menu);
    pick->setDefaultWidget(frame);
    menu->addAction(pick);
    auto* resizer = new PopupResizer(menu, pick, frame, QStringLiteral("shapes/pickerSize"), QSize(246, 326), QSize(180, 160));
    QObject::connect(menu, &QMenu::aboutToShow, resizer, &PopupResizer::restore);
}

namespace {
// Un champ de nombre de la barre ne suit la molette qu'une fois cliqué : la survoler ne change pas l'outil (PhotoCraft #19747)
class WheelAfterClick final : public QObject {
public:
    explicit WheelAfterClick(QWidget* bar) : QObject(bar), bar_(bar) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if ((e->type() != QEvent::Wheel && e->type() != QEvent::Enter) || !o->isWidgetType()) return false;
        // La liste des styles de police, elle, ne suit plus la molette une fois cliquée (PhotoCraft #19748)
        if (auto* list = qobject_cast<QComboBox*>(o); list && list->objectName() == QLatin1String("textStyle") && bar_->isAncestorOf(list)) {
            if (list->focusPolicy() == Qt::WheelFocus) list->setFocusPolicy(Qt::StrongFocus);
            if (e->type() == QEvent::Enter || !list->hasFocus()) return false;
            e->accept();
            return true;
        }
        // Un cran sur les styles de la Déformation remplacerait par un modèle une déformation faite à la main (PhotoCraft #15011)
        if (auto* list = qobject_cast<QComboBox*>(o); list && list->objectName() == QLatin1String("warpStyle") && bar_->isAncestorOf(list)) {
            if (e->type() == QEvent::Enter) return false;
            e->accept();
            return true;
        }
        auto* field = qobject_cast<QAbstractSpinBox*>(o);
        if (!field) field = qobject_cast<QAbstractSpinBox*>(o->parent());
        if (!field || !bar_->isAncestorOf(field)) return false;
        if (field->focusPolicy() == Qt::WheelFocus) field->setFocusPolicy(Qt::StrongFocus); // la molette ne donne pas le clavier
        if (e->type() == QEvent::Enter) return false;
        if (field->hasFocus()) return step(field, static_cast<QWheelEvent*>(e));
        e->ignore();
        return true;
    }

private:
    // Maj, avec ou sans Ctrl, avance de dix pas ; Alt ou Ctrl d'un pas entier, et ne change pas un champ au dixième. Les
    // morceaux de cran d'une souris à défilement fin s'additionnent jusqu'au cran entier, comme Qt le fait d'un pavé tactile ;
    // PhotoCraft les perd (#19749). Un geste du pavé qui sort du champ est à la
    // vue jusqu'à sa fin (PhotoCraft #5473) ; Qt l'enverrait encore au champ
    bool step(QAbstractSpinBox* field, QWheelEvent* e)
    {
        if (e->phase() == Qt::ScrollBegin) gone_ = false;
        if (e->phase() != Qt::NoScrollPhase) {
            gone_ = gone_ || !field->rect().contains(field->mapFromGlobal(e->globalPosition().toPoint()));
            if (gone_) {
                if (QWidget* under = QApplication::widgetAt(e->globalPosition().toPoint()); under && !under->isAncestorOf(field) && !bar_->isAncestorOf(under)) {
                    QWheelEvent moved(under->mapFromGlobal(e->globalPosition()), e->globalPosition(), e->pixelDelta(), e->angleDelta(), e->buttons(), e->modifiers(), e->phase(), e->inverted(), e->source());
                    QApplication::sendEvent(under, &moved);
                }
                if (e->phase() == Qt::ScrollEnd) gone_ = false;
                e->accept();
                return true;
            }
            return false;
        }
        const int turned = e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
        if (field != turning_ || (turned > 0) != (turned_ > 0)) turned_ = 0; // un autre champ, ou l'autre sens, repart de zéro
        turning_ = field;
        turned_ += turned;
        const int notches = turned_ / 120;
        turned_ -= notches * 120;
        const bool shift = e->modifiers() & Qt::ShiftModifier, other = e->modifiers() & (Qt::AltModifier | Qt::ControlModifier);
        const auto* real = qobject_cast<const QDoubleSpinBox*>(field);
        e->accept();
        if (notches && (shift || !other || !real || real->singleStep() >= 1)) field->stepBy(shift ? notches * 10 : notches);
        return true;
    }
    bool gone_ = false; // le geste en cours a quitté le champ
    QPointer<QAbstractSpinBox> turning_;
    int turned_ = 0; // le morceau de cran en attente, en huitièmes de degré
    QWidget* bar_;
};

bool modeGreyed(const img::PixelFormat& format, img::BlendMode mode)
{
    const auto greyed = img::greyedModes(format);
    return std::ranges::find(greyed, mode) != greyed.end();
}

// Échap remet la valeur que le champ avait en prenant le clavier, frappe et flèches comprises ; Entrée valide. Les deux
// rendent le clavier à l'image (PhotoCraft #16808). La barre de Transformation a ses propres touches.
class FieldKeys final : public QObject {
public:
    FieldKeys(OptionsBar* bar, std::function<bool(const QWidget*)> skip) : QObject(bar), bar_(bar), skip_(std::move(skip)) { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        const auto type = e->type();
        if (type != QEvent::FocusIn && type != QEvent::KeyPress && type != QEvent::ShortcutOverride) return false;
        auto* field = qobject_cast<QAbstractSpinBox*>(o);
        if (!field || !bar_->isAncestorOf(field) || skip_(field)) return false;
        auto* whole = qobject_cast<QSpinBox*>(field);
        auto* real = qobject_cast<QDoubleSpinBox*>(field);
        if (!whole && !real) return false;
        if (type == QEvent::FocusIn) {
            const auto reason = static_cast<QFocusEvent*>(e)->reason();
            if (field_ == field && (reason == Qt::PopupFocusReason || reason == Qt::ActiveWindowFocusReason)) return false;
            field_ = field;
            before_ = whole ? whole->value() : real->value();
            return false;
        }
        const auto* key = static_cast<QKeyEvent*>(e);
        if (type == QEvent::KeyPress) ++presses_; // une nouvelle frappe garde le champ
        if (type == QEvent::KeyPress && arrows(field, *key)) return true;
        if (key->modifiers() & ~Qt::KeypadModifier) return false;
        if (key->key() == Qt::Key_Escape && field_ == field) {
            e->accept();
            if (type == QEvent::ShortcutOverride) return true;
            if (whole) whole->setValue(static_cast<int>(before_));
            else real->setValue(before_);
            leave(field);
            return true;
        }
        if (type == QEvent::KeyPress && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter))
            QTimer::singleShot(0, field, [this, field, press = presses_] {
                QTimer::singleShot(0, field, [this, field, press] { // après l'alerte d'une saisie refusée, qui garde le champ
                    if (press == presses_ && !QApplication::activeModalWidget()) leave(field);
                });
            });
        return false;
    }

private:
    // Haut et Bas avancent d'un pas depuis la valeur telle quelle, de dix avec Maj ; avec Ctrl, comme Page préc. et Page suiv.,
    // rien ne change (PhotoCraft #16807, #16811)
    static bool arrows(QAbstractSpinBox* field, const QKeyEvent& key)
    {
        if (key.key() == Qt::Key_PageUp || key.key() == Qt::Key_PageDown) return true;
        if (key.key() != Qt::Key_Up && key.key() != Qt::Key_Down) return false;
        if (key.modifiers() & Qt::ControlModifier) return true;
        if (!(key.modifiers() & Qt::ShiftModifier) || field->isReadOnly()) return false;
        field->stepBy(key.key() == Qt::Key_Up ? 10 : -10);
        field->selectAll();
        return true;
    }
    void leave(QWidget* field)
    {
        if (const QWidget* now = QApplication::focusWidget(); now && now != field) return;
        emit bar_->canvasFocusRequested();
        if (field->hasFocus()) field->clearFocus();
    }
    OptionsBar* bar_;
    std::function<bool(const QWidget*)> skip_;
    QPointer<QAbstractSpinBox> field_;
    double before_ = 0;
    int presses_ = 0;
};

// La poignée : tirée assez loin, elle dit où est le pointeur et où la barre est prise, puis qu'elle est lâchée
class BarGrip : public QLabel {
public:
    explicit BarGrip(std::function<void(QPoint, QPoint, bool)> dragged) : dragged_(std::move(dragged))
    {
        setPixmap(icons::get(QStringLiteral("grip-vertical")).pixmap(16, 16));
        setCursor(Qt::SizeAllCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        from_ = e->globalPosition().toPoint();
        held_ = mapTo(parentWidget(), e->position().toPoint());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPoint at = e->globalPosition().toPoint();
        if (!from_ || (!moving_ && (at - *from_).manhattanLength() < QApplication::startDragDistance())) return;
        moving_ = true;
        dragged_(at, held_, false);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        from_.reset();
        if (std::exchange(moving_, false)) dragged_(e->globalPosition().toPoint(), held_, true);
    }

private:
    std::function<void(QPoint, QPoint, bool)> dragged_;
    std::optional<QPoint> from_;
    QPoint held_;
    bool moving_ = false;
};
} // namespace

OptionsBar::OptionsBar(ToolState* tools, QWidget* parent) : QToolBar(tr("Options"), parent), tools_(tools)
{
    new WheelAfterClick(this);
    new FieldKeys(this, [this](const QWidget* field) { return transform_ && transform_->isAncestorOf(field); });
    setObjectName(QStringLiteral("options"));
    setMovable(false);
    setFixedHeight(36);

    grip_ = new BarGrip([this](QPoint global, QPoint held, bool dropped) { emit gripDragged(global, held, dropped); });
    grip_->setObjectName(QStringLiteral("optionsGrip"));
    grip_->setAccessibleName(tr("Déplacer la barre"));
    grip_->setToolTip(tr("Déplacer la barre"));
    addWidget(grip_);
    home_ = iconButton("house", tr("Accueil"), true);
    home_->setObjectName(QStringLiteral("homeButton"));
    home_->setAccessibleName(home_->toolTip());
    addWidget(home_);
    addWidget(separator());
    connect(home_, &QToolButton::clicked, this, &OptionsBar::homeRequested);

    toolIcon_ = iconButton("brush", tr("Sélecteur d'outils prédéfinis"), true);
    toolIcon_->setObjectName(QStringLiteral("toolPresetPicker"));
    toolIcon_->setPopupMode(QToolButton::InstantPopup);
    {
        // Sélecteur d'outils prédéfinis : la liste du panneau Outils prédéfinis, « Outil actif seulement » coché
        auto* menu = new QMenu(toolIcon_);
        toolPresets_ = new ToolPresetList(tools_, true);
        toolPresets_->currentOnly()->setChecked(true);
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(toolPresets_);
        menu->addAction(action);
        connect(toolPresets_, &ToolPresetList::resized, action, [this, action] { action->setData(toolPresets_->size()); }); // le menu suit
        connect(menu, &QMenu::aboutToShow, toolPresets_, &ToolPresetList::refresh);
        connect(menu, &QMenu::aboutToShow, toolPresets_, [this] { QTimer::singleShot(0, toolPresets_, [this] { toolPresets_->list()->setFocus(); }); });
        connect(toolPresets_, &ToolPresetList::chosen, this, &OptionsBar::toolPresetChosen); // la liste reste ouverte (PhotoCraft #16796)
        connect(toolPresets_, &ToolPresetList::closeRequested, menu, &QMenu::close);
        connect(toolPresets_, &ToolPresetList::toolLetter, this, &OptionsBar::toolLetterTyped);
        connect(toolPresets_, &ToolPresetList::createRequested, this, [this, menu] {
            menu->close();
            emit toolPresetCreateRequested();
        });
        connect(toolPresets_, &ToolPresetList::menuUsed, menu, &QMenu::close);
        connect(toolPresets_, &ToolPresetList::managerRequested, this, &OptionsBar::toolPresetManagerRequested);
        connect(toolPresets_, &ToolPresetList::resetRequested, this, [this](bool all) { all ? askResetTools() : resetTools(false); });
        toolIcon_->setMenu(menu);
        // Clic droit : Réinitialiser l'outil, Réinitialiser tous les outils (PhotoCraft, tool_reset.rs)
        toolIcon_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(toolIcon_, &QToolButton::customContextMenuRequested, this, [this](QPoint p) {
            QMenu resetMenu(this);
            connect(resetMenu.addAction(tr("Réinitialiser l'outil")), &QAction::triggered, this, [this] { resetTools(false); });
            connect(resetMenu.addAction(tr("Réinitialiser tous les outils")), &QAction::triggered, this, [this] { askResetTools(); });
            resetMenu.exec(toolIcon_->mapToGlobal(p));
        });
    }
    addWidget(toolIcon_);
    addWidget(separator());

    stack_ = new QStackedWidget;
    connect(stack_, &QStackedWidget::currentChanged, this, [this] {
        if (QWidget* page = stack_->currentWidget()) widenFields(page);
    });
    stack_->addWidget(brushPage(brush_, &tools_->brush, Tool::Brush));
    stack_->addWidget(brushPage(eraser_, &tools_->eraser, Tool::Eraser));
    stack_->addWidget(brushPage(pencil_, &tools_->pencil, Tool::Pencil));
    stack_->addWidget(brushPage(history_, &tools_->historyBrush, Tool::HistoryBrush));
    stack_->addWidget(brushPage(artHistory_, &tools_->artHistoryBrush, Tool::ArtHistoryBrush));
    stack_->addWidget(brushPage(patternStamp_, &tools_->patternStamp, Tool::PatternStamp));
    const Tool retouchTools[8] = {Tool::Blur,   Tool::Sharpen, Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::ColorReplacement,
                                  Tool::BackgroundEraser};
    for (int i = 0; i < 8; ++i) {
        retouchPage(retouch_[i], retouchTools[i]);
        stack_->addWidget(retouch_[i].widget);
    }
    selectPage(marquee_, SelectKind::Marquee);
    selectPage(lasso_, SelectKind::Lasso);
    selectPage(magnetic_, SelectKind::Magnetic);
    selectPage(wand_, SelectKind::Wand);
    selectPage(object_, SelectKind::Object);
    selectPage(patch_, SelectKind::Patch);
    selectPage(contentMove_, SelectKind::ContentMove);
    stack_->addWidget(object_.widget);
    marquee_.widget = scrollableRow(marquee_.widget);
    stack_->addWidget(marquee_.widget);
    stack_->addWidget(lasso_.widget);
    stack_->addWidget(magnetic_.widget);
    stack_->addWidget(wand_.widget);
    stack_->addWidget(patch_.widget); // Pièce et Déplacement basé sur le contenu
    stack_->addWidget(contentMove_.widget);
    stack_->addWidget(move_ = movePage());
    stack_->addWidget(crop_ = cropPage());
    stack_->addWidget(perspective_ = perspectivePage());
    stack_->addWidget(pen_ = penPage(Tool::Pen));
    stack_->addWidget(freeformPen_ = penPage(Tool::FreeformPen));
    stack_->addWidget(curvaturePen_ = penPage(Tool::CurvaturePen));
    stack_->addWidget(pathSelect_ = scrollableRow(pathSelectPage()));
    for (Tool t : {Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape})
        stack_->addWidget(shapePage(t));
    for (Tool t : {Tool::Type, Tool::VerticalType, Tool::VerticalTypeMask, Tool::HorizontalTypeMask}) stack_->addWidget(typePage(t));
    stack_->addWidget(transform_ = transformPage());
    stack_->addWidget(compare_ = comparePage());
    stack_->addWidget(warp_ = warpPage());
    stack_->addWidget(puppet_ = puppetPage());
    stack_->addWidget(perspectiveWarpPage_ = perspectiveWarpPage());
    stack_->addWidget(bucket_ = bucketPage());
    stack_->addWidget(outline_.page = outlineFillPage());
    stack_->addWidget(magicEraser_ = magicEraserPage());
    stack_->addWidget(redEye_ = redEyePage());
    stack_->addWidget(heal_ = healingPage());
    stack_->addWidget(spot_ = spotHealingPage());
    stack_->addWidget(remove_ = removePage());
    stack_->addWidget(clone_ = cloneStampPage());
    stack_->addWidget(ruler_ = rulerPage());
    stack_->addWidget(gradient_ = gradientPage());
    stack_->addWidget(quick_ = quickSelectPage());
    stack_->addWidget(count_ = countPage());
    stack_->addWidget(selectionBrush_ = selectionBrushPage());
    stack_->addWidget(mixerPage_ = mixerPage());
    stack_->addWidget(adjBrushPage_ = adjustmentBrushPage());
    stack_->addWidget(framePage_ = framePage());
    stack_->addWidget(artboardPage_ = artboardPage());
    stack_->addWidget(note_ = notePage());
    stack_->addWidget(slice_ = slicePage());
    stack_->addWidget(sliceSelect_ = sliceSelectPage());
    stack_->addWidget(eyedropper_ = eyedropperPage());
    stack_->addWidget(hand_ = viewPage(false));
    stack_->addWidget(zoom_ = viewPage(true));
    stack_->addWidget(rotate_ = rotateViewPage());
    stack_->addWidget(sampler_ = colorSamplerPage());
    // Les pages qui n'ont pas encore leurs flèches : leur rangée passe dans la vue, la page elle-même reste la même
    for (int i = 0; i < stack_->count(); ++i) {
        QWidget* page = stack_->widget(i);
        if (!page->layout() || page->findChild<QScrollArea*>(QString(), Qt::FindDirectChildrenOnly)) continue;
        auto* content = new QWidget;
        content->setLayout(page->layout());
        scrollRow(page, content);
    }
    stack_->addWidget(empty_ = new QWidget);
    // Seule la page affichée compte dans la taille de la barre : sinon la plus large (baguette magique,
    // transformation) l'agrandit pour tous les outils, et la barre cache tout dans une fenêtre étroite
    const auto fit = [this](int current) {
        for (int i = 0; i < stack_->count(); ++i)
            stack_->widget(i)->setSizePolicy(i == current ? QSizePolicy::Preferred : QSizePolicy::Ignored, QSizePolicy::Preferred);
        stack_->updateGeometry();
        // Une page trop large pour la fenêtre est masquée par la barre ; masquée, elle ne demande plus de mise en page
        if (stack_->isHidden() && layout()) layout()->invalidate();
    };
    connect(stack_, &QStackedWidget::currentChanged, this, fit);
    fit(stack_->currentIndex());
    addWidget(stack_);
    // Au bout de la barre, pour tous les outils : Rechercher, puis l'espace de travail (PhotoCraft #16799, #16800)
    end_ = new QWidget(this);
    end_->setObjectName(QStringLiteral("optionsEnd"));
    auto* row = new QHBoxLayout(end_);
    row->setContentsMargins(4, 0, 6, 0);
    row->setSpacing(2);
    search_ = iconButton("search", tr("Rechercher des outils, de l'aide et plus"), true);
    search_->setObjectName(QStringLiteral("optionsSearch"));
    search_->setAccessibleName(tr("Rechercher"));
    search_->setCheckable(true);
    connect(search_, &QToolButton::clicked, this, &OptionsBar::searchRequested);
    workspaces_ = iconButton("app-window", tr("Choisir un espace de travail"), true);
    workspaces_->setObjectName(QStringLiteral("optionsWorkspace"));
    workspaces_->setAccessibleName(workspaces_->toolTip());
    workspaces_->setPopupMode(QToolButton::InstantPopup);
    workspaces_->setMenu(new QMenu(workspaces_));
    row->addWidget(search_);
    row->addWidget(workspaces_);
    refresh();
}

bool OptionsBar::event(QEvent* event)
{
    const bool done = QToolBar::event(event);
    if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) placeEnd();
    return done;
}

// Le bout de la barre ne prend que la place que la page de l'outil laisse : dans une fenêtre étroite, il se cache
void OptionsBar::placeEnd()
{
    if (!end_ || !stack_ || !stack_->currentWidget()) return;
    constexpr int kEdge = 16; // les marges de QToolBar et de la rangée : au plus juste, la page défilerait
    const int w = end_->sizeHint().width();
    const bool rtl = isRightToLeft();
    const int before = rtl ? width() - stack_->geometry().right() - 1 : stack_->x();
    // Une page qui défile demande ce que prend sa rangée entière
    const QWidget* page = stack_->currentWidget();
    const auto* view = page->findChild<QScrollArea*>(QString(), Qt::FindDirectChildrenOnly);
    const int wanted = (view && view->widget() ? view->widget() : page)->sizeHint().width();
    const bool fits = !stack_->isHidden() && before + wanted + kEdge + w <= width();
    const QMargins room = !fits ? QMargins() : rtl ? QMargins(w, 0, 0, 0) : QMargins(0, 0, w, 0);
    if (contentsMargins() != room) setContentsMargins(room);
    end_->setGeometry(rtl ? 0 : width() - w, 0, w, height());
    end_->setVisible(fits);
    if (fits) end_->raise();
}

QToolButton* OptionsBar::brushSettingsButton()
{
    QToolButton* b = iconButton("settings", tr("Afficher ou masquer le panneau Paramètres de forme"), true);
    b->setObjectName(QStringLiteral("brushSettingsToggle"));
    connect(b, &QToolButton::clicked, this, &OptionsBar::brushSettingsToggled);
    return b;
}

QToolButton* OptionsBar::cloneSourceButton()
{
    QToolButton* b = iconButton("copy", tr("Afficher ou masquer le panneau Source de duplication"), true);
    b->setObjectName(QStringLiteral("cloneSourceToggle"));
    b->setCheckable(true);
    connect(b, &QToolButton::clicked, this, &OptionsBar::cloneSourceToggled);
    return b;
}

QToolButton* OptionsBar::symmetryButton()
{
    QToolButton* b = iconButton("flip-horizontal-2", tr("Définir les options de symétrie de peinture"), true);
    b->setObjectName(QStringLiteral("symmetry"));
    b->setPopupMode(QToolButton::InstantPopup);
    b->setCheckable(true);
    auto* menu = new QMenu(b);
    // Dans l'ordre de Photoshop
    using img::SymmetryCurve;
    const auto curve = [](SymmetryCurve c) { return recorder::Op::SymmetryCurves + static_cast<int>(c); };
    const struct {
        QString text;
        int mode;
    } items[] = {{tr("Vertical"), static_cast<int>(img::SymmetryMode::Vertical)}, {tr("Horizontal"), static_cast<int>(img::SymmetryMode::Horizontal)},
                 {tr("Deux axes"), static_cast<int>(img::SymmetryMode::Dual)},      {tr("Diagonale"), static_cast<int>(img::SymmetryMode::Diagonal)},
                 {tr("Ondulation"), curve(SymmetryCurve::Wavy)},                                              {tr("Cercle"), curve(SymmetryCurve::Circle)},
                 {tr("Spirale"), curve(SymmetryCurve::Spiral)},                                                 {tr("Lignes parallèles"), curve(SymmetryCurve::Parallel)},
                 {tr("Radial…"), static_cast<int>(img::SymmetryMode::Radial)},      {tr("Mandala…"), static_cast<int>(img::SymmetryMode::Mandala)}};
    for (const auto& item : items) {
        QAction* a = menu->addAction(item.text);
        a->setCheckable(true);
        a->setData(item.mode);
        const int mode = item.mode;
        connect(a, &QAction::triggered, this, [this, mode] { emit symmetryRequested(mode); });
    }
    menu->addSeparator();
    QAction* transform = menu->addAction(tr("Transformer la symétrie"));
    transform->setObjectName(QStringLiteral("symmetryTransform"));
    connect(transform, &QAction::triggered, this, &OptionsBar::transformSymmetryRequested);
    QAction* off = menu->addAction(tr("Désactiver la symétrie"));
    connect(off, &QAction::triggered, this, [this] { emit symmetryRequested(-1); });
    // Comme PhotoCraft (#17378, #17379) : la dernière symétrie retirée, et le tracé choisi dans le panneau Tracés
    QAction* last = menu->addAction(tr("Dernière symétrie utilisée"));
    last->setObjectName(QStringLiteral("symmetryLast"));
    connect(last, &QAction::triggered, this, &OptionsBar::lastSymmetryRequested);
    QAction* path = menu->addAction(tr("Tracé sélectionné"));
    path->setObjectName(QStringLiteral("symmetryPath"));
    connect(path, &QAction::triggered, this, &OptionsBar::pathSymmetryRequested);
    QAction* hide = menu->addAction(tr("Masquer la symétrie")); // #17380 : l'axe seulement, les traits restent reflétés
    hide->setObjectName(QStringLiteral("symmetryHide"));
    connect(hide, &QAction::triggered, this, &OptionsBar::hideSymmetryRequested);
    connect(menu, &QMenu::aboutToShow, this, [this, last, path, hide] {
        hide->setText(symmetryHidden && symmetryHidden() ? tr("Afficher la symétrie") : tr("Masquer la symétrie"));
        hide->setEnabled(symmetryInForce && symmetryInForce());
        const auto [again, chosen] = symmetrySources ? symmetrySources() : std::pair{false, false};
        last->setEnabled(again);
        path->setEnabled(chosen);
    });
    b->setMenu(menu);
    styleSyncs_.push_back([this, b, menu, off, transform] {
        const std::optional<img::Symmetry> s = symmetryInForce ? symmetryInForce() : std::nullopt;
        b->setChecked(s.has_value());
        const int type = !s ? -1 : s->curve ? recorder::Op::SymmetryCurves + static_cast<int>(*s->curve) : static_cast<int>(s->mode);
        for (QAction* a : menu->actions())
            if (a->data().isValid()) a->setChecked(a->data().toInt() == type);
        off->setEnabled(s.has_value());
        transform->setEnabled(s.has_value());
    });
    return b;
}

QToolButton* OptionsBar::pressureOpacityButton(std::function<img::BrushSettings*()> settings)
{
    QToolButton* b = iconButton("pen", tr("Toujours utiliser la pression pour l'opacité"), true);
    b->setObjectName(QStringLiteral("pressureOpacity"));
    b->setCheckable(true);
    connect(b, &QToolButton::toggled, this, [this, settings](bool on) {
        if (syncing_) return;
        settings()->pressureOpacity = on;
        emit changed();
    });
    styleSyncs_.push_back([this, b, settings] {
        const bool was = syncing_;
        syncing_ = true;
        b->setChecked(settings()->pressureOpacity);
        syncing_ = was;
    });
    return b;
}

QToolButton* OptionsBar::airbrushButton(std::function<img::BrushSettings*()> settings)
{
    QToolButton* b = iconButton("spray-can", tr("Activer les effets d'accumulation façon aérographe"), true);
    b->setObjectName(QStringLiteral("airbrush"));
    b->setCheckable(true);
    connect(b, &QToolButton::toggled, this, [this, settings](bool on) {
        if (syncing_) return;
        settings()->buildUp = on;
        emit changed();
    });
    styleSyncs_.push_back([this, b, settings] {
        const bool was = syncing_;
        syncing_ = true;
        b->setChecked(settings()->buildUp);
        syncing_ = was;
    });
    return b;
}

// « Angle » de la forme : celui du panneau Paramètres de forme, en degrés entiers
QSpinBox* OptionsBar::angleField(QHBoxLayout* l, std::function<img::BrushSettings*()> settings)
{
    // S'applique pendant la frappe ; un nombre hors de la plage attend la validation, qui le ramène au bord (PhotoCraft #27173)
    auto* angle = newBrushNumber(true);
    angle->setObjectName(QStringLiteral("brushAngle"));
    angle->setRange(-180, 180);
    angle->setSuffix(QStringLiteral("°"));
    angle->setToolTip(tr("Définir l'angle de la forme"));
    angle->setFixedWidth(58);
    connect(angle, &QSpinBox::valueChanged, this, [this, settings](int value) {
        if (syncing_) return;
        settings()->angle = static_cast<float>(value);
        emit changed();
    });
    styleSyncs_.push_back([angle, settings] {
        const QSignalBlocker block(angle);
        angle->setValue(static_cast<int>(std::lround(settings()->angle)));
    });
    // Le signe d'angle, avant le champ, règle la valeur en glissant : un degré par pixel (PhotoCraft #18226, #21520)
    auto* sign = new QLabel;
    sign->setObjectName(QStringLiteral("brushAngleSign"));
    sign->setPixmap(icons::pixmap(QStringLiteral("angle"), 14, palette().color(QPalette::WindowText)));
    sign->setToolTip(angle->toolTip());
    sign->setBuddy(angle);
    l->addWidget(sign);
    l->addWidget(angle);
    return angle;
}

// La barre montre des entiers : la valeur gardée, plus fine, ne change que si le nombre montré change (PhotoCraft #16806)
static void keepSize(img::BrushSettings& b, int shown)
{
    if (std::lround(b.size) != shown) b.resizeWithDual(static_cast<float>(shown));
}

static void keepPercent(float& v, int shown)
{
    if (std::lround(v * 100) != shown) v = static_cast<float>(shown) / 100;
}

void OptionsBar::smoothingControls(QHBoxLayout* l, const QString& objectName, std::function<img::BrushSettings*()> settings)
{
    QSpinBox* amount = sliderField(10);
    amount->setMinimum(0); // 0 % : sans lissage
    amount->setObjectName(objectName);
    l->addWidget(amount);
    // Options de lissage, dans l'ordre de Photoshop
    QToolButton* options = iconButton("settings", tr("Options de lissage"), true);
    options->setObjectName(objectName + QStringLiteral("Options"));
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    const auto option = [&](const QString& text, bool img::SmoothingSettings::*field) {
        QAction* a = menu->addAction(text);
        a->setCheckable(true);
        connect(a, &QAction::toggled, this, [this, settings, field](bool on) {
            if (syncing_) return;
            settings()->smoothing.*field = on;
            emit changed();
        });
        return a;
    };
    QAction* pulled = option(tr("Mode corde tendue"), &img::SmoothingSettings::pulledString);
    QAction* catchUp = option(tr("Rattrapage du trait"), &img::SmoothingSettings::catchUp);
    QAction* onEnd = option(tr("Rattraper en fin de trait"), &img::SmoothingSettings::catchUpOnEnd);
    QAction* zoom = option(tr("Adapter au zoom"), &img::SmoothingSettings::adjustForZoom);
    options->setMenu(menu);
    l->addWidget(options);
    // La corde ne rattrape jamais le pointeur : ses deux rattrapages sont grisés et gardent leur coche (PhotoCraft #13163).
    // Sans lissage, aucune option ne sert.
    const auto enable = [=] {
        const bool on = amount->value() > 0;
        pulled->setEnabled(on);
        catchUp->setEnabled(on && !pulled->isChecked());
        onEnd->setEnabled(on && !pulled->isChecked());
        zoom->setEnabled(on);
    };
    connect(pulled, &QAction::toggled, menu, enable);
    connect(amount, &QSpinBox::valueChanged, this, [this, settings, enable](int v) {
        enable();
        if (syncing_) return;
        settings()->smoothing.amount = static_cast<float>(v) / 100.0f;
        emit changed();
    });
    enable();
    styleSyncs_.push_back([this, settings, amount, pulled, catchUp, onEnd, zoom] {
        const bool was = syncing_;
        syncing_ = true;
        const img::SmoothingSettings& s = settings()->smoothing;
        amount->setValue(static_cast<int>(std::lround(s.amount * 100)));
        amount->setEnabled(settings() != &tools_->brush || s.enabled); // Pinceau : décoché dans Paramètres de forme (PhotoCraft #27463)
        pulled->setChecked(s.pulledString);
        catchUp->setChecked(s.catchUp);
        onEnd->setChecked(s.catchUpOnEnd);
        zoom->setChecked(s.adjustForZoom);
        syncing_ = was;
    });
}

QWidget* OptionsBar::brushPage(BrushPage& page, img::BrushSettings* settings, Tool tool)
{
    const bool eraser = tool == Tool::Eraser, pencil = tool == Tool::Pencil, art = tool == Tool::ArtHistoryBrush;
    const bool history = tool == Tool::HistoryBrush || art;
    const bool stamp = tool == Tool::PatternStamp;
    page.settings = settings;
    auto* w = page.widget = new QWidget;
    QHBoxLayout* l = row(w);
    if (stamp) {
        w->setObjectName(QStringLiteral("patternStampOptions"));
        l->setSpacing(2); // laisser la place aux réglages du motif à 1 200 px
    }

    page.preset = presetButton(&page.size, &page.hardness);
    l->addWidget(page.preset);
    l->addWidget(brushSettingsButton());

    l->addWidget(new QLabel(tr("Mode :")));
    if (eraser) {
        page.eraserMode = new QComboBox;
        page.eraserMode->addItems({tr("Pinceau"), tr("Crayon"), tr("Carré")});
        l->addWidget(page.eraserMode);
    } else if (art) {
        // Les modes de couleur disponibles dépendent des couches de la cible.
        page.mode = new QComboBox;
        page.mode->setObjectName(QStringLiteral("artHistoryMode"));
        const std::pair<QString, img::BlendMode> modes[] = {{tr("Normal"), img::BlendMode::Normal},   {tr("Obscurcir"), img::BlendMode::Darken},
                                                            {tr("Éclaircir"), img::BlendMode::Lighten}, {tr("Teinte"), img::BlendMode::Hue},
                                                            {tr("Saturation"), img::BlendMode::Saturation}, {tr("Couleur"), img::BlendMode::Color},
                                                            {tr("Luminosité"), img::BlendMode::Luminosity}};
        for (const auto& [label, mode] : modes) page.mode->addItem(label, static_cast<int>(mode));
        if (auto* model = qobject_cast<QStandardItemModel*>(page.mode->model()))
            for (int i = 1; i < model->rowCount(); ++i) model->item(i)->setEnabled(false);
        l->addWidget(page.mode);
    } else {
        page.mode = new QComboBox;
        fillBlendModes(page.mode, true, !history); // la Forme d'historique a Derrière, pas Effacer (PhotoCraft)
        if (stamp) { // barre la plus chargée : menu plus étroit que le plus long des modes, dont la liste garde sa largeur
            page.mode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            page.mode->setMinimumContentsLength(7);
            page.mode->view()->setMinimumWidth(page.mode->view()->sizeHintForColumn(0) + 24);
        }
        l->addWidget(page.mode);
    }
    l->addWidget(new QLabel(tr("Opacité :")));
    const bool alerts = tool == Tool::Brush || pencil || eraser; // les autres n'ont pas l'alerte dans PhotoCraft
    l->addWidget(page.opacity = alerts ? sliderField(100) : percent(100));
    l->addWidget(pressureOpacityButton([&page] { return page.settings; }));
    // Le crayon n'a ni flux ni aérographe, comme dans Photoshop
    page.flow = alerts ? sliderField(100) : percent(100);
    if (art) {
        // Ni flux ni aérographe ; Style, Zone et Tolérance, dans l'ordre de Photoshop
        page.flow->setParent(w);
        page.flow->hide();
        l->addWidget(new QLabel(tr("Style :")));
        page.artStyle = new QComboBox;
        page.artStyle->setObjectName(QStringLiteral("artStyle"));
        const QString styles[] = {tr("Serré court"), tr("Serré moyen"), tr("Serré long"), tr("Lâche moyen"), tr("Lâche long"),
                                  tr("Touche"),    tr("Boucle serrée"), tr("Boucle serrée longue"), tr("Boucle lâche"), tr("Boucle lâche longue")};
        for (const QString& st : styles) page.artStyle->addItem(st);
        l->addWidget(page.artStyle);
        l->addWidget(new QLabel(tr("Aire :")));
        // Un nombre hors de la plage prend le plus proche et un texte qui n'en est pas un est défait, chacun avec son alerte
        // (PhotoCraft #12630, #32244)
        page.artArea = newBrushNumber(true);
        page.artArea->setObjectName(QStringLiteral("artArea"));
        page.artArea->setRange(0, 500);
        page.artArea->setSuffix(tr(" px"));
        page.artArea->setFixedWidth(68);
        l->addWidget(page.artArea);
        l->addWidget(new QLabel(tr("Tolérance :")));
        l->addWidget(page.artTolerance = newBrushNumber(true));
        page.artArea->setToolTip(tr("Diamètre de l'aire peinte"));
        page.artTolerance->setObjectName(QStringLiteral("artTolerance"));
        page.artTolerance->setRange(0, 100);
        page.artTolerance->setSuffix(QStringLiteral(" %"));
        page.artTolerance->setFixedWidth(64);
        page.artTolerance->setToolTip(tr("Tolérance de la peinture"));
        angleField(l, [settings] { return settings; });
    } else if (!pencil) {
        l->addWidget(new QLabel(tr("Flux :")));
        l->addWidget(page.flow);
        l->addWidget(airbrushButton([settings] { return settings; }));
        if (stamp || history) angleField(l, [settings] { return settings; });
    } else {
        page.flow->setParent(w); // garde le flux à 100 %, sans le montrer
        page.flow->hide();
    }
    if (!history && !stamp) { // PhotoCraft : ni lissage ni symétrie dans la barre du Tampon de motif
        l->addWidget(new QLabel(tr("Lissage :")));
        smoothingControls(l, QStringLiteral("smoothing"), [settings] { return settings; });
        if (settings == &tools_->brush) { // le Pinceau seul (PhotoCraft #28397)
            new EmptiedAlert(page.flow, false);
            new EmptiedAlert(w->findChild<QSpinBox*>(QStringLiteral("smoothing")), false);
        }
    }
    if (tool == Tool::Brush || pencil) angleField(l, [settings] { return settings; });
    if (eraser) { // l'angle, vide et grisé en Carré (PhotoCraft #25423)
        QSpinBox* angle = angleField(l, [settings] { return settings; });
        const auto block = [this, angle] {
            const bool on = tools_->eraserMode == EraserMode::Block;
            angle->setEnabled(!on);
            angle->findChild<QLineEdit*>()->setVisible(!on);
        };
        connect(page.eraserMode, &QComboBox::currentIndexChanged, angle, [angle, block] { QTimer::singleShot(0, angle, block); }); // apply() lit d'abord le mode ; angle : rien après la fenêtre
        styleSyncs_.push_back(block);
    }
    if (eraser) l->addWidget(page.eraseHistory = new QCheckBox(tr("Effacer de l'historique")));
    if (stamp) {
        // Tampon de motif : sélecteur de motif, « Aligné », « Impressionniste », Echelle et Angle du motif
        l->addWidget(patternButton(true));
        l->addWidget(page.aligned = new QCheckBox(tr("Aligné")));
        page.aligned->setToolTip(tr("Utiliser le même décalage pour chaque trait"));
        l->addWidget(page.impressionist = new QCheckBox(tr("Impressionniste")));
        page.impressionist->setObjectName(QStringLiteral("patternImpressionist"));
        page.impressionist->setToolTip(tr("Rendre le motif par touches de peinture, pour un effet impressionniste"));
        l->addWidget(new QLabel(tr("Échelle :")));
        l->addWidget(page.patternScale = new QSpinBox);
        page.patternScale->setObjectName(QStringLiteral("patternScale"));
        page.patternScale->setRange(1, 1000);
        page.patternScale->setSuffix(QStringLiteral(" %"));
        l->addWidget(new QLabel(tr("Angle :")));
        l->addWidget(page.patternAngle = new QSpinBox);
        page.patternAngle->setObjectName(QStringLiteral("patternAngle"));
        page.patternAngle->setRange(-180, 180);
        page.patternAngle->setSuffix(QStringLiteral("°"));
        page.patternAngle->setToolTip(tr("Angle du motif"));
        page.patternScale->setFixedWidth(70);
        page.patternAngle->setFixedWidth(58);
    }
    if (pencil) l->addWidget(page.autoErase = new QCheckBox(tr("Effacement automatique")));
    page.pressureSize = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    page.pressureSize->setCheckable(true);
    if (art) page.pressureSize->setObjectName(QStringLiteral("artPressureSize"));
    l->addWidget(page.pressureSize);
    if (tool == Tool::Brush || pencil || eraser) l->addWidget(symmetryButton());
    if (tool == Tool::Brush) { // PhotoCraft #11813
        page.mode->setToolTip(tr("Mode de peinture"));
        page.opacity->setToolTip(tr("Définir l'opacité du trait"));
        page.flow->setToolTip(tr("Définir le flux du trait"));
        w->findChild<QSpinBox*>(QStringLiteral("smoothing"))->setToolTip(tr("Définir le lissage du trait\nUne valeur plus élevée réduit le tremblement des traits"));
    }
    l->addStretch();

    const auto apply = [this, &page] {
        if (syncing_) return;
        keepSize(*page.settings, page.size->value());
        keepPercent(page.settings->hardness, page.hardness->value());
        keepPercent(page.settings->opacity, page.opacity->value());
        keepPercent(page.settings->flow, page.flow->value());
        page.settings->pressureSize = page.pressureSize->isChecked();
        // Normal montré à la place de Derrière ou Effacer, ou Effacer pendant la touche qui gomme, n'est pas un choix : le réglage reste
        if (page.mode && &page != &artHistory_ && !tools_->erasesByKey() &&
            !(&page == &pencil_ && pencilShowsNormal() && blendModeOf(page.mode) == img::BlendMode::Normal))
            page.settings->mode = blendModeOf(page.mode);
        if (page.eraserMode) {
            const auto mode = static_cast<EraserMode>(page.eraserMode->currentIndex());
            if (mode != std::exchange(tools_->eraserMode, mode)) ++tools_->lineBreaks;
            // Pavé : opacité et flux ne comptent pas (grisés, comme dans Photoshop)
            const bool block = tools_->eraserMode == EraserMode::Block;
            page.opacity->setEnabled(!block);
            page.flow->setEnabled(!block);
        }
        if (page.autoErase) tools_->setAutoErase(page.autoErase->isChecked());
        if (page.eraseHistory && page.showsHistory && page.eraseHistory->isChecked() != std::exchange(tools_->eraseToHistory, page.eraseHistory->isChecked()) &&
            tools_->eraserMode == EraserMode::Block)
            ++tools_->lineBreaks; // la prochaine marque part seule
        if (page.aligned) {
            tools_->patternAligned = page.aligned->isChecked();
            tools_->patternImpressionist = page.impressionist->isChecked();
            tools_->patternScale = page.patternScale->value();
            tools_->patternAngle = page.patternAngle->value();
        }
        if (page.artStyle) {
            tools_->artStyle = static_cast<img::ArtStyle>(page.artStyle->currentIndex());
            tools_->artArea = page.artArea->value();
            tools_->artTolerance = page.artTolerance->value();
        }
        page.preset->setText(QString::number(page.size->value()));
        emit changed();
    };
    connect(page.size, &QSlider::valueChanged, this, apply);
    connect(page.hardness, &QSlider::valueChanged, this, apply);
    connect(page.opacity, &QSpinBox::valueChanged, this, apply);
    connect(page.flow, &QSpinBox::valueChanged, this, apply);
    connect(page.pressureSize, &QToolButton::toggled, this, apply);
    if (page.mode) connect(page.mode, &QComboBox::currentIndexChanged, this, [this, &page, apply] {
        // Un mode momentanément indisponible est affiché en Normal. Ne pas l’écraser
        // lorsqu’on change seulement la taille, le style ou la pression de la forme.
        if (!syncing_ && &page == &artHistory_) page.settings->mode = blendModeOf(page.mode);
        apply();
    });
    if (page.eraserMode) connect(page.eraserMode, &QComboBox::currentIndexChanged, this, apply);
    if (page.autoErase) connect(page.autoErase, &QCheckBox::toggled, this, apply);
    if (page.eraseHistory) connect(page.eraseHistory, &QCheckBox::toggled, this, apply);
    if (page.aligned) {
        for (QCheckBox* c : {page.aligned, page.impressionist}) connect(c, &QCheckBox::toggled, this, apply);
        for (QSpinBox* s : {page.patternScale, page.patternAngle}) connect(s, &QSpinBox::valueChanged, this, apply);
    }
    if (page.artStyle) {
        connect(page.artStyle, &QComboBox::currentIndexChanged, this, apply);
        connect(page.artArea, &QSpinBox::valueChanged, this, apply);
        connect(page.artTolerance, &QSpinBox::valueChanged, this, apply);
    }
    page.widget = scrollableRow(w);
    return page.widget;
}

void OptionsBar::retouchPage(RetouchPage& page, Tool tool)
{
    page.tool = tool;
    auto* w = page.widget = new QWidget;
    QHBoxLayout* l = row(w);
    page.preset = presetButton(&page.size, &page.hardness);
    l->addWidget(page.preset);
    l->addWidget(brushSettingsButton());
    const auto angle = [&] {
        angleField(l, [this, tool] { return &tools_->retouchSettings(tool).brush; });
    };
    const bool focus = tool == Tool::Blur || tool == Tool::Sharpen || tool == Tool::Smudge;
    if (focus) {
        // Mode : ceux de Photoshop pour ces outils
        l->addWidget(new QLabel(tr("Mode :")));
        page.mode = new QComboBox;
        const std::pair<QString, img::BlendMode> modes[] = {{tr("Normal"), img::BlendMode::Normal},   {tr("Obscurcir"), img::BlendMode::Darken},
                                                            {tr("Éclaircir"), img::BlendMode::Lighten}, {tr("Teinte"), img::BlendMode::Hue},
                                                            {tr("Saturation"), img::BlendMode::Saturation}, {tr("Couleur"), img::BlendMode::Color},
                                                            {tr("Luminosité"), img::BlendMode::Luminosity}};
        for (const auto& [label, mode] : modes) page.mode->addItem(label, static_cast<int>(mode));
        l->addWidget(page.mode);
        l->addWidget(new QLabel(tr("Intensité :")));
        l->addWidget(page.strength = alertingField(50));
        page.strength->setObjectName(QStringLiteral("retouchStrength"));
        if (tool != Tool::Blur) angle(); // PhotoCraft : pas d'Angle pour la Goutte d'eau
        l->addWidget(page.allLayers = new QCheckBox(tr("Échantillonner tous les calques")));
        if (tool == Tool::Sharpen) l->addWidget(page.protect = new QCheckBox(tr("Protéger les détails")));
        if (tool == Tool::Smudge) l->addWidget(page.finger = new QCheckBox(tr("Peinture au doigt")));
    } else if (tool == Tool::ColorReplacement || tool == Tool::BackgroundEraser) {
        // Dans l'ordre de Photoshop : (Mode,) échantillonnage, Limites, Tolérance, Lissage ou « Protéger la couleur
        // de premier plan »
        const bool eraser = tool == Tool::BackgroundEraser;
        if (!eraser) l->addWidget(new QLabel(tr("Mode :")));
        if (!eraser) page.mode = new QComboBox;
        const std::pair<QString, img::BlendMode> modes[] = {{tr("Teinte"), img::BlendMode::Hue},
                                                            {tr("Saturation"), img::BlendMode::Saturation},
                                                            {tr("Couleur"), img::BlendMode::Color},
                                                            {tr("Luminosité"), img::BlendMode::Luminosity}};
        if (!eraser) {
            for (const auto& [label, mode] : modes) page.mode->addItem(label, static_cast<int>(mode));
            l->addWidget(page.mode);
        }
        const struct {
            const char* icon;
            QString tip;
        } samplings[3] = {{"pipette", tr("Échantillonnage : continu")},
                          {"circle-dot", tr("Échantillonnage : une fois")},
                          {"square", tr("Échantillonnage : nuance d'arrière-plan")}};
        for (int i = 0; i < 3; ++i) {
            page.sampling[i] = iconButton(samplings[i].icon, samplings[i].tip, true);
            page.sampling[i]->setCheckable(true);
            page.sampling[i]->setAutoExclusive(true);
            l->addWidget(page.sampling[i]);
        }
        l->addWidget(new QLabel(tr("Limites :")));
        page.limits = new QComboBox;
        page.limits->addItems({tr("Non contigu"), tr("Contigu"), tr("Détecter les contours")});
        l->addWidget(page.limits);
        l->addWidget(new QLabel(tr("Tolérance :")));
        l->addWidget(page.tolerance = alertingField(eraser ? 50 : 30));
        if (eraser) angle(); // avant « Protéger » pour la gomme, après « Lissage » pour le remplacement
        // Dans le sélecteur de formes : la tolérance peut suivre la pression du stylet (PhotoCraft, bg_eraser_popup)
        auto* control = new QWidget;
        QHBoxLayout* cl = row(control);
        cl->addWidget(new QLabel(tr("Tolérance :")));
        cl->addWidget(page.toleranceControl = new QComboBox);
        page.toleranceControl->setObjectName(QStringLiteral("toleranceControl"));
        page.toleranceControl->addItems({tr("Désactivé"), tr("Pression du stylet")});
        cl->addStretch();
        auto* action = new QWidgetAction(page.preset->menu());
        action->setDefaultWidget(control);
        page.preset->menu()->addAction(action);
        if (eraser) {
            l->addWidget(page.protectFg = new QCheckBox(tr("Protéger la couleur de premier plan")));
        } else {
            l->addWidget(page.antialias = new QCheckBox(tr("Lissage")));
            angle();
        }
    } else if (tool == Tool::Sponge) {
        l->addWidget(new QLabel(tr("Mode :")));
        page.spongeMode = new QComboBox;
        page.spongeMode->addItems({tr("Désaturer"), tr("Saturer")});
        l->addWidget(page.spongeMode);
        l->addWidget(new QLabel(tr("Flux :")));
        l->addWidget(page.flow = sliderField(50));
        angle();
        l->addWidget(page.vibrance = new QCheckBox(tr("Vibrance")));
    } else {
        l->addWidget(new QLabel(tr("Plage :")));
        page.range = new QComboBox;
        page.range->addItems({tr("Ombres"), tr("Tons moyens"), tr("Hautes lumières")});
        l->addWidget(page.range);
        l->addWidget(new QLabel(tr("Exposition :")));
        l->addWidget(page.exposure = sliderField(50));
        l->addWidget(airbrushButton([this, tool] { return &tools_->retouchSettings(tool).brush; }));
        angle();
        l->addWidget(page.protectTones = new QCheckBox(tr("Protéger les tons")));
    }
    page.pressureSize = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    page.pressureSize->setCheckable(true);
    l->addWidget(page.pressureSize);
    l->addStretch();

    const auto apply = [this, &page] {
        if (syncing_) return;
        RetouchToolSettings& r = tools_->retouchSettings(page.tool);
        keepSize(r.brush, page.size->value());
        keepPercent(r.brush.hardness, page.hardness->value());
        r.brush.pressureSize = page.pressureSize->isChecked();
        if (page.mode) r.retouch.mode = static_cast<img::BlendMode>(page.mode->currentData().toInt());
        if (page.protect) r.retouch.protectDetail = page.protect->isChecked();
        if (page.finger) r.retouch.fingerPainting = page.finger->isChecked();
        if (page.allLayers) r.allLayers = page.allLayers->isChecked();
        if (page.spongeMode) r.retouch.saturate = page.spongeMode->currentIndex() == 1;
        if (page.flow) keepPercent(r.brush.flow, page.flow->value());
        if (page.vibrance) r.retouch.vibrance = page.vibrance->isChecked();
        if (page.range) r.retouch.range = static_cast<img::ToneRange>(page.range->currentIndex());
        if (page.exposure) keepPercent(r.retouch.exposure, page.exposure->value());
        if (page.protectTones) r.retouch.protectTones = page.protectTones->isChecked();
        if (page.limits) r.retouch.limits = static_cast<img::ReplaceLimits>(page.limits->currentIndex());
        if (page.tolerance) keepPercent(r.retouch.tolerance, page.tolerance->value());
        if (page.toleranceControl) r.retouch.pressureTolerance = page.toleranceControl->currentIndex() == 1;
        if (page.antialias) r.retouch.antialias = page.antialias->isChecked();
        if (page.protectFg) r.retouch.protectForeground = page.protectFg->isChecked();
        for (int i = 0; i < 3; ++i)
            if (page.sampling[i] && page.sampling[i]->isChecked()) r.retouch.sampling = static_cast<img::ReplaceSampling>(i);
        page.preset->setText(QString::number(page.size->value()));
        emit changed();
    };
    connect(page.size, &QSlider::valueChanged, this, apply);
    connect(page.hardness, &QSlider::valueChanged, this, apply);
    connect(page.pressureSize, &QToolButton::toggled, this, apply);
    for (QToolButton* b : page.sampling)
        if (b) connect(b, &QToolButton::toggled, this, apply);
    for (QComboBox* c : {page.mode, page.spongeMode, page.range, page.limits, page.toleranceControl})
        if (c) connect(c, &QComboBox::currentIndexChanged, this, apply);
    if (page.strength)
        connect(page.strength, &QSpinBox::valueChanged, this, [this, tool = page.tool](int value) {
            if (syncing_) return;
            tools_->retouchSettings(tool).retouch.strength = static_cast<float>(value) / 100.f;
            emit changed();
        });
    for (QSpinBox* s : {page.flow, page.exposure, page.tolerance})
        if (s) connect(s, &QSpinBox::valueChanged, this, apply);
    for (QCheckBox* c : {page.protect, page.finger, page.allLayers, page.vibrance, page.protectTones, page.antialias, page.protectFg})
        if (c) connect(c, &QCheckBox::toggled, this, apply);
    page.widget = scrollableRow(w);
}

void OptionsBar::syncRetouch(RetouchPage& page)
{
    const RetouchToolSettings& r = tools_->retouchSettings(page.tool);
    page.size->setValue(static_cast<int>(std::lround(r.brush.size)));
    page.hardness->setValue(static_cast<int>(std::lround(r.brush.hardness * 100)));
    page.pressureSize->setChecked(r.brush.pressureSize);
    page.preset->setText(QString::number(page.size->value()));
    if (page.mode) page.mode->setCurrentIndex(std::max(0, page.mode->findData(static_cast<int>(r.retouch.mode))));
    if (page.strength) page.strength->setValue(static_cast<int>(std::lround(r.retouch.strength * 100)));
    if (page.protect) page.protect->setChecked(r.retouch.protectDetail);
    if (page.finger) page.finger->setChecked(r.retouch.fingerPainting);
    if (page.allLayers) page.allLayers->setChecked(r.allLayers);
    if (page.spongeMode) page.spongeMode->setCurrentIndex(r.retouch.saturate ? 1 : 0);
    if (page.flow) page.flow->setValue(static_cast<int>(std::lround(r.brush.flow * 100)));
    if (page.vibrance) page.vibrance->setChecked(r.retouch.vibrance);
    if (page.range) page.range->setCurrentIndex(static_cast<int>(r.retouch.range));
    if (page.exposure) page.exposure->setValue(static_cast<int>(std::lround(r.retouch.exposure * 100)));
    if (page.protectTones) page.protectTones->setChecked(r.retouch.protectTones);
    if (page.limits) page.limits->setCurrentIndex(static_cast<int>(r.retouch.limits));
    if (page.tolerance) page.tolerance->setValue(static_cast<int>(std::lround(r.retouch.tolerance * 100)));
    if (page.toleranceControl) page.toleranceControl->setCurrentIndex(r.retouch.pressureTolerance ? 1 : 0);
    if (page.antialias) page.antialias->setChecked(r.retouch.antialias);
    if (page.protectFg) page.protectFg->setChecked(r.retouch.protectForeground);
    if (page.sampling[0]) page.sampling[static_cast<int>(r.retouch.sampling)]->setChecked(true);
}

void OptionsBar::popupShapePicker(QPoint globalPos)
{
    if (auto* b = findChild<QToolButton*>(QStringLiteral("customShapeButton"))) b->menu()->popup(globalPos);
}

void OptionsBar::selectPage(SelectPage& page, SelectKind kind)
{
    page.widget = new QWidget;
    QHBoxLayout* l = row(page.widget);
    const struct {
        const char* icon;
        QString tip;
    } ops[4] = {{"square", tr("Nouvelle sélection")},
                {"square-plus", tr("Ajouter à la sélection")},
                {"square-minus", tr("Soustraire de la sélection")},
                {"squares-intersect", tr("Sélectionner l'intersection")}};
    for (int i = 0; i < 4; ++i) {
        QToolButton* b = page.ops[i] = iconButton(ops[i].icon, ops[i].tip, true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            tools_->selectionOp = static_cast<img::Mask::Op>(i);
            emit changed();
        });
    }
    l->addWidget(separator());
    if (kind == SelectKind::ContentMove) {
        // Déplacement basé sur le contenu, dans l'ordre de Photoshop
        l->addWidget(new QLabel(tr("Mode :")));
        l->addWidget(contentMoveMode_ = new QComboBox);
        contentMoveMode_->addItems({tr("Déplacement"), tr("Extension")});
        l->addWidget(new QLabel(tr("Structure :")));
        l->addWidget(moveStructure_ = levelBox("moveStructure", 1, 7, tr("Régler la fidélité à la structure de la source")));
        l->addWidget(new QLabel(tr("Couleur :")));
        l->addWidget(moveColor_ = levelBox("moveColor", 0, 10, tr("Régler à quel point la couleur de la source peut être modifiée")));
        l->addWidget(moveAll_ = new QCheckBox(tr("Échantillonner tous les calques")));
        l->addWidget(moveOnDrop_ = new QCheckBox(tr("Transformer en cas de dépôt")));
        moveOnDrop_->setObjectName(QStringLiteral("contentMoveTransformOnDrop"));
        moveOnDrop_->setToolTip(tr("Permet de faire pivoter et de mettre à l'échelle la sélection"));
        l->addStretch();
        // Les réglages défilent, mais ⊘ et ✓ restent au bout de la barre, même dans une fenêtre étroite.
        page.widget = scrollableRow(page.widget);
        moveBoxCancel_ = iconButton("ban", tr("Annuler la transformation"), false);
        moveBoxApply_ = iconButton("check", tr("Valider la transformation"), false);
        moveBoxCancel_->setObjectName(QStringLiteral("contentMoveCancel"));
        moveBoxApply_->setObjectName(QStringLiteral("contentMoveApply"));
        moveBoxCancel_->hide();
        moveBoxApply_->hide();
        page.widget->layout()->addWidget(moveBoxCancel_);
        page.widget->layout()->addWidget(moveBoxApply_);
        connect(moveBoxCancel_, &QToolButton::clicked, this, [this] { emit contentMoveAnswered(false); });
        connect(moveBoxApply_, &QToolButton::clicked, this, [this] { emit contentMoveAnswered(true); });
        const auto apply = [this] {
            if (syncing_) return;
            PatchSettings& p = tools_->patch;
            p.extend = contentMoveMode_->currentIndex() == 1;
            p.structure = moveStructure_->value();
            p.color = moveColor_->value();
            p.moveAllLayers = moveAll_->isChecked();
            p.transformOnDrop = moveOnDrop_->isChecked();
            emit changed();
        };
        connect(contentMoveMode_, &QComboBox::currentIndexChanged, this, apply);
        connect(moveStructure_, &QSpinBox::valueChanged, this, apply);
        connect(moveColor_, &QSpinBox::valueChanged, this, apply);
        connect(moveAll_, &QCheckBox::toggled, this, apply);
        connect(moveOnDrop_, &QCheckBox::toggled, this, apply);
        return;
    }
    if (kind == SelectKind::Patch) {
        // Outil Pièce, dans l'ordre de Photoshop : la sorte de pièce, puis ses réglages
        l->addWidget(new QLabel(tr("Pièce :")));
        l->addWidget(patchKind_ = new QComboBox);
        patchKind_->addItems({tr("Normal"), tr("Selon le contenu")});
        patchKind_->setToolTip(tr("Choisir un mode de pièce"));
        l->addWidget(patchNormal_ = new QWidget);
        QHBoxLayout* n = row(patchNormal_);
        n->setContentsMargins(0, 0, 0, 0);
        n->addWidget(patchSource_ = new QRadioButton(tr("Source")));
        n->addWidget(patchDestination_ = new QRadioButton(tr("Destination")));
        patchSource_->setToolTip(tr("Réparer la source avec la destination"));
        patchDestination_->setToolTip(tr("Réparer la destination avec la source"));
        n->addWidget(patchTransparent_ = new QCheckBox(tr("Transparent")));
        patchTransparent_->setObjectName(QStringLiteral("patchTransparent"));
        // « Utiliser le motif » répare la sélection avec le motif du sélecteur voisin, comme dans Photoshop
        auto* pattern = new QPushButton(tr("Utiliser le motif"));
        pattern->setObjectName(QStringLiteral("usePattern"));
        pattern->setToolTip(tr("Remplir la zone sélectionnée avec le motif et la réparer"));
        n->addWidget(pattern);
        QToolButton* swatch = patternButton();
        n->addWidget(swatch);
        patchNeedsSelection_ = {pattern, swatch};
        setHasSelection(false);
        connect(pattern, &QPushButton::clicked, this, &OptionsBar::usePatternRequested);
        n->addWidget(new QLabel(tr("Diffusion :")));
        n->addWidget(patchDiffusion_ = levelBox("patchDiffusion", 1, 7, tr("Régler le degré de diffusion")));
        l->addWidget(patchContent_ = new QWidget);
        QHBoxLayout* c = row(patchContent_);
        c->setContentsMargins(0, 0, 0, 0);
        c->addWidget(new QLabel(tr("Structure :")));
        c->addWidget(patchStructure_ = levelBox("patchStructure", 1, 7, tr("Régler à quel point la pièce garde les bords et la texture")));
        c->addWidget(new QLabel(tr("Couleur :")));
        c->addWidget(patchColor_ = levelBox("patchColor", 0, 10, tr("Régler à quel point la couleur de la pièce s'adapte à son entourage")));
        c->addWidget(patchAll_ = new QCheckBox(tr("Échantillonner tous les calques")));
        l->addStretch();
        const auto apply = [this] {
            if (syncing_) return;
            PatchSettings& p = tools_->patch;
            p.contentAware = patchKind_->currentIndex() == 1;
            p.destination = patchDestination_->isChecked();
            p.transparent = patchTransparent_->isChecked();
            p.diffusion = patchDiffusion_->value();
            p.patchStructure = patchStructure_->value();
            p.patchColor = patchColor_->value();
            p.patchAllLayers = patchAll_->isChecked();
            patchNormal_->setVisible(!p.contentAware);
            patchContent_->setVisible(p.contentAware);
            emit changed();
        };
        connect(patchKind_, &QComboBox::currentIndexChanged, this, apply);
        connect(patchDestination_, &QRadioButton::toggled, this, apply);
        for (QCheckBox* b : {patchTransparent_, patchAll_}) connect(b, &QCheckBox::toggled, this, apply);
        for (QSpinBox* b : {patchDiffusion_, patchStructure_, patchColor_}) connect(b, &QSpinBox::valueChanged, this, apply);
        return;
    }
    if (kind == SelectKind::Object) {
        // Sélection d'objet, dans l'ordre de Photoshop
        auto* refresh = iconButton("refresh-cw", tr("Actualiser l'outil de recherche d'objets"), true);
        refresh->setObjectName(QStringLiteral("objectRefresh"));
        connect(refresh, &QToolButton::clicked, this, &OptionsBar::objectRefreshRequested);
        l->addWidget(refresh);
        objectShowAll_ = iconButton("square", tr("Afficher tous les objets"), true);
        objectShowAll_->setObjectName(QStringLiteral("objectShowAll"));
        objectShowAll_->setCheckable(true);
        l->addWidget(objectShowAll_);
        auto* gear = iconButton("settings", tr("Définir des options supplémentaires"), true);
        gear->setObjectName(QStringLiteral("objectOptions"));
        gear->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(gear);
        auto* box = new QWidget;
        auto* form = new QFormLayout(box);
        form->setContentsMargins(10, 6, 10, 6);
        form->addRow(objectFinder_ = new QCheckBox(tr("Outil de recherche d'objets")));
        objectFinder_->setObjectName(QStringLiteral("objectFinder"));
        form->addRow(objectSubtract_ = new QCheckBox(tr("Soustraction d'objet")));
        objectSubtract_->setObjectName(QStringLiteral("objectSubtract"));
        const auto radios = [form, box](const QString& name, const QStringList& labels) {
            auto* group = new QButtonGroup(box);
            for (int i = 0; i < labels.size(); ++i) {
                auto* button = new QRadioButton(labels[i]);
                button->setObjectName(name + QString::number(i));
                group->addButton(button, i);
                form->addRow(button);
            }
            return group;
        };
        form->addRow(new QLabel(tr("Mode de l'outil de recherche d'objets"))); // PhotoCraft #27214
        objectRefreshMode_ = radios(QStringLiteral("objectRefreshMode"), {tr("Actualisation automatique"), tr("Actualisation manuelle")});
        auto* divider = new QFrame;
        divider->setFrameShape(QFrame::HLine);
        form->addRow(divider);
        form->addRow(new QLabel(tr("Options d'incrustation")));
        objectOverlayColor_ = overlayColors(ObjectSelectSettings::colors);
        objectOverlayColor_->setObjectName(QStringLiteral("objectOverlayColor"));
        form->addRow(tr("Couleur :"), objectOverlayColor_);
        const auto field = [form](const QString& name, const QString& label, int limit, const QString& suffix) {
            QSpinBox* spin = alertingField(0, 0, limit, suffix); // (PhotoCraft #12860)
            spin->setObjectName(name);
            form->addRow(label, spin);
            return spin;
        };
        objectOverlayOutline_ = field(QStringLiteral("objectOverlayOutline"), tr("Contour :"), 50, tr(" px"));
        objectOverlayOpacity_ = field(QStringLiteral("objectOverlayOpacity"), tr("Opacité :"), 100, tr(" %"));
        objectOverlayShow_ = radios(QStringLiteral("objectOverlayShow"), {tr("Afficher automatiquement l'incrustation"),
                                                                          tr("Toujours afficher l'incrustation"), tr("Ne jamais afficher l'incrustation")});
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(box);
        menu->addAction(action);
        gear->setMenu(menu);
        l->addWidget(gear);
        l->addWidget(separator());
        l->addWidget(new QLabel(tr("Mode :")));
        objectMode_ = new QComboBox;
        objectMode_->setObjectName(QStringLiteral("objectMode"));
        objectMode_->addItems({tr("Rectangle"), tr("Lasso")});
        l->addWidget(objectMode_);
        l->addWidget(objectAllLayers_ = new QCheckBox(tr("Échantillonner tous les calques")));
        l->addWidget(objectHardEdge_ = new QCheckBox(tr("Contour net")));
        objectHardEdge_->setObjectName(QStringLiteral("objectHardEdge"));
        objectAllLayers_->setObjectName(QStringLiteral("objectAllLayers"));
        l->addWidget(separator());
        auto* subject = new QPushButton(tr("Sélectionner le sujet"));
        subject->setObjectName(QStringLiteral("selectSubject"));
        connect(subject, &QPushButton::clicked, this, &OptionsBar::subjectRequested);
        l->addWidget(subject);
        auto* refine = new QPushButton(tr("Sélectionner et masquer…"));
        refine->setObjectName(QStringLiteral("selectAndMask"));
        connect(refine, &QPushButton::clicked, this, &OptionsBar::selectAndMaskRequested);
        l->addWidget(refine);
        l->addStretch();
        const auto apply = [this] {
            if (syncing_) return;
            ObjectSelectSettings& o = tools_->object;
            o.finder = objectFinder_->isChecked();
            o.showAll = objectShowAll_->isChecked();
            o.manualRefresh = objectRefreshMode_->checkedId() == 1;
            o.overlayColor = objectOverlayColor_->currentIndex();
            o.overlayOpacity = objectOverlayOpacity_->value();
            o.overlayOutline = objectOverlayOutline_->value();
            o.overlayShow = objectOverlayShow_->checkedId();
            o.lasso = objectMode_->currentIndex() == 1;
            o.allLayers = objectAllLayers_->isChecked();
            o.subtract = objectSubtract_->isChecked();
            o.hardEdge = objectHardEdge_->isChecked();
            emit changed();
        };
        connect(objectShowAll_, &QToolButton::toggled, this, apply);
        for (auto* b : {objectRefreshMode_, objectOverlayShow_}) connect(b, &QButtonGroup::idClicked, this, apply);
        for (auto* s : {objectOverlayOpacity_, objectOverlayOutline_}) connect(s, &QSpinBox::valueChanged, this, apply);
        connect(objectOverlayColor_, &QComboBox::currentIndexChanged, this, apply);
        connect(objectMode_, &QComboBox::currentIndexChanged, this, apply);
        for (QCheckBox* c : {objectFinder_, objectAllLayers_, objectSubtract_, objectHardEdge_}) connect(c, &QCheckBox::toggled, this, apply);
        return;
    }
    if (kind == SelectKind::Wand) {
        // Baguette magique, dans l'ordre de Photoshop
        l->addWidget(new QLabel(tr("Taille de l'échantillon :")));
        wandSample_ = sampleSizeCombo(true);
        wandSample_->setObjectName(QStringLiteral("wandSampleSize"));
        l->addWidget(wandSample_);
        l->addWidget(separator());
        l->addWidget(new QLabel(tr("Tolérance :")));
        wandTolerance_ = new ClampingSpin<QSpinBox>;
        wandTolerance_->setObjectName(QStringLiteral("wandTolerance"));
        wandTolerance_->setRange(0, 255);
        wandTolerance_->setFixedWidth(56);
        l->addWidget(wandTolerance_);
        l->addWidget(page.antialias = new QCheckBox(tr("Lissage")));
        l->addWidget(wandContiguous_ = new QCheckBox(tr("Pixels contigus")));
        l->addWidget(wandAllLayers_ = new QCheckBox(tr("Échantillonner tous les calques")));
        l->addWidget(separator());
        auto* subject = new QPushButton(tr("Sélectionner le sujet"));
        subject->setObjectName(QStringLiteral("selectSubject"));
        connect(subject, &QPushButton::clicked, this, &OptionsBar::subjectRequested);
        l->addWidget(subject);
        auto* refine = new QPushButton(tr("Sélectionner et masquer…"));
        refine->setObjectName(QStringLiteral("selectAndMask"));
        connect(refine, &QPushButton::clicked, this, &OptionsBar::selectAndMaskRequested);
        l->addWidget(refine);
        l->addStretch();
        const auto apply = [this] {
            if (syncing_) return;
            WandSettings& w = tools_->wand;
            w.sampleSize = wandSample_->currentData().toInt();
            w.tolerance = wandTolerance_->value();
            w.antialias = wand_.antialias->isChecked();
            w.contiguous = wandContiguous_->isChecked();
            w.allLayers = wandAllLayers_->isChecked();
            emit changed();
        };
        connect(wandSample_, &QComboBox::currentIndexChanged, this, apply);
        connect(wandTolerance_, &QSpinBox::valueChanged, this, apply);
        for (QCheckBox* c : {page.antialias, wandContiguous_, wandAllLayers_}) connect(c, &QCheckBox::toggled, this, apply);
        return;
    }
    l->addWidget(new QLabel(tr("Adoucissement :")));
    auto* clamping = new ClampingSpin<QDoubleSpinBox>;
    clamping->emptyClears = true;
    QDoubleSpinBox* feather = page.feather = clamping;
    feather->setRange(0, 1000);
    feather->setDecimals(1);
    feather->setSingleStep(0.1);
    // Glisser sur le libellé des rectangles et ellipses : un pixel par point ; celui des lassos suit les flèches (PhotoCraft #27212)
    if (kind == SelectKind::Marquee) feather->setProperty("scrubStep", 1.0);
    feather->setSuffix(tr(" px"));
    feather->setFixedWidth(72);
    l->addWidget(feather);
    feather->setObjectName(QStringLiteral("selectionFeather"));
    feather->installEventFilter(this);
    connect(feather, &QDoubleSpinBox::editingFinished, this, [this, feather] { featherBefore_ = feather->value(); });
    connect(feather, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (syncing_) return;
        tools_->selectionSettings().feather = v;
        emit changed();
    });
    page.antialias = new QCheckBox(tr("Lissage"));
    l->addWidget(page.antialias);
    connect(page.antialias, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->selectionSettings().antialias = on;
        emit changed();
    });
    if (kind == SelectKind::Magnetic) {
        // Largeur, Contraste, Fréquence et pression de la tablette, dans l'ordre de Photoshop
        const auto field = [&](const QString& label, int lo, int hi, const QString& suffix, const char* name) {
            l->addWidget(new QLabel(label));
            QSpinBox* spin = new ClampingSpin<QSpinBox>;
            spin->setObjectName(QLatin1String(name));
            spin->setRange(lo, hi);
            spin->setSuffix(suffix);
            spin->setFixedWidth(64);
            l->addWidget(spin);
            return spin;
        };
        magneticWidth_ = field(tr("Largeur :"), 1, 256, tr(" px"), "magneticWidth");
        magneticContrast_ = field(tr("Contraste :"), 1, 100, QStringLiteral(" %"), "magneticContrast");
        magneticFrequency_ = field(tr("Fréquence :"), 0, 100, QString(), "magneticFrequency");
        magneticPressure_ = iconButton("pen-tool", tr("Utiliser la pression de la tablette pour modifier la largeur de la forme"), true);
        magneticPressure_->setCheckable(true);
        magneticPressure_->setObjectName(QStringLiteral("magneticPressureWidth"));
        l->addWidget(magneticPressure_);
        const auto apply = [this] {
            if (syncing_) return;
            tools_->magnetic = {magneticWidth_->value(), magneticContrast_->value(), magneticFrequency_->value(), magneticPressure_->isChecked()};
            emit changed();
        };
        for (QSpinBox* spin : {magneticWidth_, magneticContrast_, magneticFrequency_}) connect(spin, &QSpinBox::valueChanged, this, apply);
        connect(magneticPressure_, &QToolButton::toggled, this, apply);
    }
    if (kind == SelectKind::Marquee) {
        l->addWidget(separator());
        // Rangée et colonne d'un pixel : style grisé, comme dans Photoshop
        styleControls(l, "marquee", [this]() -> RectStyle* {
            return tools_->tool == Tool::RectMarquee || tools_->tool == Tool::EllipseMarquee ? &tools_->selectionSettings().style : nullptr;
        });
    }
    l->addWidget(separator());
    auto* refine = new QPushButton(tr("Sélectionner et masquer…"));
    refine->setObjectName(QStringLiteral("selectAndMask"));
    connect(refine, &QPushButton::clicked, this, &OptionsBar::selectAndMaskRequested);
    l->addWidget(refine);
    l->addStretch();
}

namespace {
// Les bornes de la Résolution, 1 à 29 999,999 px/in, arrondies vers l'intérieur dans l'unité du champ
std::pair<double, double> perspectiveResolutions(bool perCentimeter)
{
    const double per = perCentimeter ? 2.54 : 1;
    return {std::ceil(1 / per * 1000) / 1000, std::floor(ToolState::kPerspectivePpi / per * 1000 + 1e-6) / 1000};
}
QString cropFieldWarning(bool valid, double low, double high, const QString& suffix = {});
} // namespace

void OptionsBar::syncPerspective()
{
    const CropSettings& c = tools_->perspective;
    perspectiveW_->setText(CropSettings::lengthText(c.width));
    perspectiveH_->setText(CropSettings::lengthText(c.height));
    perspectiveResolution_->setText(c.resolution > 0 ? QString::number(c.resolution, 'g', 9) : QString());
    perspectiveUnit_->setCurrentIndex(c.perCentimeter ? 1 : 0);
}

// L et H de 1 à 300 000 pixels, la Résolution de 1 à 29 999,999 px/in : dehors, la valeur la plus proche ; une saisie illisible rend
// celle d'avant ; vide, le champ le reste (PhotoCraft #11977)
void OptionsBar::perspectiveTyped(QLineEdit* f)
{
    if (syncing_ || !f->isModified()) return;
    f->setModified(false);
    CropSettings& c = tools_->perspective;
    const QString text = f->text().trimmed();
    QString warning;
    if (f == perspectiveResolution_) {
        const auto [low, high] = perspectiveResolutions(c.perCentimeter);
        bool ok = false;
        const double v = QString(text).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        const bool valid = ok && std::isfinite(v);
        if (text.isEmpty()) c.resolution = 0;
        else if (valid) c.resolution = std::clamp(std::round(v * 1000) / 1000, low, high);
        if (!text.isEmpty() && (!valid || v < low || v > high)) warning = cropFieldWarning(valid, low, high);
    } else {
        CropLength& target = f == perspectiveW_ ? c.width : c.height;
        const double ppi = c.fieldPpi() > 0 ? c.fieldPpi() : cropDocument ? cropDocument().second : 72;
        CropLength typed = CropSettings::parseLength(text, target.unit);
        const bool valid = !std::isnan(typed.value);
        if (text.isEmpty()) target = {};
        else {
            const auto [low, high] = (valid ? typed : target).limits(ppi);
            if (!valid || typed.value < low || typed.value > high) warning = cropFieldWarning(valid, low, high, CropSettings::unitSuffix(valid ? typed.unit : target.unit));
            if (valid) target = {std::clamp(typed.value, low, high), typed.unit};
        }
    }
    syncPerspective();
    emit changed();
    if (warning.isEmpty()) return;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), warning, QMessageBox::Ok, this);
    box.setObjectName(QStringLiteral("perspectiveFieldWarning"));
    box.exec();
}

// Correction de perspective par recadrage, dans l'ordre de Photoshop : L, permuter, H, Résolution et son unité,
// Image de premier plan, Effacer, Afficher la grille ; à droite, annuler et valider
QWidget* OptionsBar::perspectivePage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    const auto field = [&](const QString& label, const char* name, int width) {
        l->addWidget(new QLabel(label));
        auto* f = new QLineEdit;
        f->setObjectName(QLatin1String(name));
        f->setFixedWidth(width);
        l->addWidget(f);
        connect(f, &QLineEdit::editingFinished, this, [this, f] { perspectiveTyped(f); });
        return f;
    };
    perspectiveW_ = field(tr("L :"), "perspectiveWidth", 84);
    QToolButton* swap = iconButton("arrow-left-right", tr("Permuter la hauteur et la largeur"), true);
    l->addWidget(swap);
    perspectiveH_ = field(tr("H :"), "perspectiveHeight", 84);
    perspectiveResolution_ = field(tr("Résolution :"), "perspectiveResolution", 72);
    perspectiveUnit_ = new QComboBox;
    perspectiveUnit_->setObjectName(QStringLiteral("perspectiveUnit"));
    perspectiveUnit_->addItems({tr("Pixels/pouce"), tr("Pixels/cm")});
    l->addWidget(perspectiveUnit_);
    auto* front = new QPushButton(tr("Image de premier plan"));
    front->setObjectName(QStringLiteral("perspectiveFront"));
    auto* clear = new QPushButton(tr("Effacer"));
    clear->setObjectName(QStringLiteral("perspectiveClear"));
    l->addWidget(front);
    l->addWidget(clear);
    l->addWidget(perspectiveGrid_ = new QCheckBox(tr("Afficher la grille")));
    l->addStretch();
    QToolButton* cancel = iconButton("ban", tr("Annuler l'opération de recadrage en cours"), true);
    QToolButton* commit = iconButton("check", tr("Valider l'opération de recadrage en cours"), true);
    cancel->setObjectName(QStringLiteral("perspectiveCropCancel"));
    commit->setObjectName(QStringLiteral("perspectiveCropCommit"));
    perspectiveEnds_ = {cancel, commit};
    setPerspectivePending(false);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::cropCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::cropCommitRequested);
    l->addWidget(cancel);
    l->addWidget(commit);
    connect(perspectiveGrid_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->perspectiveGrid = on;
        emit changed();
    });
    const auto then = [this] {
        syncPerspective();
        emit changed();
    };
    connect(perspectiveUnit_, &QComboBox::activated, this, [this, then](int i) {
        tools_->perspective.setPerCentimeter(i == 1, ToolState::kPerspectivePpi, 3);
        then();
    });
    connect(swap, &QToolButton::clicked, this, [this, then] {
        tools_->perspective.swapFields();
        then();
    });
    connect(clear, &QPushButton::clicked, this, [this, then] {
        tools_->perspective.clear();
        then();
    });
    // Image de premier plan : la taille et la résolution du document actif, dans les bornes des champs
    connect(front, &QPushButton::clicked, this, [this, then] {
        const auto [size, dpi] = cropDocument ? cropDocument() : std::pair{QSize(), 72.0};
        if (size.isEmpty()) return;
        CropSettings& c = tools_->perspective;
        c.frontImage(size, dpi);
        const auto [low, high] = perspectiveResolutions(c.perCentimeter);
        c.resolution = std::clamp(std::round(dpi / (c.perCentimeter ? 2.54 : 1) * 1000) / 1000, low, high);
        then();
    });
    return w;
}

void OptionsBar::setCropPending(bool ends, bool edited)
{
    for (QToolButton* b : std::as_const(cropEnds_)) b->setVisible(ends);
    // Notre bouton enlève aussi les proportions choisies
    if (cropReset_) cropReset_->setEnabled(edited || tools_->crop.ratio != CropSettings::Free);
}

// Annuler et Valider ne se montrent que le temps d'un cadre (PhotoCraft #11978)
void OptionsBar::setPerspectivePending(bool on)
{
    for (QToolButton* b : std::as_const(perspectiveEnds_)) b->setVisible(on);
}

// Alignement et Disposition des tracés, menus de Photoshop : sur les composants choisis du tracé
void OptionsBar::pathAlignButtons(QHBoxLayout* l)
{
    auto* align = iconButton("align-start-vertical", tr("Alignement des tracés"), true);
    align->setObjectName(QStringLiteral("pathAlign"));
    align->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(align);
    const std::pair<const char*, QString> aligns[6] = {{"align-start-vertical", tr("Aligner les bords gauches")},
                                                       {"align-center-vertical", tr("Aligner les centres horizontaux")},
                                                       {"align-end-vertical", tr("Aligner les bords droits")},
                                                       {"align-start-horizontal", tr("Aligner les bords supérieurs")},
                                                       {"align-center-horizontal", tr("Aligner les centres verticaux")},
                                                       {"align-end-horizontal", tr("Aligner les bords inférieurs")}};
    const std::pair<const char*, QString> distributes[6] = {{"align-horizontal-distribute-start", tr("Répartir les bords gauches")},
                                                            {"align-horizontal-distribute-center", tr("Répartir les centres horizontaux")},
                                                            {"align-horizontal-distribute-end", tr("Répartir les bords droits")},
                                                            {"align-vertical-distribute-start", tr("Répartir les bords supérieurs")},
                                                            {"align-vertical-distribute-center", tr("Répartir les centres verticaux")},
                                                            {"align-vertical-distribute-end", tr("Répartir les bords inférieurs")}};
    for (int i = 0; i < 6; ++i)
        menu->addAction(icons::get(QLatin1String(aligns[i].first)), aligns[i].second, this, [this, i] { emit pathAlignRequested(0, i); })
            ->setObjectName(QStringLiteral("pathAlign0_%1").arg(i));
    menu->addSeparator();
    for (int i = 0; i < 6; ++i)
        menu->addAction(icons::get(QLatin1String(distributes[i].first)), distributes[i].second, this, [this, i] { emit pathAlignRequested(1, i); })
            ->setObjectName(QStringLiteral("pathAlign1_%1").arg(i));
    menu->addSeparator();
    menu->addAction(tr("Répartir horizontalement"), this, [this] { emit pathAlignRequested(2, 0); })->setObjectName(QStringLiteral("pathAlign2_0"));
    menu->addAction(tr("Répartir verticalement"), this, [this] { emit pathAlignRequested(2, 1); })->setObjectName(QStringLiteral("pathAlign2_1"));
    menu->addSeparator();
    menu->addSection(tr("Aligner sur :"));
    auto* toSelection = menu->addAction(tr("Sélection"));
    auto* toCanvas = menu->addAction(tr("Canevas"));
    toSelection->setObjectName(QStringLiteral("pathAlignToSelection"));
    toCanvas->setObjectName(QStringLiteral("pathAlignToCanvas"));
    for (QAction* a : {toSelection, toCanvas}) a->setCheckable(true);
    connect(menu, &QMenu::aboutToShow, this, [this, toSelection, toCanvas] {
        toSelection->setChecked(!tools_->pathAlignToCanvas);
        toCanvas->setChecked(tools_->pathAlignToCanvas);
    });
    connect(toSelection, &QAction::triggered, this, [this] { tools_->pathAlignToCanvas = false; });
    connect(toCanvas, &QAction::triggered, this, [this] { tools_->pathAlignToCanvas = true; });
    align->setMenu(menu);
    l->addWidget(align);
    auto* arrange = iconButton("layers", tr("Disposition des tracés"), true);
    arrange->setObjectName(QStringLiteral("pathArrange"));
    arrange->setPopupMode(QToolButton::InstantPopup);
    auto* amenu = new QMenu(arrange);
    const QString arranges[4] = {tr("Mettre la forme au premier plan"), tr("Avancer la forme"), tr("Reculer la forme"),
                                 tr("Mettre la forme à l'arrière-plan")};
    for (int i = 0; i < 4; ++i)
        amenu->addAction(arranges[i], this, [this, i] { emit pathArrangeRequested(i); })->setObjectName(QStringLiteral("pathArrange%1").arg(i));
    arrange->setMenu(amenu);
    l->addWidget(arrange);
}

// Options de tracé, comme Photoshop : Épaisseur (0,5 à 8 px) et Couleur de l'affichage des tracés, partagées par
// les plumes et les outils de forme
std::vector<std::pair<QString, QColor>> OptionsBar::pathColors()
{
    return {{tr("Par défaut"), QColor()}, {tr("Bleu clair"), QColor(0x4a, 0x84, 0xff)}, {tr("Rouge clair"), QColor(0xff, 0x4a, 0x4a)},
            {tr("Vert"), QColor(0x4a, 0xff, 0x4a)},  {tr("Bleu moyen"), QColor(0x4a, 0x4a, 0xff)}, {tr("Jaune"), QColor(0xff, 0xff, 0x4a)},
            {tr("Magenta"), QColor(0xff, 0x4a, 0xff)}, {tr("Cyan"), QColor(0x4a, 0xff, 0xff)},   {tr("Gris clair"), QColor(0xe6, 0xe6, 0xe6)},
            {tr("Noir"), QColor(0, 0, 0)}};
}

void OptionsBar::pathOptionsRows(QFormLayout* form)
{
    form->addRow(new QLabel(tr("Options de tracé")));
    auto* thickness = new QDoubleSpinBox;
    thickness->setObjectName(QStringLiteral("pathThickness"));
    thickness->setRange(0.5, 8);
    thickness->setDecimals(2);
    thickness->setSingleStep(0.5);
    thickness->setSuffix(tr(" px"));
    thickness->setValue(tools_->pathThickness);
    connect(thickness, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        tools_->pathThickness = v;
        emit changed();
    });
    form->addRow(tr("Épaisseur :"), thickness);
    styleSyncs_.push_back([this, thickness] { // la même valeur dans l'engrenage de chaque outil
        const QSignalBlocker b(thickness);
        if (!thickness->hasFocus()) thickness->setValue(tools_->pathThickness);
    });
    auto* row = new QHBoxLayout;
    auto* color = new QToolButton;
    color->setObjectName(QStringLiteral("pathColor"));
    color->setAccessibleName(tr("Couleur"));
    color->setToolTip(tr("Sélecteur de couleurs (couleur du tracé)"));
    color->setIcon(swatchIcon(theme::pathColor(tools_->pathColor)));
    auto* reset = iconButton("undo-2", tr("Par défaut"), tools_->pathColor.isValid());
    reset->setObjectName(QStringLiteral("pathColorDefault"));
    reset->setAccessibleName(reset->toolTip());
    row->addWidget(color);
    row->addWidget(reset);
    row->addStretch();
    const auto setColor = [this](const QColor& chosen) {
        if (tools_->pathColor == chosen) return;
        tools_->pathColor = chosen;
        syncPathColors();
        emit changed();
    };
    connect(color, &QToolButton::clicked, this, [this, color, setColor] {
        // Sans couleur choisie, celle que montre la pastille (PhotoCraft #13233)
        const QColor picked = ColorPickerDialog::getColor(theme::pathColor(tools_->pathColor), this, color->toolTip());
        if (picked.isValid()) setColor(picked);
    });
    connect(reset, &QToolButton::clicked, this, [setColor] { setColor({}); });
    form->addRow(tr("Couleur :"), row);
}

void OptionsBar::syncPathColors()
{
    const auto chip = swatchIcon(theme::pathColor(tools_->pathColor));
    for (auto* color : findChildren<QToolButton*>(QStringLiteral("pathColor"))) color->setIcon(chip);
    for (auto* reset : findChildren<QToolButton*>(QStringLiteral("pathColorDefault"))) reset->setEnabled(tools_->pathColor.isValid());
}

// Bouton des opérations sur les tracés (Combiner, Soustraire, Intersection, Exclure), menu comme dans Photoshop
QToolButton* OptionsBar::pathOpButton()
{
    auto* b = iconButton("square-plus", tr("Opérations sur les tracés"), true);
    b->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(b);
    const std::tuple<const char*, QString, img::PathOp> ops[] = {{"square-plus", tr("Combiner les formes"), img::PathOp::Combine},
                                                                 {"square-minus", tr("Soustraire la forme de premier plan"), img::PathOp::Subtract},
                                                                 {"squares-intersect", tr("Intersection des zones de formes"), img::PathOp::Intersect},
                                                                 {"squares-exclude", tr("Exclure les formes superposées"), img::PathOp::Exclude}};
    for (const auto& [icon, label, op] : ops) {
        const img::PathOp o = op;
        const char* ic = icon;
        QAction* a = menu->addAction(icons::get(QLatin1String(icon)), label, this, [this, b, o, ic] {
            // Sélection de tracé avec des composants choisis : eux seuls changent, l'outil garde son opération
            if (tools_->tool != Tool::PathSelection || !componentsChosen || !componentsChosen()) {
                tools_->pathOp = o;
                b->setIcon(icons::get(QLatin1String(ic)));
            }
            emit pathOpChosen(o);
        });
        a->setObjectName(QStringLiteral("pathOp%1").arg(static_cast<int>(op)));
    }
    menu->addSeparator();
    menu->addAction(tr("Fusionner les composants de forme"), this, &OptionsBar::mergeComponentsRequested)->setObjectName(QStringLiteral("mergeComponents"));
    b->setMenu(menu);
    pathOpButtons_.push_back(b);
    return b;
}

// Plume, Plume libre, Plume de courbure, dans l'ordre de Photoshop : mode, Créer : Sélection… Masque Forme,
// opérations, alignement, disposition, options (engrenage), puis Ajout/suppression auto (Plume) ou Magnétique
// (Plume libre), Aligner les bords
void OptionsBar::refreshMagneticPen()
{
    const auto& m = tools_->magneticPen;
    const bool enabled = tools_->penMagnetic;
    const QSignalBlocker bar(penMagnetic_), menu(penMagneticMenu_);
    penMagnetic_->setChecked(enabled);
    penMagneticMenu_->setChecked(enabled);
    for (auto* field : {penWidth_, penContrast_, penFrequency_}) field->setEnabled(enabled);
    penPressure_->setEnabled(enabled);
    penWidth_->setValue(m.width);
    penContrast_->setValue(m.contrast);
    penFrequency_->setValue(m.frequency);
    penPressure_->setChecked(m.pressureWidth);
}

// Engrenage des plumes et des sélections de tracé : ses options, dans un formulaire que l'appelant complète
QToolButton* OptionsBar::pathOptionsGear(QFormLayout*& form)
{
    auto* gear = iconButton("settings", tr("Définir d'autres options de la plume et du tracé"), true);
    gear->setObjectName(QStringLiteral("pathOptionsGear"));
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(gear);
    auto* box = new QWidget;
    form = new QFormLayout(box);
    form->setContentsMargins(10, 6, 10, 6);
    pathOptionsRows(form);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(box);
    menu->addAction(action);
    gear->setMenu(menu);
    return gear;
}

// Créer : Sélection…, Masque et Forme, d'après le tracé (plumes, et outils de forme en mode Tracé)
void OptionsBar::pathMakeRow(QHBoxLayout* l, const QString& prefix)
{
    l->addWidget(new QLabel(tr("Créer :")));
    auto* selection = new QPushButton(tr("Sélection…"));
    selection->setObjectName(prefix + QStringLiteral("MakeSelection"));
    connect(selection, &QPushButton::clicked, this, &OptionsBar::pathSelectionRequested);
    l->addWidget(selection);
    auto* mask = new QPushButton(tr("Masque"));
    mask->setObjectName(prefix + QStringLiteral("MakeMask"));
    connect(mask, &QPushButton::clicked, this, &OptionsBar::pathMaskRequested);
    l->addWidget(mask);
    auto* shape = new QPushButton(tr("Forme"));
    shape->setObjectName(prefix + QStringLiteral("MakeShape"));
    connect(shape, &QPushButton::clicked, this, &OptionsBar::pathShapeRequested);
    l->addWidget(shape);
}

void OptionsBar::setPathReady(bool ready)
{
    pathReady_ = ready;
    for (const ShapePage& p : shapePages_)
        for (auto* b : p.pathOnly->findChildren<QPushButton*>()) b->setEnabled(ready);
}

QWidget* OptionsBar::penPage(Tool tool)
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    auto* mode = new QComboBox;
    mode->addItems({tr("Forme"), tr("Tracé"), tr("Pixels")});
    mode->setObjectName(QStringLiteral("penMode"));
    if (auto* model = qobject_cast<QStandardItemModel*>(mode->model())) model->item(2)->setEnabled(false); // grisé aussi dans Photoshop
    mode->setCurrentIndex(tools_->penShape ? 0 : 1);
    connect(mode, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_) return;
        // En couleurs indexées, Forme se propose mais les plumes restent en mode Tracé (PhotoCraft #33443, #12840)
        if (!(i == 0 && outline_.indexed)) tools_->penShape = i == 0;
        refresh();
    });
    l->addWidget(mode);
    {
        ShapePage page;
        page.tool = tool;
        page.page = w;
        shapeAppearanceRow(page);
        l->addWidget(page.shapeOnly);
        penShapePages_.push_back(page);
    }
    pathMakeRow(l, QStringLiteral("path"));
    l->addWidget(pathOpButton());
    pathAlignButtons(l);
    QFormLayout* form = nullptr;
    QToolButton* gear = pathOptionsGear(form);
    if (tool == Tool::FreeformPen) {
        auto* fit = new QDoubleSpinBox;
        fit->setObjectName(QStringLiteral("curveFit"));
        fit->setRange(0.5, 10);
        fit->setDecimals(1);
        fit->setSuffix(tr(" pixels"));
        fit->setValue(tools_->curveFit);
        connect(fit, &QDoubleSpinBox::valueChanged, this, [this](double v) { tools_->curveFit = v; });
        form->addRow(tr("Ajustement de courbe :"), fit);
        penMagnetic_ = new QCheckBox(tr("Magnétique"));
        penMagnetic_->setObjectName(QStringLiteral("penMagnetic"));
        penMagneticMenu_ = new QCheckBox(tr("Magnétique"));
        penMagneticMenu_->setObjectName(QStringLiteral("penMagneticMenu"));
        form->addRow(penMagneticMenu_);
        const auto field = [&](const char* name, const QString& label, int lo, int hi, const QString& unit, int& value) {
            auto* spin = new QSpinBox;
            spin->setObjectName(QLatin1String(name));
            spin->setRange(lo, hi);
            spin->setSuffix(unit);
            form->addRow(label, spin);
            connect(spin, &QSpinBox::valueChanged, this, [&value](int v) { value = v; });
            return spin;
        };
        auto& m = tools_->magneticPen;
        penWidth_ = field("penMagneticWidth", tr("Largeur :"), 1, 256, tr(" px"), m.width);
        penContrast_ = field("penMagneticContrast", tr("Contraste :"), 1, 100, QStringLiteral(" %"), m.contrast);
        penFrequency_ = field("penMagneticFrequency", tr("Fréquence :"), 0, 100, {}, m.frequency);
        penPressure_ = new QCheckBox(tr("Pression du stylet"));
        penPressure_->setObjectName(QStringLiteral("penMagneticPressureWidth"));
        form->addRow(penPressure_);
        connect(penPressure_, &QCheckBox::toggled, this, [this](bool on) { tools_->magneticPen.pressureWidth = on; });
        for (auto* box : {penMagnetic_, penMagneticMenu_})
            connect(box, &QCheckBox::toggled, this, [this](bool on) {
                tools_->penMagnetic = on;
                refreshMagneticPen();
                emit changed();
            });
        refreshMagneticPen();
    } else {
        auto* rubber = new QCheckBox(tr("Élastique"));
        rubber->setObjectName(QStringLiteral("rubberBand"));
        rubber->setChecked(tools_->rubberBand);
        connect(rubber, &QCheckBox::toggled, this, [this](bool on) { tools_->rubberBand = on; });
        styleSyncs_.push_back([this, rubber] { rubber->setChecked(tools_->rubberBand); }); // un réglage pour les deux plumes (PhotoCraft #33411)
        form->addRow(QString(), rubber);
    }
    l->addWidget(gear);
    if (tool == Tool::Pen) {
        auto* autoAdd = new QCheckBox(tr("Ajout/suppr. auto"));
        autoAdd->setObjectName(QStringLiteral("autoAddDelete"));
        autoAdd->setChecked(tools_->autoAddDelete);
        connect(autoAdd, &QCheckBox::toggled, this, [this](bool on) { tools_->autoAddDelete = on; });
        l->addWidget(autoAdd);
    } else if (tool == Tool::FreeformPen) {
        l->addWidget(penMagnetic_);
    }
    l->addWidget(alignEdgesCheck());
    l->addStretch();
    return w;
}

// Outils de forme, dans l'ordre de Photoshop : mode ; Forme : Fond, Contour, épaisseur et type du contour, L et H ;
// Pixels : Mode, Opacité, Lissage ; puis opérations (avec « Nouveau calque »), alignement, disposition, options
// (engrenage), réglage propre à l'outil (rayon, côtés, épaisseur), Aligner les bords
void OptionsBar::fillTextStyles(QComboBox* style, const QString& family)
{
    const QSignalBlocker b(style);
    style->clear();
    style->setPlaceholderText({});
    QStringList styles = QFontDatabase::styles(family);
    if (styles.isEmpty()) styles << QStringLiteral("Regular");
    style->addItems(styles);
}

QString OptionsBar::textSizeText() const
{
    return tools_->mixedText(img::CharPatch::Size) ? QString() : tools_->textUnits.format(tools_->text.size);
}

// Orientation du texte : la barre en I, debout pour le texte horizontal, couchée pour le texte vertical
static QIcon textOrientationIcon(bool vertical)
{
    const QIcon icon = icons::get(QStringLiteral("type-orientation-vertical"));
    if (vertical) return icon;
    QIcon turned;
    for (const QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled}) turned.addPixmap(icon.pixmap(QSize(40, 40), 1.0, mode).transformed(QTransform().rotate(90)), mode);
    return turned;
}

void OptionsBar::enableTextButtons(bool warp, bool orientation)
{
    for (const TypePage& p : typePages_) p.warp->setEnabled(warp), p.orient->setEnabled(orientation);
}

QWidget* OptionsBar::typePage(Tool tool)
{
    // Ordre de Photoshop : orientation, police, style, taille, lissage, alignement, couleur, texte déformé,
    // panneaux Caractère et Paragraphe, 3D ; pendant la saisie, annuler et valider
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    TypePage page;
    page.page = w;
    page.vertical = tool == Tool::VerticalType || tool == Tool::VerticalTypeMask;
    QToolButton* orient = page.orient = iconButton("type-orientation-vertical", tr("Changer l'orientation du texte"), true);
    orient->setObjectName(QStringLiteral("textOrientation"));
    connect(orient, &QToolButton::clicked, this, &OptionsBar::textOrientationRequested);
    l->addWidget(orient);
    page.family = new TypeFields::FamilyBox;
    page.family->setObjectName(QStringLiteral("textFamily"));
    page.family->setToolTip(tr("Définir la famille de polices"));
    page.family->setMaximumWidth(190);
    TypeFields::watchFamily(page.family, [this] { refresh(); }, [this](const QString& family) { emit familyHovered(family); });
    page.family->setItemDelegate(new FontPreviewDelegate(&fontPreview_, page.family));
    page.family->view()->setMinimumWidth(340);
    l->addWidget(page.family);
    page.style = new QComboBox;
    page.style->setObjectName(QStringLiteral("textStyle"));
    page.style->setToolTip(tr("Définir le style de police"));
    page.style->setMinimumWidth(90);
    l->addWidget(page.style);
    auto* sizeIcon = new QLabel;
    sizeIcon->setPixmap(icons::get(QStringLiteral("type")).pixmap(16, 16));
    l->addWidget(sizeIcon);
    page.size = new QComboBox;
    page.size->setObjectName(QStringLiteral("textSize"));
    page.size->setToolTip(tr("Définir le corps de la police"));
    page.size->setEditable(true);
    page.size->setInsertPolicy(QComboBox::NoInsert);
    tools_->textUnits.choices(page.size, 0, 1296);
    // Réserver la place des décimales et de l'unité, indépendamment de la valeur en cours de glissement.
    page.size->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    page.size->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    l->addWidget(page.size);
    auto* aa = new QLabel(QStringLiteral("<i>a</i>a"));
    l->addWidget(aa);
    page.antialias = new QComboBox;
    page.antialias->setObjectName(QStringLiteral("textAntialias"));
    page.antialias->setToolTip(tr("Définir la méthode de lissage"));
    page.antialias->addItems({tr("Sans"), tr("Net"), tr("Précis"), tr("Fort"), tr("Léger"), tr("Windows LCD"), tr("Windows")}); // libellés du menu Texte › Lissage
    l->addWidget(page.antialias);
    // Alignement : à gauche, au centre, à droite (en haut, au centre, en bas pour le texte vertical)
    const char* alignIcons[3] = {"text-align-start", "text-align-center", "text-align-end"};
    const QString tips[3] = {page.vertical ? tr("Aligner le texte en haut") : tr("Aligner le texte à gauche"), tr("Centrer le texte"),
                             page.vertical ? tr("Aligner le texte en bas") : tr("Aligner le texte à droite")};
    for (int i = 0; i < 3; ++i) {
        page.align[i] = iconButton(alignIcons[i], tips[i], true);
        page.align[i]->setCheckable(true);
        page.align[i]->setObjectName(QStringLiteral("textAlign%1").arg(i));
        if (page.vertical) page.align[i]->setIcon(QIcon(icons::get(QLatin1String(alignIcons[i])).pixmap(18, 18).transformed(QTransform().rotate(90))));
        connect(page.align[i], &QToolButton::clicked, this, [this, i] {
            tools_->setTextAlign(i);
            refresh();
            emit textOptionsChanged();
        });
        l->addWidget(page.align[i]);
    }
    page.color = new QToolButton;
    page.color->setObjectName(QStringLiteral("textColor"));
    page.color->setFixedSize(24, 20);
    page.color->setToolTip(tr("Définir la couleur du texte"));
    connect(page.color, &QToolButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(tools_->textColor(), this, tr("Sélecteur de couleurs (Couleur du texte)"),
            [this](const QColor& tried) { emit textColorTried(tried); }, ColorPickerDialog::Light::Free);
        emit textColorTried({});
        if (!c.isValid() || tools_->textMask) return; // un masque de texte n'a pas de couleur
        tools_->setTextColor(c);
        refresh();
        emit textOptionsChanged();
    });
    l->addWidget(page.color);
    QToolButton* warp = iconButton("spline", tr("Créer un texte déformé"), true);
    warp->setObjectName(QStringLiteral("textWarp"));
    page.warp = warp;
    connect(warp, &QToolButton::clicked, this, &OptionsBar::warpTextRequested);
    l->addWidget(warp);
    QToolButton* dynamic = iconButton("type-dynamic", QString(), true);
    dynamic->setObjectName(QStringLiteral("textDynamic")); // reçoit la bascule de la fenêtre
    l->addWidget(dynamic);
    QToolButton* panels = iconButton("panel-right", tr("Afficher/masquer les panneaux Caractère et Paragraphe"), true); // (PhotoCraft #12054)
    panels->setObjectName(QStringLiteral("textPanels"));
    connect(panels, &QToolButton::clicked, this, &OptionsBar::textPanelsToggled);
    l->addWidget(panels);
    l->addWidget(new QLabel(QStringLiteral("3D")));
    l->itemAt(l->count() - 1)->widget()->setEnabled(false);
    page.cancel = iconButton("ban", tr("Annuler toutes les modifications en cours"), true);
    page.cancel->setObjectName(QStringLiteral("textCancel"));
    page.commit = iconButton("check", tr("Valider toutes les modifications en cours"), true);
    page.commit->setObjectName(QStringLiteral("textCommit"));
    connect(page.cancel, &QToolButton::clicked, this, &OptionsBar::textCancelRequested);
    connect(page.commit, &QToolButton::clicked, this, &OptionsBar::textCommitRequested);
    l->addStretch();
    l->addWidget(page.cancel);
    l->addWidget(page.commit);
    // Réglages : la police, son style, sa taille, le lissage
    connect(page.family, &QFontComboBox::activated, this, [this, box = page.family](int index) {
        if (syncing_ || index < 0) return;
        tools_->setTextFamily(box->itemText(index));
        refresh();
        emit textOptionsChanged();
    });
    static_cast<TypeFields::FamilyBox*>(page.family)->facePicked = [this](const QString& family, const QString& style) {
        if (syncing_) return;
        tools_->setTextFamily(family);
        tools_->setTextStyle(style);
        refresh();
        emit textOptionsChanged();
    };
    connect(page.style, &QComboBox::currentTextChanged, this, [this](const QString& st) {
        if (syncing_ || st.isEmpty()) return;
        tools_->setTextStyle(st);
        emit textOptionsChanged();
    });
    connect(page.style, &QComboBox::activated, this, [this, box = page.style] {
        if (!tools_->mixedText(img::CharPatch::FontStyle)) return;
        tools_->setTextStyle(box->currentText());
        emit textOptionsChanged();
    });
    const auto applySize = [this, size = page.size] {
        if (syncing_ || size->currentText() == textSizeText()) return;
        auto entry = tools_->textUnits.readSize(size, true);
        if (size->currentText().trimmed().isEmpty()) entry = {0.01, {}}; // vidé : le plus petit corps, sans alerte (PhotoCraft #28401)
        if (entry.points) tools_->setTextSize(*entry.points);
        refresh();
        if (entry.points) emit textOptionsChanged();
        entry.warn(this);
    };
    connect(page.size, &QComboBox::activated, this, applySize);
    connect(page.size->lineEdit(), &QLineEdit::editingFinished, this, applySize);
    connect(page.antialias, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_) return;
        tools_->text.antialias = static_cast<img::TextContent::AntiAlias>(i);
        emit textOptionsChanged();
    });
    typePages_.push_back(page);
    return w;
}

// Outil Tranche : Style, L, H, « Tranches d'après les repères »
QWidget* OptionsBar::slicePage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    styleControls(l, "slice", [this] { return &tools_->slice.style; });
    l->addWidget(separator());
    sliceGuides_ = new QPushButton(tr("Tranches d'après les repères"));
    sliceGuides_->setObjectName(QStringLiteral("slicesFromGuides"));
    connect(sliceGuides_, &QPushButton::clicked, this, &OptionsBar::slicesFromGuidesRequested);
    l->addWidget(sliceGuides_);
    l->addStretch();
    return w;
}

// Outil Sélection de tranche, dans l'ordre de Photoshop : ordre d'empilement, Promouvoir, Diviser…, aligner et
// répartir, « Masquer les tranches automatiques », options de la tranche
QWidget* OptionsBar::sliceSelectPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    const struct {
        const char* icon;
        const char* tip;
    } order[4] = {{"bring-to-front", QT_TR_NOOP("Placer la tranche au premier plan")},
                  {"arrow-up", QT_TR_NOOP("Placer la tranche en avant")},
                  {"arrow-down", QT_TR_NOOP("Placer la tranche en arrière")},
                  {"send-to-back", QT_TR_NOOP("Placer la tranche à l'arrière-plan")}};
    for (int i = 0; i < 4; ++i) {
        QToolButton* b = iconButton(order[i].icon, tr(order[i].tip), true);
        b->setObjectName(QStringLiteral("sliceOrder%1").arg(i));
        connect(b, &QToolButton::clicked, this, [this, i] { emit sliceOrderRequested(i); });
        sliceUserButtons_.push_back(b);
        l->addWidget(b);
    }
    l->addWidget(separator());
    slicePromote_ = new QPushButton(tr("Promouvoir"));
    slicePromote_->setObjectName(QStringLiteral("slicePromote"));
    connect(slicePromote_, &QPushButton::clicked, this, &OptionsBar::slicePromoteRequested);
    l->addWidget(slicePromote_);
    auto* divide = new QPushButton(tr("Diviser…"));
    divide->setObjectName(QStringLiteral("sliceDivide"));
    connect(divide, &QPushButton::clicked, this, &OptionsBar::sliceDivideRequested);
    sliceUserButtons_.push_back(divide);
    l->addWidget(divide);
    l->addWidget(separator());
    const struct {
        const char* icon;
        const char* tip;
    } align[12] = {{"align-start-horizontal", QT_TR_NOOP("Aligner les bords supérieurs")},
                   {"align-center-horizontal", QT_TR_NOOP("Aligner les centres verticaux")},
                   {"align-end-horizontal", QT_TR_NOOP("Aligner les bords inférieurs")},
                   {"align-start-vertical", QT_TR_NOOP("Aligner les bords gauches")},
                   {"align-center-vertical", QT_TR_NOOP("Aligner les centres horizontaux")},
                   {"align-end-vertical", QT_TR_NOOP("Aligner les bords droits")},
                   {"align-vertical-distribute-start", QT_TR_NOOP("Répartir les bords supérieurs")},
                   {"align-vertical-distribute-center", QT_TR_NOOP("Répartir les centres verticaux")},
                   {"align-vertical-distribute-end", QT_TR_NOOP("Répartir les bords inférieurs")},
                   {"align-horizontal-distribute-start", QT_TR_NOOP("Répartir les bords gauches")},
                   {"align-horizontal-distribute-center", QT_TR_NOOP("Répartir les centres horizontaux")},
                   {"align-horizontal-distribute-end", QT_TR_NOOP("Répartir les bords droits")}};
    for (int i = 0; i < 12; ++i) {
        if (i == 6) l->addWidget(separator());
        QToolButton* b = iconButton(align[i].icon, tr(align[i].tip), true);
        b->setObjectName(QStringLiteral("sliceAlign%1").arg(i));
        connect(b, &QToolButton::clicked, this, [this, i] { emit sliceAlignRequested(i); });
        sliceAlign_[i] = b;
        l->addWidget(b);
    }
    l->addWidget(separator());
    sliceHideAuto_ = new QPushButton(tr("Masquer les tranches automatiques"));
    sliceHideAuto_->setObjectName(QStringLiteral("sliceHideAuto"));
    connect(sliceHideAuto_, &QPushButton::clicked, this, [this] {
        tools_->slice.hideAuto = !tools_->slice.hideAuto;
        refresh();
        emit changed();
    });
    l->addWidget(sliceHideAuto_);
    QToolButton* options = iconButton("sliders-horizontal", tr("Définir les options de la tranche sélectionnée"), true);
    options->setObjectName(QStringLiteral("sliceOptions"));
    connect(options, &QToolButton::clicked, this, &OptionsBar::sliceOptionsRequested);
    sliceUserButtons_.push_back(options);
    l->addWidget(options);
    l->addStretch();
    return w;
}

void OptionsBar::setAlignState(bool align, bool distribute, bool autoAlign, bool boards)
{
    if (moveAlignTo_) {
        moveAlignTo_->actions().at(tools_->move.alignToCanvas)->setChecked(true);
        moveAlignTo_->setEnabled(!boards);
    }
    if (moveAutoAlign_) moveAutoAlign_->setEnabled(autoAlign);
    for (int i = 0; i < 12; ++i)
        if (moveAlign_[i]) moveAlign_[i]->setEnabled(i < 6 ? align : distribute);
}

void OptionsBar::setSliceState(int userSelected, bool autoSelected, bool guides)
{
    sliceGuides_->setEnabled(guides);
    for (QWidget* b : sliceUserButtons_) b->setEnabled(userSelected == 1);
    slicePromote_->setEnabled(autoSelected);
    for (int i = 0; i < 12; ++i) sliceAlign_[i]->setEnabled(userSelected >= (i < 6 ? 2 : 3));
}

// Comme Photoshop, rien de la barre ne quitte une modification en cours (PhotoCraft #31225)
void OptionsBar::setFrameBusy(bool on)
{
    if (on == !home_->isEnabled()) return;
    home_->setEnabled(!on);
    toolIcon_->setEnabled(!on);
    if (on) toolIcon_->menu()->close();
}

void OptionsBar::setTextEditing(bool on)
{
    textEditing_ = on;
    refresh();
}

// Fond, Contour (couleur, épaisseur, type) et L et H des calques de forme, dans page.shapeOnly : barre des outils de
// forme et des plumes en mode Forme, comme Photoshop
void OptionsBar::shapeAppearanceRow(ShapePage& page)
{
    page.shapeOnly = new QWidget;
    auto* so = new QHBoxLayout(page.shapeOnly);
    so->setContentsMargins(0, 0, 0, 0);
    so->addWidget(new QLabel(tr("Remplissage :")));
    page.fill = new QToolButton;
    page.fill->setObjectName(QStringLiteral("shapeFill"));
    page.fill->setFixedSize(24, 20);
    page.fill->setToolTip(tr("Définir le type de remplissage de la forme"));
    // La même pastille pour le fond et le contour : Aucune couleur, Couleur…, Dégradé… (PhotoCraft)
    page.fill->setPopupMode(QToolButton::InstantPopup);
    {
        auto* menu = new QMenu(page.fill);
        menu->addAction(QObject::tr("Aucune couleur"), this, [this] {
            tools_->shape.noFill = true; // le dégradé reste pour quand le fond revient
            refresh();
            emit shapeFillChanged();
        })->setObjectName(QStringLiteral("shapeOptionsFillNone"));
        const auto paint = [this](const QColor& c) {
            tools_->shape.fill = c;
            tools_->shape.fillPaint.reset();
            tools_->shape.noFill = false;
            refresh();
            emit shapeFillChanged();
        };
        menu->addAction(QObject::tr("Couleur…"), this, [this, paint] {
            const QColor c = ColorPickerDialog::getColor(tools_->shape.fill.isValid() ? tools_->shape.fill : tools_->foreground, this, tr("Sélecteur de couleurs (Couleur de remplissage)"),
                [this](const QColor& tried) { emit shapeColorTried(false, tried); }, ColorPickerDialog::Light::Free);
            emit shapeColorTried(false, {});
            if (c.isValid()) paint(c);
        })->setObjectName(QStringLiteral("shapeOptionsFillSolid"));
        menu->addAction(QObject::tr("Dégradé…"), this, &OptionsBar::shapeFillGradientRequested)->setObjectName(QStringLiteral("shapeOptionsFillGradient"));
        addSwatches(menu, paint);
        page.fill->setMenu(menu);
    }
    so->addWidget(page.fill);
    // Contour : couleur (ou aucune), épaisseur, type (Options de contour), comme Photoshop
    so->addWidget(new QLabel(tr("Contour :")));
    page.stroke = new QToolButton;
    page.stroke->setObjectName(QStringLiteral("shapeStroke"));
    page.stroke->setFixedSize(24, 20);
    page.stroke->setToolTip(tr("Définir le type de contour de la forme"));
    page.stroke->setPopupMode(QToolButton::InstantPopup);
    {
        auto* menu = new QMenu(page.stroke);
        menu->addAction(tr("Aucune couleur"), this, [this] {
            tools_->shape.stroke = QColor(); // le dégradé reste pour quand le contour revient
            refresh();
            emit shapeStrokeChanged(StrokeChange::Color);
        });
        const auto paint = [this](const QColor& c) {
            tools_->shape.stroke = c;
            tools_->shape.strokePaint.reset();
            if (tools_->shape.strokeWidth <= 0) tools_->shape.strokeWidth = 3; // PhotoCraft, enabled_stroke_width
            refresh();
            emit shapeStrokeChanged(StrokeChange::Color);
        };
        menu->addAction(tr("Couleur…"), this, [this, paint] {
            const QColor start = tools_->shape.stroke.isValid() ? tools_->shape.stroke : QColor(Qt::black);
            const QColor c = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (Couleur du contour)"),
                [this](const QColor& tried) { emit shapeColorTried(true, tried); }, ColorPickerDialog::Light::Free);
            emit shapeColorTried(true, {});
            if (c.isValid()) paint(c);
        });
        auto* gradient = menu->addAction(QObject::tr("Dégradé…"), this, [this] { emit shapeStrokePaintRequested(img::FillContent::Kind::Gradient); });
        auto* pattern = menu->addAction(QObject::tr("Motif…"), this, [this] { emit shapeStrokePaintRequested(img::FillContent::Kind::Pattern); });
        gradient->setObjectName(QStringLiteral("shapeOptionsStrokeGradient"));
        pattern->setObjectName(QStringLiteral("shapeOptionsStrokePattern"));
        connect(menu, &QMenu::aboutToShow, this, [this, pattern] {
            pattern->setEnabled(shapeSize_.has_value());
        });
        addSwatches(menu, paint);
        page.stroke->setMenu(menu);
    }
    so->addWidget(page.stroke);
    auto* strokeWidth = new LengthSpin(&tools_->textUnits, 0, 2, tr(" px"));
    page.strokeWidth = strokeWidth;
    page.strokeWidth->setObjectName(QStringLiteral("shapeStrokeWidth"));
    page.strokeWidth->setRange(0, 1000);
    strokeWidth->offerUnits(&tools_->shape.strokeWidthUnit);
    page.strokeWidth->setKeyboardTracking(false); // à Entrée ou en quittant le champ (PhotoCraft #19757)
    page.strokeWidth->setValue(tools_->shape.strokeWidth);
    page.strokeWidth->setToolTip(tr("Définir l'épaisseur du contour de la forme"));
    connect(page.strokeWidth, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (syncing_) return;
        tools_->shape.strokeWidth = v;
        emit shapeStrokeChanged(StrokeChange::Width);
    });
    new EmptiedAlert(page.strokeWidth, false);
    so->addWidget(page.strokeWidth);
    // Type du contour : les trois traits prédéfinis, l'alignement, les extrémités et les angles
    page.strokeType = new QToolButton;
    page.strokeType->setObjectName(QStringLiteral("shapeStrokeType"));
    page.strokeType->setToolTip(tr("Définir le type de contour de la forme"));
    page.strokeType->setPopupMode(QToolButton::InstantPopup);
    page.strokeType->setText(QStringLiteral("———"));
    {
        auto* menu = new QMenu(page.strokeType);
        auto* panel = new QWidget;
        panel->setObjectName(QStringLiteral("strokeOptions"));
        auto* form = new QFormLayout(panel);
        auto* presets = new QComboBox;
        presets->setObjectName(QStringLiteral("strokeDash"));
        presets->addItems({tr("Trait plein"), tr("Tirets"), tr("Points"), tr("Personnalisé…")});
        form->addRow(new QLabel(tr("Options du contour")));
        form->addRow(presets);
        auto* align = new QComboBox;
        align->setObjectName(QStringLiteral("strokeAlign"));
        align->addItems({tr("Intérieur"), tr("Centre"), tr("Extérieur")});
        form->addRow(tr("Aligner :"), align);
        auto* caps = new QComboBox;
        caps->setObjectName(QStringLiteral("strokeCap"));
        caps->addItems({tr("Plates"), tr("Arrondi"), tr("Carré")});
        form->addRow(tr("Extrémités :"), caps);
        auto* joins = new QComboBox;
        joins->setObjectName(QStringLiteral("strokeJoin"));
        joins->addItems({tr("Pointe"), tr("Arrondi"), tr("Biseau")});
        form->addRow(tr("Angles :"), joins);
        auto* more = new QPushButton(tr("Plus d'options…"));
        more->setObjectName(QStringLiteral("strokeMoreOptions"));
        form->addRow(more);
        auto* action = new QWidgetAction(menu);
        action->setDefaultWidget(panel);
        menu->addAction(action);
        page.strokeType->setMenu(menu);
        connect(menu, &QMenu::aboutToShow, this, [this, presets, align, caps, joins] {
            const ToolState::ShapeSettings& s = tools_->shape;
            const QSignalBlocker b1(presets), b2(align), b3(caps), b4(joins);
            presets->setCurrentIndex(s.strokeDash);
            align->setCurrentIndex(static_cast<int>(s.strokeAlign));
            caps->setCurrentIndex(static_cast<int>(s.strokeCap));
            joins->setCurrentIndex(static_cast<int>(s.strokeJoin));
        });
        const auto customize = [this, menu, presets] {
            menu->hide();
            auto& shape = tools_->shape;
            auto lengths = shape.strokeDash == 3 ? shape.customDashes : img::strokeDashes(shape.strokeDash);
            float offset = shape.strokeDash == 3 ? shape.dashOffset : 0;
            const bool accepted = editStrokeDashes(this, lengths, offset, shape.strokeCap);
            const QSignalBlocker block(presets);
            if (!accepted) {
                presets->setCurrentIndex(shape.strokeDash);
                return;
            }
            shape.customDashes = std::move(lengths);
            shape.dashOffset = offset;
            shape.strokeDash = 3;
            presets->setCurrentIndex(3);
            refresh();
            emit shapeStrokeChanged(StrokeChange::Style);
        };
        connect(more, &QPushButton::clicked, this, customize);
        connect(presets, &QComboBox::activated, this, [customize](int index) {
            if (index == 3) customize();
        });
        const auto changedType = [this, presets, align, caps, joins] {
            ToolState::ShapeSettings& s = tools_->shape;
            if (presets->currentIndex() == 3 && s.strokeDash != 3) return;
            // Les points de Photoshop ont des extrémités arrondies
            if (presets->currentIndex() == 2 && s.strokeDash != 2) {
                const QSignalBlocker b(caps);
                caps->setCurrentIndex(static_cast<int>(img::LineCap::Round));
            }
            s.strokeDash = presets->currentIndex();
            s.strokeAlign = static_cast<img::StrokeAlign>(align->currentIndex());
            s.strokeCap = static_cast<img::LineCap>(caps->currentIndex());
            s.strokeJoin = static_cast<img::LineJoin>(joins->currentIndex());
            refresh();
            emit shapeStrokeChanged(StrokeChange::Style);
        };
        for (QComboBox* c : {presets, align, caps, joins}) connect(c, &QComboBox::currentIndexChanged, this, changedType);
    }
    so->addWidget(page.strokeType);
    // L et H : la taille de la forme choisie, modifiable ; le lien garde ses proportions (Photoshop)
    so->addWidget(new QLabel(tr("L :")));
    page.width = new LengthSpin(&tools_->textUnits, 1, 2, tr(" px"));
    page.width->setObjectName(QStringLiteral("shapeWidth"));
    page.height = new LengthSpin(&tools_->textUnits, 1, 2, tr(" px"));
    page.height->setObjectName(QStringLiteral("shapeHeight"));
    for (QDoubleSpinBox* f : {page.width, page.height}) {
        f->setSuffix(tr(" px"));
        f->setDecimals(0);
        f->setRange(0, 300000);
        f->setKeyboardTracking(false);
        f->setEnabled(false);
    }
    so->addWidget(page.width);
    page.keepRatio = iconButton("link", tr("Conserver les proportions"), true);
    page.keepRatio->setObjectName(QStringLiteral("shapeKeepRatio"));
    page.keepRatio->setCheckable(true);
    so->addWidget(page.keepRatio);
    so->addWidget(new QLabel(tr("H :")));
    so->addWidget(page.height);
    {
        QDoubleSpinBox *wf = page.width, *hf = page.height;
        QToolButton* link = page.keepRatio;
        const auto typed = [this, wf, hf, link](bool widthTyped) {
            if (syncing_ || !shapeSize_ || shapeSize_->width() <= 0 || shapeSize_->height() <= 0) return;
            double nw = wf->value(), nh = hf->value();
            // Un trait va de 1 à 300 000 px : hors de là, la valeur la plus proche (PhotoCraft #19759)
            if (shapeLine_) nw = std::max(nw, 1.0), nh = std::max(nh, 1.0);
            if (link->isChecked() && !shapeLine_) {
                if (widthTyped) nh = nw * shapeSize_->height() / shapeSize_->width();
                else nw = nh * shapeSize_->width() / shapeSize_->height();
            }
            if (nw < 1 || nh < 1) return;
            emit shapeSizeRequested(nw, nh);
        };
        connect(page.width, &QDoubleSpinBox::valueChanged, this, [typed] { typed(true); });
        connect(page.height, &QDoubleSpinBox::valueChanged, this, [typed] { typed(false); });
    }
}

void OptionsBar::refreshShapeAppearance(const ShapePage& p)
{
    const ToolState::ShapeSettings& s = tools_->shape;
    const QColor fill = s.fill.isValid() ? s.fill : tools_->foreground;
    if (s.noFill) {
        showNoPaint(p.fill);
    } else if (s.fillPaint) {
        showShapeStrokePaint(p.fill, *s.fillPaint);
    } else {
        p.fill->setIcon(QIcon());
        p.fill->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }").arg(fill.name()));
    }
    // Contour : sa couleur, son dégradé, ou la case barrée ; une épaisseur nulle ne donne pas de contour à la forme suivante
    if (!s.stroke.isValid() || (s.strokeWidth <= 0 && !shapeSize_)) {
        showNoPaint(p.stroke);
    } else if (s.strokePaint) {
        showShapeStrokePaint(p.stroke, *s.strokePaint);
    } else {
        p.stroke->setIcon(QIcon());
        p.stroke->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }").arg(s.stroke.name()));
    }
    {
        const QSignalBlocker b(p.strokeWidth);
        static_cast<LengthSpin*>(p.strokeWidth)->follow();
        p.strokeWidth->setValue(s.strokeWidth);
    }
    showShapeSize(p);
    static const char* dashText[] = {"———", "– – –", "· · · ·", "– · – ·"};
    p.strokeType->setText(QString::fromUtf8(dashText[std::clamp(s.strokeDash, 0, 3)]));
}

void OptionsBar::showShapeSize(const ShapePage& p)
{
    const bool drawn = penDraft_ && ToolState::pathTool(tools_->tool); // une forme en cours se lit, sans se régler
    const std::optional<QSizeF> size = drawn ? penDraft_ : shapeSize_;
    const QSignalBlocker b1(p.width), b2(p.height);
    p.width->setEnabled(size && !drawn);
    p.height->setEnabled(size && !drawn);
    // Toute forme se règle au centième, dans l'unité qu'on tape, comme un trait (PhotoCraft #22745, #28395, #28400)
    for (QDoubleSpinBox* f : {p.width, p.height}) static_cast<LengthSpin*>(f)->useUnits(shapeSize_ && !drawn);
    p.keepRatio->setEnabled(!shapeLine_);
    p.width->setValue(size ? size->width() : 0);
    p.height->setValue(size ? size->height() : 0);
}

void OptionsBar::setPenDraftSize(std::optional<QSizeF> size)
{
    if (penDraft_ == size) return;
    penDraft_ = size;
    for (const ShapePage& p : penShapePages_) showShapeSize(p);
}

void OptionsBar::askResetTools()
{
    if (QMessageBox::warning(this, QStringLiteral("Imagine"), tr("Rétablir les valeurs par défaut de tous les outils ?"), QMessageBox::Ok | QMessageBox::Cancel) == QMessageBox::Ok)
        resetTools(true);
}

// « Utiliser le motif » et son sélecteur : grisés sans sélection (PhotoCraft #12126)
void OptionsBar::setHasSelection(bool has)
{
    for (QWidget* w : patchNeedsSelection_) w->setEnabled(has);
    if (!selBrushOps_[1]) return;
    selBrushOps_[1]->setEnabled(has);
    if (!has && tools_->selectionBrush.subtract) {
        tools_->selectionBrush.subtract = false;
        const QSignalBlocker add(selBrushOps_[0]), subtract(selBrushOps_[1]);
        selBrushOps_[0]->setChecked(true);
    }
}

void OptionsBar::resetTools(bool all)
{
    if (all) resetAllTools(*tools_);
    else resetTool(*tools_, tools_->tool);
    if (all) emit allToolsReset();
    if (documentTarget_ && adjustmentBrushMode(*tools_, tools_->adjustmentBrush.subtract, documentTarget_->doc().activeLayer(), documentTarget_->doc().color.format)) emit colorsChanged();
    refresh();
    emit changed();
}

void OptionsBar::setShapeSize(std::optional<QSizeF> size, bool line, bool pathEdited)
{
    if (shapeSize_ == size && shapeLine_ == line && shapePathEdited_ == pathEdited) return;
    shapePathEdited_ = pathEdited;
    shapeSize_ = size;
    shapeLine_ = line;
    refresh();
}

QWidget* OptionsBar::shapePage(Tool tool)
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    ShapePage page;
    page.mode = new QComboBox;
    page.mode->addItems({tr("Forme"), tr("Tracé"), tr("Pixels")});
    page.mode->setObjectName(QStringLiteral("shapeMode"));
    l->addWidget(page.mode);
    // Mode Forme : Fond, Contour, L et H
    shapeAppearanceRow(page);
    l->addWidget(page.shapeOnly);
    // Mode Tracé (PhotoCraft #13582)
    page.pathOnly = new QWidget;
    auto* made = new QHBoxLayout(page.pathOnly);
    made->setContentsMargins(0, 0, 0, 0);
    pathMakeRow(made, QStringLiteral("shape"));
    l->addWidget(page.pathOnly);
    // Mode Pixels
    page.pixelsOnly = new QWidget;
    auto* po = new QHBoxLayout(page.pixelsOnly);
    po->setContentsMargins(0, 0, 0, 0);
    po->addWidget(new QLabel(tr("Mode :")));
    page.blend = new QComboBox;
    fillBlendModes(page.blend, true, true);
    po->addWidget(page.blend);
    po->addWidget(new QLabel(tr("Opacité :")));
    page.opacity = percent(100);
    po->addWidget(page.opacity);
    page.antialias = new QCheckBox(tr("Lissage"));
    po->addWidget(page.antialias);
    l->addWidget(page.pixelsOnly);
    // Opérations : « Nouveau calque » en tête en mode Forme
    page.ops = iconButton("square", tr("Opérations sur les tracés"), true);
    page.ops->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(page.ops);
    menu->addAction(icons::get(QStringLiteral("square")), tr("Nouveau calque"), this, [this] {
        tools_->shape.newLayer = true;
        refresh();
    })->setObjectName(QStringLiteral("shapeNewLayer"));
    const std::tuple<const char*, QString, img::PathOp> ops[] = {{"square-plus", tr("Combiner les formes"), img::PathOp::Combine},
                                                                 {"square-minus", tr("Soustraire la forme de premier plan"), img::PathOp::Subtract},
                                                                 {"squares-intersect", tr("Intersection des zones de formes"), img::PathOp::Intersect},
                                                                 {"squares-exclude", tr("Exclure les formes superposées"), img::PathOp::Exclude}};
    for (const auto& [icon, label, op] : ops) {
        const img::PathOp o = op;
        menu->addAction(icons::get(QLatin1String(icon)), label, this, [this, o] {
            tools_->pathOp = o;
            tools_->shape.newLayer = false;
            refresh();
            emit pathOpChosen(o);
        })->setObjectName(QStringLiteral("shapeOp%1").arg(static_cast<int>(op)));
    }
    menu->addSeparator();
    menu->addAction(tr("Fusionner les composants de forme"), this, &OptionsBar::mergeComponentsRequested)->setObjectName(QStringLiteral("mergeComponents"));
    page.ops->setMenu(menu);
    l->addWidget(page.ops);
    pathAlignButtons(l);
    // Engrenage : options du tracé, et pour le Trait ses pointes de flèche, pour le Polygone l'étoile
    auto* gear = iconButton("settings", tr("Définir d'autres options de forme et de tracé"), true);
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* gearMenu = new QMenu(gear);
    auto* box = new QWidget;
    auto* form = new QFormLayout(box);
    form->setContentsMargins(10, 6, 10, 6);
    pathOptionsRows(form);
    const auto spin = [&](const QString& name, double lo, double hi, const QString& suffix) {
        auto* sp = new ShortSpin;
        sp->setObjectName(name);
        sp->setRange(lo, hi);
        sp->setDecimals(0);
        sp->setSuffix(suffix);
        connect(sp, &QDoubleSpinBox::valueChanged, this, [this] { readShapePages(); });
        return sp;
    };
    if (tool == Tool::Line) {
        form->addRow(new QLabel(tr("Pointes de flèche")));
        page.arrowStart = new QCheckBox(tr("Début"));
        page.arrowEnd = new QCheckBox(tr("Fin"));
        page.arrowStart->setObjectName(QStringLiteral("arrowStart"));
        page.arrowEnd->setObjectName(QStringLiteral("arrowEnd"));
        for (QCheckBox* c : {page.arrowStart, page.arrowEnd}) connect(c, &QCheckBox::toggled, this, [this] { readShapePages(); });
        auto* ends = new QWidget;
        auto* el = new QHBoxLayout(ends);
        el->setContentsMargins(0, 0, 0, 0);
        el->addWidget(page.arrowStart);
        el->addWidget(page.arrowEnd);
        form->addRow(QString(), ends);
        form->addRow(tr("Largeur :"), page.arrowWidth = spin(QStringLiteral("arrowWidth"), 1, 5000, tr(" px")));
        form->addRow(tr("Longueur :"), page.arrowLength = spin(QStringLiteral("arrowLength"), 1, 5000, tr(" px")));
        form->addRow(tr("Concavité :"), page.arrowConcavity = spin(QStringLiteral("arrowConcavity"), -50, 50, tr(" %")));
    } else if (tool == Tool::Rectangle || tool == Tool::EllipseShape) {
        page.constraint = new QButtonGroup(box);
        const auto own = [tool](const char* name) -> QString { return QLatin1String(tool == Tool::Rectangle ? "rect" : "ellipse") + QLatin1String(name + 4); };
        const auto choice = [&](int id, const QString& label, const char* name, QDoubleSpinBox** width, QDoubleSpinBox** height, double max, int decimals) {
            auto* radio = new QRadioButton(label);
            radio->setObjectName(own(name));
            page.constraint->addButton(radio, id);
            if (!width) {
                form->addRow(radio);
                return;
            }
            auto* sides = new QWidget;
            auto* sl = new QHBoxLayout(sides);
            sl->setContentsMargins(0, 0, 0, 0);
            for (auto [field, text, side] : {std::tuple(width, tr("L :"), "Width"), std::tuple(height, tr("H :"), "Height")}) {
                *field = spin(own(name) + QLatin1String(side), 0, max, decimals ? QString() : tr(" px"));
                (*field)->setDecimals(decimals);
                sl->addWidget(new QLabel(text));
                sl->addWidget(*field);
            }
            form->addRow(radio, sides);
        };
        choice(0, tr("Sans contrainte"), "rectUnconstrained", nullptr, nullptr, 0, 0);
        choice(1, tool == Tool::Rectangle ? tr("Carré") : tr("Cercle (tracé du diamètre ou du rayon)"), "rectSquare", nullptr, nullptr, 0, 0);
        choice(2, tr("Taille fixe"), "rectFixed", &page.fixedWidth, &page.fixedHeight, 300000, 0);
        choice(3, tr("Proportionnel"), "rectRatio", &page.ratioWidth, &page.ratioHeight, 99999, 3);
        page.fromCenter = new QCheckBox(tr("À partir du centre"));
        page.fromCenter->setObjectName(own("rectFromCenter"));
        form->addRow(page.fromCenter);
        connect(page.constraint, &QButtonGroup::idClicked, this, [this] { readShapePages(); });
        connect(page.fromCenter, &QCheckBox::toggled, this, [this] { readShapePages(); });
    } else if (tool == Tool::Polygon) {
        form->addRow(tr("Indentation des côtés en étoile :"), page.starIndent = spin(QStringLiteral("starIndent"), 0, 99, tr(" %")));
    }
    auto* action = new QWidgetAction(gearMenu);
    action->setDefaultWidget(box);
    gearMenu->addAction(action);
    gear->setMenu(gearMenu);
    l->addWidget(gear);
    // Réglage propre à l'outil
    if (tool == Tool::Rectangle || tool == Tool::Triangle || tool == Tool::Polygon || tool == Tool::Star) {
        auto* radiusIcon = new QLabel;
        radiusIcon->setPixmap(icons::get(QStringLiteral("corner-up-right")).pixmap(16, 16));
        radiusIcon->setToolTip(tr("Définir le rayon des angles arrondis"));
        l->addWidget(radiusIcon);
        auto* radius = new LengthSpin(&tools_->textUnits, 0, 3, tr(" px")); // trois décimales (PhotoCraft #28399)
        page.radius = radius;
        radius->setObjectName(QStringLiteral("shapeRadius"));
        radius->setRange(0, ToolState::kMaxRadius); // PhotoCraft #13336
        radius->setKeyboardTracking(false);
        radius->offerUnits(&tools_->shape.radiusUnit);
        connect(radius, &QDoubleSpinBox::valueChanged, this, [this] { readShapePages(); });
        if (tool == Tool::Rectangle) new EmptiedAlert(page.radius, false);
        l->addWidget(page.radius);
    }
    if (tool == Tool::Polygon || tool == Tool::Star) {
        auto* hash = new QLabel;
        hash->setPixmap(icons::get(QStringLiteral("hash")).pixmap(16, 16));
        hash->setToolTip(tr("Définir le nombre de côtés"));
        l->addWidget(hash);
        page.sides = alertingField(5, 3, tool == Tool::Star ? 20 : 100, {}); // une étoile a de 3 à 20 branches (PhotoCraft #13304, #16867)
        page.sides->setObjectName(QStringLiteral("shapeSides"));
        connect(page.sides, &QSpinBox::valueChanged, this, [this] { readShapePages(); });
        if (tool == Tool::Polygon) new EmptiedAlert(page.sides, true);
        l->addWidget(page.sides);
    }
    if (tool == Tool::CustomShape) {
        // « Forme : » le sélecteur de formes, comme dans Photoshop
        l->addWidget(new QLabel(tr("Forme :")));
        page.customShape = new QToolButton;
        page.customShape->setObjectName(QStringLiteral("customShapeButton"));
        page.customShape->setIconSize({28, 28});
        page.customShape->setPopupMode(QToolButton::InstantPopup);
        auto* shapesMenu = new QMenu(page.customShape);
        auto* picker = new ShapePicker(nullptr, true);
        picker->setObjectName(QStringLiteral("customShapePicker"));
        addShapePicker(shapesMenu, picker);
        page.customShape->setMenu(shapesMenu);
        // Un clic choisit la forme et laisse le sélecteur ouvert ; un double-clic, Échap ou un clic ailleurs le ferme
        connect(picker, &ShapePicker::chosen, this, [this](const img::ShapePreset& shape) {
            tools_->shape.custom = shape;
            refresh();
        });
        connect(picker, &QTreeWidget::itemDoubleClicked, shapesMenu, [shapesMenu](QTreeWidgetItem* item) {
            if (item->data(0, Qt::UserRole).isValid()) shapesMenu->close();
        });
        l->addWidget(page.customShape);
    }
    if (tool == Tool::Line) {
        l->addWidget(new QLabel(tr("Épaisseur :")));
        auto* weight = new LengthSpin(&tools_->textUnits, 1, 3, tr(" px"));
        weight->setObjectName(QStringLiteral("shapeWeight"));
        weight->setRange(1, 1000);
        weight->setKeyboardTracking(false);
        weight->useUnits(true);
        connect(weight, &QDoubleSpinBox::valueChanged, this, [this] { readShapePages(); });
        page.weight = weight;
        (new EmptiedAlert(page.weight, false))->smallest = true;
        l->addWidget(page.weight);
    }
    l->addWidget(alignEdgesCheck());
    l->addStretch();
    connect(page.mode, &QComboBox::currentIndexChanged, this, [this] { readShapePages(); });
    connect(page.blend, &QComboBox::currentIndexChanged, this, [this] { readShapePages(); });
    connect(page.opacity, &QSpinBox::valueChanged, this, [this] { readShapePages(); });
    connect(page.antialias, &QCheckBox::toggled, this, [this] { readShapePages(); });
    page.tool = tool;
    page.page = w;
    shapePages_.push_back(page);
    return w;
}

// Les réglages lus dans la page de forme affichée
void OptionsBar::readShapePages()
{
    if (syncing_) return;
    for (const ShapePage& p : shapePages_) {
        if (stack_->currentWidget() != p.page) continue;
        ToolState::ShapeSettings& s = tools_->shape;
        // Dans une couche, « Pixels » est le mode Forme : il revient avec les calques (PhotoCraft #33437)
        const auto mode = static_cast<ToolState::ShapeMode>(p.mode->currentIndex());
        s.mode = intoChannel_ && mode == ToolState::ShapeMode::Pixels && s.mode != mode ? ToolState::ShapeMode::Shape : mode;
        s.blend = blendModeOf(p.blend);
        s.opacity = p.opacity->value();
        s.antialias = p.antialias->isChecked();
        if (p.radius) {
            const double r = p.radius->value();
            if (p.tool == Tool::Rectangle || p.tool == Tool::Star) s.radii = {r, r, r, r};
            else if (p.tool == Tool::Triangle) s.triangleRadius = r;
            else s.polygonRadius = r;
        }
        if (p.sides) (p.tool == Tool::Star ? s.starPoints : s.sides) = p.sides->value();
        if (p.starIndent) s.starIndent = p.starIndent->value();
        if (p.weight) s.weight = p.weight->value();
        if (p.constraint) {
            ToolState::ShapeGear& g = s.gear(p.tool);
            g.constraint = static_cast<ToolState::ShapeGear::Constraint>(std::max(0, p.constraint->checkedId()));
            g.fixedWidth = p.fixedWidth->value();
            g.fixedHeight = p.fixedHeight->value();
            g.ratioWidth = p.ratioWidth->value();
            g.ratioHeight = p.ratioHeight->value();
            g.fromCenter = p.fromCenter->isChecked();
        }
        if (p.arrowStart) {
            s.arrowStart = p.arrowStart->isChecked();
            s.arrowEnd = p.arrowEnd->isChecked();
            s.arrowWidth = p.arrowWidth->value();
            s.arrowLength = p.arrowLength->value();
            s.arrowConcavity = p.arrowConcavity->value();
        }
    }
    refresh();
    emit changed();
}

QCheckBox* OptionsBar::alignEdgesCheck()
{
    auto* box = new QCheckBox(tr("Aligner les bords"));
    box->setObjectName(QStringLiteral("shapeAlignEdges"));
    connect(box, &QCheckBox::clicked, this, [this](bool on) {
        tools_->shape.alignEdges = on;
        emit shapeAlignEdgesChanged(on);
        refresh();
    });
    styleSyncs_.push_back([this, box] {
        const Tool tool = tools_->tool;
        const bool selection = tool == Tool::PathSelection || tool == Tool::DirectSelection;
        const bool shape = ToolState::pathTool(tool) ? tools_->penShape : tools_->shape.mode == ToolState::ShapeMode::Shape && !intoChannel_;
        box->setEnabled(selection ? shapeSize_.has_value() && shapePathEdited_ : shape);
        box->setChecked(tools_->shape.alignEdges);
    });
    return box;
}

// Sélection de tracé, Sélection directe : Sélectionner, puis Remplissage, Contour, L, lien et H de la forme choisie, grisés
// sans elle, opérations, alignement, disposition, Aligner les bords, options, Contraindre le déplacement du tracé
// (PhotoCraft #13808, #22745, #33507)
QWidget* OptionsBar::pathSelectPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Sélection :")));
    auto* layers = new QComboBox;
    layers->setObjectName(QStringLiteral("pathSelectLayers"));
    layers->addItems({tr("Calques actifs"), tr("Tous les calques")});
    connect(layers, &QComboBox::activated, this, [this](int i) { tools_->pathAllLayers = i == 1; });
    styleSyncs_.push_back([this, layers] { layers->setCurrentIndex(tools_->pathAllLayers ? 1 : 0); });
    l->addWidget(layers);
    {
        ShapePage page;
        page.page = w;
        shapeAppearanceRow(page);
        for (QWidget* part : page.shapeOnly->findChildren<QWidget*>()) // à part de ceux des outils de forme
            if (part->objectName().startsWith(QLatin1String("shape"))) part->setObjectName(QStringLiteral("pathSelect") + part->objectName().mid(5));
        l->addWidget(page.shapeOnly);
        styleSyncs_.push_back([this, page] {
            page.shapeOnly->setEnabled(shapeSize_.has_value() && shapePathEdited_);
            refreshShapeAppearance(page);
        });
    }
    l->addWidget(pathOpButton());
    pathAlignButtons(l);
    l->addWidget(alignEdgesCheck());
    QFormLayout* form = nullptr;
    l->addWidget(pathOptionsGear(form));
    // Avec la Sélection directe, un segment courbe garde la direction de ses tangentes (PhotoCraft #13214) ; avec la Sélection de
    // tracé, gardée seulement : son effet pendant un glisser n'est pas mesuré (PhotoCraft #13279)
    auto* constrain = new QCheckBox(tr("Contraindre le déplacement du tracé"));
    constrain->setObjectName(QStringLiteral("pathConstrainDragging"));
    connect(constrain, &QCheckBox::clicked, this, [this](bool on) { tools_->constrainPathDragging = on; });
    styleSyncs_.push_back([this, constrain] {
        constrain->setChecked(tools_->constrainPathDragging);
    });
    l->addWidget(constrain);
    l->addStretch();
    return w;
}

QWidget* OptionsBar::movePage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    // Dans l'ordre de Photoshop : Sélection automatique (Groupe, Calque), Options de transf., aligner, répartir,
    // Alignement automatique des calques
    moveAuto_ = new QCheckBox(tr("Sélection automatique :"));
    moveAuto_->setObjectName(QStringLiteral("moveAutoSelect"));
    l->addWidget(moveAuto_);
    moveAutoKind_ = new QComboBox;
    moveAutoKind_->setObjectName(QStringLiteral("moveAutoKind"));
    moveAutoKind_->addItems({tr("Groupe"), tr("Calque")}); // dans l'ordre de Photoshop (PhotoCraft #11380)
    l->addWidget(moveAutoKind_);
    moveControls_ = new QCheckBox(tr("Afficher les contrôles de transformation"));
    moveControls_->setObjectName(QStringLiteral("moveTransformControls"));
    l->addWidget(moveControls_);
    auto* moveGear = iconButton("settings", tr("Options"), true);
    moveGear->setPopupMode(QToolButton::InstantPopup);
    auto* moveMenu = new QMenu(moveGear);
    const auto gearItem = [&](const QString& label, const char* name, bool ToolState::MoveSettings::* field) {
        QAction* a = moveMenu->addAction(label);
        a->setObjectName(QLatin1String(name));
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this, field](bool on) { tools_->move.*field = on; });
        connect(moveMenu, &QMenu::aboutToShow, a, [this, a, field] { a->setChecked(tools_->move.*field); });
    };
    gearItem(tr("Afficher les limites du calque au survol"), "moveHoverBounds", &ToolState::MoveSettings::hoverBounds);
    gearItem(tr("Développer le groupe de calques au clic"), "moveExpandGroup", &ToolState::MoveSettings::expandGroup);
    gearItem(tr("Afficher les limites au survol depuis Calques"), "moveLayersHover", &ToolState::MoveSettings::layersHover);
    // Aligner sur, dans ce menu : un champ de plus rendrait la page trop large pour une fenêtre de 1300 px (PhotoCraft #10337)
    moveAlignTo_ = moveMenu->addMenu(tr("Aligner sur"));
    moveAlignTo_->setObjectName(QStringLiteral("moveAlignTo"));
    auto* alignTo = new QActionGroup(moveAlignTo_);
    for (const bool canvas : {false, true}) {
        QAction* a = moveAlignTo_->addAction(canvas ? tr("Canevas") : tr("Sélection"));
        a->setObjectName(canvas ? QStringLiteral("moveAlignToCanvas") : QStringLiteral("moveAlignToSelection"));
        a->setCheckable(true);
        a->setActionGroup(alignTo);
        connect(a, &QAction::triggered, this, [this, canvas] {
            tools_->move.alignToCanvas = canvas;
            emit alignToChanged();
        });
    }
    connect(moveMenu, &QMenu::aboutToShow, moveAlignTo_, [this] { moveAlignTo_->actions().at(tools_->move.alignToCanvas)->setChecked(true); });
    moveGear->setMenu(moveMenu);
    connect(moveAuto_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->move.autoSelect = on;
        emit changed();
    });
    connect(moveAutoKind_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_) return;
        tools_->move.autoGroup = i == 0;
        emit changed();
    });
    connect(moveControls_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->move.transformControls = on;
        emit changed();
    });
    l->addWidget(separator());
    const struct {
        const char* icon;
        const char* tip;
    } align[12] = {{"align-start-horizontal", QT_TR_NOOP("Aligner les bords supérieurs")},
                   {"align-center-horizontal", QT_TR_NOOP("Aligner les centres verticaux")},
                   {"align-end-horizontal", QT_TR_NOOP("Aligner les bords inférieurs")},
                   {"align-start-vertical", QT_TR_NOOP("Aligner les bords gauches")},
                   {"align-center-vertical", QT_TR_NOOP("Aligner les centres horizontaux")},
                   {"align-end-vertical", QT_TR_NOOP("Aligner les bords droits")},
                   {"align-vertical-distribute-start", QT_TR_NOOP("Répartir les bords supérieurs")},
                   {"align-vertical-distribute-center", QT_TR_NOOP("Répartir les centres verticaux")},
                   {"align-vertical-distribute-end", QT_TR_NOOP("Répartir les bords inférieurs")},
                   {"align-horizontal-distribute-start", QT_TR_NOOP("Répartir les bords gauches")},
                   {"align-horizontal-distribute-center", QT_TR_NOOP("Répartir les centres horizontaux")},
                   {"align-horizontal-distribute-end", QT_TR_NOOP("Répartir les bords droits")}};
    for (int i = 0; i < 12; ++i) {
        if (i == 6) l->addWidget(separator());
        QToolButton* b = iconButton(align[i].icon, tr(align[i].tip), true);
        b->setObjectName(QStringLiteral("moveAlign%1").arg(i));
        // Les boutons de répartition suivent l'ordre du menu Calque › Répartition (haut, centre, bas, gauche…)
        connect(b, &QToolButton::clicked, this, [this, i] {
            if (i < 6) emit alignRequested(i);
            else emit distributeRequested(i - 6);
        });
        moveAlign_[i] = b;
        l->addWidget(b);
    }
    l->addWidget(separator());
    moveAutoAlign_ = iconButton("layers", tr("Alignement automatique des calques"), true);
    moveAutoAlign_->setObjectName(QStringLiteral("moveAutoAlign"));
    connect(moveAutoAlign_, &QToolButton::clicked, this, &OptionsBar::autoAlignRequested);
    l->addWidget(moveAutoAlign_);
    l->addWidget(moveGear);
    l->addStretch();
    return w;
}

namespace {
QString cropFieldWarning(bool valid, double low, double high, const QString& suffix)
{
    QLocale locale;
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    const auto number = [&](double value) { return locale.toString(value, 'g', 12) + suffix; };
    const auto message = valid
        ? QCoreApplication::translate("OptionsBar", "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée.")
        : QCoreApplication::translate("OptionsBar", "Saisie numérique incorrecte. Un nombre compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.");
    return message.arg(number(low), number(high));
}
} // namespace

QWidget* OptionsBar::cropPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    cropPreset_ = new QComboBox;
    cropPreset_->setObjectName(QStringLiteral("cropPreset"));
    cropPreset_->setToolTip(tr("Choisir un paramètre prédéfini de proportions ou de taille"));
    cropPreset_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    cropPreset_->setMinimumContentsLength(14);
    cropPreset_->view()->setMinimumWidth(240);
    l->addWidget(cropPreset_);
    connect(cropPreset_, &QComboBox::activated, this, &OptionsBar::cropPresetChosen);
    cropPreset_->view()->viewport()->installEventFilter(this);
    const auto field = [&](const char* name, const QString& tip, int width) {
        auto* f = new QLineEdit;
        f->setObjectName(QLatin1String(name));
        f->setToolTip(tip);
        f->setFixedWidth(width);
        connect(f, &QLineEdit::editingFinished, this, [this, f] {
            if (syncing_ || !f->isModified()) return;
            f->setModified(false); // la perte du focus à l'ouverture de l'alerte ne valide pas deux fois
            const QString text = f->text().trimmed();
            const bool resolution = f == cropResolution_;
            CropSettings& c = tools_->crop;
            const CropSettings before = c;
            QString warning;
            if (!resolution && c.ratio == CropSettings::Size) {
                CropLength& target = f == cropWidth_ ? c.width : c.height;
                // Trop longue : la plus grande longueur, dans l'unité tapée. Trop courte ou illisible : celle d'avant, un pixel
                // dans un champ vide (PhotoCraft #27137)
                CropLength typed = CropSettings::parseSize(text, target.unit);
                const auto [least, most] = typed.limits(c.fieldPpi());
                const bool valid = typed.value >= least || text.isEmpty();
                const bool clipped = typed.value > most;
                if (clipped) typed.value = most;
                if (text.isEmpty()) target = {};
                else if (valid) target = typed;
                else if (target.value <= 0) target = {1, 0};
                if (!valid || clipped) {
                    const auto [low, high] = target.limits(c.fieldPpi());
                    warning = cropFieldWarning(valid, low, high, CropSettings::unitSuffix(target.unit));
                }
            } else {
                const double low = resolution ? 0 : 1, high = resolution ? 1e9 : 300000;
                bool ok = false;
                double v = QString(text).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
                if (!resolution && !ok) v = CropSettings::parseLength(text, 0).value, ok = !std::isnan(v); // « 400 px » : 400 (PhotoCraft #32966)
                const bool valid = text.isEmpty() || (ok && std::isfinite(v));
                if (valid) {
                    const double value = text.isEmpty() ? 0 : std::clamp(v, low, high);
                    if (resolution) c.resolution = std::round(value * 100) / 100;
                    else {
                        if (c.ratio == CropSettings::Original && cropDocument) {
                            const QSize size = cropDocument().first;
                            c.sideWidth = size.width(), c.sideHeight = size.height();
                        }
                        c.setSide(f == cropWidth_ ? 0 : 1, value);
                    }
                }
                if (!valid || (!text.isEmpty() && (v < low || v > high)))
                    warning = cropFieldWarning(valid, low, high, resolution ? QStringLiteral(" ") + cropUnit_->currentText() : QString());
            }
            syncCrop();
            if (cropSelection_ || !before.samePreset(c)) emit cropRefitRequested();
            if (!warning.isEmpty()) {
                QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"), warning, QMessageBox::Ok, this);
                box.setObjectName(QStringLiteral("cropFieldWarning"));
                box.exec();
            }
        });
        if (f->objectName() != QLatin1String("cropResolution")) {
            // Taille fixe : un clic droit propose les unités du champ, la longueur ne change pas (PhotoCraft #16812)
            f->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(f, &QWidget::customContextMenuRequested, this, [this, f](QPoint at) {
                if (tools_->crop.ratio != CropSettings::Size) {
                    QMenu* menu = f->createStandardContextMenu();
                    menu->setAttribute(Qt::WA_DeleteOnClose);
                    return menu->popup(f->mapToGlobal(at));
                }
                const auto length = [this, f]() -> CropLength& { return f == cropWidth_ ? tools_->crop.width : tools_->crop.height; };
                popupUnits(f, at, length().unit, [this, length](int unit) {
                    CropLength& l = length();
                    const double ppi = tools_->crop.fieldPpi() > 0 ? tools_->crop.fieldPpi() : documentDpi_;
                    if (l.value > 0) l = l.in(unit, ppi);
                    l.unit = unit;
                    syncCrop();
                }, true);
            });
        }
        l->addWidget(f);
        return f;
    };
    cropWidth_ = field("cropWidth", tr("Largeur"), 64);
    QToolButton* swap = iconButton("arrow-left-right", tr("Permute la hauteur et la largeur"), true);
    swap->setObjectName(QStringLiteral("cropSwap"));
    l->addWidget(swap);
    connect(swap, &QToolButton::clicked, this, [this] {
        tools_->crop.swapFields();
        syncCrop();
        emit cropRefitRequested();
    });
    cropHeight_ = field("cropHeight", tr("Hauteur"), 64);
    cropResolution_ = field("cropResolution", tr("Résolution"), 48);
    cropUnit_ = new QComboBox;
    cropUnit_->setObjectName(QStringLiteral("cropUnit"));
    cropUnit_->setToolTip(tr("Unité de résolution"));
    cropUnit_->addItems({QStringLiteral("px/in"), QStringLiteral("px/cm")});
    l->addWidget(cropUnit_);
    connect(cropUnit_, &QComboBox::activated, this, [this](int i) {
        tools_->crop.setPerCentimeter(i == 1); // la même résolution dans l'autre unité, comme Photoshop (craft-libs size_cells)
        syncCrop();
        emit cropRefitRequested();
    });
    auto* clear = new QPushButton(tr("Effacer"));
    clear->setObjectName(QStringLiteral("cropClear"));
    l->addWidget(clear);
    connect(clear, &QPushButton::clicked, this, [this] {
        tools_->crop.clear();
        syncCrop();
        emit cropRefitRequested();
    });
    l->addWidget(cropStraighten_ = iconButton("ruler", tr("Redresser l'image en traçant une ligne dessus"), true));
    cropStraighten_->setObjectName(QStringLiteral("cropStraighten"));
    cropStraighten_->setText(tr("Redresser")); // son nom à côté de l'icône (PhotoCraft #10888)
    cropStraighten_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    cropStraighten_->setCheckable(true);
    connect(cropStraighten_, &QToolButton::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->crop.straighten = on;
        emit changed();
    });
    // Incrustation : les six compositions, quand les montrer, O et Maj+O
    l->addWidget(cropGuides_ = iconButton("grid-2x2", tr("Définir les options de superposition de l'outil Recadrage"), true));
    cropGuides_->setObjectName(QStringLiteral("cropGuides"));
    cropGuides_->setPopupMode(QToolButton::InstantPopup);
    auto* guides = new QMenu(cropGuides_);
    cropGuides_->setMenu(guides);
    connect(guides, &QMenu::aboutToShow, this, [this, guides] {
        guides->clear();
        CropSettings& c = tools_->crop;
        const auto radio = [&](const QString& label, bool on, auto pick) {
            QAction* a = guides->addAction(label);
            a->setCheckable(true);
            a->setChecked(on);
            connect(a, &QAction::triggered, this, [this, pick] {
                pick();
                emit changed();
            });
        };
        const QString names[6] = {tr("Règle des tiers"), tr("Grille"), tr("Diagonale"), tr("Triangle"), tr("Nombre d'or"), tr("Spirale d'or")};
        for (int i = 0; i < 6; ++i) radio(names[i], static_cast<int>(c.guide) == i, [this, i] { tools_->crop.guide = static_cast<img::CropGuide>(i); });
        guides->addSeparator();
        const QString shows[3] = {tr("Afficher automatiquement la superposition"), tr("Toujours afficher la superposition"), tr("Ne jamais afficher la superposition")};
        for (int i = 0; i < 3; ++i) radio(shows[i], c.guideShow == i, [this, i] { tools_->crop.guideShow = static_cast<CropSettings::Show>(i); });
        guides->addSeparator();
        connect(guides->addAction(tr("Changer de superposition") + QStringLiteral("\tO")), &QAction::triggered, this, [this] {
            tools_->crop.guide = static_cast<img::CropGuide>((static_cast<int>(tools_->crop.guide) + 1) % 6);
            emit changed();
        });
        QAction* turn = guides->addAction(tr("Changer d'orientation") + QStringLiteral("\tMaj+O"));
        turn->setEnabled(img::cropGuideOrientations(c.guide) > 1);
        connect(turn, &QAction::triggered, this, [this] {
            tools_->crop.orientation = (tools_->crop.orientation + 1) % 8;
            emit changed();
        });
    });
    QToolButton* gear = iconButton("settings", tr("Définir d'autres options de recadrage"), true);
    gear->setObjectName(QStringLiteral("cropGear"));
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* options = new QMenu(gear);
    gear->setMenu(options);
    connect(options, &QMenu::aboutToShow, this, [this, options] {
        options->clear();
        const auto check = [&](const QString& label, bool CropSettings::* flag, bool enabled, bool forced = false) {
            QAction* a = options->addAction(label);
            a->setCheckable(true);
            a->setChecked(forced || tools_->crop.*flag);
            a->setEnabled(enabled);
            connect(a, &QAction::toggled, this, [this, flag](bool on) {
                tools_->crop.*flag = on;
                emit changed();
            });
        };
        const bool on = tools_->crop.shield, custom = tools_->crop.shieldColor.isValid();
        const bool classic = tools_->crop.classic;
        check(tr("Utiliser le mode classique") + QStringLiteral("\tP"), &CropSettings::classic, true);
        check(tr("Afficher la zone recadrée") + QStringLiteral("\tH"), &CropSettings::showCropped, !classic, classic);
        check(tr("Centrer l'aperçu"), &CropSettings::autoCenter, !classic);
        options->addSeparator();
        check(tr("Activer le masque de recadrage"), &CropSettings::shield, true);
        QAction* match = options->addAction(tr("Couleur : identique à la zone de travail"));
        QAction* own = options->addAction(tr("Couleur personnalisée…"));
        for (QAction* a : {match, own}) a->setCheckable(true), a->setEnabled(on);
        match->setChecked(!custom);
        own->setChecked(custom);
        connect(match, &QAction::triggered, this, [this] {
            tools_->crop.shieldColor = QColor();
            emit changed();
        });
        connect(own, &QAction::triggered, this, [this] {
            // Le masque montre la couleur du sélecteur, puis revient au choix d'avant (PhotoCraft #9886)
            const QColor before = tools_->crop.shieldColor;
            const QColor start = before.isValid() ? before : QColor(Qt::black);
            const QColor c = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (Couleur du masque de recadrage)"), [&](const QColor& shown) {
                tools_->crop.shieldColor = shown == start ? before : shown;
                emit changed();
            });
            if (c.isValid()) tools_->crop.shieldColor = c;
            emit changed();
        });
        auto* row = new QWidget;
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(28, 2, 8, 2);
        line->addWidget(new QLabel(tr("Opacité :")));
        QSpinBox* opacity = percent(tools_->crop.shieldOpacity, on);
        opacity->setObjectName(QStringLiteral("cropShieldOpacity"));
        opacity->setMinimum(0);
        line->addWidget(opacity);
        connect(opacity, &QSpinBox::valueChanged, this, [this](int v) {
            tools_->crop.shieldOpacity = v;
            emit changed();
        });
        auto* action = new QWidgetAction(options);
        action->setDefaultWidget(row);
        options->addAction(action);
        check(tr("Réglage automatique de l'opacité"), &CropSettings::autoOpacity, on);
    });
    l->addWidget(gear);
    l->addWidget(cropDelete_ = new QCheckBox(tr("Supprimer les pixels recadrés")));
    cropFill_ = new QComboBox;
    cropFill_->setObjectName(QStringLiteral("cropFill"));
    cropFill_->setToolTip(tr("Remplissage"));
    cropFill_->addItems({QString(), tr("Remplissage d'après le contenu")});
    l->addWidget(cropFill_);
    connect(cropFill_, &QComboBox::activated, this, [this](int i) { tools_->crop.contentAware = i == 1; });
    connect(cropDelete_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->cropDelete = on;
        syncCrop();
        emit changed();
    });
    l->addStretch();
    // À droite : annuler et valider le recadrage en cours
    QToolButton* reset = iconButton("undo-2", tr("Réinitialiser le cadre de recadrage, la rotation de l'image et les proportions"), true);
    reset->setObjectName(QStringLiteral("cropReset"));
    cropReset_ = reset;
    connect(reset, &QToolButton::clicked, this, [this] {
        tools_->crop.ratio = CropSettings::Free;
        tools_->crop.sideWidth = tools_->crop.sideHeight = 0;
        syncCrop();
        emit cropResetRequested();
    });
    l->addWidget(reset);
    QToolButton* cancel = iconButton("ban", tr("Annuler l'opération de recadrage en cours"), true);
    QToolButton* commit = iconButton("check", tr("Valider l'opération de recadrage en cours"), true);
    cancel->setObjectName(QStringLiteral("cropCancel"));
    commit->setObjectName(QStringLiteral("cropCommit"));
    cropEnds_ = {cancel, commit};
    setCropPending(false, false);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::cropCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::cropCommitRequested);
    l->addWidget(cancel);
    l->addWidget(commit);
    return w;
}

QList<QStringList> OptionsBar::cropUserPresets() const
{
    QList<QStringList> out;
    bool lost = false;
    for (const QVariant& v : QSettings().value(QStringLiteral("crop/presets")).toList())
        if (const QStringList p = v.toStringList(); p.size() == 10) out << p;
        else lost = true;
    if (lost) presetguard::keep(QStringLiteral("crop/presets"), QCoreApplication::translate("PresetGuard", "Recadrage"));
    return out;
}

// Ordre de PhotoCraft : Sélection si disponible, Proportions, L x H x Résolution, les proportions, les tailles, les réglages gardés, Image de premier
// plan, puis Nouveau et Supprimer. Chaque ligne porte son numéro en donnée (100 + i : réglage gardé i).
void OptionsBar::syncCrop()
{
    const bool was = syncing_;
    syncing_ = true;
    const CropSettings& c = tools_->crop;
    const std::vector<CropSettings>& presets = CropSettings::presets();
    const QList<QStringList> saved = cropUserPresets();
    cropPreset_->clear();
    const auto line = [&](const QString& text, int id) { cropPreset_->addItem(text, id); };
    const bool selection = cropSelection_;
    if (selection) line(tr("Sélection"), 51);
    line(tr("Proportions"), 0);
    line(tr("L x H x Résolution"), 50);
    const QString ratios[6] = {tr("Proportions d'origine"), tr("1 : 1 (carré)"), tr("4 : 5 (8 : 10)"), tr("5 : 7"), tr("2 : 3 (4 : 6)"), tr("16 : 9")};
    for (int i = 0; i < 6; ++i) line(ratios[i], i + 1);
    cropPreset_->insertSeparator(cropPreset_->count());
    for (size_t i = 7; i < presets.size(); ++i) line(presets[i].presetName(), static_cast<int>(i));
    for (qsizetype i = 0; i < saved.size(); ++i) line(saved[i][0], 100 + static_cast<int>(i));
    cropPreset_->insertSeparator(cropPreset_->count());
    line(tr("Image de premier plan"), 60);
    line(tr("Nouveau paramètre prédéfini de recadrage…"), 61);
    line(tr("Supprimer le paramètre prédéfini de recadrage…"), 62);
    int chosen = c.ratio == CropSettings::Size ? 50 : 0;
    for (size_t i = 0; i < presets.size(); ++i)
        if (c.samePreset(presets[i])) chosen = static_cast<int>(i);
    for (qsizetype i = 0; i < saved.size(); ++i) {
        CropSettings p;
        p.load(saved[i].mid(1));
        if (c.samePreset(p)) chosen = 100 + static_cast<int>(i);
    }
    cropPreset_->setCurrentIndex(cropPreset_->findData(selection ? 51 : chosen));
    const bool sized = !selection && c.ratio == CropSettings::Size;
    const auto number = [](double v) { return v > 0 ? QString::number(v, 'g', 9) : QString(); };
    QSizeF sides(c.sideWidth, c.sideHeight);
    if (c.ratio == CropSettings::Original && cropDocument) sides = cropDocument().first;
    if (selection && (c.ratio != CropSettings::Free || (sides.width() > 0 && sides.height() > 0))) sides = {}; // la proportion gardée ne vaut pas pour elle
    // Avec la marque décimale de la région ; la frappe lit les deux, car le pavé numérique donne souvent un point en français
    const auto written = [](QString text) { return text.replace(QLatin1Char('.'), QLocale().decimalPoint()); };
    cropWidth_->setText(written(sized ? CropSettings::lengthText(c.width) : number(sides.width())));
    cropHeight_->setText(written(sized ? CropSettings::lengthText(c.height) : number(sides.height())));
    cropResolution_->setText(written(number(c.resolution)));
    cropUnit_->setCurrentIndex(c.perCentimeter ? 1 : 0);
    for (QWidget* w : {static_cast<QWidget*>(cropResolution_), static_cast<QWidget*>(cropUnit_)}) w->setVisible(sized);
    cropStraighten_->setChecked(c.straighten && !cropUpright_);
    cropStraighten_->setEnabled(!cropUpright_);
    cropDelete_->setChecked(tools_->cropDelete || cropForced_); // le réglage gardé vaut pour le document suivant
    cropDelete_->setEnabled(!cropForced_);
    cropFill_->setItemText(0, cropDelete_->isChecked() && cropBackground_ ? tr("Arrière-plan (par défaut)") : tr("Transparent (par défaut)"));
    if (auto* model = qobject_cast<QStandardItemModel*>(cropFill_->model())) {
        model->item(1)->setEnabled(cropRefusal_.isEmpty());
        model->item(1)->setToolTip(cropRefusal_);
    }
    if (!cropRefusal_.isEmpty()) tools_->crop.contentAware = false; // il ne revient pas avec un calque qui le permet (PhotoCraft #17687)
    cropFill_->setCurrentIndex(c.contentAware ? 1 : 0);
    syncing_ = was;
}

void OptionsBar::setCropState(bool background, const QString& refusal, bool selectionFrame, bool deleteForced, bool upright)
{
    if (background == cropBackground_ && refusal == cropRefusal_ && selectionFrame == cropSelection_ && deleteForced == cropForced_ && upright == cropUpright_) return;
    cropUpright_ = upright;
    cropForced_ = deleteForced;
    cropBackground_ = background;
    cropRefusal_ = refusal;
    cropSelection_ = selectionFrame;
    if (cropPreset_) syncCrop();
}

// La liste se ferme après un court clignotement, puis Qt rend le clavier au menu déroulant : le canevas le reçoit ensuite
// (un appui qui n'a rien choisi, comme sur un séparateur, la laisse ouverte : on n'attend plus)
void OptionsBar::giveCanvasFocus(int tries)
{
    QTimer::singleShot(10, this, [this, tries] {
        if (cropPreset_->view()->isVisible()) {
            if (tries > 0) giveCanvasFocus(tries - 1);
            return;
        }
        if (tools_->tool == Tool::Crop && !QApplication::activeModalWidget()) emit canvasFocusRequested();
    });
}

// Une ligne choisie à la souris dans la liste rend le clavier au canevas : Entrée applique le recadrage au lieu de rouvrir
// la liste. Un choix au clavier laisse la barre utilisable au clavier (PhotoCraft #27078)
bool OptionsBar::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonRelease && cropPreset_ && watched == cropPreset_->view()->viewport()) giveCanvasFocus();
    // Une lettre qu'aucune unité ne contient, tapée dans Adoucissement, abandonne la saisie et prend son outil (PhotoCraft #18133)
    if (auto* feather = qobject_cast<QDoubleSpinBox*>(watched); feather && feather->objectName() == QLatin1String("selectionFeather")) {
        if (event->type() == QEvent::FocusIn) featherBefore_ = feather->value();
        else if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(event);
            const bool letter = key->key() >= Qt::Key_A && key->key() <= Qt::Key_Z && !(key->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier));
            if (letter && !QStringLiteral("PIXELSNCMT").contains(QChar(key->key()))) { // pixels, px, in, cm, mm, pt
                event->accept();
                if (event->type() == QEvent::KeyPress) {
                    feather->setValue(featherBefore_);
                    emit canvasFocusRequested();
                    emit toolLetterTyped(static_cast<char>(key->key()), key->modifiers() & Qt::ShiftModifier);
                }
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void OptionsBar::cropPresetChosen(int index)
{
    const int id = cropPreset_->itemData(index).toInt();
    CropSettings& c = tools_->crop;
    const std::vector<CropSettings>& presets = CropSettings::presets();
    QList<QStringList> saved = cropUserPresets();
    const auto store = [&] {
        QVariantList list;
        for (const QStringList& p : std::as_const(saved)) list << p;
        if (presetguard::mayWrite(QStringLiteral("crop/presets"))) QSettings().setValue(QStringLiteral("crop/presets"), list);
    };
    if (id == 50) {
        c.ratio = CropSettings::Size;
    } else if (id == 51) {
        emit cropSelectionRequested();
        return;
    } else if (id == 60) {
        if (cropDocument) c.frontImage(cropDocument().first, cropDocument().second);
    } else if (id == 61) {
        const QString suggested = c.presetName();
        bool ok = false;
        const QString name = suggested.isEmpty() ? QString()
                                                 : QInputDialog::getText(this, tr("Nouveau paramètre prédéfini de recadrage"), tr("Nom :"), QLineEdit::Normal, suggested, &ok).trimmed().left(255);
        if (ok && !name.isEmpty()) {
            saved << (QStringList{name} + c.save());
            store();
        }
        syncCrop();
        return;
    } else if (id == 62) {
        QStringList names;
        for (const QStringList& p : std::as_const(saved)) names << p[0];
        bool ok = false;
        const QString name = names.isEmpty() ? QString() : QInputDialog::getItem(this, tr("Supprimer le paramètre prédéfini de recadrage"), tr("Nom :"), names, 0, false, &ok);
        if (ok) {
            saved.removeAt(names.indexOf(name));
            store();
        }
        syncCrop();
        return;
    } else if (id >= 100) {
        if (id - 100 < saved.size()) c.load(saved[id - 100].mid(1));
    } else {
        const CropSettings& p = presets[static_cast<size_t>(std::clamp(id, 0, static_cast<int>(presets.size()) - 1))];
        c.ratio = p.ratio;
        c.sideWidth = p.sideWidth, c.sideHeight = p.sideHeight;
        if (p.ratio == CropSettings::Size) c.width = p.width, c.height = p.height, c.resolution = p.resolution, c.perCentimeter = false;
    }
    syncCrop();
    emit cropRefitRequested();
}

// Pendant une transformation manuelle, la barre montre ses valeurs à la place des réglages de l'outil :
// point de référence, X, Y, L, lien, H, angle, inclinaisons, interpolation, déformation, annuler, valider.
// Comparer avec l'original : les deux outils de la vue, et de quoi en sortir (PhotoCraft compare_split::options_bar)
QWidget* OptionsBar::comparePage()
{
    auto* page = new QWidget;
    auto* l = new QHBoxLayout(page);
    l->setContentsMargins(0, 0, 0, 0);
    const auto button = [&](const QString& icon, const QString& label, const char* name) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(icon));
        b->setAutoRaise(true);
        b->setToolTip(label);
        b->setAccessibleName(label);
        l->addWidget(b);
        return b;
    };
    for (const auto& [tool, name] : {std::pair{Tool::Zoom, "compareZoom"}, {Tool::Hand, "compareHand"}}) {
        QToolButton* b = button(QLatin1String(toolInfo(tool).icon), toolName(tool), name);
        b->setCheckable(true);
        b->setProperty("tool", static_cast<int>(tool));
        connect(b, &QToolButton::clicked, this, [this, b, tool = tool] {
            b->setChecked(true); // un clic sur l'outil déjà choisi le garde
            emit compareToolChosen(tool);
        });
    }
    l->addWidget(separator());
    // Comment l'original se montre (PhotoCraft #28253)
    l->addWidget(new QLabel(tr("Affichage :")));
    auto* view = new QComboBox;
    view->setObjectName(QStringLiteral("compareView"));
    fillCompareViews(view, static_cast<int>(CanvasWidget::compareView()), true);
    connect(view, &QComboBox::activated, this, &OptionsBar::compareViewChosen);
    l->addWidget(view);
    l->addWidget(separator());
    connect(button(QStringLiteral("check"), tr("Fermer la comparaison"), "compareClose"), &QToolButton::clicked, this, &OptionsBar::compareClosed);
    l->addStretch();
    return page;
}

void OptionsBar::showCompareView(int view, bool splits)
{
    if (auto* c = findChild<QComboBox*>(QStringLiteral("compareView"))) fillCompareViews(c, view, splits);
}

void OptionsBar::fillCompareViews(QComboBox* list, int view, bool splits)
{
    if (list->count() == 0) list->addItems({tr("Divisé gauche/droite"), tr("Divisé haut/bas"), tr("Original seul")});
    for (int i : {0, 1}) static_cast<QStandardItemModel*>(list->model())->item(i)->setEnabled(splits);
    list->setCurrentIndex(view);
}

void OptionsBar::setComparing(bool on)
{
    if (std::exchange(comparing_, on) != on) refresh();
}

QWidget* OptionsBar::transformPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->setSpacing(3); // page chargée : elle doit tenir dans une fenêtre de 1200 px
    referenceShown_ = new QCheckBox;
    referenceShown_->setObjectName(QStringLiteral("referenceShown"));
    referenceShown_->setToolTip(tr("Afficher le point de référence"));
    l->addWidget(referenceShown_);
    connect(referenceShown_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->showReferencePoint = on;
        referenceGrid_->setEnabled(on);
        emit referencePointShown(on);
    });
    // Position du point de référence : les coins, les milieux et le centre de la boîte
    referenceGrid_ = new QWidget;
    referenceGrid_->setObjectName(QStringLiteral("referenceGrid"));
    referenceGrid_->setToolTip(tr("Position du point de référence"));
    auto* places = new QGridLayout(referenceGrid_);
    places->setContentsMargins(0, 0, 0, 0);
    places->setSpacing(1);
    referenceAnchors_ = new QButtonGroup(this);
    for (int i = 0; i < 9; ++i) {
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("referenceAnchor%1").arg(i));
        b->setCheckable(true);
        b->setFixedSize(8, 8);
        b->setFocusPolicy(Qt::NoFocus);
        b->setStyleSheet(QStringLiteral("QToolButton { border: 1px solid #8c8c8c; padding: 0; margin: 0; min-width: 0; min-height: 0; border-radius: 0; background: transparent; }"
                                        "QToolButton:checked { background: palette(text); border-color: palette(text); }"
                                        "QToolButton:disabled { border-color: #5c5c5c; }"));
        referenceAnchors_->addButton(b, i);
        places->addWidget(b, i / 3, i % 3);
    }
    l->addWidget(referenceGrid_);
    connect(referenceAnchors_, &QButtonGroup::idClicked, this, [this](int i) {
        if (syncing_ || !tools_->transform.active) return;
        tools_->transform.setReference(tools_->transform.anchorPoint(i));
        emit transformEdited();
        refresh();
    });
    const auto field = [&](const QString& label, const QString& suffix, double lo, double hi, int decimals, int width) {
        if (!label.isEmpty()) l->addWidget(new QLabel(label));
        auto* f = new QDoubleSpinBox;
        f->setRange(lo, hi);
        f->setDecimals(decimals);
        f->setSuffix(suffix);
        f->setFixedWidth(width);
        f->setKeyboardTracking(false); // la valeur s'applique à Entrée ou en quittant le champ
        l->addWidget(f);
        return f;
    };
    const auto boxField = [&](const QString& label, const QString& suffix, double most, int decimals, int width) {
        l->addWidget(new QLabel(label));
        auto* f = new UnitSpin(decimals);
        f->setRange(-most, most);
        f->setSuffix(suffix);
        f->setFixedWidth(width);
        f->setKeyboardTracking(false);
        f->resolution = [this] { return documentTarget_ ? documentTarget_->doc().resolution : 72.0; };
        l->addWidget(f);
        return f;
    };
    constexpr double big = 1e7;
    transformX_ = boxField(tr("X :"), tr(" px"), big, 2, 76);
    transformRelative_ = iconButton("triangle", tr("Utiliser le positionnement relatif pour le point de référence"), true);
    transformRelative_->setObjectName(QStringLiteral("transformRelative"));
    transformRelative_->setCheckable(true);
    l->addWidget(transformRelative_);
    connect(transformRelative_, &QToolButton::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->transformRelative = on;
        emit changed();
        refresh();
    });
    transformY_ = boxField(tr("Y :"), tr(" px"), big, 2, 76);
    UnitSpin* across = boxField(tr("L :"), QStringLiteral(" %"), 100000, 1, 68);
    transformW_ = across;
    transformW_->setObjectName(QStringLiteral("transformWidth"));
    transformLink_ = iconButton("link", tr("Conserver les proportions"), true);
    transformLink_->setCheckable(true);
    l->addWidget(transformLink_);
    UnitSpin* down = boxField(tr("H :"), QStringLiteral(" %"), 100000, 1, 68);
    transformH_ = down;
    transformH_->setObjectName(QStringLiteral("transformHeight"));
    transformX_->setObjectName(QStringLiteral("transformX"));
    transformY_->setObjectName(QStringLiteral("transformY"));
    static_cast<UnitSpin*>(transformX_)->whole = [this] { return double(documentSize_.width()); };
    static_cast<UnitSpin*>(transformY_)->whole = [this] { return double(documentSize_.height()); };
    // Clic droit : l'unité des deux champs, gardée d'une session à l'autre (PhotoCraft)
    transformSizeUnit_ = std::clamp(QSettings().value(QStringLiteral("transform/sizeUnit"), 6).toInt(), 0, 6);
    showTransformUnits();
    for (QDoubleSpinBox* f : {transformW_, transformH_}) {
        f->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(f, &QWidget::customContextMenuRequested, this, [this, f](QPoint at) {
            auto* menu = new QMenu(this);
            menu->setObjectName(QStringLiteral("transformSizeUnits"));
            menu->setAttribute(Qt::WA_DeleteOnClose);
            for (int unit = 0; unit < 7; ++unit) {
                QAction* a = menu->addAction(Preferences::unitNames().at(unit));
                a->setCheckable(true);
                a->setChecked(unit == transformSizeUnit_);
                connect(a, &QAction::triggered, this, [this, unit] {
                    transformSizeUnit_ = unit;
                    QSettings().setValue(QStringLiteral("transform/sizeUnit"), unit);
                    showTransformUnits();
                    refresh();
                });
            }
            menu->popup(f->mapToGlobal(at));
        });
    }
    const int freeFrom = l->count();
    l->addWidget(new QLabel(QStringLiteral("∠")));
    transformAngle_ = field(QString(), QStringLiteral(" °"), -180, 180, 1, 62);
    transformAngle_->setWrapping(true);
    // Objet dynamique : une case Lissage grisée à la place des inclinaisons et de l'interpolation (PhotoCraft #17883, #25394)
    objectSmoothing_ = new QCheckBox(tr("Lissage"));
    objectSmoothing_->setObjectName(QStringLiteral("transformAntiAlias"));
    objectSmoothing_->setEnabled(false);
    l->addWidget(objectSmoothing_);
    const int hiddenFrom = l->count();
    l->addWidget(new QLabel(tr("H :")));
    transformSkewX_ = field(QString(), QStringLiteral(" °"), -80, 80, 1, 56);
    transformSkewX_->setToolTip(tr("Définir l'inclinaison horizontale"));
    transformSkewY_ = field(tr("V :"), QStringLiteral(" °"), -80, 80, 1, 56);
    transformSkewY_->setToolTip(tr("Définir l'inclinaison verticale"));
    l->addWidget(new QLabel(tr("Interpolation :")));
    transformMethod_ = new QComboBox;
    // Les six méthodes, dans l'ordre de Photoshop ; au départ celle de Préférences › Général › Interpolation de l'image
    // (PhotoCraft #15898)
    transformMethod_->setObjectName(QStringLiteral("transformMethod"));
    transformMethod_->addItem(tr("Au plus proche"), static_cast<int>(img::Resample::Nearest));
    transformMethod_->addItem(tr("Bilinéaire"), static_cast<int>(img::Resample::Bilinear));
    transformMethod_->addItem(tr("Bicubique"), static_cast<int>(img::Resample::Bicubic));
    transformMethod_->addItem(tr("Bicubique plus lisse"), static_cast<int>(img::Resample::BicubicSmoother));
    transformMethod_->addItem(tr("Bicubique plus net"), static_cast<int>(img::Resample::BicubicSharper));
    transformMethod_->addItem(tr("Bicubique automatique"), static_cast<int>(img::Resample::BicubicAutomatic));
    transformMethod_->setCurrentIndex(transformMethod_->findData(static_cast<int>(tools_->transform.method)));
    transformMethod_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    transformMethod_->setMinimumContentsLength(17);
    l->addWidget(transformMethod_);
    for (int i = hiddenFrom; i < l->count(); ++i)
        if (QWidget* item = l->itemAt(i)->widget()) objectHidden_ << item;
    QToolButton* toWarp = iconButton("spline", tr("Basculer entre les modes transformation libre et déformation"), true);
    toWarp->setObjectName(QStringLiteral("toWarp"));
    toWarp_ = toWarp;
    connect(toWarp, &QToolButton::clicked, this, &OptionsBar::warpToggleRequested);
    l->addWidget(toWarp);
    for (int i = freeFrom; i < l->count(); ++i)
        if (QWidget* item = l->itemAt(i)->widget()) freeOnly_ << item;
    // Echelle basée sur le contenu : Quantité, Protéger, Protéger les tons chair (Photoshop)
    auto* amountLabel = new QLabel(tr("Quantité :"));
    casAmount_ = new AlertingPercent;
    casAmount_->setObjectName(QStringLiteral("casAmount"));
    casAmount_->setRange(0, 100);
    casAmount_->setSuffix(QStringLiteral(" %"));
    casAmount_->setKeyboardTracking(false);
    auto* protectLabel = new QLabel(tr("Protéger :"));
    casProtect_ = new QComboBox;
    casProtect_->setObjectName(QStringLiteral("casProtect"));
    casProtect_->addItem(tr("Aucun"), -1);
    casSkin_ = iconButton("user", tr("Protéger les tons chair"), true);
    casSkin_->setCheckable(true);
    casSkin_->setObjectName(QStringLiteral("casSkin"));
    for (QWidget* item : std::initializer_list<QWidget*>{amountLabel, casAmount_, protectLabel, casProtect_, casSkin_}) {
        l->addWidget(item);
        casOnly_ << item;
    }
    const auto casEdited = [this] {
        if (syncing_ || !tools_->transform.active) return;
        tools_->transform.casAmount = casAmount_->value();
        tools_->transform.casProtect = casProtect_->currentData().toInt();
        tools_->transform.casSkin = casSkin_->isChecked();
        tools_->contentScale.amount = casAmount_->value();
        tools_->contentScale.skin = casSkin_->isChecked();
        emit transformEdited();
    };
    connect(casAmount_, &QSpinBox::valueChanged, this, casEdited);
    connect(casProtect_, &QComboBox::currentIndexChanged, this, casEdited);
    connect(casProtect_, &QComboBox::activated, this, &OptionsBar::warpPicked); // PhotoCraft #30932
    // Seul un choix fait dans la liste se retient, pas une couche absente du document (PhotoCraft #30921)
    connect(casProtect_, &QComboBox::activated, this, [this](int i) { tools_->contentScale.protect = i > 0 ? casProtect_->itemText(i) : QString(); });
    connect(casSkin_, &QToolButton::toggled, this, casEdited);
    l->addStretch();
    QToolButton* cancel = iconButton("ban", tr("Annuler la transformation (Échap)"), true);
    QToolButton* commit = iconButton("check", tr("Valider la transformation (Entrée)"), true);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::transformCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::transformCommitRequested);
    l->addWidget(cancel);
    l->addWidget(commit);

    // Une valeur tapée change la transformation en cours
    const auto edited = [this](auto apply) {
        return [this, apply](double v) {
            if (syncing_ || !tools_->transform.active) return;
            apply(tools_->transform, v);
            emit transformEdited();
        };
    };
    connect(transformX_, &QDoubleSpinBox::valueChanged, this, edited([this](TransformState& t, double v) {
        t.movePivotTo({v + (tools_->transformRelative ? t.referenceStart() : t.zero).x(), t.pivot().y()});
    }));
    connect(transformY_, &QDoubleSpinBox::valueChanged, this, edited([this](TransformState& t, double v) {
        t.movePivotTo({t.pivot().x(), v + (tools_->transformRelative ? t.referenceStart() : t.zero).y()});
    }));
    const auto scale = [this](bool horizontal) {
        return [this, horizontal](TransformState& t, double v) {
            if (t.contentAware && v == 0) return; // la dernière taille valable reste (PhotoCraft #30923)
            const double side = horizontal ? t.box.width() : t.box.height();
            double s = transformSizeUnit_ == 6 ? v / 100 : side > 0 ? v / side : 1; // une longueur est en pixels
            if (std::fabs(s) < 1e-3) s = s < 0 ? -1e-3 : 1e-3;
            t.resize(horizontal, s, transformLink_->isChecked());
        };
    };
    connect(transformW_, &QDoubleSpinBox::valueChanged, this, edited(scale(true)));
    connect(transformH_, &QDoubleSpinBox::valueChanged, this, edited(scale(false)));
    connect(transformAngle_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.turnTo(v); }));
    connect(transformSkewX_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.skewTo(v, t.skewY); }));
    connect(transformSkewY_, &QDoubleSpinBox::valueChanged, this, edited([](TransformState& t, double v) { t.skewTo(t.readout().skewX, v); }));
    connect(transformLink_, &QToolButton::toggled, this, [this](bool on) {
        if (syncing_) return;
        TransformState& t = tools_->transform;
        (t.contentAware ? t.casLink : t.link) = on;
    });
    connect(transformMethod_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        tools_->transform.method = static_cast<img::Resample>(transformMethod_->currentData().toInt());
        tools_->transform.methodPicked = true;
        emit transformEdited();
    });
    return scrollableRow(w);
}

void OptionsBar::setAlphaChannels(const QStringList& names)
{
    syncing_ = true;
    casProtect_->clear();
    casProtect_->addItem(tr("Aucun"), -1);
    for (int i = 0; i < names.size(); ++i) casProtect_->addItem(names[i], i);
    syncing_ = false;
    refresh();
}

// Déformation (Edition › Transformation › Déformation), dans l'ordre de Photoshop : Fractionner, Grille, le style
// et ses valeurs, puis le retour à la transformation manuelle, Annuler et Valider.
// Icône d'un style de déformation : une grille 3 × 3 passée par le style à 50 % d'inflexion (PhotoCraft #12500)
QIcon warpIcon(img::WarpStyle style)
{
    img::Warp w;
    w.style = style;
    if (style != img::WarpStyle::Custom) w.bend = 50;
    if (style == img::WarpStyle::Cylinder) w = *img::Warp::cylinderFor({0, 0, 1, 1}); // le cylindre de départ du menu
    QPainterPath lines;
    for (int i = 0; i <= 3; ++i)
        for (const bool across : {true, false})
            for (int k = 0; k <= 8; ++k) {
                const auto [x, y] = style == img::WarpStyle::Custom ? std::pair(across ? k / 8.0 : i / 3.0, across ? i / 3.0 : k / 8.0)
                                                                    : w.map(across ? k / 8.0 : i / 3.0, across ? i / 3.0 : k / 8.0);
                if (k == 0) lines.moveTo(x, y);
                else lines.lineTo(x, y);
            }
    QPixmap pm(32, 32);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(220, 220, 220), 1));
    const QRectF box = lines.boundingRect();
    const double s = 14 / std::max(box.width(), box.height());
    p.drawPath((QTransform::fromTranslate(-box.center().x(), -box.center().y()) * QTransform::fromScale(s, s) * QTransform::fromTranslate(8, 8)).map(lines));
    return pm;
}

// Grille › Personnalisé… : la boîte Taille de grille personnalisée (PhotoCraft #12502), Colonnes et Lignes de 1 à 50,
// 3 × 3 à chaque ouverture ; OK pose une grille régulière (MainWindow::changeWarpGrid) ; Annuler ne change rien
void OptionsBar::openCustomWarpGrid()
{
    TransformState& t = tools_->transform;
    if (!t.warp) return;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("warpCustomGridDialog"));
    dlg.setWindowTitle(tr("Taille de grille personnalisée"));
    auto* form = new QFormLayout;
    const auto count = [&](const char* name) {
        auto* f = new AlertingPercent; // hors de la plage, la valeur la plus proche et l'alerte
        f->alertsFraction = true;
        f->setObjectName(QLatin1String(name));
        f->setRange(1, 50);
        f->setValue(3);
        return f;
    };
    QSpinBox* columns = count("warpGridColumns");
    QSpinBox* rows = count("warpGridRows");
    form->addRow(tr("Colonnes :"), columns);
    form->addRow(tr("Lignes :"), rows);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const bool good = columns->hasAcceptableInput() && rows->hasAcceptableInput();
        columns->interpretText();
        rows->interpretText();
        if (good) dlg.accept(); // sinon l'alerte d'abord, la boîte reste ouverte (PhotoCraft #12502)
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* box = new QVBoxLayout(&dlg);
    box->addLayout(form);
    box->addWidget(buttons);
    if (dlg.exec() == QDialog::Accepted && t.warp) {
        t.pendingSplit.reset();
        emit warpGridRequested(columns->value(), rows->value());
        emit warpPicked();
    }
    refresh();
}

namespace {

// Une liste qui sait si son choix vient de sa fenêtre ouverte, ou des flèches ou de la molette sur la liste fermée
class PickBox : public QComboBox {
public:
    bool stepping() const { return stepping_; }

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        const QScopedValueRollback guard(stepping_, true);
        QComboBox::keyPressEvent(e);
    }
    void wheelEvent(QWheelEvent* e) override
    {
        const QScopedValueRollback guard(stepping_, true);
        QComboBox::wheelEvent(e);
    }

private:
    bool stepping_ = false;
};

} // namespace

// Paramètres des repères de la grille, dans l'ordre de Photoshop (PhotoCraft #12501)
QToolButton* OptionsBar::warpGuidesButton()
{
    using Show = WarpGuides::Show;
    QToolButton* gear = iconButton("settings", tr("Définir les options d'affichage des lignes de repère de la déformation"), true);
    gear->setObjectName(QStringLiteral("warpGuides"));
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(gear);
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    auto* color = new QComboBox;
    color->setObjectName(QStringLiteral("warpGuidesColor"));
    for (const auto& [name, value] : WarpGuides::colors()) {
        if (!value.isValid()) {
            color->addItem(tr(name));
            continue;
        }
        QPixmap chip(12, 12);
        chip.fill(value);
        color->addItem(chip, tr(name));
    }
    form->addRow(tr("Couleur :"), color);
    const auto number = [&](const char* id, const QString& label, int max, const QString& suffix) {
        auto* f = new QSpinBox;
        f->setObjectName(QLatin1String(id));
        f->setRange(1, max);
        f->setSuffix(suffix);
        form->addRow(label, f);
        return f;
    };
    QSpinBox* opacity = number("warpGuidesOpacity", tr("Opacité :"), 100, QStringLiteral(" %"));
    QSpinBox* density = number("warpGuidesDensity", tr("Densité :"), 10, {});
    std::array<QRadioButton*, 3> show{};
    const std::array<std::pair<Show, QString>, 3> choices{
        {{Show::Auto, tr("Affichage automatique des repères")}, {Show::Always, tr("Toujours afficher les repères")}, {Show::Never, tr("Ne jamais afficher les repères")}}};
    for (size_t i = 0; i < 3; ++i) {
        show[i] = new QRadioButton(choices[i].second);
        show[i]->setObjectName(QStringLiteral("warpGuidesShow%1").arg(i));
        form->addRow(show[i]);
    }
    const auto sync = [this, color, opacity, density, show] {
        const WarpGuides& g = tools_->warpGuides;
        const QSignalBlocker a(color), b(opacity), c(density);
        color->setCurrentIndex(g.color);
        opacity->setValue(g.opacity);
        density->setValue(g.density);
        for (size_t i = 0; i < 3; ++i) {
            const QSignalBlocker block(show[i]);
            show[i]->setChecked(static_cast<size_t>(g.show) == i);
        }
    };
    const auto apply = [this, color, opacity, density] {
        WarpGuides& g = tools_->warpGuides;
        g.color = color->currentIndex();
        g.opacity = opacity->value();
        g.density = density->value();
        g.save();
        emit warpEdited();
    };
    connect(color, &QComboBox::currentIndexChanged, this, apply);
    connect(opacity, &QSpinBox::valueChanged, this, apply);
    connect(density, &QSpinBox::valueChanged, this, apply);
    for (size_t i = 0; i < 3; ++i)
        connect(show[i], &QRadioButton::toggled, this, [this, i](bool on) {
            if (!on) return;
            tools_->warpGuides.setShow(static_cast<Show>(i));
            tools_->warpGuides.save();
            emit warpEdited();
        });
    connect(menu, &QMenu::aboutToShow, this, sync);
    sync();
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(page);
    menu->addAction(action);
    gear->setMenu(menu);
    return gear;
}

QWidget* OptionsBar::warpPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->setSpacing(3);
    l->addWidget(iconButton("grid-2x2", tr("Position du point de référence"), false));
    l->addWidget(fixedCheck(QString()));
    l->addWidget(warpSplitLabel_ = new QLabel(tr("Division :")));
    const std::array<std::pair<const char*, QString>, 3> splits{{{"grid-2x2", tr("Diviser la déformation transversalement")},
                                                                 {"columns-2", tr("Diviser la déformation verticalement")},
                                                                 {"rows-2", tr("Diviser la déformation horizontalement")}}};
    for (size_t i = 0; i < 3; ++i) {
        warpSplit_[i] = iconButton(splits[i].first, splits[i].second, true);
        warpSplit_[i]->setCheckable(true);
        warpSplit_[i]->setObjectName(QStringLiteral("warpSplit%1").arg(i));
        l->addWidget(warpSplit_[i]);
        static constexpr img::WarpSplit kinds[3] = {img::WarpSplit::Crosswise, img::WarpSplit::Vertical, img::WarpSplit::Horizontal};
        connect(warpSplit_[i], &QToolButton::clicked, this, [this, i](bool on) {
            if (syncing_ || !tools_->transform.active) return;
            if (on) tools_->transform.pendingSplit = kinds[i];
            else tools_->transform.pendingSplit.reset();
            emit warpEdited();
            emit warpPicked();
            refresh();
        });
    }
    l->addWidget(new QLabel(tr("Grille :")));
    auto* gridBox = new PickBox;
    warpGrid_ = gridBox;
    warpGrid_->setObjectName(QStringLiteral("warpGrid"));
    warpGrid_->addItem(tr("Par défaut"), 1);
    warpGrid_->addItem(tr("3 × 3"), 3);
    warpGrid_->addItem(tr("4 × 4"), 4);
    warpGrid_->addItem(tr("5 × 5"), 5);
    warpGrid_->addItem(tr("Personnalisé…"), -1);
    l->addWidget(warpGrid_);
    connect(warpGrid_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        if (const int n = warpGrid_->currentData().toInt(); n > 0) emit warpGridRequested(n, n);
    });
    connect(warpGrid_, &QComboBox::activated, this, [this, gridBox](int i) {
        // Personnalisé… : tout choix passe par ici une seule fois, même celui de la ligne déjà montrée
        if (warpGrid_->itemData(i).toInt() < 0) openCustomWarpGrid();
        else if (!gridBox->stepping()) emit warpPicked();
    });
    l->addWidget(new QLabel(tr("Déformation :")));
    auto* styleBox = new PickBox;
    warpStyle_ = styleBox;
    warpStyle_->setObjectName(QStringLiteral("warpStyle"));
    warpStyle_->addItem(warpIcon(img::WarpStyle::Custom), tr("Personnalisé"), static_cast<int>(img::WarpStyle::Custom));
    const std::array<std::pair<img::WarpStyle, QString>, 15> styles{{{img::WarpStyle::Arc, tr("Arc")},
                                                                    {img::WarpStyle::ArcLower, tr("Arc inférieur")},
                                                                    {img::WarpStyle::ArcUpper, tr("Arc supérieur")},
                                                                    {img::WarpStyle::Arch, tr("Arche")},
                                                                    {img::WarpStyle::Bulge, tr("Renflement")},
                                                                    {img::WarpStyle::ShellLower, tr("Coquille inférieure")},
                                                                    {img::WarpStyle::ShellUpper, tr("Coquille supérieure")},
                                                                    {img::WarpStyle::Flag, tr("Drapeau")},
                                                                    {img::WarpStyle::Wave, tr("Vague")},
                                                                    {img::WarpStyle::Fish, tr("Poisson")},
                                                                    {img::WarpStyle::Rise, tr("Montée")},
                                                                    {img::WarpStyle::Fisheye, tr("Fisheye")},
                                                                    {img::WarpStyle::Inflate, tr("Gonflement")},
                                                                    {img::WarpStyle::Squeeze, tr("Compression")},
                                                                    {img::WarpStyle::Twist, tr("Torsion")}}};
    for (const auto& [style, name] : styles) {
        if (style == img::WarpStyle::Arc || style == img::WarpStyle::Arch || style == img::WarpStyle::Flag || style == img::WarpStyle::Fisheye)
            warpStyle_->insertSeparator(warpStyle_->count());
        warpStyle_->addItem(warpIcon(style), name, static_cast<int>(style));
    }
    warpStyle_->insertSeparator(warpStyle_->count());
    warpStyle_->addItem(warpIcon(img::WarpStyle::Cylinder), tr("Cylindre"), static_cast<int>(img::WarpStyle::Cylinder));
    l->addWidget(warpStyle_);
    l->addWidget(warpGuidesButton());
    warpVertical_ = iconButton("arrow-down-up", tr("Modifier l'orientation de la déformation"), true);
    warpVertical_->setCheckable(true);
    l->addWidget(warpVertical_);
    const auto field = [&](const QString& label) {
        l->addWidget(new QLabel(label));
        auto* f = new QDoubleSpinBox;
        f->setRange(-100, 100);
        f->setDecimals(1);
        f->setSuffix(QStringLiteral(" %"));
        f->setFixedWidth(68);
        f->setKeyboardTracking(false);
        l->addWidget(f);
        return f;
    };
    warpBend_ = field(tr("Courbure :"));
    warpBend_->setObjectName(QStringLiteral("warpBend"));
    warpH_ = field(tr("H :"));
    warpV_ = field(tr("V :"));
    l->addStretch();
    QToolButton* back = iconButton("spline", tr("Basculer entre les modes transformation libre et déformation"), true);
    back->setCheckable(true);
    back->setChecked(true);
    back->setObjectName(QStringLiteral("toFreeTransform"));
    connect(back, &QToolButton::clicked, this, [this, back] {
        back->setChecked(true);
        emit warpToggleRequested();
    });
    l->addWidget(back);
    QToolButton* reset = iconButton("undo-2", tr("Réinitialiser la déformation"), true);
    reset->setObjectName(QStringLiteral("resetWarp"));
    connect(reset, &QToolButton::clicked, this, [this] {
        emit warpResetRequested();
        emit warpPicked();
    });
    l->addWidget(reset);
    QToolButton* cancel = iconButton("ban", tr("Annuler la transformation (Échap)"), true);
    QToolButton* commit = iconButton("check", tr("Valider la transformation (Entrée)"), true);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::transformCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::transformCommitRequested);
    l->addWidget(cancel);
    l->addWidget(commit);

    // Le style choisi remplace la grille (Photoshop) ; ses valeurs s'appliquent aussitôt
    const auto changed = [this] {
        if (syncing_ || !tools_->transform.warp) return;
        img::Warp& wp = *tools_->transform.warp;
        const int style = warpStyle_->currentData().toInt();
        if (style < 0) return;
        const auto s = static_cast<img::WarpStyle>(style);
        if (s == img::WarpStyle::Custom) {
            if (wp.style == img::WarpStyle::Cylinder) wp.style = img::WarpStyle::Custom, wp.values.clear(); // sa grille, telle quelle
            else if (wp.style != img::WarpStyle::Custom) wp = img::resizeWarp(wp, 1); // le style devient une grille modifiable
        } else if (s == img::WarpStyle::Cylinder) {
            tools_->transform.setWarpStyle(s);
        } else {
            if (wp.style == img::WarpStyle::Custom || wp.style == img::WarpStyle::Cylinder) wp.bend = 50, wp.hDistort = wp.vDistort = 0, wp.vertical = false; // valeur de départ de Photoshop
            else wp.bend = warpBend_->value(), wp.hDistort = warpH_->value(), wp.vDistort = warpV_->value(), wp.vertical = warpVertical_->isChecked();
            tools_->transform.setWarpStyle(s);
        }
        tools_->transform.pendingSplit.reset();
        emit warpEdited();
        refresh();
    };
    connect(warpStyle_, &QComboBox::currentIndexChanged, this, changed);
    connect(warpStyle_, &QComboBox::activated, this, [this, styleBox] { // le style déjà montré compte aussi
        if (!styleBox->stepping()) emit warpPicked();
    });
    connect(warpVertical_, &QToolButton::toggled, this, changed);
    connect(warpVertical_, &QToolButton::clicked, this, &OptionsBar::warpPicked);
    for (QDoubleSpinBox* f : {warpBend_, warpH_, warpV_}) connect(f, &QDoubleSpinBox::valueChanged, this, changed);
    return scrollableRow(w);
}

// Déformation de la marionnette, dans l'ordre de Photoshop : Mode, Densité, Extension, Afficher le maillage,
// Profondeur des épingles, Rotation ; puis Supprimer toutes les épingles, Annuler, Valider
// Edition › Déformation de perspective : Disposition et Déformation (boutons de texte, l'un enfoncé), puis en mode
// Déformation les trois redressements automatiques, Supprimer la déformation, Annuler et Valider
QWidget* OptionsBar::perspectiveWarpPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    auto* group = new QButtonGroup(w);
    const auto modeButton = [&](const QString& text, const char* name) {
        auto* b = new QToolButton;
        b->setText(text);
        b->setObjectName(QLatin1String(name));
        b->setCheckable(true);
        b->setAutoRaise(true);
        group->addButton(b);
        l->addWidget(b);
        return b;
    };
    perspectiveLayout_ = modeButton(tr("Disposition"), "perspectiveLayout");
    perspectiveWarp_ = modeButton(tr("Déformer"), "perspectiveWarp");
    l->addWidget(separator());
    const std::array<std::pair<const char*, QString>, 3> straighten{{
        {"align-center-vertical", tr("Redresser automatiquement les segments proches de la verticale")},
        {"align-center-horizontal", tr("Redresser automatiquement les segments proches de l'horizontale")},
        {"grid-2x2", tr("Redresser automatiquement les segments proches de la verticale et de l'horizontale")},
    }};
    for (int i = 0; i < 3; ++i) {
        QToolButton* b = iconButton(straighten[static_cast<size_t>(i)].first, straighten[static_cast<size_t>(i)].second, true);
        b->setObjectName(QStringLiteral("perspectiveStraighten%1").arg(i));
        connect(b, &QToolButton::clicked, this, [this, i] { emit perspectiveStraightenRequested(i); });
        perspectiveStraighten_ << b;
        l->addWidget(b);
    }
    l->addStretch();
    perspectiveReset_ = iconButton("rotate-ccw", tr("Supprimer la déformation"), true);
    perspectiveReset_->setObjectName(QStringLiteral("perspectiveReset"));
    QToolButton* cancel = iconButton("ban", tr("Annuler la déformation de perspective (Échap)"), true);
    QToolButton* commit = iconButton("check", tr("Valider la déformation de perspective (Entrée)"), true);
    cancel->setObjectName(QStringLiteral("perspectiveCancel"));
    commit->setObjectName(QStringLiteral("perspectiveCommit"));
    l->addWidget(perspectiveReset_);
    l->addWidget(cancel);
    l->addWidget(commit);
    connect(perspectiveLayout_, &QToolButton::clicked, this, [this] { emit perspectiveModeRequested(false); });
    connect(perspectiveWarp_, &QToolButton::clicked, this, [this] { emit perspectiveModeRequested(true); });
    connect(perspectiveReset_, &QToolButton::clicked, this, &OptionsBar::perspectiveResetRequested);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::transformCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::transformCommitRequested);
    return w;
}

QWidget* OptionsBar::puppetPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Mode :")));
    puppetMode_ = new QComboBox;
    puppetMode_->setObjectName(QStringLiteral("puppetMode"));
    puppetMode_->addItems({tr("Rigide"), tr("Normal"), tr("Déformation")});
    l->addWidget(puppetMode_);
    l->addWidget(new QLabel(tr("Densité :")));
    puppetDensity_ = new QComboBox;
    puppetDensity_->setObjectName(QStringLiteral("puppetDensity"));
    puppetDensity_->addItems({tr("Moins de points"), tr("Normal"), tr("Plus de points")});
    l->addWidget(puppetDensity_);
    l->addWidget(new QLabel(tr("Expansion :")));
    puppetExpansion_ = new QSpinBox;
    puppetExpansion_->setObjectName(QStringLiteral("puppetExpansion"));
    puppetExpansion_->setRange(-200, 200);
    puppetExpansion_->setSuffix(tr(" px"));
    puppetExpansion_->setFixedWidth(72);
    puppetExpansion_->setKeyboardTracking(false);
    l->addWidget(puppetExpansion_);
    puppetMesh_ = new QCheckBox(tr("Afficher le maillage"));
    puppetMesh_->setObjectName(QStringLiteral("puppetShowMesh"));
    l->addWidget(puppetMesh_);
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Profondeur de l'épingle :")));
    puppetUp_ = iconButton("arrow-up-to-line", tr("Placer l'épingle au premier plan"), true);
    puppetUp_->setObjectName(QStringLiteral("puppetDepthUp"));
    puppetDown_ = iconButton("arrow-down-to-line", tr("Placer l'épingle à l'arrière-plan"), true);
    puppetDown_->setObjectName(QStringLiteral("puppetDepthDown"));
    l->addWidget(puppetUp_);
    l->addWidget(puppetDown_);
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Rotation :")));
    puppetRotation_ = new QComboBox;
    puppetRotation_->setObjectName(QStringLiteral("puppetRotation"));
    puppetRotation_->addItems({tr("Auto"), tr("Fixe")});
    l->addWidget(puppetRotation_);
    puppetAngle_ = new QDoubleSpinBox;
    puppetAngle_->setObjectName(QStringLiteral("puppetAngle"));
    puppetAngle_->setRange(-180, 180);
    puppetAngle_->setDecimals(0);
    puppetAngle_->setSuffix(QStringLiteral(" °"));
    puppetAngle_->setWrapping(true);
    puppetAngle_->setFixedWidth(68);
    puppetAngle_->setKeyboardTracking(false);
    l->addWidget(puppetAngle_);
    l->addStretch();
    QToolButton* reset = iconButton("rotate-ccw", tr("Supprimer toutes les épingles"), true);
    reset->setObjectName(QStringLiteral("puppetRemoveAll"));
    QToolButton* cancel = iconButton("ban", tr("Annuler la déformation de la marionnette (Échap)"), true);
    QToolButton* commit = iconButton("check", tr("Valider la déformation de la marionnette (Entrée)"), true);
    cancel->setObjectName(QStringLiteral("puppetCancel"));
    commit->setObjectName(QStringLiteral("puppetCommit"));
    l->addWidget(reset);
    l->addWidget(cancel);
    l->addWidget(commit);
    connect(reset, &QToolButton::clicked, this, &OptionsBar::puppetRemoveAllRequested);
    connect(cancel, &QToolButton::clicked, this, &OptionsBar::transformCancelRequested);
    connect(commit, &QToolButton::clicked, this, &OptionsBar::transformCommitRequested);
    connect(puppetUp_, &QToolButton::clicked, this, [this] { emit puppetDepthRequested(1); });
    connect(puppetDown_, &QToolButton::clicked, this, [this] { emit puppetDepthRequested(-1); });
    const auto options = [this] {
        if (syncing_ || !tools_->transform.puppet) return;
        TransformState::Puppet& p = *tools_->transform.puppet;
        p.warp.mode = static_cast<img::PuppetMode>(puppetMode_->currentIndex());
        p.warp.density = static_cast<img::PuppetDensity>(puppetDensity_->currentIndex());
        p.warp.expansion = puppetExpansion_->value();
        p.showMesh = puppetMesh_->isChecked();
        emit puppetEdited();
    };
    connect(puppetMode_, &QComboBox::currentIndexChanged, this, options);
    connect(puppetDensity_, &QComboBox::currentIndexChanged, this, options);
    connect(puppetExpansion_, &QSpinBox::valueChanged, this, options);
    connect(puppetMesh_, &QCheckBox::toggled, this, options);
    const auto rotation = [this] {
        if (!syncing_) emit puppetRotationRequested(puppetRotation_->currentIndex() == 1, puppetAngle_->value());
    };
    connect(puppetRotation_, &QComboBox::currentIndexChanged, this, rotation);
    connect(puppetAngle_, &QDoubleSpinBox::valueChanged, this, rotation);
    return w;
}

QWidget* OptionsBar::outlineFillPage()
{
    auto* page = new QWidget;
    auto* l = row(page);
    auto& p = outline_;
    const auto field = [&](QWidget* w, const char* name, const QString& tip) {
        w->setObjectName(QLatin1String(name));
        w->setToolTip(tip);
        w->setAccessibleName(tip);
        l->addWidget(w);
    };
    const auto choice = [&](const char* name, const QString& tip, const QStringList& items) {
        auto* combo = new QComboBox;
        combo->addItems(items);
        field(combo, name, tip);
        return combo;
    };
    p.shape = choice("outlineShape", tr("Forme du contour"), {tr("Main levée"), tr("Rectangle"), tr("Ellipse")});
    p.style = choice("outlineStyle", tr("Remplir et tracer utilise la couleur d’arrière-plan pour le trait."),
                     {tr("Remplir"), tr("Contour"), tr("Remplir et tracer")});
    p.width = new QSpinBox;
    p.width->setRange(1, 250);
    p.width->setSuffix(QStringLiteral(" px"));
    field(p.width, "outlineWidth", tr("Épaisseur du contour"));
    p.position = choice("outlinePosition", tr("Position du contour"), {tr("Intérieur"), tr("Centre"), tr("Extérieur")});
    l->addWidget(separator());
    p.source = choice("outlineSource", tr("Couleur de remplissage"), {tr("Premier plan"), tr("Moyenne")});
    p.mode = new QComboBox;
    fillBlendModes(p.mode, true, true);
    p.mode->setFixedWidth(113);
    p.mode->view()->setMinimumWidth(p.mode->view()->sizeHintForColumn(0) + 24);
    field(p.mode, "outlineMode", tr("Mode de fusion"));
    field(p.opacity = percent(100), "outlineOpacity", tr("Opacité"));
    p.feather = new QDoubleSpinBox;
    p.feather->setRange(0, 250);
    p.feather->setDecimals(1);
    p.feather->setSuffix(QStringLiteral(" px"));
    l->addWidget(new QLabel(tr("Contour progressif :")));
    field(p.feather, "outlineFeather", tr("Adoucir le bord du remplissage et du trait"));
    field(p.antialias = new QCheckBox(tr("Lissage")), "outlineAntialias", tr("Lisser les bords"));
    field(p.allLayers = new QCheckBox(tr("Tous les calques")), "outlineAllLayers", tr("Calculer la moyenne des calques visibles"));
    field(p.newLayer = new QCheckBox(tr("Nouveau calque")), "outlineNewLayer", tr("Peindre chaque forme sur un nouveau calque"));
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        auto& o = tools_->outlineFill;
        const auto& p = outline_;
        o.shape = static_cast<OutlineFillSettings::Shape>(p.shape->currentIndex());
        o.style = static_cast<img::OutlineFillOptions::Style>(p.style->currentIndex());
        o.width = p.width->value();
        o.location = p.position->currentIndex();
        o.average = p.source->currentIndex() == 1;
        o.mode = blendModeOf(p.mode);
        o.opacity = p.opacity->value();
        o.feather = p.feather->value();
        o.antialias = p.antialias->isChecked();
        o.allLayers = p.allLayers->isChecked();
        o.newLayer = p.newLayer->isChecked();
        syncOutlineFill();
        emit changed();
    };
    for (QComboBox* c : {p.shape, p.style, p.position, p.source, p.mode}) connect(c, &QComboBox::currentIndexChanged, this, apply);
    for (QSpinBox* s : {p.width, p.opacity}) connect(s, &QSpinBox::valueChanged, this, apply);
    connect(p.feather, &QDoubleSpinBox::valueChanged, this, apply);
    for (QCheckBox* b : {p.antialias, p.allLayers, p.newLayer}) connect(b, &QCheckBox::toggled, this, apply);
    return scrollableRow(page);
}

namespace {
// Le même menu pour les deux outils. Le mode mémorisé survit au changement de document (#17748).
void configureFillModes(QComboBox* combo, bool indexed, bool transparency, bool newLayer)
{
    using enum img::BlendMode;
    const QSignalBlocker block(combo);
    combo->setItemText(combo->findData(int(Normal)), indexed ? OptionsBar::tr("Seuil") : OptionsBar::tr("Normal"));
    if (auto* model = qobject_cast<QStandardItemModel*>(combo->model()))
        for (int i = 0; i < combo->count(); ++i) {
            if (!combo->itemData(i).isValid()) continue;
            const auto m = static_cast<img::BlendMode>(combo->itemData(i).toInt());
            const bool enabled = indexed ? (m == Normal || m == Dissolve)
                                         : (transparency || (m != Clear && (m != Behind || newLayer)));
            model->item(i)->setEnabled(enabled);
        }
}
} // namespace

void OptionsBar::syncOutlineFill()
{
    const QScopedValueRollback guard(syncing_, true);
    auto& p = outline_;
    const auto& o = tools_->outlineFill;
    p.shape->setCurrentIndex(int(o.shape));
    p.style->setCurrentIndex(int(o.style));
    p.width->setValue(o.width);
    p.position->setCurrentIndex(o.location);
    p.source->setCurrentIndex(o.average ? 1 : 0);
    p.opacity->setValue(o.opacity);
    p.feather->setValue(o.feather);
    p.antialias->setChecked(o.antialias);
    p.allLayers->setChecked(o.allLayers);
    p.newLayer->setChecked(o.newLayer);
    const bool stroke = o.style != img::OutlineFillOptions::Style::Fill;
    p.width->setEnabled(stroke);
    p.position->setEnabled(stroke);
    p.allLayers->setEnabled(o.average);
    p.antialias->setEnabled(!p.indexed);
    p.newLayer->setEnabled(o.mode != img::BlendMode::Clear);
    configureFillModes(p.mode, p.indexed, p.transparency, o.makesLayer());
    selectBlendMode(p.mode, o.mode);
}

QWidget* OptionsBar::bucketPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    // Source du remplissage ; avec « Motif », le sélecteur de motif à côté, comme dans Photoshop
    l->addWidget(bucketSource_ = new QComboBox);
    bucketSource_->addItems({tr("Premier plan"), tr("Motif")});
    bucketSource_->setObjectName(QStringLiteral("bucketSource"));
    l->addWidget(bucketPattern_ = patternButton());
    bucketPattern_->setObjectName(QStringLiteral("bucketPattern"));
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(bucketMode_ = new QComboBox);
    bucketMode_->setObjectName(QStringLiteral("bucketMode"));
    fillBlendModes(bucketMode_, true, true);
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(bucketOpacity_ = sliderField(100));
    l->addWidget(new QLabel(tr("Tolérance :")));
    bucketTolerance_ = alertingField(32, 0, 255, {});
    static_cast<AlertingPercent*>(bucketTolerance_)->alertsFraction = true;
    l->addWidget(bucketTolerance_);
    l->addWidget(bucketAntialias_ = new QCheckBox(tr("Lissage")));
    bucketAntialias_->setObjectName(QStringLiteral("bucketAntialias"));
    l->addWidget(bucketContiguous_ = new QCheckBox(tr("Pixels contigus")));
    l->addWidget(bucketAllLayers_ = new QCheckBox(tr("Tous les calques")));
    l->addStretch();

    const auto apply = [this] {
        if (syncing_) return;
        BucketSettings& b = tools_->bucket;
        b.usePattern = bucketSource_->currentIndex() == 1;
        bucketPattern_->setEnabled(b.usePattern); // toujours montré (PhotoCraft #12532)
        b.mode = blendModeOf(bucketMode_);
        b.opacity = bucketOpacity_->value();
        b.tolerance = bucketTolerance_->value();
        b.antialias = bucketAntialias_->isChecked();
        b.contiguous = bucketContiguous_->isChecked();
        b.allLayers = bucketAllLayers_->isChecked();
        emit changed();
    };
    connect(bucketMode_, &QComboBox::currentIndexChanged, this, apply);
    connect(bucketSource_, &QComboBox::currentIndexChanged, this, apply);
    connect(bucketOpacity_, &QSpinBox::valueChanged, this, apply);
    connect(bucketTolerance_, &QSpinBox::valueChanged, this, apply);
    for (QCheckBox* c : {bucketAntialias_, bucketContiguous_, bucketAllLayers_}) connect(c, &QCheckBox::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::rulerPage()
{
    // Dans l'ordre de Photoshop : X, Y, L, H, A, L1, L2, échelle de mesure, Redresser le calque, Effacer
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    const QString names[7] = {tr("X :"), tr("Y :"), tr("L :"), tr("H :"), tr("A :"), tr("L1 :"), tr("L2 :")};
    for (int i = 0; i < 7; ++i) {
        l->addWidget(new QLabel(names[i]));
        rulerValues_[i] = new QLabel;
        rulerValues_[i]->setMinimumWidth(56);
        rulerValues_[i]->setObjectName(QStringLiteral("ruler%1").arg(i));
        l->addWidget(rulerValues_[i]);
    }
    l->addWidget(rulerScale_ = new QCheckBox(tr("Utiliser l'échelle de mesure")));
    rulerScale_->setObjectName(QStringLiteral("rulerUseScale"));
    rulerScale_->setToolTip(tr("Affiche les longueurs dans les unités de l'échelle de mesure (Image › Analyse)"));
    connect(rulerScale_, &QCheckBox::toggled, this, &OptionsBar::rulerScaleToggled);
    l->addWidget(straighten_ = new QPushButton(tr("Redresser le calque")));
    straighten_->setToolTip(tr("Redresse le calque actif d'après la ligne de mesure (Alt : sans recadrer)"));
    straighten_->setObjectName(QStringLiteral("rulerStraighten"));
    l->addWidget(rulerClear_ = new QPushButton(tr("Effacer")));
    rulerClear_->setObjectName(QStringLiteral("rulerClear"));
    l->addStretch();
    connect(straighten_, &QPushButton::clicked, this, [this] { emit straightenRequested(QGuiApplication::keyboardModifiers() & Qt::AltModifier); });
    connect(rulerClear_, &QPushButton::clicked, this, &OptionsBar::rulerClearRequested);
    setRuler({}, false, false);
    return w;
}

bool OptionsBar::rulerUsesScale() const { return rulerScale_ && rulerScale_->isChecked(); }

void OptionsBar::setRuler(const QStringList& values, bool clearable, bool straightens)
{
    if (!rulerValues_[0]) return;
    for (int i = 0; i < 7; ++i) rulerValues_[i]->setText(values.value(i));
    straighten_->setEnabled(straightens);
    rulerClear_->setEnabled(clearable);
}

QWidget* OptionsBar::cloneStampPage()
{
    // Dans l'ordre de Photoshop
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(clonePreset_ = presetButton(&cloneSize_, &cloneHardness_));
    l->addWidget(brushSettingsButton());
    l->addWidget(cloneSourceButton());
    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(cloneMode_ = new QComboBox);
    fillBlendModes(cloneMode_, true, false); // Derrière, pas Effacer (PhotoCraft)
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(cloneOpacity_ = alertingField(100));
    l->addWidget(pressureOpacityButton([this] { return &tools_->clone.brush; }));
    l->addWidget(new QLabel(tr("Flux :")));
    l->addWidget(cloneFlow_ = alertingField(100));
    l->addWidget(airbrushButton([this] { return &tools_->clone.brush; }));
    l->addWidget(cloneAligned_ = new QCheckBox(tr("Aligné")));
    l->addWidget(new QLabel(tr("Échantillon :")));
    l->addWidget(cloneSample_ = new QComboBox);
    cloneSample_->addItems({tr("Calque actif"), tr("Actif et inférieurs"), tr("Tous les calques")});
    l->addWidget(cloneIgnoreAdjustments_ = iconButton("ban", tr("Ignorer les calques de réglage lors de la duplication"), true));
    cloneIgnoreAdjustments_->setCheckable(true);
    cloneIgnoreAdjustments_->setObjectName(QStringLiteral("cloneIgnoreAdjustments"));
    clonePressure_ = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    clonePressure_->setCheckable(true);
    l->addWidget(clonePressure_);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        CloneSettings& c = tools_->clone;
        keepSize(c.brush, cloneSize_->value());
        keepPercent(c.brush.hardness, cloneHardness_->value());
        keepPercent(c.brush.opacity, cloneOpacity_->value());
        keepPercent(c.brush.flow, cloneFlow_->value());
        c.brush.pressureSize = clonePressure_->isChecked();
        c.brush.mode = blendModeOf(cloneMode_);
        if (c.aligned != cloneAligned_->isChecked()) c.slot().offset.reset();
        c.aligned = cloneAligned_->isChecked();
        if (cloneSample_->isEnabled()) c.sample = static_cast<CloneSample>(cloneSample_->currentIndex());
        // Sans effet avec « Calque actif », comme dans Photoshop (le bouton est alors grisé)
        cloneIgnoreAdjustments_->setEnabled(cloneSample_->isEnabled() && c.sample != CloneSample::Current);
        c.ignoreAdjustments = cloneIgnoreAdjustments_->isChecked();
        clonePreset_->setText(QString::number(cloneSize_->value()));
        emit changed();
    };
    connect(cloneSize_, &QSlider::valueChanged, this, apply);
    connect(cloneHardness_, &QSlider::valueChanged, this, apply);
    connect(cloneOpacity_, &QSpinBox::valueChanged, this, apply);
    connect(cloneFlow_, &QSpinBox::valueChanged, this, apply);
    connect(clonePressure_, &QToolButton::toggled, this, apply);
    connect(cloneMode_, &QComboBox::currentIndexChanged, this, apply);
    connect(cloneSample_, &QComboBox::currentIndexChanged, this, apply);
    connect(cloneIgnoreAdjustments_, &QToolButton::toggled, this, apply);
    connect(cloneAligned_, &QCheckBox::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::removePage()
{
    // Dans l'ordre de PhotoCraft : ajouter ou soustraire, taille, pression, mode IA générative,
    // Échantillonner tous les calques, Supprimer après chaque trait, Créer un nouveau calque, Incrustation, puis la
    // réponse aux traits en attente
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    QToolButton* add = iconButton("plus", tr("Ajouter à la zone peinte"), true);
    add->setObjectName(QStringLiteral("removeAdd"));
    removeSubtract_ = iconButton("minus", tr("Soustraire de la zone peinte"), true);
    removeSubtract_->setObjectName(QStringLiteral("removeSubtract"));
    for (QToolButton* b : {add, removeSubtract_}) {
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
    }
    add->setChecked(true);
    removeAdd_ = add;
    l->addWidget(separator());
    auto* label = new QLabel(tr("Taille :"));
    l->addWidget(label);
    l->addWidget(removeSize_ = removeSizeField());
    label->setBuddy(removeSize_);
    removePressure_ = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    removePressure_->setObjectName(QStringLiteral("removePressure"));
    removePressure_->setCheckable(true);
    l->addWidget(removePressure_);
    l->addWidget(separator());
    auto* generative = new QComboBox;
    generative->addItems({tr("Mode IA générative : désactivé")});
    generative->setEnabled(false); // PhotoCraft n'a pas non plus de remplissage génératif
    l->addWidget(generative);
    l->addWidget(removeAll_ = new QCheckBox(tr("Échantillonner tous les calques")));
    l->addWidget(removeEach_ = new QCheckBox(tr("Supprimer après chaque trait")));
    removeEach_->setObjectName(QStringLiteral("removeEach"));
    removeEach_->setToolTip(tr("Supprimer la zone après un seul trait"));
    l->addWidget(removeNewLayer_ = new QCheckBox(tr("Créer un nouveau calque")));
    removeNewLayer_->setObjectName(QStringLiteral("removeNewLayer"));
    removeNewLayer_->setToolTip(tr("Créer un nouveau calque avec le résultat"));
    l->addWidget(separator());
    auto* gear = iconButton("settings", tr("Définir des options supplémentaires"), true);
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(gear);
    auto* popup = new QWidget;
    auto* form = new QFormLayout(popup);
    form->addRow(new QLabel(tr("Options d'incrustation")));
    form->addRow(tr("Couleur :"), removeColor_ = new QToolButton);
    removeColor_->setObjectName(QStringLiteral("removeOverlayColor"));
    form->addRow(tr("Opacité :"), removeOpacity_ = percent(50));
    removeOpacity_->setObjectName(QStringLiteral("removeOverlayOpacity"));
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(popup);
    menu->addAction(action);
    gear->setMenu(menu);
    l->addWidget(gear);
    l->addStretch();
    removeCancel_ = iconButton("ban", tr("Réinitialiser tous les traits"), false);
    removeApply_ = iconButton("check", tr("Appliquer aux traits en cours"), false);
    removeCancel_->setObjectName(QStringLiteral("removeCancel"));
    removeApply_->setObjectName(QStringLiteral("removeApply"));
    l->addWidget(removeCancel_);
    l->addWidget(removeApply_);
    connect(removeCancel_, &QToolButton::clicked, this, [this] { emit removeAnswered(false); });
    connect(removeApply_, &QToolButton::clicked, this, [this] { emit removeAnswered(true); });
    const auto apply = [this] {
        if (syncing_) return;
        RemoveSettings& r = tools_->remove;
        keepSize(r.brush, removeSize_->value());
        r.brush.pressureSize = removePressure_->isChecked();
        r.allLayers = removeAll_->isChecked();
        r.afterEach = removeEach_->isChecked();
        r.newLayer = removeNewLayer_->isChecked();
        r.subtract = removeSubtract_->isChecked();
        r.overlayOpacity = removeOpacity_->value();
        emit changed();
    };
    connect(removeColor_, &QToolButton::clicked, this, [this, apply] {
        const auto show = [this, apply](const QColor& c) { // PhotoCraft #9886
            tools_->remove.overlay = c;
            removeColor_->setIcon(swatchIcon(c));
            apply();
        };
        if (const QColor c = ColorPickerDialog::getColor(tools_->remove.overlay, this, tr("Sélecteur de couleurs"), show); c.isValid()) show(c);
    });
    connect(removeSize_, &QSpinBox::valueChanged, this, apply);
    for (QToolButton* b : {removePressure_, removeSubtract_}) connect(b, &QToolButton::toggled, this, apply);
    for (QCheckBox* b : {removeAll_, removeEach_, removeNewLayer_}) connect(b, &QCheckBox::toggled, this, apply);
    connect(removeOpacity_, &QSpinBox::valueChanged, this, apply);
    return w;
}

// Déplacement basé sur le contenu : la boîte de Transformer en cas de dépôt est posée ; ⊘ et ✓ répondent, les autres
// réglages attendent (PhotoCraft)
void OptionsBar::setContentMoveBox(bool up)
{
    moveBoxCancel_->setVisible(up);
    moveBoxApply_->setVisible(up);
    moveBoxCancel_->setEnabled(up);
    moveBoxApply_->setEnabled(up);
    for (QWidget* w : std::initializer_list<QWidget*>{contentMoveMode_, moveStructure_, moveColor_, moveAll_, moveOnDrop_})
        w->setEnabled(!up);
    for (QToolButton* b : contentMove_.ops)
        if (b) b->setEnabled(!up);
}

// Des traits de l'outil Retirer attendent : ✓ et ⊘ répondent, la case ne change plus
void OptionsBar::setRemoveWaiting(bool waiting)
{
    removeApply_->setEnabled(waiting);
    removeCancel_->setEnabled(waiting);
    removeEach_->setEnabled(!waiting);
}

QWidget* OptionsBar::spotHealingPage()
{
    // Dans l'ordre de Photoshop : forme, Mode, Type, Échantillonner tous les calques, pression pour la taille
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(spotPreset_ = presetButton(&spotSize_, &spotHardness_));
    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(spotMode_ = new QComboBox);
    const std::pair<QString, img::BlendMode> modes[] = {{tr("Normal"), img::BlendMode::Normal},       {tr("Produit"), img::BlendMode::Multiply},
                                                        {tr("Superposition"), img::BlendMode::Screen}, {tr("Obscurcir"), img::BlendMode::Darken},
                                                        {tr("Éclaircir"), img::BlendMode::Lighten},    {tr("Couleur"), img::BlendMode::Color},
                                                        {tr("Luminosité"), img::BlendMode::Luminosity}};
    for (const auto& [label, mode] : modes) {
        spotMode_->addItem(label, static_cast<int>(mode));
        if (mode == img::BlendMode::Normal) spotMode_->addItem(tr("Remplacer"), -1);
    }
    l->addWidget(new QLabel(tr("Type :")));
    const QString types[3] = {tr("Selon le contenu"), tr("Créer une texture"), tr("Correspondance de proximité")};
    for (int i = 0; i < 3; ++i) {
        spotTypes_[i] = new QRadioButton(types[i]);
        l->addWidget(spotTypes_[i]);
    }
    l->addWidget(spotAll_ = new QCheckBox(tr("Échantillonner tous les calques")));
    spotPressure_ = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    spotPressure_->setCheckable(true);
    l->addWidget(spotPressure_);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        SpotHealSettings& h = tools_->spotHeal;
        keepSize(h.brush, spotSize_->value());
        keepPercent(h.brush.hardness, spotHardness_->value());
        h.brush.pressureSize = spotPressure_->isChecked();
        const int mode = spotMode_->currentData().toInt();
        h.replace = mode < 0;
        h.brush.mode = mode < 0 ? img::BlendMode::Normal : static_cast<img::BlendMode>(mode);
        for (int i = 0; i < 3; ++i)
            if (spotTypes_[i]->isChecked()) h.type = static_cast<img::SpotType>(i);
        h.allLayers = spotAll_->isChecked();
        spotPreset_->setText(QString::number(spotSize_->value()));
        emit changed();
    };
    connect(spotSize_, &QSlider::valueChanged, this, apply);
    connect(spotHardness_, &QSlider::valueChanged, this, apply);
    connect(spotPressure_, &QToolButton::toggled, this, apply);
    connect(spotMode_, &QComboBox::currentIndexChanged, this, apply);
    for (QRadioButton* b : spotTypes_) connect(b, &QRadioButton::toggled, this, apply);
    connect(spotAll_, &QCheckBox::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::healingPage()
{
    // Dans l'ordre de Photoshop : forme, Mode (avec « Remplacer »), Source, Aligné, Echantillon, Angle
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(healPreset_ = presetButton(&healSize_, &healHardness_));
    l->addWidget(cloneSourceButton());
    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(healMode_ = new QComboBox);
    // Les modes du Correcteur dans Photoshop
    const std::pair<QString, img::BlendMode> modes[] = {{tr("Normal"), img::BlendMode::Normal},       {tr("Produit"), img::BlendMode::Multiply},
                                                        {tr("Superposition"), img::BlendMode::Screen}, {tr("Obscurcir"), img::BlendMode::Darken},
                                                        {tr("Éclaircir"), img::BlendMode::Lighten},    {tr("Couleur"), img::BlendMode::Color},
                                                        {tr("Luminosité"), img::BlendMode::Luminosity}};
    for (const auto& [label, mode] : modes) {
        healMode_->addItem(label, static_cast<int>(mode));
        if (mode == img::BlendMode::Normal) healMode_->addItem(tr("Remplacer"), -1); // juste après Normal
    }
    l->addWidget(new QLabel(tr("Source :")));
    auto* sampled = sampledSource_ = new QRadioButton(tr("Échantillonnée"));
    sampled->setChecked(true);
    healPatternSource_ = new QRadioButton(tr("Motif"));
    healPatternSource_->setObjectName(QStringLiteral("healPatternSource"));
    l->addWidget(sampled);
    l->addWidget(healPatternSource_);
    l->addWidget(healPattern_ = patternButton());
    l->addWidget(healAligned_ = new QCheckBox(tr("Aligné")));
    l->addWidget(new QLabel(tr("Échantillon :")));
    l->addWidget(healSample_ = new QComboBox);
    healSample_->addItems({tr("Calque actif"), tr("Actif et inférieurs"), tr("Tous les calques")});
    l->addWidget(healIgnoreAdjustments_ = iconButton("ban", tr("Ignorer les calques de réglage lors de la correction"), true));
    healIgnoreAdjustments_->setCheckable(true);
    healPressure_ = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    healPressure_->setCheckable(true);
    angleField(l, [this] { return &tools_->heal.brush; });
    l->addWidget(healPressure_);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        HealSettings& h = tools_->heal;
        keepSize(h.brush, healSize_->value());
        keepPercent(h.brush.hardness, healHardness_->value());
        h.brush.pressureSize = healPressure_->isChecked();
        const int mode = healMode_->currentData().toInt();
        h.replace = mode < 0;
        h.brush.mode = mode < 0 ? img::BlendMode::Normal : static_cast<img::BlendMode>(mode);
        if (h.aligned != healAligned_->isChecked()) h.offset.reset();
        h.aligned = healAligned_->isChecked();
        h.sample = static_cast<CloneSample>(healSample_->currentIndex());
        healIgnoreAdjustments_->setEnabled(h.sample != CloneSample::Current);
        h.ignoreAdjustments = healIgnoreAdjustments_->isChecked();
        h.usePattern = healPatternSource_->isChecked();
        healPattern_->setVisible(h.usePattern);
        healPreset_->setText(QString::number(healSize_->value()));
        emit changed();
    };
    connect(healSize_, &QSlider::valueChanged, this, apply);
    connect(healHardness_, &QSlider::valueChanged, this, apply);
    connect(healPressure_, &QToolButton::toggled, this, apply);
    connect(healMode_, &QComboBox::currentIndexChanged, this, apply);
    connect(healSample_, &QComboBox::currentIndexChanged, this, apply);
    connect(healIgnoreAdjustments_, &QToolButton::toggled, this, apply);
    connect(healAligned_, &QCheckBox::toggled, this, apply);
    connect(healPatternSource_, &QRadioButton::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::redEyePage()
{
    // Comme Photoshop : Taille de la pupille, Quantité d'obscurcissement
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Taille de la pupille :")));
    l->addWidget(redEyePupil_ = percent(50));
    redEyePupil_->setMinimum(1);
    l->addWidget(new QLabel(tr("Quantité d'assombrissement :")));
    l->addWidget(redEyeDarken_ = percent(50));
    redEyeDarken_->setMinimum(1);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        tools_->redEye.pupil = redEyePupil_->value();
        tools_->redEye.darken = redEyeDarken_->value();
        emit changed();
    };
    connect(redEyePupil_, &QSpinBox::valueChanged, this, apply);
    connect(redEyeDarken_, &QSpinBox::valueChanged, this, apply);
    return w;
}

QWidget* OptionsBar::magicEraserPage()
{
    // Dans l'ordre de Photoshop : Tolérance, Lissage, Pixels contigus, Échantillonner tous les calques, Opacité
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Tolérance :")));
    magicTolerance_ = alertingField(32, 0, 255, {});
    l->addWidget(magicTolerance_);
    l->addWidget(magicAntialias_ = new QCheckBox(tr("Lissage")));
    l->addWidget(magicContiguous_ = new QCheckBox(tr("Pixels contigus")));
    l->addWidget(magicAllLayers_ = new QCheckBox(tr("Échantillonner tous les calques")));
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(magicOpacity_ = alertingField(100));
    magicOpacity_->setMinimum(1);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        MagicEraserSettings& m = tools_->magicEraser;
        m.tolerance = magicTolerance_->value();
        m.opacity = magicOpacity_->value();
        m.antialias = magicAntialias_->isChecked();
        m.contiguous = magicContiguous_->isChecked();
        m.allLayers = magicAllLayers_->isChecked();
        emit changed();
    };
    connect(magicTolerance_, &QSpinBox::valueChanged, this, apply);
    connect(magicOpacity_, &QSpinBox::valueChanged, this, apply);
    for (QCheckBox* c : {magicAntialias_, magicContiguous_, magicAllLayers_}) connect(c, &QCheckBox::toggled, this, apply);
    return w;
}

// Sélecteur de motif : la vignette du motif choisi ; un clic ouvre les motifs
QToolButton* OptionsBar::patternButton(bool stamp)
{
    auto* button = new QToolButton;
    button->setIconSize(QSize(24, 24));
    button->setPopupMode(QToolButton::InstantPopup);
    button->setToolTip(tr("Cliquez pour ouvrir le sélecteur de motif"));
    auto* menu = new QMenu(button);
    auto* picker = new PatternPicker;
    picker->setMinimumSize(240, 300);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(picker);
    menu->addAction(action);
    button->setMenu(menu);
    connect(picker, &PatternPicker::chosen, this, [this, menu, stamp](const img::Pattern& pattern) {
        if (stamp) tools_->patternStampPattern = pattern;
        else tools_->pattern = pattern;
        menu->close();
        refresh();
        emit changed();
    });
    patternButtons_.push_back({button, stamp});
    return button;
}

// Outil Annotation, dans l'ordre de Photoshop : Auteur, Couleur, Effacer tout, panneau Annotations
QWidget* OptionsBar::notePage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Auteur :")));
    noteAuthor_ = new QLineEdit;
    noteAuthor_->setObjectName(QStringLiteral("noteAuthor"));
    noteAuthor_->setFixedWidth(160);
    noteAuthor_->setText(tools_->noteAuthor);
    // Une note choisie : Entrée lui donne l'auteur tapé ; sinon, c'est celui des prochaines notes
    connect(noteAuthor_, &QLineEdit::textEdited, this, [this](const QString& t) { (tools_->noteShown ? tools_->noteShown->author : tools_->noteAuthor) = t; });
    connect(noteAuthor_, &QLineEdit::returnPressed, this, [this] {
        if (tools_->noteShown) emit noteAuthorEdited(noteAuthor_->text());
    });
    l->addWidget(noteAuthor_);
    l->addWidget(new QLabel(tr("Couleur :")));
    noteColor_ = new QToolButton;
    noteColor_->setToolTip(tr("Couleur de la note"));
    noteColor_->setFixedSize(22, 22);
    connect(noteColor_, &QToolButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(tools_->noteShown ? tools_->noteShown->color : tools_->noteColor, this, tr("Couleur de la note"));
        if (c.isValid()) pickNoteColor(c);
    });
    l->addWidget(noteColor_);
    auto* clear = new QPushButton(tr("Tout effacer"));
    clear->setObjectName(QStringLiteral("notesClearAll"));
    connect(clear, &QPushButton::clicked, this, &OptionsBar::notesClearAllRequested);
    l->addWidget(clear);
    notesPanelToggle_ = iconButton("sticky-note", tr("Afficher ou masquer le panneau Annotations"), true);
    notesPanelToggle_->setObjectName(QStringLiteral("notesPanelToggle"));
    notesPanelToggle_->setCheckable(true);
    connect(notesPanelToggle_, &QToolButton::clicked, this, &OptionsBar::notesPanelRequested);
    l->addWidget(notesPanelToggle_);
    l->addStretch();
    return w;
}

void OptionsBar::setNotesPanelVisible(bool visible)
{
    notesPanelToggle_->setChecked(visible);
}

void OptionsBar::setCloneSourceVisible(bool visible)
{
    for (auto* b : findChildren<QToolButton*>(QStringLiteral("cloneSourceToggle"))) b->setChecked(visible);
}

// La note choisie change de couleur ; sans elle, c'est la couleur des prochaines notes
void OptionsBar::pickNoteColor(const QColor& color)
{
    if (tools_->noteShown) {
        tools_->noteShown->color = color;
        emit noteColorEdited(color);
    } else {
        tools_->noteColor = color;
    }
    refresh();
}

// La note choisie montre son auteur et sa couleur ; nullptr rend les réglages de l'outil
void OptionsBar::showNote(const img::Note* note)
{
    if (!noteAuthor_) return;
    if (note) tools_->noteShown = ToolState::ShownNote{QString::fromStdString(note->author), QColor(note->color.r, note->color.g, note->color.b)};
    else tools_->noteShown.reset();
    const QString author = note ? tools_->noteShown->author : tools_->noteAuthor;
    if (noteAuthor_->text() != author) noteAuthor_->setText(author);
    refreshNoteColor();
}

void OptionsBar::refreshNoteColor()
{
    if (!noteColor_) return;
    const QColor c = tools_->noteShown ? tools_->noteShown->color : tools_->noteColor;
    noteColor_->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #222;").arg(c.name()));
}

// Outil Comptage, dans l'ordre de Photoshop : Nombre, groupe, visibilité, nouveau groupe, suppression, Effacer,
// couleur, Taille du repère, Taille de l'étiquette ; les réglages vont au document par MainWindow
QWidget* OptionsBar::countPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(countTotal_ = new QLabel);
    countTotal_->setObjectName(QStringLiteral("countTotal"));
    l->addWidget(separator());
    l->addWidget(countGroup_ = new QComboBox);
    countGroup_->setMinimumWidth(150);
    countGroup_->setObjectName(QStringLiteral("countGroup"));
    countVisible_ = iconButton("eye", tr("Afficher ou masquer le groupe de comptage"), true);
    l->addWidget(countVisible_);
    QToolButton* add = iconButton("folder", tr("Créer un groupe de comptage"), true);
    l->addWidget(add);
    countDelete_ = iconButton("trash-2", tr("Supprimer le groupe de comptage sélectionné"), true);
    l->addWidget(countDelete_);
    l->addWidget(countClear_ = new QPushButton(tr("Effacer")));
    countClear_->setObjectName(QStringLiteral("countClear"));
    countColor_ = new QToolButton;
    countColor_->setToolTip(tr("Couleur du groupe de comptage"));
    countColor_->setFixedSize(22, 22);
    l->addWidget(countColor_);
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Taille du marqueur :")));
    l->addWidget(countMarker_ = alertingField(1, 1, 10, {})); // (PhotoCraft #11768)
    countMarker_->setObjectName(QStringLiteral("countMarkerSize"));
    l->addWidget(new QLabel(tr("Taille des libellés :")));
    l->addWidget(countLabel_ = alertingField(8, 8, 72, tr(" pt")));
    countLabel_->setObjectName(QStringLiteral("countLabelSize"));
    l->addStretch();
    // Les groupes, puis « Renommer… » après un séparateur (comme Photoshop)
    connect(countGroup_, &QComboBox::activated, this, [this](int i) {
        if (countGroup_->itemData(i).toInt() < 0) {
            const QSignalBlocker b(countGroup_);
            countGroup_->setCurrentIndex(countIndex_);
            emit countRenameRequested();
            return;
        }
        emit countGroupChosen(i);
    });
    connect(countVisible_, &QToolButton::clicked, this, &OptionsBar::countVisibilityToggled);
    connect(add, &QToolButton::clicked, this, &OptionsBar::countNewGroupRequested);
    connect(countDelete_, &QToolButton::clicked, this, &OptionsBar::countDeleteGroupRequested);
    connect(countClear_, &QPushButton::clicked, this, &OptionsBar::countClearRequested);
    connect(countColor_, &QToolButton::clicked, this, &OptionsBar::countColorRequested);
    connect(countMarker_, &QSpinBox::editingFinished, this, [this] { emit countSizesEdited(countMarker_->value(), countLabel_->value()); });
    connect(countLabel_, &QSpinBox::editingFinished, this, [this] { emit countSizesEdited(countMarker_->value(), countLabel_->value()); });
    showCount(nullptr);
    return w;
}

void OptionsBar::showCount(const img::Document* doc)
{
    if (!countTotal_) return;
    const QSignalBlocker b1(countGroup_), b2(countMarker_), b3(countLabel_);
    countGroup_->clear();
    const img::CountGroup fresh = Session::countDefaults();
    const img::CountGroup* g = &fresh;
    int total = 0;
    if (doc && !doc->countGroups.empty()) {
        for (const auto& grp : doc->countGroups) {
            countGroup_->addItem(QString::fromStdString(grp.name));
            if (grp.visible || doc->countGroups.size() == 1) total += static_cast<int>(grp.points.size());
        }
        const int active = std::clamp(doc->activeCountGroup, 0, static_cast<int>(doc->countGroups.size()) - 1);
        countGroup_->insertSeparator(countGroup_->count());
        countGroup_->addItem(tr("Renommer..."), -1);
        countGroup_->setCurrentIndex(active);
        countIndex_ = active;
        g = &doc->countGroups[static_cast<size_t>(active)];
    } else {
        countGroup_->addItem(tr("Groupe de comptage 1"));
    }
    const bool groups = doc && !doc->countGroups.empty();
    // Plusieurs groupes : les marques visibles, puis entre parenthèses celles du groupe actif, 0 s'il est masqué (PhotoCraft #11764)
    const QString count = groups && doc->countGroups.size() > 1 ? QStringLiteral("%1 (%2)").arg(total).arg(g->visible ? g->points.size() : 0) : QString::number(total);
    countTotal_->setText(tr("Nombre : %1").arg(count));
    countGroup_->setEnabled(groups);
    countVisible_->setEnabled(groups);
    countVisible_->setIcon(icons::get(g->visible ? QStringLiteral("eye") : QStringLiteral("eye-off")));
    countDelete_->setEnabled(doc && doc->countGroups.size() >= 2);
    countClear_->setEnabled(groups && g->visible && !g->points.empty());
    countColor_->setEnabled(doc); // sans groupe, la couleur et les tailles créent le premier (PhotoCraft #33358)
    countColor_->setStyleSheet(QStringLiteral("background: rgb(%1, %2, %3); border: 1px solid #222;").arg(g->color.r).arg(g->color.g).arg(g->color.b));
    countMarker_->setValue(g->markerSize);
    countLabel_->setValue(g->labelSize);
    countMarker_->setEnabled(doc);
    countLabel_->setEnabled(doc);
}

// Sélection rapide, dans l'ordre de Photoshop : Nouvelle sélection, Ajouter, Soustraire ; forme ; « Échantillonner
// tous les calques », « Améliorer le contour » ; « Sélectionner le sujet », « Sélectionner et masquer… »
// Pinceau mélangeur, dans l'ordre de Photoshop : forme, panneau Formes, charge actuelle (et son menu), Charger et
// Nettoyer après chaque trait, combinaison, Humidité, Charge, Mélange, Flux, aérographe, lissage, Échantillonner tous
// les calques, pression
QWidget* OptionsBar::mixerPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(mixerPreset_ = presetButton(&mixerSize_, &mixerHardness_));
    l->addWidget(brushSettingsButton());
    mixerLoad_ = new QToolButton;
    mixerLoad_->setObjectName(QStringLiteral("mixerLoad"));
    mixerLoad_->setToolTip(tr("Charge actuelle de la forme"));
    mixerLoad_->setFixedSize(36, 22);
    mixerLoad_->setIconSize(QSize(18, 18));
    mixerLoad_->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(mixerLoad_);
    QAction* load = menu->addAction(tr("Charger la forme"));
    QAction* clean = menu->addAction(tr("Nettoyer la forme"));
    QAction* solid = menu->addAction(tr("Charger uniquement les couleurs unies"));
    solid->setObjectName(QStringLiteral("mixerSolidOnly"));
    solid->setCheckable(true);
    connect(solid, &QAction::toggled, this, [this](bool on) { tools_->mixerSolidOnly = on; });
    styleSyncs_.push_back([this, solid] { solid->setChecked(tools_->mixerSolidOnly); });
    mixerLoad_->setMenu(menu);
    connect(load, &QAction::triggered, this, [this] { emit mixerCommand(QStringLiteral("brush.mixer.load")); });
    connect(clean, &QAction::triggered, this, [this] { emit mixerCommand(QStringLiteral("brush.mixer.clean")); });
    l->addWidget(mixerLoad_);
    mixerLoadAfter_ = iconButton("paintbrush", tr("Charger la forme après chaque trait"), true);
    mixerCleanAfter_ = iconButton("eraser", tr("Nettoyer la forme après chaque trait"), true);
    for (QToolButton* b : {mixerLoadAfter_, mixerCleanAfter_}) {
        b->setCheckable(true);
        l->addWidget(b);
    }
    // Combinaisons utiles : Humidité, Charge et Mélange d'un coup (le Flux reste)
    const struct {
        QString name;
        int wet = -1, load = 0, mix = 0;
    } combinations[13] = {{tr("Personnalisé")},
                          {tr("Sec"), 0, 50, 0},
                          {tr("Sec, charge légère"), 0, 5, 0},
                          {tr("Sec, charge importante"), 0, 100, 0},
                          {tr("Humide"), 10, 5, 50},
                          {tr("Humide, mélange léger"), 10, 5, 0},
                          {tr("Humide, mélange important"), 10, 5, 100},
                          {tr("Mouillé"), 50, 50, 50},
                          {tr("Mouillé, mélange léger"), 50, 50, 0},
                          {tr("Mouillé, mélange important"), 50, 50, 100},
                          {tr("Très mouillé"), 100, 50, 50},
                          {tr("Très mouillé, mélange léger"), 100, 50, 0},
                          {tr("Très mouillé, mélange important"), 100, 50, 100}};
    auto* combination = new QComboBox;
    combination->setObjectName(QStringLiteral("mixerCombination"));
    combination->setToolTip(tr("Combinaisons utiles du pinceau mélangeur"));
    for (int i = 0; i < 13; ++i) {
        if (i % 3 == 1) combination->insertSeparator(combination->count());
        combination->addItem(combinations[i].name, QVariant::fromValue(QList<int>{i, combinations[i].wet, combinations[i].load, combinations[i].mix}));
    }
    connect(combination, &QComboBox::activated, this, [this, combination](int row) {
        const auto v = combination->itemData(row).value<QList<int>>();
        if (v.size() != 4) return;
        tools_->mixerCombination = v[0];
        if (v[1] >= 0) {
            tools_->mixer.wet = v[1] / 100.0f;
            tools_->mixer.load = v[2] / 100.0f;
            tools_->mixer.mix = v[3] / 100.0f;
        }
        refresh();
        emit changed();
    });
    styleSyncs_.push_back([this, combination] {
        const int n = std::clamp(tools_->mixerCombination, 0, 12);
        combination->setCurrentIndex(n + (n + 2) / 3); // les séparateurs comptent
    });
    l->addWidget(combination);
    const auto field = [&](const QString& label, const char* name) {
        l->addWidget(new QLabel(label));
        QSpinBox* spin = sliderField(50);
        spin->setObjectName(QLatin1String(name));
        l->addWidget(spin);
        return spin;
    };
    mixerWet_ = field(tr("Humidité :"), "mixerWet");
    mixerCharge_ = field(tr("Charge :"), "mixerCharge");
    mixerMix_ = field(tr("Mélange :"), "mixerMix");
    mixerFlow_ = field(tr("Flux :"), "mixerFlow");
    // Humidité et Mélange de 0 à 100 % ; Charge et Flux de 1 à 100 % (PhotoCraft #11951)
    for (QSpinBox* s : {mixerWet_, mixerMix_}) s->setMinimum(0);
    for (QSpinBox* s : {mixerCharge_, mixerFlow_}) s->setMinimum(1);
    const auto settings = [this] { return &tools_->mixerBrush; };
    l->addWidget(airbrushButton(settings));
    l->addWidget(new QLabel(tr("Lissage :")));
    smoothingControls(l, QStringLiteral("smoothing"), settings);
    angleField(l, settings);
    l->addWidget(mixerSampleAll_ = new QCheckBox(tr("Échantillonner tous les calques")));
    mixerPressureSize_ = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true); // PhotoCraft #11948
    mixerPressureSize_->setObjectName(QStringLiteral("mixerPressureSize"));
    mixerPressureSize_->setCheckable(true);
    l->addWidget(mixerPressureSize_);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        keepSize(tools_->mixerBrush, mixerSize_->value());
        keepPercent(tools_->mixerBrush.hardness, mixerHardness_->value());
        tools_->mixer.wet = mixerWet_->value() / 100.0f;
        tools_->mixer.load = mixerCharge_->value() / 100.0f;
        tools_->mixer.mix = mixerMix_->value() / 100.0f;
        keepPercent(tools_->mixer.flow, mixerFlow_->value());
        tools_->mixer.loadAfterStroke = mixerLoadAfter_->isChecked();
        tools_->mixer.cleanAfterStroke = mixerCleanAfter_->isChecked();
        tools_->mixerSampleAll = mixerSampleAll_->isChecked();
        tools_->mixerBrush.pressureSize = mixerPressureSize_->isChecked();
        mixerPreset_->setText(QString::number(mixerSize_->value()));
        emit changed();
    };
    connect(mixerSize_, &QSlider::valueChanged, this, apply);
    connect(mixerHardness_, &QSlider::valueChanged, this, apply);
    for (QSpinBox* spin : {mixerWet_, mixerCharge_, mixerMix_, mixerFlow_}) connect(spin, &QSpinBox::valueChanged, this, apply);
    for (QToolButton* b : {mixerLoadAfter_, mixerCleanAfter_}) connect(b, &QToolButton::toggled, this, apply);
    connect(mixerSampleAll_, &QCheckBox::toggled, this, apply);
    connect(mixerPressureSize_, &QToolButton::toggled, this, apply);
    return scrollableRow(w);
}

// Outil Plan de travail, dans l'ordre de Photoshop : Taille (tailles prédéfinies), L, H, Portrait, Paysage, « Ajouter
// un nouveau plan de travail », fond et engrenage. Ils règlent le plan choisi, ou sinon le prochain plan.
QWidget* OptionsBar::artboardPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Taille :")));
    artboardPreset_ = new QComboBox;
    artboardPreset_->setObjectName(QStringLiteral("artboardPreset"));
    artboardPreset_->addItem(tr("Personnalisé"), -1);
    for (size_t k = 0; k < img::artboardPresets().size(); ++k) artboardPreset_->addItem(QString::fromUtf8(img::artboardPresets()[k].name), static_cast<int>(k));
    l->addWidget(artboardPreset_);
    const auto side = [](const QString& name) {
        auto* sp = new QSpinBox;
        sp->setObjectName(name);
        sp->setRange(1, img::kMaxDocumentSide);
        sp->setSuffix(QStringLiteral(" px"));
        return sp;
    };
    l->addWidget(new QLabel(tr("L :")));
    l->addWidget(artboardWidth_ = side(QStringLiteral("artboardWidth")));
    l->addWidget(new QLabel(tr("H :")));
    l->addWidget(artboardHeight_ = side(QStringLiteral("artboardHeight")));
    auto* portrait = iconButton("rectangle-vertical", tr("Format portrait"), true);
    portrait->setObjectName(QStringLiteral("artboardPortrait"));
    auto* landscape = iconButton("rectangle-horizontal", tr("Format paysage"), true);
    landscape->setObjectName(QStringLiteral("artboardLandscape"));
    l->addWidget(portrait);
    l->addWidget(landscape);
    l->addWidget(separator());
    artboardAdd_ = iconButton("square-plus", tr("Ajouter un plan de travail"), true);
    artboardAdd_->setObjectName(QStringLiteral("artboardAdd"));
    artboardAdd_->setCheckable(true);
    l->addWidget(artboardAdd_);
    l->addWidget(separator());
    using Background = img::Artboard::Background;
    artboardBackground_ = new QComboBox;
    artboardBackground_->setObjectName(QStringLiteral("artboardBackground"));
    artboardBackground_->setAccessibleName(tr("Fond du plan de travail"));
    artboardBackground_->addItems({tr("Blanc"), tr("Noir"), tr("Transparent"), tr("Autre…")});
    l->addWidget(new QLabel(tr("Fond :")));
    l->addWidget(artboardBackground_);
    artboardColor_ = new QToolButton;
    artboardColor_->setObjectName(QStringLiteral("artboardBackgroundColor"));
    artboardColor_->setToolTip(tr("Couleur du fond du plan de travail"));
    l->addWidget(artboardColor_);
    const auto chooseBackground = [this](int index) {
        if (syncing_) return;
        auto& a = tools_->artboard;
        const auto background = static_cast<Background>(index);
        bool apply = true;
        if (background == Background::Custom) {
            // Les fonds nommés ne remplacent pas la dernière couleur choisie.
            const auto rgb = a.firstSelected && a.firstSelected->background == Background::Custom ? a.firstSelected->color : a.next.color;
            ColorPickerDialog picker(toolColor(rgb), this, tr("Sélecteur de couleurs (couleur du fond du plan de travail)"));
            picker.useLight();
            const QColor start = picker.color();
            if (picker.exec() != QDialog::Accepted) {
                refreshArtboardPage();
                return;
            }
            apply = picker.color() != start;
            a.next.color = toToolColor(picker.color());
        }
        a.next.background = background;
        if (apply) emit artboardBackgroundChosen();
        refreshArtboardPage();
    };
    connect(artboardBackground_, &QComboBox::activated, this, chooseBackground);
    connect(artboardColor_, &QToolButton::clicked, this, [chooseBackground] { chooseBackground(int(Background::Custom)); });
    l->addWidget(separator());
    // Dans PhotoCraft, seule l'imbrication automatique est activable (#18153, #18155).
    auto* gear = iconButton("settings", tr("Définir d'autres options du plan de travail"), true);
    gear->setObjectName(QStringLiteral("artboardOptions"));
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(gear);
    artboardAutoNest_ = menu->addAction(tr("Imbriquer les calques automatiquement"));
    artboardAutoNest_->setObjectName(QStringLiteral("artboardAutoNest"));
    artboardAutoNest_->setCheckable(true);
    connect(artboardAutoNest_, &QAction::triggered, this, [this](bool on) { tools_->artboard.autoNest = on; });
    for (const QString& label : {tr("Redimensionner le canevas automatiquement"),
                                 tr("Conserver la position relative lors de la réorganisation des calques"),
                                 tr("Réduire le canevas au contenu à l'enregistrement")}) {
        QAction* a = menu->addAction(label);
        a->setCheckable(true);
        a->setChecked(true);
        a->setEnabled(false);
    }
    gear->setMenu(menu);
    l->addWidget(gear);
    l->addStretch();
    const auto choose = [this](int width, int height, const QString& preset = {}) {
        if (syncing_) return;
        emit artboardSizeChosen(width, height, preset);
        refreshArtboardPage();
    };
    connect(artboardPreset_, &QComboBox::currentIndexChanged, this, [this, choose] {
        const int k = artboardPreset_->currentData().toInt();
        if (k < 0) return;
        const img::ArtboardPreset& p = img::artboardPresets()[static_cast<size_t>(k)];
        choose(p.width, p.height, QString::fromUtf8(p.name));
    });
    connect(artboardWidth_, &QSpinBox::editingFinished, this, [this, choose] { choose(artboardWidth_->value(), artboardHeight_->value()); });
    connect(artboardHeight_, &QSpinBox::editingFinished, this, [this, choose] { choose(artboardWidth_->value(), artboardHeight_->value()); });
    connect(portrait, &QToolButton::clicked, this, [this, choose] {
        const int a = artboardWidth_->value(), b = artboardHeight_->value();
        if (a > b) choose(b, a);
    });
    connect(landscape, &QToolButton::clicked, this, [this, choose] {
        const int a = artboardWidth_->value(), b = artboardHeight_->value();
        if (a < b) choose(b, a);
    });
    connect(artboardAdd_, &QToolButton::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->artboard.adding = on;
        emit changed();
    });
    return scrollableRow(w);
}

void OptionsBar::refreshArtboardPage()
{
    if (!artboardPage_) return;
    const auto& a = tools_->artboard;
    const QSize size = a.board.value_or(QSize(a.width, a.height));
    const bool was = syncing_;
    syncing_ = true;
    artboardWidth_->setValue(size.width());
    artboardHeight_->setValue(size.height());
    int preset = 0;
    for (size_t k = 0; k < img::artboardPresets().size(); ++k)
        if (img::artboardPresets()[k].width == size.width() && img::artboardPresets()[k].height == size.height()) preset = static_cast<int>(k) + 1;
    artboardPreset_->setCurrentIndex(preset);
    artboardAdd_->setChecked(a.adding);
    artboardAutoNest_->setChecked(a.autoNest);
    const auto& shown = a.firstSelected ? *a.firstSelected : a.next;
    artboardBackground_->setCurrentIndex(int(shown.background));
    artboardColor_->setIcon(artboardBackgroundIcon(shown));
    syncing_ = was;
}

// Outil Image, dans l'ordre de PhotoCraft : les cinq formes de cadre, côtés (Polygone), rayon des coins (Rectangle,
// Triangle, Polygone), rapport d'étoile (Polygone), forme personnalisée, puis le contour des nouveaux cadres : couleur
// (aucune au départ), épaisseur et alignement
QWidget* OptionsBar::framePage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    const char* icons[5] = {"square", "circle", "triangle", "pentagon", "shapes"};
    const QString tips[5] = {tr("Utiliser la souris pour créer un nouveau cadre rectangulaire"), tr("Utiliser la souris pour créer un nouveau cadre elliptique"),
                             tr("Utiliser la souris pour créer un nouveau cadre triangulaire"), tr("Utiliser la souris pour créer un nouveau cadre polygonal"),
                             tr("Utiliser la souris pour créer un nouveau cadre personnalisé")};
    for (int i = 0; i < 5; ++i) {
        QToolButton* b = frameShapes_[i] = iconButton(icons[i], tips[i], true);
        b->setObjectName(QStringLiteral("frameShape%1").arg(i));
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            tools_->frame.shape = i;
            refreshFramePage();
            emit changed();
        });
    }
    const auto box = [](QWidget* label, QWidget* field) {
        auto* b = new QWidget;
        auto* bl = new QHBoxLayout(b);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->addWidget(label);
        bl->addWidget(field);
        return b;
    };
    frameSides_ = new QSpinBox;
    frameSides_->setObjectName(QStringLiteral("frameSides"));
    frameSides_->setRange(3, 100);
    frameSides_->setToolTip(tr("Définir le nombre de côtés"));
    l->addWidget(frameSidesBox_ = box(new QLabel(QStringLiteral("#")), frameSides_));
    frameRadius_ = new QDoubleSpinBox;
    frameRadius_->setObjectName(QStringLiteral("frameRadius"));
    frameRadius_->setRange(0, 150000);
    frameRadius_->setDecimals(2);
    frameRadius_->setSuffix(tr(" px"));
    frameRadius_->setToolTip(tr("Définir le rayon des angles arrondis"));
    l->addWidget(frameRadiusBox_ = box(new QLabel(tr("Rayon :")), frameRadius_));
    frameStar_ = new QSpinBox;
    frameStar_->setObjectName(QStringLiteral("frameStarRatio"));
    frameStar_->setRange(1, 100);
    frameStar_->setSuffix(tr(" %"));
    l->addWidget(frameStarBox_ = box(new QLabel(tr("Proportion de l'étoile :")), frameStar_));
    frameSmooth_ = new QCheckBox(tr("Lisser les indentations en étoile"));
    frameSmooth_->setObjectName(QStringLiteral("frameSmoothIndents"));
    l->addWidget(frameSmooth_);
    frameCustom_ = new QToolButton;
    frameCustom_->setObjectName(QStringLiteral("frameCustomShape"));
    frameCustom_->setIconSize({28, 28});
    frameCustom_->setPopupMode(QToolButton::InstantPopup);
    {
        auto* menu = new QMenu(frameCustom_);
        auto* picker = new ShapePicker;
        addShapePicker(menu, picker);
        frameCustom_->setMenu(menu);
        connect(picker, &ShapePicker::chosen, this, [this, menu](const img::ShapePreset& shape) {
            tools_->frame.s.custom = shape;
            menu->close();
            refreshFramePage();
            emit changed();
        });
    }
    l->addWidget(frameCustomBox_ = box(new QLabel(tr("Forme :")), frameCustom_));
    l->addWidget(separator());
    frameStroke_ = new QToolButton;
    frameStroke_->setObjectName(QStringLiteral("frameStroke"));
    frameStroke_->setFixedSize(24, 20);
    frameStroke_->setToolTip(tr("Définir le type de contour du cadre"));
    frameStroke_->setPopupMode(QToolButton::InstantPopup);
    {
        auto* menu = new QMenu(frameStroke_);
        menu->addAction(tr("Aucune couleur"), this, [this] {
            if (const QColor own = std::exchange(tools_->frame.s.stroke, QColor()); own.isValid()) tools_->frame.keptStroke = own;
            refreshFramePage();
            emit changed();
        });
        const auto paint = [this](const QColor& c) {
            tools_->frame.s.stroke = c;
            refreshFramePage();
            emit changed();
        };
        menu->addAction(tr("Couleur…"), this, [this, paint] {
            const QColor start = tools_->frame.s.stroke.isValid() ? tools_->frame.s.stroke : tools_->frame.keptStroke;
            const QColor c = ColorPickerDialog::getColor(start, this, tr("Sélecteur de couleurs (Couleur du contour)"));
            if (c.isValid()) paint(c);
        });
        addSwatches(menu, paint);
        frameStroke_->setMenu(menu);
    }
    l->addWidget(frameStroke_);
    frameStrokeWidth_ = new QDoubleSpinBox;
    frameStrokeWidth_->setObjectName(QStringLiteral("frameStrokeWidth"));
    frameStrokeWidth_->setRange(0, 288);
    frameStrokeWidth_->setDecimals(2);
    frameStrokeWidth_->setSuffix(tr(" px"));
    frameStrokeWidth_->setToolTip(tr("Définir l'épaisseur du contour du cadre"));
    l->addWidget(frameStrokeWidth_);
    frameStrokeAlign_ = new QComboBox;
    frameStrokeAlign_->setObjectName(QStringLiteral("frameStrokeAlign"));
    frameStrokeAlign_->addItems({tr("Intérieur"), tr("Centre"), tr("Extérieur")});
    frameStrokeAlign_->setToolTip(tr("Définir le type d'alignement du contour"));
    l->addWidget(frameStrokeAlign_);
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        auto& f = tools_->frame;
        f.s.sides = frameSides_->value();
        f.radius = frameRadius_->value();
        f.s.starIndent = 100 - frameStar_->value();
        f.s.smoothIndents = frameSmooth_->isChecked();
        f.s.strokeWidth = frameStrokeWidth_->value();
        f.s.strokeAlign = static_cast<img::StrokeAlign>(frameStrokeAlign_->currentIndex());
        emit changed();
    };
    connect(frameSides_, &QSpinBox::valueChanged, this, apply);
    connect(frameRadius_, &QDoubleSpinBox::valueChanged, this, apply);
    connect(frameStar_, &QSpinBox::valueChanged, this, apply);
    connect(frameSmooth_, &QCheckBox::toggled, this, apply);
    connect(frameStrokeWidth_, &QDoubleSpinBox::valueChanged, this, apply);
    connect(frameStrokeAlign_, &QComboBox::currentIndexChanged, this, apply);
    return w;
}

void OptionsBar::refreshFramePage()
{
    if (!framePage_) return;
    const auto& f = tools_->frame;
    const bool was = syncing_;
    syncing_ = true;
    for (int i = 0; i < 5; ++i) frameShapes_[i]->setChecked(f.shape == i);
    frameSidesBox_->setVisible(f.shape == 3);
    frameStarBox_->setVisible(f.shape == 3);
    frameSmooth_->setVisible(f.shape == 3);
    frameSmooth_->setChecked(f.s.smoothIndents);
    frameRadiusBox_->setVisible(f.shape == 0 || f.shape == 2 || f.shape == 3);
    frameCustomBox_->setVisible(f.shape == 4);
    frameSides_->setValue(f.s.sides);
    frameRadius_->setValue(f.radius);
    frameStar_->setValue(static_cast<int>(std::lround(100 - f.s.starIndent)));
    frameStrokeWidth_->setValue(f.s.strokeWidth);
    frameStrokeAlign_->setCurrentIndex(static_cast<int>(f.s.strokeAlign));
    frameCustom_->setIcon(shapeIcon(ToolState::customShape(f.s).path, {28, 28}));
    // Contour : sa couleur, ou la case barrée de « Aucune couleur »
    if (f.s.stroke.isValid()) {
        frameStroke_->setIcon(QIcon());
        frameStroke_->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #888; }").arg(f.s.stroke.name()));
    } else {
        QPixmap none(20, 16);
        none.fill(Qt::white);
        QPainter painter(&none);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(220, 40, 40), 2));
        painter.drawLine(QPointF(1, 15), QPointF(19, 1));
        painter.end();
        frameStroke_->setIcon(QIcon(none));
        frameStroke_->setIconSize(none.size());
        frameStroke_->setStyleSheet(QStringLiteral("QToolButton { border: 1px solid #888; }"));
    }
    syncing_ = was;
}

// Pinceau de réglage, dans l'ordre de Photoshop (relevé par PhotoCraft) : Réglage, Soustraire et Ajouter, forme,
// pression pour la taille, « Choisir un objet », Incrustation, Opacité, pression pour l'opacité, Flux, aérographe
// Les deux barres partagent la liste et les commandes, y compris les couleurs d’ajout et de soustraction. Sur un calque de réglage
// masqué, celle des tâches a aussi Soustraire, Ajouter, l'incrustation et « Ajouter un nouveau réglage » (PhotoCraft #31781)
void OptionsBar::addAdjustmentBrushControls(CommandTaskBar* bar, bool masked)
{
    auto* kind = new QComboBox;
    kind->setObjectName("adjustmentTaskKind");
    kind->setAccessibleName(tr("Réglage :"));
    kind->setModel(adjBrushKind_->model());
    kind->setMaximumWidth(195);
    bar->addWidget(kind);
    connect(kind, &QComboBox::currentIndexChanged, adjBrushKind_, &QComboBox::setCurrentIndex);
    const auto button = [bar](const char* name, const char* icon, QAbstractButton* original, const QString& text = {}) {
        auto* b = bar->addText(text, QLatin1String(name), icon);
        b->setAccessibleName(original->toolTip());
        b->setToolTip(original->toolTip());
        b->setCheckable(true);
        if (text.isEmpty()) {
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setFixedWidth(28);
        }
        connect(b, &QToolButton::clicked, original, &QAbstractButton::click);
        return b;
    };
    auto* object = button("adjustmentTaskObject", "square-dashed-mouse-pointer", adjBrushChoose_, tr("Appliquer à l'objet")); // PhotoCraft #17621
    auto* sub = masked ? button("adjustmentTaskSubtract", "minus", adjBrushOps_[0]) : nullptr;
    auto* add = masked ? button("adjustmentTaskAdd", "plus", adjBrushOps_[1]) : nullptr;
    // Taille : son nom à l'écran, qui se glisse, et l'alerte d'un nombre hors plage, comme les champs de la barre d'options (#17621)
    auto* sizeName = new QLabel(tr("Taille :"));
    sizeName->setObjectName(QStringLiteral("adjustmentTaskSizeName"));
    bar->addWidget(sizeName);
    auto* size = alertingField(adjBrushSize_->value(), adjBrushSize_->minimum(), adjBrushSize_->maximum(), tr(" px"));
    size->setFixedWidth(78);
    size->setObjectName(QStringLiteral("adjustmentTaskSize"));
    sizeName->setBuddy(size);
    size->setAccessibleName(tr("Taille :"));
    size->setToolTip(tr("Taille"));
    size->setKeyboardTracking(false);
    bar->addWidget(size);
    connect(size, &QSpinBox::valueChanged, adjBrushSize_, &QSlider::setValue);
    auto* overlay = masked ? button("adjustmentTaskOverlay", "eye", adjBrushOverlay_) : nullptr;
    if (masked) {
        auto* fresh = bar->addText(tr("Ajouter un nouveau réglage"), QStringLiteral("adjustmentTaskNew"), "square-plus");
        auto* menu = new QMenu(fresh);
        for (const AdjustmentBrushEntry& e : adjustmentBrushEntries()) {
            const int entry = static_cast<int>(&e - adjustmentBrushEntries().data());
            QAction* a = menu->addAction(QCoreApplication::translate("Tools", e.label), this, [this, entry] { emit adjustmentLayerRequested(entry); });
            a->setData(entry);
            a->setCheckable(true);
            if (e.separatorAfter) menu->addSeparator();
        }
        // Grisés : les calques que le mode du document refuse ; coché : le réglage du calque actif
        connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            const img::Document* d = documentTarget_ ? &documentTarget_->doc() : nullptr;
            const img::Layer* active = d ? d->activeLayer() : nullptr;
            const int now = active && active->adjustment ? adjustmentBrushEntryOf(active->adjustment->kind) : -1;
            for (QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                const int entry = a->data().toInt();
                a->setChecked(entry == now);
                a->setEnabled(d && adjustmentBrushOffered(adjustmentBrushEntries()[static_cast<size_t>(entry)], d->color.format));
            }
        });
        fresh->setMenu(menu);
        fresh->setPopupMode(QToolButton::InstantPopup);
    }
    const auto sync = [this, kind, sub, add, object, overlay, size] {
        const QSignalBlocker block(kind), quiet(size);
        kind->setCurrentIndex(adjBrushKind_->currentIndex());
        size->setValue(adjBrushSize_->value());
        object->setChecked(tools_->adjustmentBrush.chooseObject);
        object->setEnabled(adjBrushChoose_->isEnabled());
        if (!sub) return;
        sub->setChecked(tools_->adjustmentBrush.subtract);
        add->setChecked(!tools_->adjustmentBrush.subtract && !tools_->adjustmentBrush.ownColor);
        overlay->setChecked(tools_->adjustmentBrush.overlay);
    };
    connect(this, &OptionsBar::changed, bar, sync);
    connect(this, &OptionsBar::adjustmentBrushRefreshed, bar, sync);
    if (masked) {
        connect(add, &QToolButton::clicked, bar, sync);
        connect(sub, &QToolButton::clicked, bar, sync);
    }
    sync();
}

QWidget* OptionsBar::adjustmentBrushPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Réglage :")));
    adjBrushKind_ = new QComboBox;
    adjBrushKind_->setObjectName(QStringLiteral("adjustmentBrushKind"));
    // Les rangs de la liste suivent ceux de adjustmentBrushEntries() : les séparateurs sont des éléments en plus
    for (const AdjustmentBrushEntry& e : adjustmentBrushEntries()) {
        adjBrushKind_->addItem(QCoreApplication::translate("Tools", e.label), static_cast<int>(&e - adjustmentBrushEntries().data()));
        if (!e.kind)
            if (auto* model = qobject_cast<QStandardItemModel*>(adjBrushKind_->model())) model->item(adjBrushKind_->count() - 1)->setEnabled(false);
        if (e.separatorAfter) adjBrushKind_->insertSeparator(adjBrushKind_->count());
    }
    l->addWidget(adjBrushKind_);
    connect(adjBrushKind_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        const QVariant entry = adjBrushKind_->currentData();
        if (!entry.isValid()) return;
        tools_->adjustmentBrush.entry = entry.toInt();
        if (documentTarget_) followAdjustmentLayer(*tools_, documentTarget_->doc().activeLayer(), documentTarget_->doc().color.format);
        emit changed();
    });
    const char* icons[2] = {"minus", "plus"};
    const QString tips[2] = {tr("Soustraire des zones du masque pour retirer le réglage de certaines zones de l'image"),
                             tr("Ajouter des zones au masque pour appliquer le réglage à davantage de zones de l'image")};
    const char* names[2] = {"adjustmentBrushSubtract", "adjustmentBrushAdd"};
    for (int i = 0; i < 2; ++i) {
        QToolButton* b = adjBrushOps_[i] = iconButton(icons[i], tips[i], true);
        b->setObjectName(QLatin1String(names[i]));
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            auto& ab = tools_->adjustmentBrush;
            // Sans masque à reprendre, Soustraire ne fait rien (PhotoCraft #31618)
            if (i == 0 && documentTarget_ && !adjustmentBrushInto(*tools_, documentTarget_->doc().activeLayer(), documentTarget_->doc().color.format)) {
                const QScopedValueRollback<bool> quiet(syncing_, true);
                adjBrushOps_[1]->setChecked(true);
                return;
            }
            ab.subtract = i == 0;
            ab.ownColor = false;
            // Les couleurs du trait suivent tout de suite, comme Photoshop
            tools_->foreground = ab.subtract ? QColor(Qt::black) : QColor(Qt::white);
            tools_->background = ab.subtract ? QColor(Qt::white) : QColor(Qt::black);
            emit colorsChanged();
            emit changed();
        });
    }
    l->addWidget(separator());
    l->addWidget(adjBrushPreset_ = presetButton(&adjBrushSize_, &adjBrushHardness_));
    l->addWidget(brushSettingsButton());
    adjBrushPressureSize_ = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    adjBrushPressureSize_->setCheckable(true);
    l->addWidget(adjBrushPressureSize_);
    l->addWidget(separator());
    adjBrushChoose_ = iconButton("square-dashed-mouse-pointer", tr("Choisir un objet et lui appliquer le réglage"), true);
    adjBrushChoose_->setObjectName(QStringLiteral("adjustmentBrushChooseObject"));
    adjBrushChoose_->setCheckable(true);
    l->addWidget(adjBrushChoose_);
    adjBrushOverlay_ = new QCheckBox(tr("Incrustation"));
    adjBrushOverlay_->setObjectName(QStringLiteral("adjustmentBrushOverlay"));
    adjBrushOverlay_->setToolTip(tr("Afficher ou masquer les zones peintes du masque"));
    l->addWidget(adjBrushOverlay_);
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(adjBrushOpacity_ = alertingField(100));
    adjBrushOpacity_->setMinimum(1);
    l->addWidget(pressureOpacityButton([this] { return &tools_->adjustmentBrush.brush; }));
    l->addWidget(new QLabel(tr("Flux :")));
    l->addWidget(adjBrushFlow_ = alertingField(100));
    adjBrushFlow_->setMinimum(1);
    l->addWidget(airbrushButton([this] { return &tools_->adjustmentBrush.brush; }));
    l->addStretch();
    const auto apply = [this] {
        if (syncing_) return;
        auto& ab = tools_->adjustmentBrush;
        keepSize(ab.brush, adjBrushSize_->value());
        keepPercent(ab.brush.hardness, adjBrushHardness_->value());
        ab.brush.pressureSize = adjBrushPressureSize_->isChecked();
        keepPercent(ab.brush.opacity, adjBrushOpacity_->value());
        keepPercent(ab.brush.flow, adjBrushFlow_->value());
        ab.chooseObject = adjBrushChoose_->isChecked();
        ab.overlay = adjBrushOverlay_->isChecked();
        adjBrushPreset_->setText(QString::number(adjBrushSize_->value()));
        emit changed();
    };
    connect(adjBrushSize_, &QSlider::valueChanged, this, apply);
    connect(adjBrushHardness_, &QSlider::valueChanged, this, apply);
    connect(adjBrushPressureSize_, &QToolButton::toggled, this, apply);
    connect(adjBrushChoose_, &QToolButton::toggled, this, apply);
    connect(adjBrushOverlay_, &QCheckBox::toggled, this, apply);
    connect(adjBrushOpacity_, &QSpinBox::valueChanged, this, apply);
    connect(adjBrushFlow_, &QSpinBox::valueChanged, this, apply);
    return w;
}

// Pinceau de sélection, dans l'ordre de PhotoCraft : Ajouter, Soustraire, Opacité, forme (taille et dureté),
// options de superposition
QWidget* OptionsBar::selectionBrushPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    const char* icons[2] = {"square-plus", "square-minus"};
    const QString tips[2] = {tr("Ajouter"), tr("Soustraction")};
    for (int i = 0; i < 2; ++i) {
        QToolButton* b = selBrushOps_[i] = iconButton(icons[i], tips[i], i == 0);
        b->setObjectName(i ? QStringLiteral("selectionBrushSubtract") : QStringLiteral("selectionBrushAdd"));
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            tools_->selectionBrush.subtract = i == 1;
            emit changed();
        });
    }
    l->addWidget(separator());
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(selBrushOpacity_ = sliderField(100));
    selBrushOpacity_->setMinimum(1);
    selBrushOpacity_->setObjectName(QStringLiteral("selectionBrushOpacity"));
    connect(selBrushOpacity_, &QSpinBox::valueChanged, this, [this](int v) {
        if (syncing_) return;
        tools_->selectionBrush.brush.opacity = v / 100.0f;
        emit changed();
    });
    l->addWidget(selBrushPreset_ = presetButton(&selBrushSize_, &selBrushHardness_));
    const auto apply = [this] {
        if (syncing_) return;
        keepSize(tools_->selectionBrush.brush, selBrushSize_->value());
        keepPercent(tools_->selectionBrush.brush.hardness, selBrushHardness_->value());
        selBrushPreset_->setText(QString::number(selBrushSize_->value()));
        emit changed();
    };
    connect(selBrushSize_, &QSlider::valueChanged, this, apply);
    connect(selBrushHardness_, &QSlider::valueChanged, this, apply);
    auto* gear = iconButton("settings", tr("Options de superposition"), true);
    gear->setObjectName(QStringLiteral("selectionBrushOverlay"));
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(gear);
    auto* box = new QWidget;
    auto* form = new QFormLayout(box);
    form->setContentsMargins(10, 6, 10, 6);
    selBrushColor_ = overlayColors(ToolState::SelectionBrushSettings::colors);
    selBrushColor_->setObjectName(QStringLiteral("selectionBrushColor"));
    form->addRow(tr("Couleur :"), selBrushColor_);
    connect(selBrushColor_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (syncing_ || index < 0) return;
        tools_->selectionBrush.overlayColor = index;
        emit changed();
    });
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(box);
    menu->addAction(action);
    gear->setMenu(menu);
    l->addWidget(gear);
    l->addStretch();
    return w;
}

QWidget* OptionsBar::quickSelectPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    const struct {
        const char* icon;
        QString tip;
        img::Mask::Op op;
    } ops[3] = {{"square", tr("Nouvelle sélection"), img::Mask::Op::Replace},
                {"square-plus", tr("Ajouter à la sélection"), img::Mask::Op::Add},
                {"square-minus", tr("Soustraire de la sélection"), img::Mask::Op::Subtract}};
    for (int i = 0; i < 3; ++i) {
        QToolButton* b = quickOps_[i] = iconButton(ops[i].icon, ops[i].tip, true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        const img::Mask::Op op = ops[i].op;
        connect(b, &QToolButton::toggled, this, [this, op](bool on) {
            if (syncing_ || !on) return;
            tools_->quick.op = op;
            emit changed();
        });
    }
    l->addWidget(separator());
    QSlider* hardness = nullptr;
    l->addWidget(quickPreset_ = presetButton(&quickSize_, &hardness));
    hardness->setEnabled(false); // la forme de la sélection rapide est toujours dure
    angleField(l, [this] { return &tools_->quick.brush; });
    l->addWidget(separator());
    l->addWidget(quickAllLayers_ = new QCheckBox(tr("Échantillonner tous les calques")));
    quickAllLayers_->setObjectName(QStringLiteral("quickAllLayers"));
    l->addWidget(quickEnhance_ = new QCheckBox(tr("Améliorer le contour")));
    quickEnhance_->setObjectName(QStringLiteral("quickEnhanceEdge"));
    l->addWidget(new QLabel(tr("Alt pour soustraire")));
    l->addWidget(separator());
    auto* subject = new QPushButton(tr("Sélectionner le sujet"));
    subject->setObjectName(QStringLiteral("selectSubject"));
    connect(subject, &QPushButton::clicked, this, &OptionsBar::subjectRequested);
    l->addWidget(subject);
    auto* refine = new QPushButton(tr("Sélectionner et masquer…"));
    refine->setObjectName(QStringLiteral("selectAndMask"));
    connect(refine, &QPushButton::clicked, this, &OptionsBar::selectAndMaskRequested);
    l->addWidget(refine);
    const auto apply = [this] {
        if (syncing_) return;
        keepSize(tools_->quick.brush, quickSize_->value());
        tools_->quick.allLayers = quickAllLayers_->isChecked();
        tools_->quick.enhanceEdge = quickEnhance_->isChecked();
        quickPreset_->setText(QString::number(quickSize_->value()));
        emit changed();
    };
    connect(quickSize_, &QSlider::valueChanged, this, apply);
    connect(quickAllLayers_, &QCheckBox::toggled, this, apply);
    connect(quickEnhance_, &QCheckBox::toggled, this, apply);
    return scrollableRow(w);
}

// Le menu ouvert au clavier rend Entrée au canevas à sa fermeture, sans activer la vignette survolée.
class OptionsBar::GradientMenu : public QMenu {
public:
    explicit GradientMenu(QWidget* parent) : QMenu(parent)
    {
        installEventFilter(this);
        connect(this, &QMenu::aboutToHide, this, [this] { atPointer = false; });
    }
    bool atPointer = false;

protected:
    bool eventFilter(QObject* obj, QEvent* e) override
    {
        if (atPointer && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress)) {
            const auto* key = static_cast<QKeyEvent*>(e);
            if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !(key->modifiers() & ~Qt::KeypadModifier)) {
                e->accept();
                if (e->type() == QEvent::KeyPress && !key->isAutoRepeat()) close();
                return true;
            }
        }
        return QMenu::eventFilter(obj, e);
    }
};

void OptionsBar::focusToolOpacity()
{
    QSpinBox* opacity = tools_->tool == Tool::Brush ? brush_.opacity : selBrushOpacity_;
    opacity->setFocus(Qt::ShortcutFocusReason);
    opacity->selectAll();
}

void OptionsBar::popupGradientPreset(QPoint globalPos)
{
    if (!gradientMenu_ || tools_->tool != Tool::Gradient) return;
    gradientMenu_->atPointer = true;
    gradientMenu_->popup(globalPos);
    gradientBox_->setFocus(Qt::PopupFocusReason);
}

QWidget* OptionsBar::gradientPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    // Première case : Dégradé (calque de remplissage retouché sur l'image) ou Dégradé classique (pixels peints), Dégradé
    // par défaut comme PhotoCraft (#12015)
    l->addWidget(gradientKind_ = new QComboBox);
    gradientKind_->setObjectName(QStringLiteral("gradientKind"));
    gradientKind_->setToolTip(tr("Mode de dégradé"));
    gradientKind_->addItem(tr("Dégradé"));
    gradientKind_->addItem(tr("Dégradé classique"));
    connect(gradientKind_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_ || gradientForced_) return;
        tools_->gradient.classic = i == 1;
        syncGradientCells();
        emit changed();
    });
    // Sélecteur de dégradé : l'aperçu du dégradé choisi ; la flèche ouvre les dégradés prédéfinis
    gradientPreview_ = new QToolButton;
    gradientPreview_->setObjectName(QStringLiteral("gradientPreview"));
    gradientPreview_->setIconSize(QSize(72, 16));
    // Un clic sur l'aperçu ouvre ou ferme le sélecteur, comme la flèche ; avec une touche, en Dégradé classique ou sur un
    // calque Dégradé, même masqué ou verrouillé, il ouvre l'éditeur (PhotoCraft #28938)
    gradientPreview_->setPopupMode(QToolButton::MenuButtonPopup);
    connect(gradientPreview_, &QToolButton::clicked, this, [this] {
        if (!tools_->gradient.classic && !gradientFillChosen_ && QGuiApplication::keyboardModifiers() == Qt::NoModifier) return gradientPreview_->showMenu();
        const img::GradientPreset before = tools_->gradient.preset;
        const auto edited = editGradient(window(), before, tools_->foreground, tools_->background);
        if (!edited) return;
        tools_->gradient.preset = *edited;
        refresh();
        emit changed();
    });
    auto* menu = gradientMenu_ = new GradientMenu(gradientPreview_);
    gradientPicker_ = new GradientPicker;
    gradientPicker_->installEventFilter(menu);
    gradientPicker_->setObjectName(QStringLiteral("gradientPicker"));
    gradientPicker_->setMinimumSize(260, 320);
    gradientBox_ = new GradientPickerBox(gradientPicker_, menu, QStringLiteral("gradientPickerView"), QStringLiteral("gradientPicker"), [this, menu] {
        menu->close();
        bool ok = false;
        const auto preset = tools_->gradient.preset;
        const QString name = QInputDialog::getText(window(), tr("Nom du dégradé"), tr("Nom :"), QLineEdit::Normal, QString::fromStdString(preset.name), &ok);
        if (ok && !name.trimmed().isEmpty()) gradientPicker_->showPreset(GradientStore::instance().add(preset, name));
    });
    if (auto* grid = gradientBox_->findChild<QAbstractItemView*>(QStringLiteral("presetGrid"))) grid->installEventFilter(menu);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(gradientBox_);
    menu->addAction(action);
    gradientPreview_->setMenu(menu);
    connect(gradientPicker_, &GradientPicker::chosen, this, [this, menu](const img::GradientPreset& preset) {
        tools_->gradient.preset = preset;
        menu->close();
        refresh();
        emit changed();
    });
    l->addWidget(gradientPreview_);
    l->addWidget(separator());
    const QString names[5] = {tr("Dégradé linéaire"), tr("Dégradé radial"), tr("Dégradé angulaire"), tr("Dégradé réfléchi"), tr("Dégradé en losange")};
    for (int i = 0; i < 5; ++i) {
        QToolButton* b = gradientTypes_[i] = new QToolButton;
        b->setObjectName(QStringLiteral("gradientStyle%1").arg(i));
        b->setIcon(gradientIcon(static_cast<img::GradientType>(i), Qt::black, Qt::white, QSize(18, 18)));
        b->setToolTip(names[i]);
        b->setAutoRaise(true);
        b->setCheckable(true);
        b->setAutoExclusive(true);
        l->addWidget(b);
        connect(b, &QToolButton::toggled, this, [this, i](bool on) {
            if (syncing_ || !on) return;
            tools_->gradient.type = static_cast<img::GradientType>(i);
            emit changed(); // le prochain dégradé seulement : le calque actif garde les siens (PhotoCraft #32948)
        });
    }
    l->addWidget(separator());
    l->addWidget(gradientModeLabel_ = new QLabel(tr("Mode :")));
    l->addWidget(gradientMode_ = new QComboBox);
    fillBlendModes(gradientMode_, true, false);
    l->addWidget(gradientOpacityLabel_ = new QLabel(tr("Opacité :")));
    l->addWidget(gradientOpacity_ = sliderField(100));
    gradientOpacity_->setObjectName(QStringLiteral("gradientOpacity"));
    l->addWidget(gradientReverse_ = new QCheckBox(tr("Inverser l'ordre")));
    l->addWidget(gradientDither_ = new QCheckBox(tr("Tramage")));
    gradientReverse_->setObjectName(QStringLiteral("gradientReverse"));
    gradientDither_->setObjectName(QStringLiteral("gradientDither"));
    l->addWidget(gradientTransparency_ = new QCheckBox(tr("Transparence")));
    gradientTransparency_->setObjectName(QStringLiteral("gradientTransparency"));
    // Méthode : l'interpolation, dans l'ordre de PhotoCraft (#12004)
    l->addWidget(new QLabel(tr("Méthode :")));
    l->addWidget(gradientMethod_ = new QComboBox);
    gradientMethod_->setObjectName(QStringLiteral("gradientMethod"));
    for (const auto& [m, name] : {std::pair{img::GradientMethod::Perceptual, tr("Perceptuelle")}, std::pair{img::GradientMethod::Linear, tr("Linéaire")},
                                  std::pair{img::GradientMethod::Classic, tr("Classique")}, std::pair{img::GradientMethod::Smooth, tr("Lisse")},
                                  std::pair{img::GradientMethod::Stripes, tr("Bandes")}})
        gradientMethod_->addItem(name, static_cast<int>(m));
    l->addStretch();

    const auto apply = [this] {
        if (syncing_) return;
        GradientSettings& g = tools_->gradient;
        g.mode = blendModeOf(gradientMode_);
        g.opacity = gradientOpacity_->value();
        g.reverse = gradientReverse_->isChecked();
        g.dither = gradientDither_->isChecked();
        g.transparency = gradientTransparency_->isChecked();
        g.method = static_cast<img::GradientMethod>(gradientMethod_->currentData().toInt());
        refresh();
        emit changed();
    };
    connect(gradientMode_, &QComboBox::currentIndexChanged, this, apply);
    connect(gradientOpacity_, &QSpinBox::valueChanged, this, apply);
    connect(gradientReverse_, &QCheckBox::toggled, this, apply);
    connect(gradientDither_, &QCheckBox::toggled, this, apply);
    connect(gradientTransparency_, &QCheckBox::toggled, this, apply);
    connect(gradientMethod_, &QComboBox::currentIndexChanged, this, apply);
    return scrollableRow(w);
}

// Cases du Dégradé selon le mode : Mode et Opacité pour le Dégradé classique ou un masque de fusion ciblé, Transparence
// pour le Dégradé classique seulement ; un calque Dégradé choisi se retouche en mode Dégradé, la case Mode le dit et
// reste grisée (PhotoCraft bar.rs, #12007, #12008, #12009)
void OptionsBar::syncGradientCells()
{
    if (!gradientKind_) return;
    const bool classic = tools_->gradient.classic && !gradientForced_;
    // En Dégradé classique, l'aperçu suit le champ Opacité (PhotoCraft #18644)
    img::GradientStops stops = tools_->gradientStops();
    if (classic)
        for (auto& stop : stops) stop.second[3] *= static_cast<float>(tools_->gradient.opacity) / 100;
    gradientPreview_->setIcon(gradientPresetIcon(stops, QSize(72, 16)));
    {
        const QSignalBlocker block(gradientKind_);
        gradientKind_->setCurrentIndex(classic ? 1 : 0);
    }
    gradientKind_->setEnabled(!gradientForced_);
    const bool blend = classic || gradientMaskControls_;
    for (QWidget* c : {gradientModeLabel_, static_cast<QWidget*>(gradientMode_), gradientOpacityLabel_, static_cast<QWidget*>(gradientOpacity_)})
        c->setVisible(blend);
    gradientTransparency_->setVisible(classic);
}

void OptionsBar::setGradientTarget(bool forced, bool maskControls, bool fillChosen)
{
    gradientFillChosen_ = fillChosen;
    if (forced == gradientForced_ && maskControls == gradientMaskControls_) return;
    gradientForced_ = forced;
    gradientMaskControls_ = maskControls;
    syncGradientCells();
}

// Les mêmes tailles sont proposées pour la pipette et la baguette. Leurs réglages sont indépendants.
QComboBox* OptionsBar::sampleSizeCombo(bool wand)
{
    auto* combo = new QComboBox;
    const std::pair<QString, int> sizes[] = {{tr("Échantillon ponctuel"), 1}, {tr("Moyenne 3 × 3"), 3},    {tr("Moyenne 5 × 5"), 5},
                                             {tr("Moyenne 11 × 11"), 11},     {tr("Moyenne 31 × 31"), 31}, {tr("Moyenne 51 × 51"), 51},
                                             {tr("Moyenne 101 × 101"), 101}};
    for (const auto& [label, size] : sizes) combo->addItem(label, size);
    if (wand) return combo; // appliqué avec les autres options de la Baguette magique
    connect(combo, &QComboBox::currentIndexChanged, this, [this, combo] {
        if (syncing_) return;
        tools_->eyedropperSize = combo->currentData().toInt();
        QComboBox* peer = combo == eyedropperSize_ ? samplerSize_ : eyedropperSize_;
        if (peer) {
            const QSignalBlocker block(peer);
            peer->setCurrentIndex(combo->currentIndex());
        }
        emit changed();
    });
    return combo;
}

QWidget* OptionsBar::colorSamplerPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Taille de l'échantillon :")));
    l->addWidget(samplerSize_ = sampleSizeCombo());
    samplerSize_->setObjectName(QStringLiteral("samplerSize"));
    auto* clear = new QPushButton(tr("Tout effacer"));
    connect(clear, &QPushButton::clicked, this, &OptionsBar::clearSamplersRequested);
    l->addWidget(clear);
    l->addStretch();
    return w;
}

QWidget* OptionsBar::eyedropperPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Taille :")));
    l->addWidget(eyedropperSize_ = sampleSizeCombo());
    eyedropperSize_->setObjectName(QStringLiteral("eyedropperSize"));
    l->addWidget(new QLabel(tr("Échantillon :")));
    eyedropperLayers_ = new QComboBox;
    eyedropperLayers_->setObjectName(QStringLiteral("eyedropperLayers"));
    using From = img::SampleLayers;
    for (const auto& [label, which] : {std::pair{tr("Calque actif"), From::Current}, std::pair{tr("Actif et inférieurs"), From::CurrentAndBelow},
                                       std::pair{tr("Tous les calques"), From::All}, std::pair{tr("Tous les calques sans réglage"), From::AllNoAdjustments},
                                       std::pair{tr("Actif et inférieurs sans réglage"), From::CurrentAndBelowNoAdjustments}})
        eyedropperLayers_->addItem(label, static_cast<int>(which));
    connect(eyedropperLayers_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        tools_->eyedropperLayers = validSampleLayers(eyedropperLayers_->currentData().toInt());
        emit changed();
    });
    l->addWidget(eyedropperLayers_);
    auto* ring = new QCheckBox(tr("Afficher l'anneau d'échantillonnage"));
    ring->setObjectName(QStringLiteral("samplingRing"));
    ring->setToolTip(tr("Tant que le bouton est enfoncé, un anneau montre la couleur prélevée au-dessus de celle qu'elle remplace."));
    connect(ring, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->samplingRing = on;
        emit changed();
    });
    viewChecks_.emplace_back(ring, &ToolState::samplingRing);
    l->addWidget(ring);
    l->addStretch();
    return w;
}

// Rotation de l'affichage, dans l'ordre de Photoshop : angle, « Réinitialiser la vue », « Pivoter toutes les fenêtres »
QWidget* OptionsBar::rotateViewPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Angle de rotation :")));
    rotateAngle_ = new QDoubleSpinBox;
    rotateAngle_->setObjectName(QStringLiteral("viewAngle"));
    rotateAngle_->setRange(-180, 180);
    rotateAngle_->setDecimals(0);
    rotateAngle_->setSuffix(QStringLiteral("°"));
    rotateAngle_->setWrapping(true);
    rotateAngle_->setKeyboardTracking(false);
    l->addWidget(rotateAngle_);
    // Le cadran montre où pointe le haut de l'image ; le glisser le suit, même hors du cadran (PhotoCraft #19013)
    rotateDial_ = new AngleDial;
    rotateDial_->setObjectName(QStringLiteral("viewAngleDial"));
    rotateDial_->setCompass(true);
    rotateDial_->setFixedSize(26, 26);
    rotateDial_->setToolTip(tr("Définir l'angle de rotation de l'affichage"));
    connect(rotateDial_, &AngleDial::moved, this, &OptionsBar::viewAngleRequested);
    l->addWidget(rotateDial_);
    auto* reset = new QPushButton(tr("Réinitialiser la vue"));
    l->addWidget(reset);
    l->addWidget(rotateAll_ = new QCheckBox(tr("Pivoter toutes les fenêtres")));
    l->addStretch();
    connect(rotateAngle_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!syncing_) emit viewAngleRequested(v);
    });
    connect(reset, &QPushButton::clicked, this, [this] { emit viewAngleRequested(0); });
    connect(rotateAll_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        tools_->rotateAll = on;
        emit changed();
    });
    return w;
}

void OptionsBar::setViewAngle(double degrees)
{
    const bool was = syncing_;
    syncing_ = true;
    rotateAngle_->setValue(std::round(degrees));
    rotateDial_->setAngle(std::round(degrees));
    syncing_ = was;
}

QWidget* OptionsBar::viewPage(bool zoomTool)
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    if (zoomTool) {
        zoomIn_ = iconButton("zoom-in", tr("Zoom avant"), true);
        zoomOut_ = iconButton("zoom-out", tr("Zoom arrière"), true);
        for (QToolButton* b : {zoomIn_, zoomOut_}) {
            b->setCheckable(true);
            b->setAutoExclusive(true);
            l->addWidget(b);
        }
        connect(zoomOut_, &QToolButton::toggled, this, [this](bool out) {
            if (syncing_) return;
            tools_->zoomOut = out;
            emit changed();
        });
    }
    const auto check = [&](const QString& text, const char* name, bool ToolState::*setting, const QString& tip = {}) {
        auto* c = new QCheckBox(text);
        c->setObjectName(QLatin1String(name));
        c->setToolTip(tip);
        c->setChecked(tools_->*setting);
        connect(c, &QCheckBox::toggled, this, [this, setting](bool on) {
            if (syncing_) return;
            tools_->*setting = on;
            emit changed();
        });
        viewChecks_.emplace_back(c, setting);
        l->addWidget(c);
    };
    if (zoomTool) {
        check(tr("Redimensionner les fenêtres"), "zoomResizeWindows", &ToolState::zoomResizeWindows, tr("Redimensionner les fenêtres quand l'outil Zoom change le zoom"));
        check(tr("Zoom toutes fenêtres"), "zoomAllWindows", &ToolState::zoomAllWindows);
        check(tr("Zoom par glissement"), "zoomScrubby", &ToolState::zoomScrubby, tr("Cliquer et tirer vers la gauche ou la droite pour changer le zoom"));
    } else {
        check(tr("Faire défiler toutes les fenêtres"), "handScrollAll", &ToolState::handScrollAll);
    }
    auto* actual = new QPushButton(QStringLiteral("100 %"));
    auto* fit = new QPushButton(tr("Adapter à l'écran"));
    auto* fill = new QPushButton(tr("Remplir l'écran"));
    actual->setToolTip(tr("Afficher la fenêtre active à 1:1")); // PhotoCraft #12068
    fit->setToolTip(tr("Afficher toute l'image dans la fenêtre active"));
    fill->setToolTip(tr("Remplir la fenêtre active avec l'image"));
    connect(actual, &QPushButton::clicked, this, &OptionsBar::zoomActualRequested);
    connect(fit, &QPushButton::clicked, this, &OptionsBar::fitOnScreenRequested);
    connect(fill, &QPushButton::clicked, this, &OptionsBar::fillScreenRequested);
    l->addWidget(actual);
    l->addWidget(fit);
    l->addWidget(fill);
    l->addStretch();
    return w;
}

void OptionsBar::syncBrush(BrushPage& page)
{
    const img::BrushSettings& b = *page.settings;
    page.size->setValue(static_cast<int>(std::lround(b.size)));
    page.hardness->setValue(static_cast<int>(std::lround(b.hardness * 100)));
    page.opacity->setValue(static_cast<int>(std::lround(b.opacity * 100)));
    page.flow->setValue(static_cast<int>(std::lround(b.flow * 100)));
    page.pressureSize->setChecked(b.pressureSize);
    page.preset->setText(QString::number(page.size->value()));
    if (page.mode) selectBlendMode(page.mode, &page == &brush_ && tools_->erasesByKey() ? img::BlendMode::Clear : b.mode);
    if (&page == &pencil_) showPencilMode();
    if (&page == &artHistory_) showArtHistoryMode();
    if (page.eraserMode) {
        page.eraserMode->setCurrentIndex(static_cast<int>(tools_->eraserMode));
        const bool block = tools_->eraserMode == EraserMode::Block;
        page.opacity->setEnabled(!block);
        page.flow->setEnabled(!block);
    }
    if (page.autoErase) page.autoErase->setChecked(tools_->autoErase);
    if (page.eraseHistory) page.eraseHistory->setChecked(page.showsHistory && tools_->eraseToHistory);
    if (page.aligned) {
        page.aligned->setChecked(tools_->patternAligned);
        page.impressionist->setChecked(tools_->patternImpressionist);
        page.patternScale->setValue(tools_->patternScale);
        page.patternAngle->setValue(tools_->patternAngle);
    }
    if (page.artStyle) {
        page.artStyle->setCurrentIndex(static_cast<int>(tools_->artStyle));
        page.artArea->setValue(tools_->artArea);
        page.artTolerance->setValue(tools_->artTolerance);
    }
}

bool OptionsBar::pencilShowsNormal() const
{
    const img::BlendMode m = tools_->pencil.mode;
    return !pencilTransparency_ && (m == img::BlendMode::Behind || m == img::BlendMode::Clear);
}

QComboBox* OptionsBar::blendModeCombo() const
{
    switch (tools_->tool) {
    case Tool::Brush: return brush_.mode;
    case Tool::Pencil: return pencil_.mode;
    case Tool::HistoryBrush: return history_.mode;
    case Tool::PatternStamp: return patternStamp_.mode;
    case Tool::CloneStamp: return cloneMode_;
    case Tool::Healing: return healMode_;
    case Tool::PaintBucket: return bucketMode_;
    case Tool::Gradient: return gradientMode_;
    default: return nullptr;
    }
}

// Le menu de PhotoCraft (28185d6dc3) reprend la liste de la barre d'options, ses lignes grisées comprises
bool OptionsBar::popupPaintModes(QPoint globalPos, bool marked)
{
    const Tool t = tools_->tool;
    QComboBox* combo = blendModeCombo();
    bool edits = t != Tool::Healing && t != Tool::PaintBucket && t != Tool::Gradient && t != Tool::Eraser;
    switch (t) {
    case Tool::Eraser: combo = eraser_.eraserMode; break;
    case Tool::Dodge: case Tool::Burn: case Tool::Sponge:
        for (const RetouchPage& page : retouch_)
            if (page.tool == t && page.widget) combo = t == Tool::Sponge ? page.spongeMode : page.range;
        break;
    case Tool::MixerBrush: case Tool::ColorReplacement: case Tool::BackgroundEraser: case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: break;
    default: if (!combo) return false;
    }
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("paintModeMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (edits) {
        connect(menu->addAction(tr("Modifier la forme…")), &QAction::triggered, this, [this, globalPos] {
            QTimer::singleShot(0, this, [this, globalPos] { popupBrushPreset(globalPos); }); // une fois ce menu fermé
        });
        menu->addSeparator();
    }
    const auto* model = combo ? qobject_cast<const QStandardItemModel*>(combo->model()) : nullptr;
    for (int i = 0; combo && i < combo->count(); ++i) {
        if (combo->itemText(i).isEmpty()) {
            menu->addSeparator();
            continue;
        }
        QAction* a = menu->addAction(combo->itemText(i), combo, [combo, i] { combo->setCurrentIndex(i); });
        a->setCheckable(marked);
        a->setChecked(marked && i == combo->currentIndex());
        if (const QStandardItem* item = model ? model->item(i) : nullptr) a->setEnabled(item->isEnabled());
    }
    menu->popup(globalPos);
    return true;
}

void OptionsBar::pickBlendMode(int step, img::BlendMode mode)
{
    QComboBox* combo = blendModeCombo();
    // Le menu fait le reste. Un mode gardé mais montré Normal le reste avec la touche de Normal (PhotoCraft #28571)
    if (const int row = combo ? blendRow(combo, step, mode) : -1; row >= 0) combo->setCurrentIndex(row);
}

void OptionsBar::showPencilMode()
{
    if (!pencil_.mode) return;
    const QSignalBlocker block(pencil_.mode);
    selectBlendMode(pencil_.mode, tools_->erasesByKey() ? img::BlendMode::Clear : pencilShowsNormal() ? img::BlendMode::Normal : tools_->pencil.mode);
}

// Les deux outils partagent les noms et l'ordre des couleurs, mais leurs teintes diffèrent.
QComboBox* OptionsBar::overlayColors(const std::array<QRgb, 13>& colors)
{
    auto* combo = new QComboBox;
    const QStringList names{tr("Bleu"), tr("Vert"), tr("Chartreuse"), tr("Jaune"), tr("Orange"), tr("Rouge"), tr("Magenta"),
                            tr("Violet"), tr("Indigo"), tr("Fuchsia"), tr("Vert d'eau"), tr("Blanc"), tr("Noir")};
    for (int i = 0; i < names.size(); ++i) {
        QPixmap swatch(14, 14);
        swatch.fill(QColor::fromRgb(colors[static_cast<size_t>(i)]));
        combo->addItem(QIcon(swatch), names[i]);
    }
    return combo;
}

void OptionsBar::showArtHistoryMode()
{
    auto* box = artHistory_.mode;
    const QSignalBlocker block(box);
    auto* model = qobject_cast<QStandardItemModel*>(box->model());
    if (model) {
        for (int i = 1; i < model->rowCount(); ++i) {
            const auto mode = static_cast<img::BlendMode>(box->itemData(i).toInt());
            model->item(i)->setEnabled(documentTarget_ && documentTarget_->artHistoryModeAllowed(mode));
        }
    }
    nameNormalMode(box, true); // PhotoCraft #18509
    const int row = box->findData(static_cast<int>(tools_->artHistoryBrush.mode));
    box->setCurrentIndex(row > 0 && model && model->item(row)->isEnabled() ? row : 0);
}

// Liste « Réglage » : les entrées que le mode du document n'a pas sont grisées. Un choix grisé reste le choix : la liste
// montre la première entrée proposée, ou le choix lui-même quand l'outil refuse de peindre avec (PhotoCraft #25443).
// Sans document, comme en RVB 8 bits.
void OptionsBar::showAdjustmentBrushKinds()
{
    if (!adjBrushKind_) return;
    const QSignalBlocker block(adjBrushKind_);
    const img::PixelFormat f = documentTarget_ ? documentTarget_->doc().color.format : img::PixelFormat{};
    const auto& entries = adjustmentBrushEntries();
    if (auto* model = qobject_cast<QStandardItemModel*>(adjBrushKind_->model()))
        for (int i = 0; i < model->rowCount(); ++i) {
            const QVariant entry = adjBrushKind_->itemData(i);
            if (entry.isValid()) model->item(i)->setEnabled(adjustmentBrushOffered(entries[static_cast<size_t>(entry.toInt())], f));
        }
    const int stored = tools_->adjustmentBrush.entry;
    const bool kept = stored >= 0 && stored < static_cast<int>(entries.size()) && adjustmentBrushUnavailable(entries[static_cast<size_t>(stored)], f);
    const int row = adjBrushKind_->findData(kept ? stored : adjustmentBrushEntryIn(stored, f));
    if (row == adjBrushKind_->currentIndex()) return;
    adjBrushKind_->setCurrentIndex(row);
    emit adjustmentBrushRefreshed(); // la barre des tâches contextuelle montre la même entrée
}

bool OptionsBar::updateDocumentUnits()
{
    const auto* session = documentTarget_.data();
    const auto bounds = session ? session->doc().bounds() : img::Rect{0, 0, 1, 1};
    const QSize size(std::max(1, bounds.w), std::max(1, bounds.h));
    const double dpi = session ? std::max(1., double(session->doc().resolution)) : 72.;
    if (size == documentSize_ && dpi == documentDpi_) return false;
    documentSize_ = size;
    documentDpi_ = dpi;
    return true;
}

void OptionsBar::setRulerUnit(int unit)
{
    const QSignalBlocker x(transformX_), y(transformY_);
    for (QDoubleSpinBox* f : {transformX_, transformY_}) static_cast<UnitSpin*>(f)->setUnit(unit);
}

// L et H de la transformation : en % de la boîte, ou sa taille dans l'unité choisie
void OptionsBar::showTransformUnits()
{
    const QSignalBlocker w(transformW_), h(transformH_);
    for (const bool across : {true, false}) {
        auto* f = static_cast<UnitSpin*>(across ? transformW_ : transformH_);
        const std::function<double()> size = [this, across] { return across ? tools_->transform.box.width() : tools_->transform.box.height(); };
        const bool percent = transformSizeUnit_ == 6;
        f->side = percent ? size : std::function<double()>();
        f->whole = percent ? std::function<double()>() : size;
        f->setUnit(transformSizeUnit_);
        f->setFixedWidth(percent ? 68 : 84);
    }
}

void OptionsBar::setDocumentTarget(Session* session)
{
    // Un document qui devient actif et n'a pas le mode du Dégradé classique le remet à Normal, pour de bon (PhotoCraft #17543)
    if (session && session != documentTarget_ && modeGreyed(session->doc().color.format, tools_->gradient.mode)) {
        tools_->gradient.mode = img::BlendMode::Normal;
        const QSignalBlocker block(gradientMode_);
        selectBlendMode(gradientMode_, img::BlendMode::Normal);
    }
    documentTarget_ = session;
    if (const bool into = session && session->alphaTarget() >= 0; into != std::exchange(intoChannel_, into) && ToolState::shapeTool(tools_->tool)) refresh();
    if (updateDocumentUnits() && syncMarquee_ && tools_->marquee()) syncMarquee_();
    showArtHistoryMode();
    showAdjustmentBrushKinds();
    // « Choisir un objet » demande un calque actif ; sans lui, il s'éteint et un trait peint un nouveau calque (PhotoCraft #28456)
    const bool choose = !session || session->doc().hasActive();
    if (adjBrushChoose_->isEnabled() != choose || (!choose && tools_->adjustmentBrush.chooseObject)) {
        adjBrushChoose_->setEnabled(choose);
        if (!choose) adjBrushChoose_->setChecked(false);
        if (!choose) tools_->adjustmentBrush.chooseObject = false;
        emit adjustmentBrushRefreshed();
    }
    if (tools_->tool == Tool::MixerBrush) refreshMixerLoad();
}

void OptionsBar::loadMixer(bool clean)
{
    if (clean) tools_->mixerState.cleanBrush();
    else tools_->mixerState.load(mixerForeground());
    tools_->mixerState.color = mixerForeground();
    refresh();
}

std::array<float, 4> OptionsBar::mixerForeground() const
{
    const auto fg = toToolColor(tools_->foreground);
    if (documentTarget_) return documentTarget_->mixerColor(fg);
    return {fg.r / 255.f, fg.g / 255.f, fg.b / 255.f, 1};
}

// Charge actuelle (PhotoCraft, paint::mixer_load). La vignette montre ce que portera le prochain
// trait, y compris les détails et la transparence d'une charge prélevée sur l'image.
void OptionsBar::refreshMixerLoad()
{
    const auto& m = tools_->mixerState;
    const auto fg = mixerForeground();
    const bool same = m.color == fg;
    const auto next = same ? m.reservoir : std::optional(fg);
    const bool linear = documentTarget_ && !documentTarget_->grayTarget() && img::linearLight(documentTarget_->doc().color.format);
    const auto rgba = [linear](const std::array<float, 4>& c) {
        const auto byte = [](float x) { return static_cast<int>(std::lround(255 * std::clamp(x, 0.f, 1.f))); };
        const auto rgb = [&](float x) { return byte(linear ? img::linearToSrgb(x) : x); };
        return qRgba(rgb(c[0]), rgb(c[1]), rgb(c[2]), byte(c[3]));
    };
    QImage swatch(64, 64, QImage::Format_ARGB32);
    if (next && same && m.tip.size() == 64 * 64) {
        for (int y = 0; y < 64; ++y) {
            auto* row = reinterpret_cast<QRgb*>(swatch.scanLine(y));
            for (int x = 0; x < 64; ++x) row[x] = rgba(m.tip[static_cast<size_t>(y) * 64 + x]);
        }
    } else if (next) swatch.fill(rgba(*next));
    else {
        swatch.fill(Qt::white);
        QPainter p(&swatch);
        p.setPen(QPen(QColor(204, 0, 0), 5));
        p.drawLine(0, 63, 63, 0);
    }
    mixerLoad_->setIcon(QIcon(QPixmap::fromImage(swatch)));
}

// Modes que le Crayon perd selon ce qu'il peint, relevés pour ces seuls formats et couches (PhotoCraft #28559, #28570)
static std::vector<img::BlendMode> pencilGreyedModes(const Session& s)
{
    using enum img::BlendMode;
    static const std::vector<img::BlendMode> mask{DarkerColor, LighterColor, Hue, Saturation, Color, Luminosity, Behind, Clear};
    static const std::vector<img::BlendMode> lab{Darken, ColorBurn, Lighten, ColorDodge, Difference, Exclusion, Subtract, Divide};
    static const std::vector<img::BlendMode> light{ColorBurn, LinearBurn, Screen, ColorDodge, Overlay, SoftLight, HardLight, VividLight, LinearLight, PinLight, HardMix, Exclusion};
    const img::PixelFormat f = s.doc().color.format;
    const bool alpha = s.alphaTarget() >= 0 && !s.inQuickMask(), onMask = s.grayTarget() && s.alphaTarget() < 0;
    const bool pixels = !s.grayTarget() && !s.colorsTargeted() && s.alphaTarget() < 0;
    const uint8_t colors = !s.grayTarget() && s.colorsTargeted() ? s.colorTarget() : uint8_t(0);
    const int count = std::popcount(colors);
    bool limited = false;
    const std::vector<img::BlendMode>* also = nullptr;
    if (f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::U8) limited = !pixels;
    else if (f.mode == img::ColorMode::Cmyk && f.sample == img::SampleType::U8) limited = onMask || count == 2;
    else if (f.mode == img::ColorMode::Lab && f.sample == img::SampleType::U8) {
        limited = onMask || colors == 1 || colors == 6;
        if (pixels || colors == 6) also = &lab; // a et b
    } else if (f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::F32 && (onMask || count == 2 || alpha)) limited = true, also = &light;
    else if (f.mode == img::ColorMode::Grayscale && f.sample == img::SampleType::U8) limited = pixels;
    else if (f.mode == img::ColorMode::Grayscale && f.sample == img::SampleType::F32 && (onMask || pixels)) limited = true, also = &light;
    std::vector<img::BlendMode> out = limited ? mask : std::vector<img::BlendMode>();
    if (pixels) std::erase_if(out, [](img::BlendMode m) { return m == Behind || m == Clear; });
    if (also) out.insert(out.end(), also->begin(), also->end());
    return out;
}

// Un document RVB 32 bits retire au Pinceau et au Crayon les modes que lui retire aussi un calque, et Derrière et Effacer, que
// le Crayon garde sur les pixels d'un calque (PhotoCraft #11815, #28568). Le mode déjà choisi reste montré et se peint
static bool greyInRgb32(QComboBox* combo, const Session& s, bool pencil)
{
    using enum img::BlendMode;
    if (s.doc().color.format.mode != img::ColorMode::Rgb || s.doc().color.format.sample != img::SampleType::F32) return false;
    const bool pixels = !s.grayTarget() && !s.colorsTargeted() && s.alphaTarget() < 0, kept = pencil && pixels;
    auto* model = qobject_cast<QStandardItemModel*>(combo->model());
    for (const img::BlendMode m : {ColorBurn, LinearBurn, Screen, ColorDodge, Overlay, SoftLight, HardLight, VividLight, LinearLight, PinLight, HardMix, Exclusion, Behind, Clear})
        if (!(kept && (m == Behind || m == Clear)))
            if (auto* item = model ? model->item(combo->findData(static_cast<int>(m))) : nullptr) item->setEnabled(false);
    return !kept;
}

// Sur une encre d'un Multicouche ou un ton direct d'un document RVB, le Pinceau perd les huit modes qui demandent de la couleur ou
// de la transparence ; les tons directs des autres modes et les autres outils n'ont pas été mesurés (PhotoCraft #28471)
static bool brushOnInk(const Session& s)
{
    const img::ColorMode mode = s.doc().color.format.mode;
    if (s.inQuickMask() || s.alphaTarget() < 0 || (mode != img::ColorMode::Multichannel && mode != img::ColorMode::Rgb)) return false;
    return s.doc().channels[static_cast<size_t>(s.alphaTarget())].spot;
}

// Couleurs indexées ou Bitmap
bool OptionsBar::ownPaletteMode() const
{
    const auto mode = documentTarget_ ? documentTarget_->doc().color.format.mode : img::ColorMode::Rgb;
    return mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap;
}

// Couleurs indexées, et Bitmap pour les pinceaux qui y peignent : la première ligne se lit « Seuil » (PhotoCraft #11815)
void OptionsBar::nameNormalMode(QComboBox* combo, bool inBitmap)
{
    const auto mode = documentTarget_ ? documentTarget_->doc().color.format.mode : img::ColorMode::Rgb;
    const bool threshold = mode == img::ColorMode::Indexed || (inBitmap && mode == img::ColorMode::Bitmap);
    combo->setItemText(combo->findData(int(img::BlendMode::Normal)), threshold ? tr("Seuil") : tr("Normal"));
}

void OptionsBar::setPaintTarget(bool transparency, bool colour, const std::vector<img::BlendMode>& greyedGradient, bool indexed)
{
    setPaintModesEnabled(brush_.mode, transparency, colour);
    setPaintModesEnabled(pencil_.mode, transparency, colour);
    bool pencilNormal = false;
    if (documentTarget_) {
        greyInRgb32(brush_.mode, *documentTarget_, false);
        if (brushOnInk(*documentTarget_)) setPaintModesEnabled(brush_.mode, false, false);
        pencilNormal = greyInRgb32(pencil_.mode, *documentTarget_, true);
    }
    if (documentTarget_) {
        const QSignalBlocker block(pencil_.mode); // le mode choisi reste celui de l'outil
        greyBlendModes(pencil_.mode, pencilGreyedModes(*documentTarget_));
    }
    pencilTransparency_ = transparency && !pencilNormal;
    showPencilMode();
    // La Forme d'historique perd les modes que ces documents ne peignent pas ; le choix reste, et l'appui le refuse (PhotoCraft #12849)
    setPaintModesEnabled(history_.mode, transparency && !ownPaletteMode(), colour);
    if (ownPaletteMode())
        if (auto* model = qobject_cast<QStandardItemModel*>(history_.mode->model()))
            for (const img::BlendMode m : img::greyedModes(documentTarget_->doc().color.format))
                if (auto* item = model->item(history_.mode->findData(static_cast<int>(m)))) item->setEnabled(false);
    setPaintModesEnabled(cloneMode_, transparency, colour);
    setPaintModesEnabled(patternStamp_.mode, transparency, colour); // Derrière et Effacer grisés sur l'arrière-plan (PhotoCraft #12879)
    for (QComboBox* mode : {brush_.mode, pencil_.mode, history_.mode}) nameNormalMode(mode, true);
    for (QComboBox* mode : {cloneMode_, patternStamp_.mode}) nameNormalMode(mode, false);
    configureFillModes(bucketMode_, indexed, transparency, false);
    bucketAntialias_->setEnabled(!indexed);
    {
        // Tampon de duplication en Couleurs indexées : Échantillon grisé sur Calque actif, le choix reste (PhotoCraft #12613)
        const QSignalBlocker block(cloneSample_);
        cloneSample_->setEnabled(!indexed);
        cloneSample_->setCurrentIndex(static_cast<int>(indexed ? CloneSample::Current : tools_->clone.sample));
        cloneIgnoreAdjustments_->setEnabled(!indexed && tools_->clone.sample != CloneSample::Current);
    }
    outline_.transparency = transparency;
    outline_.indexed = indexed;
    syncOutlineFill();
    setPaintModesEnabled(gradientMode_, transparency, colour); // un masque n'a que faire des modes de couleur (PhotoCraft #18634)
    {
        // Le réglage reste celui de l'utilisateur ; un mode refusé par ce document se montre et se peint Normal
        const QSignalBlocker block(gradientMode_);
        selectBlendMode(gradientMode_, tools_->gradient.mode);
        greyBlendModes(gradientMode_, greyedGradient);
        // Couleurs indexées : la liste du Dégradé classique n'offre que Seuil et Fondu (PhotoCraft #17537)
        nameNormalMode(gradientMode_, false);
        if (indexed) {
            std::vector<img::BlendMode> others;
            for (int i = 0; i < gradientMode_->count(); ++i)
                if (const QVariant m = gradientMode_->itemData(i); m.isValid() && m.toInt() != int(img::BlendMode::Normal) && m.toInt() != int(img::BlendMode::Dissolve))
                    others.push_back(static_cast<img::BlendMode>(m.toInt()));
            greyBlendModes(gradientMode_, others);
        }
    }
}

void OptionsBar::setEraseHistoryAvailable(bool available, bool showsChoice)
{
    if (!eraser_.eraseHistory) return;
    const QSignalBlocker block(eraser_.eraseHistory);
    eraser_.showsHistory = showsChoice;
    eraser_.eraseHistory->setEnabled(available);
    eraser_.eraseHistory->setChecked(showsChoice && tools_->eraseToHistory);
}

// Style, L et H d'un rectangle tracé, dans l'ordre de Photoshop : Style, L, bouton d'échange, H. Les champs
// montrent les proportions (Proportions fixes) ou la taille dans l'unité de chaque axe (Taille fixe) ; grisés en Normal
void OptionsBar::styleControls(QHBoxLayout* l, const char* name, std::function<RectStyle*()> target)
{
    l->addWidget(new QLabel(tr("Style :")));
    auto* kind = new QComboBox;
    kind->setObjectName(QLatin1String(name) + QStringLiteral("Style"));
    kind->addItems({tr("Normal"), tr("Proportions fixes"), tr("Taille fixe")});
    l->addWidget(kind);
    auto* width = new UnitSpin(3);
    auto* height = new UnitSpin(3);
    width->setObjectName(QLatin1String(name) + QStringLiteral("StyleWidth"));
    height->setObjectName(QLatin1String(name) + QStringLiteral("StyleHeight"));
    const bool marquee = QLatin1String(name) == QLatin1String("marquee");
    const auto scaleOf = [this, width](QDoubleSpinBox* f, int unit) {
        return Preferences::unitPixels(unit, f == width ? documentSize_.width() : documentSize_.height(), documentDpi_);
    };
    // Taille fixe : une longueur se tape avec son unité (PhotoCraft #7910)
    for (UnitSpin* f : {width, height}) {
        f->resolution = [this] { return documentDpi_; };
        f->side = [=, this] {
            const RectStyle* s = target();
            return s && s->kind == RectStyle::FixedSize ? 100 * scaleOf(f, f == width ? s->unitW : s->unitH) : 0.0;
        };
    }
    l->addWidget(new QLabel(tr("L :")));
    l->addWidget(width);
    QToolButton* swap = iconButton("arrow-left-right", tr("Intervertir la hauteur et la largeur"), true);
    l->addWidget(swap);
    l->addWidget(new QLabel(tr("H :")));
    l->addWidget(height);
    const auto sync = [=, this] {
        const RectStyle* s = target();
        const QSignalBlocker b0(kind), b1(width), b2(height);
        kind->setEnabled(s);
        const RectStyle style = s ? *s : RectStyle{};
        kind->setCurrentIndex(style.kind);
        const bool size = style.kind == RectStyle::FixedSize;
        const auto dimension = [&](QDoubleSpinBox* f, double pixels, int unit, double ratio) {
            const double scale = scaleOf(f, unit);
            static_cast<UnitSpin*>(f)->showDecimals(size && unit == 0 ? 0 : 3);
            static_cast<UnitSpin*>(f)->blank = !s; // Rangée et Colonne d'un pixel (PhotoCraft #18177)
            f->setRange(size ? 1 / scale : 0.001, size ? 30000 / scale : 999.999); // PhotoCraft #18148
            f->setSuffix(size ? (unit == 6 ? QStringLiteral(" %") : CropSettings::unitSuffix(unit)) : QString());
            f->setFixedWidth(size && unit ? 102 : 72); // « 999.999 » en entier
            f->setEnabled(s && style.kind != RectStyle::Normal);
            f->setValue(size ? pixels / scale : ratio);
            if (marquee) {
                f->setContextMenuPolicy(size ? Qt::ActionsContextMenu : Qt::DefaultContextMenu);
                for (auto* a : f->actions()) a->setChecked(a->data().toInt() == unit);
            }
        };
        dimension(width, style.sizeW, style.unitW, style.ratioW);
        dimension(height, style.sizeH, style.unitH, style.ratioH);
        swap->setEnabled(s && style.kind != RectStyle::Normal);
    };
    styleSyncs_.push_back(sync);
    if (marquee) {
        syncMarquee_ = sync;
        const auto units = Preferences::unitNames();
        for (auto* field : {width, height})
            for (int unit = 0; unit < units.size(); ++unit) {
                auto* action = field->addAction(units[unit]);
                action->setCheckable(true);
                action->setData(unit);
                connect(action, &QAction::triggered, this, [=, this] {
                    if (RectStyle* s = target(); s && s->kind == RectStyle::FixedSize) {
                        (field == width ? s->unitW : s->unitH) = unit;
                        sync();
                        emit changed();
                    }
                });
            }
    }
    // Une unité tapée devient celle du champ (PhotoCraft #18146)
    for (UnitSpin* f : {width, height}) {
        if (!marquee) break;
        f->whole = [this, f, width] { return double(f == width ? documentSize_.width() : documentSize_.height()); };
        f->unitTyped = [=, this](int typed) {
            RectStyle* s = target();
            if (!s || s->kind != RectStyle::FixedSize) return;
            int& unit = f == width ? s->unitW : s->unitH;
            if (typed == unit) return;
            (f == width ? s->sizeW : s->sizeH) = std::clamp(f->value() * scaleOf(f, unit), 1., 30000.); // sans l'arrondi des pixels
            unit = typed;
            sync();
            emit changed();
        };
    }
    connect(kind, &QComboBox::currentIndexChanged, this, [=, this](int i) {
        if (RectStyle* s = target(); s && !syncing_) {
            s->kind = i;
            sync();
            emit changed();
        }
    });
    const auto applyDimension = [=, this](QDoubleSpinBox* field) {
        RectStyle* s = target();
        if (!s || syncing_) return;
        if (s->kind == RectStyle::FixedSize) {
            const int unit = field == width ? s->unitW : s->unitH;
            double pixels = field->value() * scaleOf(field, unit);
            if (unit == 0) pixels = std::round(pixels);
            (field == width ? s->sizeW : s->sizeH) = std::clamp(pixels, 1., 30000.);
        } else {
            (field == width ? s->ratioW : s->ratioH) = field->value();
        }
        emit changed();
    };
    connect(width, &QDoubleSpinBox::valueChanged, this, [=] { applyDimension(width); });
    connect(height, &QDoubleSpinBox::valueChanged, this, [=] { applyDimension(height); });
    connect(swap, &QToolButton::clicked, this, [=, this] {
        RectStyle* s = target();
        if (!s) return;
        std::swap(s->ratioW, s->ratioH);
        std::swap(s->sizeW, s->sizeH);
        std::swap(s->unitW, s->unitH);
        sync();
        emit changed();
    });
}

void OptionsBar::setObjectPreviewKey(const QString& key)
{
    objectShowAll_->setToolTip(key.isEmpty() ? tr("Afficher tous les objets") : tr("Afficher tous les objets (maintenir %1 pour un aperçu)").arg(key));
}

void OptionsBar::showShiftAdds(bool on)
{
    shiftAdds_ = on;
    const QScopedValueRollback quiet(syncing_, true); // le mode choisi reste
    marquee_.ops[static_cast<int>(on ? img::Mask::Op::Add : tools_->selectionOp)]->setChecked(true);
}

void OptionsBar::lend(std::optional<Tool> shown)
{
    lent_ = shown;
    refresh();
}

// Préférences › Espace de travail › Activer la barre d'options étroite : ces commandes ne montrent plus que leur icône, leur
// texte passe dans l'info-bulle (PhotoCraft #26019)
void OptionsBar::setNarrow(bool on)
{
    if (std::exchange(narrow_, on) == on) return;
    narrowButtons();
    refresh();
}

void OptionsBar::narrowButtons()
{
    static const std::pair<const char*, const char*> icons[] = {
        {"selectSubject", "square-dashed-mouse-pointer"}, {"selectAndMask", "layer-mask"}, {"notesClearAll", "eraser"}, {"countClear", "eraser"},
        {"MakeSelection", "square-dashed"}, {"MakeMask", "layer-mask"}, {"MakeShape", "shapes"},
    };
    constexpr const char* kText = "wideText";
    for (QPushButton* b : findChildren<QPushButton*>())
        for (const auto& [name, icon] : icons) {
            if (!b->objectName().endsWith(QLatin1String(name)) || b->property(kText).isValid() == narrow_) continue;
            if (narrow_) {
                b->setProperty(kText, b->text());
                b->setProperty("wideTip", b->toolTip());
                b->setAccessibleName(b->text());
                if (b->toolTip().isEmpty()) b->setToolTip(b->text());
                b->setIcon(icons::get(QLatin1String(icon)));
                b->setText({});
            } else {
                b->setText(b->property(kText).toString());
                b->setToolTip(b->property("wideTip").toString());
                b->setIcon({});
                b->setProperty(kText, QVariant());
            }
        }
    if (!moveAuto_) return;
    const std::pair<QCheckBox*, const char*> boxes[] = {{moveAuto_, "layers"}, {moveControls_, "frame"}};
    for (const auto& [box, icon] : boxes) {
        const QString name = box->objectName() + QStringLiteral("Narrow");
        auto* button = box->parentWidget()->findChild<QToolButton*>(name);
        if (!button && !narrow_) continue;
        if (!button) {
            button = iconButton(icon, box->text(), true);
            button->setObjectName(name);
            button->setAccessibleName(box->text());
            button->setCheckable(true);
            button->setChecked(box->isChecked());
            connect(box, &QCheckBox::toggled, button, &QToolButton::setChecked);
            connect(button, &QToolButton::toggled, box, &QCheckBox::setChecked);
            auto* l = static_cast<QHBoxLayout*>(box->parentWidget()->layout());
            l->insertWidget(l->indexOf(box), button);
        }
        button->setVisible(narrow_);
        box->setVisible(!narrow_);
    }
}

void OptionsBar::refresh()
{
    tools_->noteRecentBrush();
    if (gradientMenu_ && gradientMenu_->atPointer && tools_->tool != Tool::Gradient) gradientMenu_->close();
    updateDocumentUnits();
    for (const auto& sync : styleSyncs_) sync();
    if (narrow_) narrowButtons(); // une page faite depuis
    if (moveAuto_) {
        syncing_ = true;
        moveAuto_->setChecked(tools_->move.autoSelect);
        moveAutoKind_->setCurrentIndex(tools_->move.autoGroup ? 0 : 1);
        moveControls_->setChecked(tools_->move.transformControls);
        syncing_ = false;
    }
    if (sliceHideAuto_)
        sliceHideAuto_->setText(tools_->slice.hideAuto ? tr("Afficher les tranches automatiques") : tr("Masquer les tranches automatiques"));
    for (const TypePage& p : typePages_) {
        const img::TextContent& t = tools_->text;
        syncing_ = true;
        const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
        if (p.family->currentFont().family() != family) p.family->setCurrentFont(QFont(family));
        if (const QString shown = TypeFields::familyText(*tools_, family); p.family->currentText() != shown) p.family->setEditText(shown);
        p.orient->setIcon(textOrientationIcon(tools_->textIsDefault ? p.vertical : t.vertical));
        const bool missing = TypeFields::missingFont(*tools_);
        if (missing) {
            TypeFields::showMissingStyle(p.style, *tools_);
        } else if (p.style->count() == 0 || p.style->property("family").toString() != family) {
            fillTextStyles(p.style, family);
            p.style->setProperty("family", family);
        }
        if (!missing) {
            const QSignalBlocker b(p.style);
            const int at = p.style->findText(QString::fromStdString(t.style));
            p.style->setCurrentIndex(tools_->mixedText(img::CharPatch::FontStyle) ? -1 : at >= 0 ? at : std::max(0, p.style->findText(QStringLiteral("Regular"))));
        }
        {
            const QSignalBlocker b(p.size);
            tools_->textUnits.choices(p.size, 0, 1296);
            p.size->setMinimumContentsLength(tools_->textUnits.kind == 0 ? 6 : 8);
            p.size->setEditText(textSizeText());
        }
        {
            const QSignalBlocker b(p.antialias);
            p.antialias->setCurrentIndex(static_cast<int>(t.antialias));
        }
        for (int i = 0; i < 3; ++i) p.align[i]->setChecked(tools_->textAlign() == i);
        const QColor c = QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
        const bool unknown = tools_->textMask || tools_->mixedText(img::CharPatch::Color); // « ? » noir sur blanc (PhotoCraft #19548, #12081)
        p.color->setStyleSheet(QStringLiteral("QToolButton { background: %1; color: black; border: 1px solid #222; }").arg(unknown ? QStringLiteral("#ffffff") : c.name()));
        p.color->setText(unknown ? QStringLiteral("?") : QString()); // couleurs différentes
        p.cancel->setVisible(textEditing_);
        p.commit->setVisible(textEditing_);
        syncing_ = false;
    }
    if (outline_.indexed && tools_->tool == Tool::FreeformPen) tools_->penShape = false; // même choisi ailleurs (PhotoCraft #12840)
    // Plumes en mode Forme : Fond, Contour, L et H
    for (const ShapePage& p : penShapePages_) {
        p.shapeOnly->setVisible(tools_->penShape);
        refreshShapeAppearance(p);
    }
    // Mode des plumes : le même dans leurs trois pages
    for (QComboBox* c : findChildren<QComboBox*>(QStringLiteral("penMode"))) {
        const QSignalBlocker b(c);
        c->setCurrentIndex(tools_->penShape ? 0 : 1);
    }
    // Options de tracé : les mêmes dans toutes les pages
    for (QDoubleSpinBox* sp : findChildren<QDoubleSpinBox*>(QStringLiteral("pathThickness"))) {
        const QSignalBlocker b(sp);
        sp->setValue(tools_->pathThickness);
    }
    syncPathColors();
    for (const ShapePage& p : shapePages_) {
        const ToolState::ShapeSettings& s = tools_->shape;
        const QSignalBlocker b1(p.mode), b2(p.blend), b3(p.opacity), b4(p.antialias);
        const bool painted = intoChannel_ && s.mode == ToolState::ShapeMode::Shape; // une couche ne prend pas de calque de forme (#33437)
        if (auto* rows = qobject_cast<QStandardItemModel*>(p.mode->model())) rows->item(static_cast<int>(ToolState::ShapeMode::Shape))->setEnabled(!intoChannel_);
        p.mode->setCurrentIndex(static_cast<int>(painted ? ToolState::ShapeMode::Pixels : s.mode));
        selectBlendMode(p.blend, s.blend);
        p.opacity->setValue(s.opacity);
        p.antialias->setChecked(s.antialias);
        p.shapeOnly->setVisible(s.mode == ToolState::ShapeMode::Shape && !painted);
        p.pathOnly->setVisible(s.mode == ToolState::ShapeMode::Path);
        for (auto* b : p.pathOnly->findChildren<QPushButton*>()) b->setEnabled(pathReady_);
        p.pixelsOnly->setVisible(s.mode == ToolState::ShapeMode::Pixels);
        p.ops->setEnabled(s.mode != ToolState::ShapeMode::Pixels && !painted);
        refreshShapeAppearance(p);
        static const char* opIcons[] = {"square-plus", "square-minus", "squares-intersect", "squares-exclude"};
        p.ops->setIcon(icons::get(QLatin1String(s.mode == ToolState::ShapeMode::Shape && s.newLayer ? "square" : opIcons[static_cast<int>(tools_->pathOp)])));
        if (p.radius) {
            const QSignalBlocker b(p.radius);
            static_cast<LengthSpin*>(p.radius)->follow();
            p.radius->setValue(p.tool == Tool::Rectangle || p.tool == Tool::Star ? s.radii[0] : p.tool == Tool::Triangle ? s.triangleRadius : s.polygonRadius);
        }
        if (p.sides) {
            const QSignalBlocker b(p.sides);
            p.sides->setValue(p.tool == Tool::Star ? s.starPoints : s.sides);
        }
        if (p.starIndent) {
            const QSignalBlocker b(p.starIndent);
            p.starIndent->setValue(s.starIndent);
        }
        if (p.customShape) {
            const img::ShapePreset shape = ToolState::customShape(s);
            p.customShape->setIcon(shapeIcon(shape.path, {28, 28}));
            p.customShape->setToolTip(QString::fromStdString(shape.name));
        }
        if (p.weight) {
            const QSignalBlocker b(p.weight);
            static_cast<LengthSpin*>(p.weight)->useUnits(true);
            p.weight->setValue(s.weight);
        }
        if (p.constraint) {
            const ToolState::ShapeGear& g = s.gear(p.tool);
            p.constraint->button(g.constraint)->setChecked(true);
            const std::pair<QDoubleSpinBox*, double> fields[4] = {{p.fixedWidth, g.fixedWidth}, {p.fixedHeight, g.fixedHeight}, {p.ratioWidth, g.ratioWidth}, {p.ratioHeight, g.ratioHeight}};
            for (const auto& [field, value] : fields) {
                const QSignalBlocker b(field);
                field->setValue(value);
                field->setEnabled(g.constraint == (field == p.fixedWidth || field == p.fixedHeight ? ToolState::ShapeSettings::FixedSize : ToolState::ShapeSettings::Proportional));
            }
            const QSignalBlocker b(p.fromCenter);
            p.fromCenter->setChecked(g.fromCenter);
        }
        if (p.arrowStart) {
            const QSignalBlocker c1(p.arrowStart), c2(p.arrowEnd), c3(p.arrowWidth), c4(p.arrowLength), c5(p.arrowConcavity);
            p.arrowStart->setChecked(s.arrowStart);
            p.arrowEnd->setChecked(s.arrowEnd);
            p.arrowWidth->setValue(s.arrowWidth);
            p.arrowLength->setValue(s.arrowLength);
            p.arrowConcavity->setValue(s.arrowConcavity);
        }
    }
    if (perspective_) {
        const QSignalBlocker blocker(perspectiveGrid_);
        syncPerspective();
        perspectiveGrid_->setChecked(tools_->perspectiveGrid);
    }
    if (mixerPage_) {
        const QSignalBlocker b1(mixerSize_), b2(mixerHardness_), b3(mixerWet_), b4(mixerCharge_), b5(mixerMix_), b6(mixerFlow_), b7(mixerLoadAfter_),
            b8(mixerCleanAfter_), b9(mixerSampleAll_), b10(mixerPressureSize_);
        mixerSize_->setValue(static_cast<int>(std::lround(tools_->mixerBrush.size)));
        mixerHardness_->setValue(static_cast<int>(std::lround(tools_->mixerBrush.hardness * 100)));
        mixerPreset_->setText(QString::number(mixerSize_->value()));
        mixerWet_->setValue(static_cast<int>(std::lround(tools_->mixer.wet * 100)));
        mixerCharge_->setValue(static_cast<int>(std::lround(tools_->mixer.load * 100)));
        mixerMix_->setValue(static_cast<int>(std::lround(tools_->mixer.mix * 100)));
        mixerFlow_->setValue(static_cast<int>(std::lround(tools_->mixer.flow * 100)));
        mixerLoadAfter_->setChecked(tools_->mixer.loadAfterStroke);
        mixerCleanAfter_->setChecked(tools_->mixer.cleanAfterStroke);
        mixerSampleAll_->setChecked(tools_->mixerSampleAll);
        mixerPressureSize_->setChecked(tools_->mixerBrush.pressureSize);
        if (tools_->tool == Tool::MixerBrush) refreshMixerLoad();
    }
    refreshFramePage();
    refreshArtboardPage();
    if (adjBrushPage_) {
        const auto& ab = tools_->adjustmentBrush;
        const QSignalBlocker b1(adjBrushKind_), b2(adjBrushSize_), b3(adjBrushHardness_), b4(adjBrushPressureSize_), b5(adjBrushChoose_),
            b6(adjBrushOverlay_), b7(adjBrushOpacity_), b8(adjBrushFlow_), b9(adjBrushOps_[0]), b10(adjBrushOps_[1]);
        showAdjustmentBrushKinds();
        for (int i = 0; i < 2; ++i) { // aucun des deux pour une couleur ni noire ni blanche
            adjBrushOps_[i]->setAutoExclusive(false);
            adjBrushOps_[i]->setChecked(!ab.ownColor && ab.subtract == (i == 0));
        }
        for (QToolButton* b : adjBrushOps_) b->setAutoExclusive(true);
        adjBrushSize_->setValue(static_cast<int>(std::lround(ab.brush.size)));
        adjBrushHardness_->setValue(static_cast<int>(std::lround(ab.brush.hardness * 100)));
        adjBrushPreset_->setText(QString::number(adjBrushSize_->value()));
        adjBrushPressureSize_->setChecked(ab.brush.pressureSize);
        adjBrushChoose_->setChecked(ab.chooseObject);
        adjBrushOverlay_->setChecked(ab.overlay);
        adjBrushOpacity_->setValue(static_cast<int>(std::lround(ab.brush.opacity * 100)));
        adjBrushFlow_->setValue(static_cast<int>(std::lround(ab.brush.flow * 100)));
        emit adjustmentBrushRefreshed();
    }
    if (selectionBrush_) {
        const QSignalBlocker b1(selBrushSize_), b2(selBrushHardness_), b3(selBrushOpacity_);
        const img::BrushSettings& sb = tools_->selectionBrush.brush;
        selBrushOps_[tools_->selectionBrush.subtract ? 1 : 0]->setChecked(true);
        selBrushColor_->setCurrentIndex(tools_->selectionBrush.overlayColor);
        selBrushSize_->setValue(static_cast<int>(std::lround(sb.size)));
        selBrushHardness_->setValue(static_cast<int>(std::lround(sb.hardness * 100)));
        selBrushOpacity_->setValue(static_cast<int>(std::lround(sb.opacity * 100)));
        selBrushPreset_->setText(QString::number(selBrushSize_->value()));
    }
    refreshNoteColor();
    syncing_ = true;
    for (RetouchPage& page : retouch_) syncRetouch(page);
    syncBrush(brush_);
    syncBrush(pencil_);
    syncBrush(eraser_);
    syncBrush(history_);
    syncBrush(artHistory_);
    syncBrush(patternStamp_);
    (tools_->zoomOut ? zoomOut_ : zoomIn_)->setChecked(true);
    for (const auto& [box, setting] : viewChecks_) box->setChecked(tools_->*setting);
    rotateAll_->setChecked(tools_->rotateAll);
    contentMoveMode_->setCurrentIndex(tools_->patch.extend ? 1 : 0);
    for (SelectPage* page : {&marquee_, &lasso_, &magnetic_, &wand_, &patch_, &contentMove_, &object_}) page->ops[static_cast<int>(shiftAdds_ && page == &marquee_ ? img::Mask::Op::Add : tools_->selectionOp)]->setChecked(true);
    objectFinder_->setChecked(tools_->object.finder);
    objectShowAll_->setChecked(tools_->object.showAll);
    objectRefreshMode_->button(tools_->object.manualRefresh ? 1 : 0)->setChecked(true);
    objectOverlayColor_->setCurrentIndex(tools_->object.overlayColor);
    objectOverlayOpacity_->setValue(tools_->object.overlayOpacity);
    objectOverlayOutline_->setValue(tools_->object.overlayOutline);
    objectOverlayShow_->button(tools_->object.overlayShow)->setChecked(true);
    objectMode_->setCurrentIndex(tools_->object.lasso ? 1 : 0);
    objectAllLayers_->setChecked(tools_->object.allLayers);
    objectSubtract_->setChecked(tools_->object.subtract);
    objectHardEdge_->setChecked(tools_->object.hardEdge);
    (tools_->patch.destination ? patchDestination_ : patchSource_)->setChecked(true);
    patchKind_->setCurrentIndex(tools_->patch.contentAware ? 1 : 0);
    patchNormal_->setVisible(!tools_->patch.contentAware);
    patchContent_->setVisible(tools_->patch.contentAware);
    patchTransparent_->setChecked(tools_->patch.transparent);
    patchDiffusion_->setValue(tools_->patch.diffusion);
    patchStructure_->setValue(tools_->patch.patchStructure);
    patchColor_->setValue(tools_->patch.patchColor);
    patchAll_->setChecked(tools_->patch.patchAllLayers);
    moveStructure_->setValue(tools_->patch.structure);
    moveColor_->setValue(tools_->patch.color);
    moveAll_->setChecked(tools_->patch.moveAllLayers);
    moveOnDrop_->setChecked(tools_->patch.transformOnDrop);
    // Réglages propres à l'outil actif (la page des rectangles sert aux quatre outils du groupe)
    const SelectionToolSettings& own = tools_->selectionSettings();
    for (SelectPage* page : {&marquee_, &lasso_, &magnetic_}) {
        page->antialias->setChecked(own.antialias);
        page->feather->setValue(own.feather);
    }
    magneticWidth_->setValue(tools_->magnetic.width);
    magneticContrast_->setValue(tools_->magnetic.contrast);
    magneticFrequency_->setValue(tools_->magnetic.frequency);
    magneticPressure_->setChecked(tools_->magnetic.pressureWidth);
    refreshMagneticPen();
    const WandSettings& w = tools_->wand;
    wandSample_->setCurrentIndex(std::max(0, wandSample_->findData(w.sampleSize)));
    for (QComboBox* c : {eyedropperSize_, samplerSize_}) c->setCurrentIndex(std::max(0, c->findData(tools_->eyedropperSize)));
    eyedropperLayers_->setCurrentIndex(std::max(0, eyedropperLayers_->findData(static_cast<int>(tools_->eyedropperLayers))));
    wandTolerance_->setValue(w.tolerance);
    wand_.antialias->setChecked(w.antialias);
    wandContiguous_->setChecked(w.contiguous);
    wandAllLayers_->setChecked(w.allLayers);
    // Comme dans Photoshop : le lissage ne concerne pas les rectangles
    marquee_.antialias->setEnabled(tools_->tool == Tool::EllipseMarquee);
    // Rangée et Colonne d'un pixel : décoché, le réglage gardé reste (PhotoCraft #18177)
    if (tools_->tool == Tool::SingleRowMarquee || tools_->tool == Tool::SingleColumnMarquee) marquee_.antialias->setChecked(false);
    cropDelete_->setChecked(tools_->cropDelete || cropForced_);
    if (tools_->tool == Tool::Crop) syncCrop();
    const BucketSettings& b = tools_->bucket;
    selectBlendMode(bucketMode_, b.mode);
    bucketOpacity_->setValue(b.opacity);
    bucketTolerance_->setValue(b.tolerance);
    bucketAntialias_->setChecked(b.antialias);
    bucketContiguous_->setChecked(b.contiguous);
    bucketAllLayers_->setChecked(b.allLayers);
    syncOutlineFill();
    const CloneSettings& cs = tools_->clone;
    cloneSize_->setValue(static_cast<int>(std::lround(cs.brush.size)));
    cloneHardness_->setValue(static_cast<int>(std::lround(cs.brush.hardness * 100)));
    cloneOpacity_->setValue(static_cast<int>(std::lround(cs.brush.opacity * 100)));
    cloneFlow_->setValue(static_cast<int>(std::lround(cs.brush.flow * 100)));
    clonePressure_->setChecked(cs.brush.pressureSize);
    selectBlendMode(cloneMode_, cs.brush.mode);
    cloneAligned_->setChecked(cs.aligned);
    cloneSample_->setCurrentIndex(static_cast<int>(cloneSample_->isEnabled() ? cs.sample : CloneSample::Current));
    cloneIgnoreAdjustments_->setChecked(cs.ignoreAdjustments);
    cloneIgnoreAdjustments_->setEnabled(cloneSample_->isEnabled() && cs.sample != CloneSample::Current);
    clonePreset_->setText(QString::number(cloneSize_->value()));
    const MagicEraserSettings& me = tools_->magicEraser;
    magicTolerance_->setValue(me.tolerance);
    redEyePupil_->setValue(tools_->redEye.pupil);
    {
        const RemoveSettings& r = tools_->remove;
        removeSize_->setValue(static_cast<int>(r.brush.size));
        removePressure_->setChecked(r.brush.pressureSize);
        removeAll_->setChecked(r.allLayers);
        removeEach_->setChecked(r.afterEach);
        removeNewLayer_->setChecked(r.newLayer);
        (r.subtract ? removeSubtract_ : removeAdd_)->setChecked(true);
        removeColor_->setIcon(swatchIcon(r.overlay));
        removeOpacity_->setValue(r.overlayOpacity);
    }
    {
        const SpotHealSettings& h = tools_->spotHeal;
        spotSize_->setValue(static_cast<int>(h.brush.size));
        spotHardness_->setValue(static_cast<int>(std::lround(h.brush.hardness * 100)));
        spotPressure_->setChecked(h.brush.pressureSize);
        spotMode_->setCurrentIndex(std::max(0, spotMode_->findData(h.replace ? -1 : static_cast<int>(h.brush.mode))));
        spotTypes_[static_cast<int>(h.type)]->setChecked(true);
        spotAll_->setChecked(h.allLayers);
        spotPreset_->setText(QString::number(spotSize_->value()));
    }
    {
        const HealSettings& h = tools_->heal;
        healSize_->setValue(static_cast<int>(h.brush.size));
        healHardness_->setValue(static_cast<int>(std::lround(h.brush.hardness * 100)));
        healPressure_->setChecked(h.brush.pressureSize);
        healMode_->setCurrentIndex(std::max(0, healMode_->findData(h.replace ? -1 : static_cast<int>(h.brush.mode))));
        healAligned_->setChecked(h.aligned);
        healPatternSource_->setChecked(h.usePattern);
        if (!h.usePattern) sampledSource_->setChecked(true);
        healPattern_->setVisible(h.usePattern);
        healSample_->setCurrentIndex(static_cast<int>(h.sample));
        healIgnoreAdjustments_->setChecked(h.ignoreAdjustments);
        healIgnoreAdjustments_->setEnabled(h.sample != CloneSample::Current);
        healPreset_->setText(QString::number(healSize_->value()));
    }
    redEyeDarken_->setValue(tools_->redEye.darken);
    magicOpacity_->setValue(me.opacity);
    magicAntialias_->setChecked(me.antialias);
    magicContiguous_->setChecked(me.contiguous);
    magicAllLayers_->setChecked(me.allLayers);
    const GradientSettings& g = tools_->gradient;
    gradientTypes_[static_cast<int>(g.type)]->setChecked(true);
    selectBlendMode(gradientMode_, g.mode);
    gradientOpacity_->setValue(g.opacity);
    gradientReverse_->setChecked(g.reverse);
    gradientDither_->setChecked(g.dither);
    gradientTransparency_->setChecked(g.transparency);
    gradientMethod_->setCurrentIndex(gradientMethod_->findData(static_cast<int>(g.method)));
    syncGradientCells();
    {
        const QuickSelectSettings& q = tools_->quick;
        quickOps_[q.op == img::Mask::Op::Add ? 1 : q.op == img::Mask::Op::Subtract ? 2 : 0]->setChecked(true);
        quickSize_->setValue(static_cast<int>(q.brush.size));
        quickPreset_->setText(QString::number(quickSize_->value()));
        quickAllLayers_->setChecked(q.allLayers);
        quickEnhance_->setChecked(q.enhanceEdge);
    }
    bucketSource_->setCurrentIndex(tools_->bucket.usePattern ? 1 : 0);
    bucketPattern_->setEnabled(tools_->bucket.usePattern);
    for (const auto& [b, stamp] : patternButtons_) {
        const img::Pattern& p = stamp ? tools_->stampPattern() : tools_->pattern;
        b->setIcon(patternIcon(p, b->iconSize(), p.width != p.height));
        b->setToolTip(tr("%1 (%2 x %3 pixels)").arg(QString::fromStdString(p.name), QString::number(p.width), QString::number(p.height)));
    }
    gradientPreview_->setToolTip(tr("Cliquez pour modifier le dégradé (%1)").arg(QString::fromStdString(tools_->gradient.preset.name)));
    gradientPicker_->setColors(tools_->foreground, tools_->background);
    const TransformState& t = tools_->transform;
    const QPointF place = t.pivot() - (tools_->transformRelative ? t.referenceStart() : t.zero);
    transformX_->setValue(place.x());
    transformY_->setValue(place.y());
    transformRelative_->setChecked(tools_->transformRelative);
    referenceShown_->setChecked(tools_->showReferencePoint);
    referenceGrid_->setEnabled(tools_->showReferencePoint);
    const int anchor = t.active ? t.anchor() : -1;
    // Posé ailleurs que sur les neuf places : aucune case, et le positionnement relatif est grisé (PhotoCraft #28333)
    referenceAnchors_->setExclusive(false);
    for (QAbstractButton* b : referenceAnchors_->buttons()) b->setChecked(referenceAnchors_->id(b) == (t.active ? anchor : 4));
    referenceAnchors_->setExclusive(true);
    transformRelative_->setEnabled(!t.active || anchor >= 0);
    // Plusieurs calques ou un groupe : la bascule reste à sa place, grisée (PhotoCraft #18499)
    toWarp_->setEnabled(!documentTarget_ || (!documentTarget_->transformingMany() && !documentTarget_->linkedToBackground()));
    const TransformState::Readout shown = t.readout();
    transformW_->setValue(shown.scaleX * (transformSizeUnit_ == 6 ? 100 : t.box.width()));
    transformH_->setValue(shown.scaleY * (transformSizeUnit_ == 6 ? 100 : t.box.height()));
    transformAngle_->setValue(shown.angle);
    transformSkewX_->setValue(shown.skewX);
    transformSkewY_->setValue(shown.skewY);
    transformLink_->setChecked(t.linked());
    {
        // RVB et niveaux de gris 32 bits : les trois bicubiques fixes sont grisés, et un tel choix mémorisé se montre en Bilinéaire sans
        // être remplacé (PhotoCraft #17881, #15898, #28958)
        const bool limited = documentTarget_ && img::limitsTransformMethods(documentTarget_->doc());
        if (auto* model = qobject_cast<QStandardItemModel*>(transformMethod_->model()))
            for (int i : {2, 3, 4})
                if (model->item(i)->isEnabled() == limited) model->item(i)->setEnabled(!limited);
        const img::Resample shown = documentTarget_ ? img::offeredTransformMethod(documentTarget_->doc(), t.method) : t.method;
        if (transformMethod_->currentData().toInt() != static_cast<int>(shown))
            transformMethod_->setCurrentIndex(transformMethod_->findData(static_cast<int>(shown)));
    }
    casAmount_->setValue(static_cast<int>(std::lround(t.casAmount)));
    casProtect_->setCurrentIndex(std::max(0, casProtect_->findData(t.casProtect)));
    casSkin_->setChecked(t.casSkin);
    const bool object = documentTarget_ && documentTarget_->transformingSmartObject() && !t.contentAware;
    for (QWidget* item : freeOnly_) item->setVisible(!t.contentAware && !(object && objectHidden_.contains(item)) && (object || item != objectSmoothing_));
    for (QWidget* item : casOnly_) item->setVisible(t.contentAware);
    if (t.warp) {
        const img::Warp& wp = *t.warp;
        warpStyle_->setCurrentIndex(warpStyle_->findData(static_cast<int>(wp.style)));
        // Un cylindre n'a ni inflexion, ni grille, ni fractionnement : ses poignées sont les siennes
        const bool preset = wp.style != img::WarpStyle::Custom && wp.style != img::WarpStyle::Cylinder;
        const bool mesh = wp.style == img::WarpStyle::Custom;
        warpBend_->setValue(preset ? wp.bend : 0);
        warpH_->setValue(preset ? wp.hDistort : 0);
        warpV_->setValue(preset ? wp.vDistort : 0);
        warpVertical_->setChecked(preset && wp.vertical);
        for (QWidget* f : std::initializer_list<QWidget*>{warpBend_, warpH_, warpV_, warpVertical_}) f->setEnabled(preset);
        // La liste montre la grille du moment ; sur un style, une taille en fait une grille de la même forme (PhotoCraft)
        int size = -1;
        for (const int n : {1, 3, 4, 5})
            if (t.hasWarpGrid(size_t(n), size_t(n))) size = n;
        warpGrid_->setCurrentIndex(warpGrid_->findData(size));
        warpGrid_->setEnabled((mesh || preset) && !t.typeWarp);
        static constexpr img::WarpSplit kinds[3] = {img::WarpSplit::Crosswise, img::WarpSplit::Vertical, img::WarpSplit::Horizontal};
        for (size_t i = 0; i < 3; ++i) {
            warpSplit_[i]->setChecked(t.pendingSplit == kinds[i]);
            warpSplit_[i]->setEnabled(mesh);
            warpSplit_[i]->setVisible(!t.typeWarp);
        }
        // Un texte ne prend que les styles : Personnalisé grisé, sans fractionnement (PhotoCraft #3004, #12499) ; Cylindre aussi,
        // sauf sur un tracé (#28577)
        warpSplitLabel_->setVisible(!t.typeWarp);
        if (auto* model = qobject_cast<QStandardItemModel*>(warpStyle_->model()))
            model->item(warpStyle_->findData(static_cast<int>(img::WarpStyle::Custom)))->setEnabled(!t.typeWarp);
        const int cylinder = warpStyle_->findData(static_cast<int>(img::WarpStyle::Cylinder));
        if (auto* model = qobject_cast<QStandardItemModel*>(warpStyle_->model()))
            model->item(cylinder)->setEnabled(!t.typeWarp || !documentTarget_ || !documentTarget_->transformsType() || !documentTarget_->floatingLayer().text->onPath());
    }
    if (t.puppet && puppetMode_) {
        const TransformState::Puppet& p = *t.puppet;
        puppetMode_->setCurrentIndex(static_cast<int>(p.warp.mode));
        puppetDensity_->setCurrentIndex(static_cast<int>(p.warp.density));
        puppetExpansion_->setValue(static_cast<int>(std::lround(p.warp.expansion)));
        puppetMesh_->setChecked(p.showMesh);
        // Profondeur et rotation : pour les épingles choisies ; l'angle d'une rotation fixe est celui de la première
        const bool chosen = !p.selected.empty();
        puppetUp_->setEnabled(chosen);
        puppetDown_->setEnabled(chosen);
        puppetRotation_->setEnabled(chosen);
        const img::PuppetPin* first = chosen && static_cast<size_t>(p.selected.front()) < p.warp.pins.size() ? &p.warp.pins[static_cast<size_t>(p.selected.front())] : nullptr;
        const bool fixed = first && first->rotate;
        puppetRotation_->setCurrentIndex(fixed ? 1 : 0);
        puppetAngle_->setEnabled(fixed);
        puppetAngle_->setValue(fixed ? std::remainder(*first->rotate, 360.0) : p.autoAngle);
    }
    if (t.perspective && perspectiveLayout_) {
        const TransformState::PerspectiveWarp& pw = *t.perspective;
        perspectiveLayout_->setChecked(!pw.warping);
        perspectiveWarp_->setChecked(pw.warping);
        perspectiveWarp_->setEnabled(!pw.planes.empty()); // il faut un plan pour déformer
        for (QToolButton* b : std::as_const(perspectiveStraighten_)) b->setVisible(pw.warping);
        perspectiveReset_->setEnabled(pw.warping && !img::perspectiveIdentity(pw.planes));
    }
    syncing_ = false;

    if (t.active && t.perspective) {
        stack_->setCurrentWidget(perspectiveWarpPage_);
        toolIcon_->setIcon(icons::get(QStringLiteral("grid-2x2")));
        return;
    }
    if (t.active && t.puppet) {
        stack_->setCurrentWidget(puppet_);
        toolIcon_->setIcon(icons::get(QStringLiteral("pin")));
        return;
    }
    if (t.active && t.warp) {
        stack_->setCurrentWidget(warp_);
        toolIcon_->setIcon(icons::get(QStringLiteral("spline")));
        return;
    }
    if (t.active) {
        stack_->setCurrentWidget(transform_);
        toolIcon_->setIcon(icons::get(QStringLiteral("move-diagonal")));
        return;
    }
    toolIcon_->setIcon(icons::get(QLatin1String(toolInfo(lent_.value_or(tools_->tool)).icon)));
    if (comparing_) {
        for (auto* b : compare_->findChildren<QToolButton*>())
            if (b->isCheckable()) b->setChecked(b->property("tool").toInt() == static_cast<int>(tools_->tool));
        stack_->setCurrentWidget(compare_);
        return;
    }
    switch (lent_.value_or(tools_->tool)) {
    case Tool::Brush: stack_->setCurrentWidget(brush_.widget); break;
    case Tool::Pencil: stack_->setCurrentWidget(pencil_.widget); break;
    case Tool::Eraser: stack_->setCurrentWidget(eraser_.widget); break;
    case Tool::Blur: stack_->setCurrentWidget(retouch_[0].widget); break;
    case Tool::Sharpen: stack_->setCurrentWidget(retouch_[1].widget); break;
    case Tool::Smudge: stack_->setCurrentWidget(retouch_[2].widget); break;
    case Tool::Dodge: stack_->setCurrentWidget(retouch_[3].widget); break;
    case Tool::Burn: stack_->setCurrentWidget(retouch_[4].widget); break;
    case Tool::Sponge: stack_->setCurrentWidget(retouch_[5].widget); break;
    case Tool::ColorReplacement: stack_->setCurrentWidget(retouch_[6].widget); break;
    case Tool::BackgroundEraser: stack_->setCurrentWidget(retouch_[7].widget); break;
    case Tool::Move: stack_->setCurrentWidget(move_); break;
    case Tool::RectMarquee:
    case Tool::EllipseMarquee:
    case Tool::SingleRowMarquee:
    case Tool::SingleColumnMarquee: stack_->setCurrentWidget(marquee_.widget); break;
    case Tool::Lasso:
    case Tool::PolygonLasso: stack_->setCurrentWidget(lasso_.widget); break;
    case Tool::MagneticLasso: stack_->setCurrentWidget(magnetic_.widget); break;
    case Tool::MagicWand: stack_->setCurrentWidget(wand_.widget); break;
    case Tool::ObjectSelection: stack_->setCurrentWidget(object_.widget); break;
    case Tool::QuickSelection: stack_->setCurrentWidget(quick_); break;
    case Tool::Count: stack_->setCurrentWidget(count_); break;
    case Tool::SelectionBrush: stack_->setCurrentWidget(selectionBrush_); break;
    case Tool::MixerBrush: stack_->setCurrentWidget(mixerPage_); break;
    case Tool::AdjustmentBrush: stack_->setCurrentWidget(adjBrushPage_); break;
    case Tool::Frame: stack_->setCurrentWidget(framePage_); break;
    case Tool::Artboard: stack_->setCurrentWidget(artboardPage_); break;
    case Tool::Note: stack_->setCurrentWidget(note_); break;
    case Tool::Slice: stack_->setCurrentWidget(slice_); break;
    case Tool::SliceSelect: stack_->setCurrentWidget(sliceSelect_); break;
    case Tool::Patch: stack_->setCurrentWidget(patch_.widget); break;
    case Tool::ContentAwareMove: stack_->setCurrentWidget(contentMove_.widget); break;
    case Tool::Crop: stack_->setCurrentWidget(crop_); break;
    case Tool::PerspectiveCrop: stack_->setCurrentWidget(perspective_); break;
    case Tool::Pen: stack_->setCurrentWidget(pen_); break;
    case Tool::FreeformPen: stack_->setCurrentWidget(freeformPen_); break;
    case Tool::CurvaturePen:
    case Tool::AddAnchorPoint:
    case Tool::DeleteAnchorPoint:
    case Tool::ConvertPoint: stack_->setCurrentWidget(curvaturePen_); break;
    case Tool::PathSelection:
    case Tool::DirectSelection: stack_->setCurrentWidget(pathSelect_); break;
    case Tool::Type:
    case Tool::VerticalType:
    case Tool::VerticalTypeMask:
    case Tool::HorizontalTypeMask: {
        static const Tool order[4] = {Tool::Type, Tool::VerticalType, Tool::VerticalTypeMask, Tool::HorizontalTypeMask};
        for (int i = 0; i < 4; ++i)
            if (order[i] == tools_->tool && i < static_cast<int>(typePages_.size())) stack_->setCurrentWidget(typePages_[static_cast<size_t>(i)].page);
        break;
    }
    case Tool::Rectangle:
    case Tool::EllipseShape:
    case Tool::Triangle:
    case Tool::Polygon:
    case Tool::Star:
    case Tool::Line:
    case Tool::CustomShape:
        for (const ShapePage& p : shapePages_)
            if (p.tool == tools_->tool) stack_->setCurrentWidget(p.page);
        break;
    case Tool::PaintBucket: stack_->setCurrentWidget(bucket_); break;
    case Tool::OutlineFill: stack_->setCurrentWidget(outline_.page); break;
    case Tool::MagicEraser: stack_->setCurrentWidget(magicEraser_); break;
    case Tool::RedEye: stack_->setCurrentWidget(redEye_); break;
    case Tool::Healing: stack_->setCurrentWidget(heal_); break;
    case Tool::SpotHealing: stack_->setCurrentWidget(spot_); break;
    case Tool::Remove: stack_->setCurrentWidget(remove_); break;
    case Tool::CloneStamp: stack_->setCurrentWidget(clone_); break;
    case Tool::Ruler: stack_->setCurrentWidget(ruler_); break;
    case Tool::HistoryBrush: stack_->setCurrentWidget(history_.widget); break;
    case Tool::ArtHistoryBrush: stack_->setCurrentWidget(artHistory_.widget); break;
    case Tool::PatternStamp: stack_->setCurrentWidget(patternStamp_.widget); break;
    case Tool::Gradient: stack_->setCurrentWidget(gradient_); break;
    case Tool::Eyedropper: stack_->setCurrentWidget(eyedropper_); break;
    case Tool::Hand: stack_->setCurrentWidget(hand_); break;
    case Tool::Zoom: stack_->setCurrentWidget(zoom_); break;
    case Tool::RotateView: stack_->setCurrentWidget(rotate_); break;
    case Tool::ColorSampler: stack_->setCurrentWidget(sampler_); break;
    default: stack_->setCurrentWidget(empty_); break;
    }
}

int OptionsBar::fontPreviewPixels(int size)
{
    static constexpr int px[] = {11, 14, 21, 31, 46}; // des capitales de 8, 10, 15, 22 et 33 px (PhotoCraft #32325)
    return px[std::clamp(size, 0, 4)];
}

void OptionsBar::setFontPreviewSize(int size)
{
    fontPreview_ = std::clamp(size, -1, 4);
    for (const TypePage& page : typePages_)
        if (page.family) page.family->view()->reset(); // les lignes reprennent leur hauteur
}
