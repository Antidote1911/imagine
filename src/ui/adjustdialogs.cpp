#include "adjustdialogs.h"
#include "actionspanel.h"
#include "angledial.h"

#include "core/vibrancetables.h"

#include "filterdialogs.h"
#include "filterpane.h"
#include "autooptions.h"
#include "curveeditor.h"
#include "curvepresets.h"
#include "hdrpresets.h"
#include "adjustmentpresets.h"
#include "tonalpresetrow.h"
#include "actionrecorder.h"
#include "core/smartadjustment.h"
#include "gradientpicker.h"
#include "colorpicker.h"

#include "propertiespanel.h"
#include "scaledslider.h"
#include "swatchespanel.h"
#include "session.h"
#include "undokeys.h"
#include "toolstate.h"
#include "patternpicker.h"
#include "icons.h"
#include "gradienteditor.h"
#include "imagepick.h"
#include "sampletools.h"
#include "preferences.h"

#include <QAbstractItemView>
#include <QAccessible>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDataStream>
#include <QGroupBox>
#include <QFormLayout>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QMessageBox>
#include <QImage>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QScreen>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>
#include <QMenu>
#include <QToolButton>
#include <QWidgetAction>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>

using img::Adjustment;

namespace {
struct PendingEdit {
    int index = -1;
    img::Adjustment current;
    QWidget* host = nullptr; // panneau Propriétés
};
std::optional<PendingEdit>& pendingEdit()
{
    static std::optional<PendingEdit> edit;
    return edit;
}
} // namespace

AdjustDialog::LayerEdit::LayerEdit(int index, const img::Adjustment& current) { pendingEdit() = PendingEdit{index, current}; }
AdjustDialog::LayerEdit::~LayerEdit() { pendingEdit().reset(); }
AdjustDialog::Embed::Embed(QWidget* host, int index, const img::Adjustment& current) { pendingEdit() = PendingEdit{index, current, host}; }
AdjustDialog::Embed::~Embed() { pendingEdit().reset(); }
AdjustDialog::SmartEdit::SmartEdit(const img::Adjustment& current) { pendingEdit() = PendingEdit{-1, current}; }
AdjustDialog::SmartEdit::~SmartEdit() { pendingEdit().reset(); }

int AdjustDialog::layerIndex() const
{
    if (!guard_) return -1;
    const img::Document& d = guard_->doc();
    for (int i = 0; i < d.layerCount(); ++i)
        if (d.layer(i).uid == uid_) return d.layer(i).adjustment ? i : -1;
    return -1;
}

void AdjustDialog::flush()
{
    if (commitTimer_) commitTimer_->stop();
    const int i = layerIndex();
    if (held_ || i < 0 || applied_ == committed_) return;
    // Le calque doit avoir encore le réglage de la boîte (pas un état rendu par Annuler)
    if (img::encodeAdjustment(*guard_->doc().layer(i).adjustment) != applied_) return;
    committed_ = applied_;
    // Les retouches successives d'un calque ne font qu'un état, tant que rien d'autre ne s'est passé (PhotoCraft #25854, #25613)
    if (joinsStep()) guard_->amendLast();
    else guard_->commit(label_);
    if (guard_) step_ = guard_->history().stateId(guard_->history().index());
    recordAdjustment(guard_->doc(), i);
}

bool AdjustDialog::joinsStep() const
{
    const img::History* h = guard_ ? &guard_->history() : nullptr;
    return h && step_ && !h->canRedo() && !guard_->undoOrRedoLast() && h->stateId(h->index()) == *step_;
}

void AdjustDialog::holdSteps()
{
    flush();
    held_ = true;
}

void AdjustDialog::releaseSteps(bool apart)
{
    held_ = false;
    if (apart) step_.reset();
}

void AdjustDialog::startStep()
{
    if (!embedded_) return;
    flush();
    step_.reset();
}

// L'étape « Modifier le calque de réglage », sur ce calque même s'il n'est plus l'actif ; des retouches qui se suivent n'en font
// qu'une (PhotoCraft)
void AdjustDialog::recordAdjustment(const img::Document& doc, int i)
{
    const recorder::Op op{.kind = recorder::Kind::SetAdjustment, .text = img::smartAdjustmentValue(*doc.layer(i).adjustment)};
    const int active = doc.activeOrNone();
    if (i == active) return recorder::add(op, recorder::Merge::Replace);
    std::vector<recorder::Op> ops{recorder::layer(doc, i), op};
    if (active >= 0) ops.push_back(recorder::layer(doc, active));
    recorder::add(ops);
}

std::optional<std::array<float, 3>> AdjustDialog::sampleImage(QPoint p) const
{
    if (!guard_) return std::nullopt;
    const int index = embedded_ ? layerIndex() : layer_;
    const auto c = guard_->sampleBeforeAdjustment(p, imagepick::sampleSize(), index);
    if (!c) return std::nullopt;
    return std::array<float, 3>{static_cast<float>(c->redF()), static_cast<float>(c->greenF()), static_cast<float>(c->blueF())};
}

std::optional<std::array<float, 3>> AdjustDialog::sampleRows(QPoint p) const
{
    if (!guard_) return std::nullopt;
    return guard_->sampleRowsBeforeAdjustment(p, imagepick::sampleSize(), embedded_ ? layerIndex() : layer_);
}

QWidget* AdjustDialog::pointPickers(Pickers pickers, std::function<void(img::PointPicker, const std::array<float, 3>&)> picked)
{
    // Comme Photoshop : trois pipettes, chacune marquée de sa couleur ; une pipette armée prélève sur l'image à
    // chaque clic, jusqu'à Échap ou un clic ailleurs
    auto* row = new QWidget;
    auto* l = new QHBoxLayout(row);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(2);
    const struct {
        img::PointPicker picker;
        QColor color;
        const char* tip;
        const char* name;
    } kinds[] = {{img::PointPicker::Black, QColor(0, 0, 0), QT_TR_NOOP("Prélever dans l'image pour définir le point noir"), "pickBlack"},
                 {img::PointPicker::Gray, QColor(128, 128, 128), QT_TR_NOOP("Prélever dans l'image pour définir le point gris"), "pickGray"},
                 {img::PointPicker::White, QColor(255, 255, 255), QT_TR_NOOP("Prélever dans l'image pour définir le point blanc"), "pickWhite"}};
    auto buttons = std::make_shared<std::vector<QPointer<QToolButton>>>();
    const bool lab = session_->doc().color.format.mode == img::ColorMode::Lab;
    for (const auto& k : kinds) {
        const bool available = pickers == Pickers::Image || (pickers == Pickers::Rows && !(lab && k.picker == img::PointPicker::Gray));
        QPixmap pm(22, 22);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            p.drawPixmap(0, 0, icons::get(QStringLiteral("pipette")).pixmap(16, 16));
            p.setPen(QColor(150, 150, 150));
            p.setBrush(k.color);
            p.drawRect(13, 13, 8, 8);
        }
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(k.name));
        b->setIcon(QIcon(pm));
        b->setIconSize(QSize(22, 22));
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setToolTip(available ? tr(k.tip) : tr("Indisponible dans ce mode de couleur"));
        b->setEnabled(available);
        l->addWidget(b);
        buttons->push_back(b);
        const img::PointPicker picker = k.picker;
        QPointer<QToolButton> self(b);
        connect(b, &QToolButton::toggled, this, [this, self, buttons, picker, pickers, picked](bool on) {
            if (!on) {
                if (imagepick::active()) imagepick::stop();
                return;
            }
            for (const auto& other : *buttons)
                if (other && other != self) {
                    const QSignalBlocker block(other.data());
                    other->setChecked(false);
                }
            imagepick::start(
                this,
                [this, picker, pickers, picked](QPoint p, Qt::KeyboardModifiers) {
                    if (const auto c = pickers == Pickers::Rows ? sampleRows(p) : sampleImage(p)) picked(picker, *c);
                },
                [self] {
                    if (self) {
                        const QSignalBlocker block(self.data());
                        self->setChecked(false);
                    }
                });
        });
    }
    l->addStretch(1);
    return row;
}

QToolButton* AdjustDialog::imageTool(const QString& tip, std::function<bool(QPoint)> pressed, std::function<void(QPoint, Qt::KeyboardModifiers)> dragged)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("adjustOnImage"));
    b->setIcon(icons::get(QStringLiteral("pointer")));
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setAutoRaise(true);
    QPointer<QToolButton> self(b);
    connect(b, &QToolButton::toggled, this, [this, self, pressed, dragged](bool on) {
        if (!on) {
            if (imagepick::active()) imagepick::stop();
            return;
        }
        const auto taken = std::make_shared<bool>(false);
        imagepick::start(
            this,
            [this, pressed, taken](QPoint p, Qt::KeyboardModifiers) {
                startStep(); // chaque glisser est un état de l'historique
                *taken = pressed(p);
            },
            [self] {
                if (!self) return;
                const QSignalBlocker block(self.data());
                self->setChecked(false);
            },
            [dragged, taken](QPoint by, Qt::KeyboardModifiers mods) {
                if (*taken) dragged(by, mods);
            });
    });
    return b;
}

QToolButton* AdjustDialog::whiteBalancePicker(std::function<void(const std::array<float, 3>&)> picked)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("whiteBalance"));
    b->setIcon(icons::get(QStringLiteral("pipette")));
    b->setText(tr("Balance des blancs"));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setCheckable(true);
    const auto& format = session_->doc().color.format;
    const bool available = format.mode == img::ColorMode::Rgb && format.sample != img::SampleType::F32;
    b->setEnabled(available);
    b->setToolTip(available ? tr("Cliquer dans l'image sur ce qui doit être gris") : tr("Indisponible dans ce mode de couleur"));
    QPointer<QToolButton> self(b);
    connect(b, &QToolButton::toggled, this, [this, self, picked](bool on) {
        if (!on) {
            if (imagepick::active()) imagepick::stop();
            return;
        }
        imagepick::start(
            this,
            [this, picked](QPoint p, Qt::KeyboardModifiers) {
                if (const auto c = sampleImage(p)) picked(*c);
            },
            [self] {
                if (!self) return;
                const QSignalBlocker block(self.data());
                self->setChecked(false);
            });
    });
    return b;
}

void AdjustDialog::setAdjustmentValue(const img::Adjustment& a)
{
    const int i = layerIndex();
    if (i < 0) return;
    guard_->setLayerAdjustment(i, a);
    applied_ = img::encodeAdjustment(*guard_->doc().layer(i).adjustment); // la graine d'un Grain vient de la session
    flush();
}

// Les réglages du dernier OK de chaque boîte, jusqu'à la fermeture d'Imagine
static bool atLast = false;
static std::map<img::Adjustment::Kind, img::Adjustment>& lastSettings()
{
    static std::map<img::Adjustment::Kind, img::Adjustment> settings;
    return settings;
}

img::Adjustment AdjustDialog::start(img::Adjustment::Kind kind) const
{
    if (initial_ && initial_->kind == kind) return *initial_;
    img::Adjustment a{.kind = kind};
    // Niveaux, Courbes et Mélangeur de couches règlent les encres d'une image CMJN et les composantes d'une image Lab ;
    // un masque ou une couche alpha reste un gris (PhotoCraft default_space)
    using K = img::Adjustment::Kind;
    if ((kind == K::Levels || kind == K::Curves || kind == K::ChannelMixer) && !session_->grayTarget()) {
        const auto mode = session_->doc().color.format.mode;
        if (mode == img::ColorMode::Cmyk) a.toneSpace = img::Adjustment::ToneSpace::Cmyk;
        if (mode == img::ColorMode::Lab) a.toneSpace = img::Adjustment::ToneSpace::Lab;
    }
    if (reopens(kind) && lastSettings()[kind].toneSpace == a.toneSpace) return lastSettings()[kind];
    return a;
}

bool AdjustDialog::reopens(img::Adjustment::Kind kind) const { return atLast && ordinary() && lastSettings().contains(kind); }

bool AdjustDialog::atLastSettings() const { return atLast && ordinary(); }

AdjustDialog::AtLast::AtLast(bool on) { atLast = on; }
AdjustDialog::AtLast::~AtLast() { atLast = false; }

AdjustDialog::AdjustDialog(QWidget* parent, Session* session, const QString& title) : QDialog(parent), session_(session)
{
    guard_ = session;
    QWidget* host = nullptr;
    if (pendingEdit()) {
        layer_ = pendingEdit()->index;
        initial_ = pendingEdit()->current;
        host = pendingEdit()->host;
        pendingEdit().reset(); // une seule boîte par portée
    }
    if (layer_ >= 0 && layer_ < session->doc().layerCount()) uid_ = session->doc().layer(layer_).uid;
    setWindowTitle(title);
    if (host) {
        // Dans le panneau Propriétés : un simple widget, les réglages puis les boutons de la boîte en ligne
        embedded_ = true;
        setParent(host, Qt::Widget);
        label_ = tr("Modifier le calque %1").arg(title);
        commitTimer_ = new QTimer(this);
        commitTimer_->setSingleShot(true);
        commitTimer_->setInterval(400);
        connect(commitTimer_, &QTimer::timeout, this, [this] {
            // Curseur encore tenu, ou Sélecteur de couleurs encore ouvert : Annuler y rend le réglage, sans état (PhotoCraft #8725)
            if (QApplication::mouseButtons() != Qt::NoButton || QApplication::activeModalWidget()) commitTimer_->start();
            else flush();
        });
        if (host->layout()) host->layout()->addWidget(this);
    }
    else imagepick::takeViewKeys(this); // posé le premier : les touches propres à une boîte passent avant
    auto* outer = new QBoxLayout(embedded_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    if (embedded_) outer->setContentsMargins(0, 0, 0, 0);
    form_ = new QGridLayout;
    form_->setColumnStretch(1, 1);
    outer->addLayout(form_, embedded_ ? 0 : 1);
    buttons_ = new QBoxLayout(embedded_ ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    if (embedded_) {
        form_->setHorizontalSpacing(3);
        form_->setVerticalSpacing(3);
        buttons_->setSpacing(1);
    }
    auto* ok = new QPushButton(tr("OK"));
    ok->setDefault(true);
    cancel_ = new QPushButton(tr("Annuler"));
    cancel_->setObjectName(QStringLiteral("adjustCancel"));
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel_, &QPushButton::clicked, this, &QDialog::reject);
    buttons_->addWidget(ok);
    buttons_->addWidget(cancel_);
    preview_ = new QCheckBox(tr("Aperçu"));
    preview_->setObjectName(QStringLiteral("preview"));
    preview_->setChecked(true);
    buttons_->addStretch(1);
    buttons_->addWidget(preview_);
    outer->addLayout(buttons_);
    connect(preview_, &QCheckBox::toggled, this, [this](bool on) {
        if (on || ownPreview_) changed();
        else hidePreview();
    });
    if (embedded_) {
        ok->setDefault(false);
        ok->hide();
        cancel_->hide();
        preview_->hide();
        show();
    }
}

namespace {
class AltReset final : public QObject {
public:
    AltReset(QDialog* dialog, QPushButton* cancel, std::function<void()> reset)
        : QObject(cancel), dialog_(dialog), cancel_(cancel), cancelText_(cancel->text())
    {
        // Éviter de déplacer le bouton sous la souris au changement de libellé.
        cancel_->setText(resetText_);
        cancel_->setMinimumWidth(cancel_->sizeHint().width());
        cancel_->setText(cancelText_);
        connect(cancel_, &QPushButton::clicked, this, [this, reset = std::move(reset)] {
            if (altDown_) reset();
            else dialog_->reject();
        });
        qApp->installEventFilter(this);
    }

private:
    bool eventFilter(QObject* object, QEvent* e) override
    {
        bool alt = altDown_;
        if (object == dialog_ && e->type() == QEvent::WindowDeactivate) alt = false;
        else if (object == dialog_ && e->type() == QEvent::WindowActivate) alt = QApplication::keyboardModifiers().testFlag(Qt::AltModifier);
        else if ((e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) && QApplication::activeModalWidget() == dialog_) {
            const auto* key = static_cast<QKeyEvent*>(e);
            if (key->key() == Qt::Key_Alt && !key->isAutoRepeat()) alt = e->type() == QEvent::KeyPress;
        } else if (object == cancel_ && e->type() == QEvent::MouseButtonPress) {
            alt = static_cast<QMouseEvent*>(e)->modifiers().testFlag(Qt::AltModifier);
        }
        if (altDown_ != alt) {
            altDown_ = alt;
            cancel_->setText(alt ? resetText_ : cancelText_);
        }
        return false;
    }

    QDialog* dialog_;
    QPushButton* cancel_;
    const QString cancelText_, resetText_ = AdjustDialog::tr("Réinitialiser");
    bool altDown_ = false;
};
} // namespace

void bindResetButton(QDialog* dialog, QPushButton* cancel, std::function<void()> reset)
{
    new AltReset(dialog, cancel, std::move(reset));
}

void AdjustDialog::setReset(std::function<void()> reset)
{
    if (embedded_) return;
    disconnect(cancel_, &QPushButton::clicked, this, &QDialog::reject);
    bindResetButton(this, cancel_, [this, reset = std::move(reset)] {
        reset();
        changed();
    });
}

void AdjustDialog::done(int r)
{
    if (embedded_) return;
    // Le filtre d'une boîte ordinaire aussi, si son aperçu passe par un autre fil
    const bool finishes = ownPreview_ ? finishes_ : layer_ < 0 && build_ && !previewBuild_ && live_ && live_->started();
    if (r == Accepted && finishes && isVisible()) {
        if (pending_ || (!preview_->isChecked() && !closing_)) { // le dernier changement, ou un aperçu décoché : à calculer quand même
            pending_ = false;
            if (ownPreview_) ownPreview_(true);
            else previewNow();
        }
        if (live_ && !live_->settled()) {
            if (!std::exchange(closing_, true)) {
                setCursor(Qt::BusyCursor);
                connect(live_, &LivePreview::idle, this, [this] { done(Accepted); });
            }
            live_->hurry();
            return;
        }
    }
    QDialog::done(r);
}

namespace {
using Readout = AdjustDialog::Readout;

// L'alerte d'un champ dont le nombre tapé, hors plage, vient d'être remplacé par le plus proche ; « rangeAlert » en est le titre.
// « rangeUnit » : l'unité écrite avec les limites ; « rangeValue » : la phrase demande une valeur, pas un entier. Les limites sont
// écrites sans séparateur de milliers. emptied : le champ a été vidé, et garde sa valeur. « holdsEnter » : OK y rend le curseur
void tellRange(QAbstractSpinBox* field, double min, double max, int decimals, bool emptied = false)
{
    QLocale plain = field->locale();
    plain.setNumberOptions(plain.numberOptions() | QLocale::OmitGroupSeparator);
    const QString unit = field->property("rangeUnit").toString();
    const bool value = field->property("rangeValue").toBool() || (decimals && !unit.isEmpty());
    const QString message = (emptied    ? QCoreApplication::translate("OptionsBar", "Saisie numérique incorrecte. Un entier compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.")
                             : value    ? QCoreApplication::translate("OptionsBar", "Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée.")
                             : decimals ? QCoreApplication::translate("OptionsBar", "Un nombre compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
                                        : QCoreApplication::translate("OptionsBar", "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée."))
                                .arg(plain.toString(min, 'f', decimals) + unit, plain.toString(max, 'f', decimals) + unit);
    QTimer::singleShot(0, field, [field, message] {
        if (!field->window()->isVisible()) return;
        auto* box = new QMessageBox(QMessageBox::Warning, field->property("rangeAlert").toString(), message, QMessageBox::Ok, field->window());
        box->setObjectName(QStringLiteral("rangeAlert"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        if (field->property("holdsEnter").toBool()) QObject::connect(box, &QDialog::finished, field, [field] {
            field->setFocus();
            field->selectAll();
        });
        box->open();
    });
}

// Tronquer la chaîne déjà formatée évite les erreurs d'arrondi binaire aux centièmes.
// Seule une saisie explicite remplace la valeur précise utilisée par l'aperçu et le filtre.
class AdjustmentField final : public QDoubleSpinBox {
public:
    explicit AdjustmentField(Readout format) : format_(format)
    {
        if (truncated()) setKeyboardTracking(false);
    }

protected:
    QString textFromValue(double v) const override
    {
        QString text = QDoubleSpinBox::textFromValue(v);
        if (format_ == Readout::Signed && v > 0) return locale().positiveSign() + text;
        if (truncated()) {
            const QString point = locale().decimalPoint();
            const auto pos = text.indexOf(point);
            if (pos >= 0) text.truncate(format_ == Readout::Integer ? pos : pos + point.size() + 2);
        }
        return text;
    }

    // « roundsTyped » : 2,55 tapé dans un champ au dixième donne 2,6 au lieu de refuser le second 5 (PhotoCraft #30276, #32361)
    QValidator::State validate(QString& text, int& pos) const override
    {
        const auto state = QDoubleSpinBox::validate(text, pos);
        if (state == QValidator::Invalid && (outside(text) || (holds() && (bare(text) == locale().negativeSign() || bare(text) == QLatin1String("-"))))) return QValidator::Intermediate; // fixup() le ramène et le dit
        return state == QValidator::Invalid && finer(text) ? QValidator::Acceptable : state;
    }

    // « rangeAlert », le titre d'une alerte : un nombre hors plage donne le plus proche, et l'alerte le dit, sauf avec
    // « quietRange ». « emptyAlert » : un champ vidé garde sa valeur et le dit aussi
    void fixup(QString& text) const override
    {
        const auto typed = outside(text);
        const bool emptied = !typed && property("emptyAlert").toBool() && bare(text).isEmpty();
        if (typed) text = prefix() + textFromValue(std::clamp(*typed, minimum(), maximum())) + suffix();
        else if (emptied) text = prefix() + textFromValue(value()) + suffix();
        else return QDoubleSpinBox::fixup(text);
        if (property("quietRange").toBool()) return;
        told_ = true;
        tellRange(const_cast<AdjustmentField*>(this), minimum(), maximum(), decimals(), emptied);
    }

    // « holdsEnter » : Entrée ne valide pas la boîte tant que l'alerte n'est pas lue
    void keyPressEvent(QKeyEvent* event) override
    {
        if (holds() && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
            told_ = false;
            interpretText();
            if (told_) return;
        }
        QDoubleSpinBox::keyPressEvent(event);
    }

    double valueFromText(const QString& text) const override
    {
        if (const auto typed = finer(text)) return *typed;
        if (truncated() && !lineEdit()->isModified() && text == prefix() + textFromValue(value()) + suffix())
            return value();
        return QDoubleSpinBox::valueFromText(text);
    }

private:
    bool holds() const { return property("holdsEnter").toBool(); }
    // Le texte tapé, sans le préfixe ni l'unité
    QString bare(QString text) const
    {
        if (!prefix().isEmpty() && text.startsWith(prefix())) text.remove(0, prefix().size());
        const QString unit = suffix().trimmed();
        text = text.trimmed();
        if (!unit.isEmpty() && text.endsWith(unit)) text.chop(unit.size());
        return text.trimmed();
    }
    std::optional<double> outside(QString text) const
    {
        if (property("rangeAlert").toString().isEmpty()) return std::nullopt;
        if (!suffix().isEmpty() && text.endsWith(suffix())) text.chop(suffix().size());
        bool ok = false;
        const double v = locale().toDouble(text.trimmed(), &ok);
        return ok && std::isfinite(v) && (v < minimum() || v > maximum()) ? std::optional(v) : std::nullopt;
    }
    // Un nombre de la plage tapé avec plus de décimales que le champ n'en montre, arrondi aux siennes
    std::optional<double> finer(QString text) const
    {
        if (!property("roundsTyped").toBool()) return std::nullopt;
        if (!suffix().isEmpty() && text.endsWith(suffix())) text.chop(suffix().size());
        text = text.trimmed();
        const auto point = text.indexOf(locale().decimalPoint());
        if (point < 0 || (decimals() && text.size() - point - 1 <= decimals())) return std::nullopt;
        if (point == text.size() - 1) text.chop(1); // la virgule d'un nombre entier, avant ses décimales
        bool ok = false;
        const double scale = std::pow(10.0, decimals()), v = std::floor(locale().toDouble(text, &ok) * scale + 0.5 + 1e-9) / scale;
        return ok && v >= minimum() && v <= maximum() ? std::optional(v) : std::nullopt;
    }
    bool truncated() const { return format_ == Readout::Integer || format_ == Readout::Hundredths; }
    Readout format_;
    mutable bool told_ = false; // fixup() vient de prévenir
};
} // namespace

QDoubleSpinBox* AdjustDialog::numberField() { return new AdjustmentField(Readout::Standard); }

QValidator::State WholeFilterField::validate(QString& text, int& pos) const
{
    const auto state = QSpinBox::validate(text, pos);
    return state == QValidator::Invalid && outside(text) ? QValidator::Intermediate : state;
}

void WholeFilterField::fixup(QString& text) const
{
    if (blank_) return;
    const auto typed = outside(text);
    if (!typed && emptied(text)) {
        text = prefix() + textFromValue(value()) + suffix();
        return tellRange(const_cast<WholeFilterField*>(this), minimum(), maximum(), 0, true);
    }
    if (!typed) return QSpinBox::fixup(text);
    text = prefix() + textFromValue(static_cast<int>(std::clamp<qlonglong>(*typed, minimum(), maximum()))) + suffix();
    tellRange(const_cast<WholeFilterField*>(this), minimum(), maximum(), 0);
}

bool WholeFilterField::emptied(QString text) const
{
    if (!property("emptyAlert").toBool()) return false;
    if (!prefix().isEmpty() && text.startsWith(prefix())) text.remove(0, prefix().size());
    if (const QString unit = suffix().trimmed(); !unit.isEmpty() && text.trimmed().endsWith(unit)) text = text.trimmed().chopped(unit.size());
    return text.trimmed().isEmpty();
}

bool WholeFilterField::refusesEmpty()
{
    if (!emptied(lineEdit()->text())) return false;
    interpretText();
    return true;
}

void WholeFilterField::showValue(bool shown)
{
    if (shown != blank_) return;
    if (shown) return blank_ = false, setSuffix(unit_);
    setMinimumWidth(sizeHint().width()); // la boîte garde sa mise en page
    unit_ = suffix();
    blank_ = true;
    setSuffix({});
}

void WholeFilterField::keyPressEvent(QKeyEvent* event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && refusesEmpty()) return;
    QSpinBox::keyPressEvent(event);
}

std::optional<qlonglong> WholeFilterField::outside(QString text) const
{
    if (property("rangeAlert").toString().isEmpty()) return std::nullopt;
    if (!prefix().isEmpty() && text.startsWith(prefix())) text.remove(0, prefix().size());
    if (!suffix().isEmpty() && text.endsWith(suffix())) text.chop(suffix().size());
    bool ok = false;
    const qlonglong v = locale().toLongLong(text.trimmed(), &ok);
    return ok && (v < minimum() || v > maximum()) ? std::optional(v) : std::nullopt;
}

QDoubleSpinBox* AdjustDialog::addSlider(const QString& label, double min, double max, double value, int decimals, Readout format, std::optional<TrackScale> track)
{
    const double scale = std::pow(10.0, decimals);
    auto* field = new AdjustmentField(format);
    field->setDecimals(decimals);
    field->setRange(min, max);
    field->setValue(value);
    field->setAccessibleName(label);
    auto* slider = new ScaledSlider(track.value_or(trackScaleFor(min, max)));
    slider->setAccessibleName(label);
    if (format == Readout::Signed) {
        const QString range = tr("Minimum : %1, Maximum : %2").arg(min).arg(max);
        field->setToolTip(range);
        field->setAccessibleDescription(range);
        slider->setToolTip(range);
        slider->setAccessibleDescription(range);
    }
    slider->bringsHome(field);
    slider->setRange(static_cast<int>(std::lround(min * scale)), static_cast<int>(std::lround(max * scale)));
    slider->setValue(static_cast<int>(std::lround(value * scale)));
    connect(slider, &QSlider::valueChanged, field, [field, scale](int v) { field->setValue(v / scale); });
    connect(field, &QDoubleSpinBox::valueChanged, slider, [slider, scale](double v) {
        const QSignalBlocker block(slider);
        slider->setValue(static_cast<int>(std::lround(v * scale)));
    });
    connect(field, &QDoubleSpinBox::valueChanged, this, &AdjustDialog::changed);
    form_->addWidget(new QLabel(label), rows_, 0);
    form_->addWidget(field, rows_, 2);
    form_->addWidget(slider, rows_ + 1, 0, 1, 3);
    rows_ += 2;
    return field;
}

namespace {
// Le cadran s'éteint avec son champ
class DialFollowsField : public QObject {
public:
    DialFollowsField(QWidget* field, AngleDial* dial) : QObject(dial), dial_(dial) { field->installEventFilter(this); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() == QEvent::EnabledChange) dial_->setEnabled(static_cast<QWidget*>(o)->isEnabledTo(dial_->parentWidget()));
        return false;
    }

private:
    AngleDial* dial_;
};
} // namespace

QDoubleSpinBox* AdjustDialog::addAngle(const QString& label, double min, double max, double value)
{
    QDoubleSpinBox* field = addSlider(label, min, max, value);
    // Le curseur reste, caché : les actions enregistrées et les filtres d'un PSD comptent les champs de la boîte
    form_->itemAtPosition(rows_ - 1, 0)->widget()->hide();
    auto* dial = new AngleDial;
    dial->setObjectName(QStringLiteral("filterAngleDial"));
    dial->setAccessibleName(label);
    dial->setAngle(value);
    connect(dial, &AngleDial::moved, field, [dial, field](double a) {
        // Les flèches gardent le tour du champ : 270° donne 271°, pas −89°
        const double turn = dial->dragging() ? 0 : 360 * std::round((field->value() - a) / 360);
        field->setValue(a + turn < field->minimum() || a + turn > field->maximum() ? a : a + turn);
    });
    connect(field, &QDoubleSpinBox::valueChanged, dial, &AngleDial::setAngle);
    form_->addWidget(dial, rows_ - 2, 1, Qt::AlignRight | Qt::AlignVCenter);
    new DialFollowsField(field, dial);
    return field;
}

void AdjustDialog::addRow(const QString& label, QWidget* field)
{
    form_->addWidget(new QLabel(label), rows_, 0);
    // Un nom de préréglage long ne doit pas élargir le panneau.
    if (embedded_ && qobject_cast<QComboBox*>(field)) field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    form_->addWidget(field, rows_++, 1, 1, 2);
}

void AdjustDialog::nameKey(QWidget* field)
{
    const int at = form_->indexOf(field);
    if (at < 0) return;
    int row = 0, column = 0, rows = 0, columns = 0;
    form_->getItemPosition(at, &row, &column, &rows, &columns);
    auto* name = qobject_cast<QLabel*>(form_->itemAtPosition(row, 0)->widget());
    if (!name) return;
    name->setText(QLatin1Char('&') + name->text());
    name->setBuddy(field);
}

void AdjustDialog::addBeside(QWidget* field, int rows)
{
    form_->addWidget(field, rows_ - rows, 3, rows, 1, Qt::AlignVCenter);
}

void AdjustDialog::toggleWithAltP()
{
    if (embedded_ || layer_ >= 0) return; // pas de case Aperçu
    auto* shortcut = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_P), this);
    connect(shortcut, &QShortcut::activated, this, [this] {
        if (!preview_->isEnabled()) return;
        preview_->toggle();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && QT_CONFIG(accessibility)
        QAccessibleAnnouncementEvent message(preview_, preview_->isChecked() ? tr("Aperçu activé") : tr("Aperçu désactivé"));
        QAccessible::updateAccessibility(&message);
#endif
    });
}

void AdjustDialog::enableRows(int from, int to, bool on)
{
    for (int row = from; row < to; ++row)
        for (int column = 0; column < form_->columnCount(); ++column)
            if (auto* item = form_->itemAtPosition(row, column); item && item->widget()) item->widget()->setEnabled(on);
}

void AdjustDialog::showRows(int from, int to, bool on)
{
    for (int i = 0; i < form_->count(); ++i) {
        int row = 0, column = 0, rowSpan = 0, columnSpan = 0;
        form_->getItemPosition(i, &row, &column, &rowSpan, &columnSpan);
        if (QWidget* w = form_->itemAt(i)->widget(); w && row >= from && row < to) w->setVisible(on);
    }
}

void AdjustDialog::addRow(QWidget* wide)
{
    form_->addWidget(wide, rows_++, 0, 1, 3);
}

// Les changements rapprochés (curseur glissé) ne relancent qu'un aperçu
void AdjustDialog::changed()
{
    if (pending_) return;
    pending_ = true;
    QTimer::singleShot(0, this, &AdjustDialog::refresh);
}

void AdjustDialog::setAdjustment(std::function<img::Adjustment()> build)
{
    adjustment_ = build;
    build_ = [build = std::move(build)]() -> Session::Filter {
        const img::Adjustment adj = build();
        return [adj](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::applyAdjustment(p, doc, adj, sel); };
    };
    // Chaque pixel seul : le même calcul à toute échelle
    liveBuild_ = [this] {
        const Session::Filter filter = build_();
        return LiveFilter{filter, [filter](double) { return filter; }, 0, 0};
    };
}

void AdjustDialog::hidePreview()
{
    if (live_) live_->stop();
    session_->hidePreview();
}

LivePreview& AdjustDialog::live()
{
    if (!live_) {
        live_ = new LivePreview(this, session_, qobject_cast<CanvasWidget*>(imagepick::view()));
        live_->setPane(pane_);
    }
    return *live_;
}

void AdjustDialog::previewNow()
{
    LiveFilter filter = liveBuild_ ? liveBuild_() : LiveFilter{};
    if (previewBuild_ || !filter.full) filter.full = previewBuild_ ? previewBuild_() : build_();
    if (const Session::Filter full = filter.full; !live().request(std::move(filter))) session_->previewFilter(full);
}

void AdjustDialog::refresh()
{
    pending_ = false;
    if (steps_) steps_();
    if (ownPreview_) {
        ownPreview_(preview_->isChecked() || closing_);
        return;
    }
    if (embedded_) {
        const int i = layerIndex();
        if (i < 0 || !adjustment_) return;
        const img::Adjustment a = adjustment_();
        guard_->setLayerAdjustment(i, a);
        applied_ = img::encodeAdjustment(*guard_->doc().layer(i).adjustment);
        commitTimer_->start();
        return;
    }
    if (layer_ >= 0) {
        if (adjustment_) session_->setLayerAdjustment(layer_, adjustment_());
        return;
    }
    if (build_ && (preview_->isChecked() || closing_)) previewNow();
}

void AdjustDialog::setPreviewAvailable(bool available)
{
    preview_->setEnabled(available);
}

void AdjustDialog::setOwnPreview(QWidget* view, std::function<void(bool)> refresh)
{
    ownPreview_ = std::move(refresh);
    if (!view) return; // calque de filtre : aperçu sur la zone de travail
    auto* outer = static_cast<QBoxLayout*>(layout());
    outer->insertWidget(0, view, 1);
    // La vue prend la place en plus ; les réglages restent groupés en haut
    outer->setStretchFactor(form_, 0);
    form_->setColumnMinimumWidth(1, 60);
    form_->setRowStretch(rows_, 1);
}

void AdjustDialog::showPane(std::function<img::Document()> before, bool beside)
{
    auto* canvas = pane_ || embedded_ ? nullptr : qobject_cast<CanvasWidget*>(imagepick::view());
    if (!canvas || canvas->session() != session_) return;
    pane_ = new FilterPane(session_, canvas, std::move(before));

    auto* outer = static_cast<QBoxLayout*>(layout());
    outer->removeItem(form_);
    form_->setParent(nullptr);
    auto* rows = new QVBoxLayout; // les réglages restent groupés quand la boîte grandit
    rows->addLayout(form_);
    auto* body = new QBoxLayout(QBoxLayout::TopToBottom);
    body->addLayout(rows);
    body->addWidget(pane_, 1);
    outer->insertLayout(0, body, 1);

    // Les boutons au pied : Aperçu, ceux du filtre, puis OK et Annuler
    outer->setDirection(QBoxLayout::TopToBottom);
    std::vector<QWidget*> own;
    while (QLayoutItem* item = buttons_->takeAt(0)) {
        if (QWidget* w = item->widget()) own.push_back(w);
        delete item;
    }
    buttons_->setDirection(QBoxLayout::LeftToRight);
    std::stable_partition(own.begin(), own.end(), [this](QWidget* w) { return w == preview_; });
    const auto last = std::stable_partition(own.begin(), own.end(), [this](QWidget* w) {
        auto* b = qobject_cast<QPushButton*>(w);
        return w != cancel_ && !(b && b->isDefault());
    });
    for (auto w = own.begin(); w != own.end(); ++w) {
        if (w == last) buttons_->addStretch(1);
        buttons_->addWidget(*w);
    }

    const QScreen* screen = parentWidget() ? parentWidget()->screen() : nullptr;
    if (beside || (screen && sizeHint().height() > screen->availableGeometry().height() * 85 / 100)) {
        body->setDirection(QBoxLayout::RightToLeft);
        rows->addStretch(1);
    }

    // Comparer : la case tenue montre l'image sans le filtre
    connect(preview_, &QCheckBox::pressed, pane_, [this] { pane_->setComparing(preview_->isChecked()); });
    connect(preview_, &QCheckBox::released, pane_, [this] { pane_->setComparing(false); });
}

void AdjustDialog::centerPane(QPointF doc)
{
    if (pane_) pane_->centerOn(doc);
}

QCursor AdjustDialog::locatorCursor()
{
    QPixmap square(15, 15);
    square.fill(Qt::transparent);
    QPainter p(&square);
    p.setPen(Qt::black);
    p.drawRect(1, 1, 12, 12);
    p.drawRect(3, 3, 8, 8);
    p.setPen(Qt::white);
    p.drawRect(2, 2, 10, 10);
    p.end();
    return QCursor(square, 7, 7);
}

namespace {
// Annuler et Rétablir remontent les réglages de la boîte ouverte, pas l'historique du document ; un glisser ne fait qu'un pas
// (PhotoCraft #4697)
class DialogSteps final : public QObject {
public:
    explicit DialogSteps(AdjustDialog* dialog) : QObject(dialog), dialog_(dialog)
    {
        setObjectName(QStringLiteral("dialogSteps"));
        settle_.setSingleShot(true);
        connect(&settle_, &QTimer::timeout, this, [this] {
            // Ni pendant un glisser, ni tant qu'une boîte ouverte par celle-ci (Sélecteur de couleurs, Options…) essaie ses valeurs
            if (QApplication::mouseButtons() != Qt::NoButton || (QApplication::activeModalWidget() && QApplication::activeModalWidget() != dialog_)) settle_.start(50);
            else settle();
        });
        for (const bool back : {true, false})
            connect(new QShortcut(back ? QKeySequence::Undo : QKeySequence::Redo, dialog), &QShortcut::activated, this, [this, back] { step(back); });
        new UndoKeys(dialog, [this](bool back) { step(back); });
        // Les réglages d'un filtre dynamique ou d'une action n'arrivent qu'après l'affichage
        QTimer::singleShot(0, this, [this] { QTimer::singleShot(0, this, &DialogSteps::open); });
        qApp->installEventFilter(this); // une machine lente peut livrer le premier geste avant ce relevé
    }
    void changed() { settle_.start(0); }

protected:
    bool eventFilter(QObject* object, QEvent* e) override
    {
        switch (e->type()) {
        case QEvent::KeyPress: case QEvent::ShortcutOverride: case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick: case QEvent::Wheel:
        case QEvent::TabletPress: case QEvent::TouchBegin: case QEvent::InputMethod:
            if (const auto* widget = qobject_cast<QWidget*>(object); widget && widget->window() == dialog_) open();
            break;
        default: break;
        }
        return false;
    }

private:
    // Les valeurs d'ouverture, que le dernier Annuler rend
    void open()
    {
        qApp->removeEventFilter(this);
        if (now_.empty()) now_ = read();
        setProperty("ready", true);
    }
    struct State {
        std::vector<std::string> values; // les champs, puis le réglage entier encodé d'une boîte qui en a un
        QStringList presets;             // le nom montré par chaque liste de préréglages
        std::optional<img::Adjustment> table; // Correspondance de couleurs : le réglage seul, dont les états partagent la table
        bool empty() const { return values.empty() && !table; }
    };

    // Aperçu et « Afficher plus d'options » ne sont pas des réglages
    std::vector<std::pair<QCheckBox*, bool>> holdViewBoxes() const
    {
        std::vector<std::pair<QCheckBox*, bool>> held;
        for (auto* box : dialog_->findChildren<QCheckBox*>())
            if (box == dialog_->previewBox() || box->property("viewOnly").toBool()) {
                const QSignalBlocker block(box);
                held.emplace_back(box, box->isChecked());
                box->setChecked(true);
            }
        return held;
    }
    static void release(const std::vector<std::pair<QCheckBox*, bool>>& held)
    {
        for (const auto& [box, on] : held) {
            const QSignalBlocker block(box);
            box->setChecked(on);
        }
    }
    QList<QComboBox*> presetLists() const
    {
        return dialog_->findChildren<QComboBox*>(QRegularExpression(QStringLiteral("Preset$")));
    }
    State read() const
    {
        State state;
        if (auto now = dialog_->adjustment(); now && now->kind == img::Adjustment::Kind::ColorLookup) {
            state.table = std::move(now);
            return state;
        }
        std::vector<std::string> details;
        const auto held = holdViewBoxes();
        ActionsPanel::captureDialog(dialog_, state.values, details);
        release(held);
        for (const auto* list : presetLists()) state.presets << list->currentText();
        return state;
    }
    // Montrer une autre couche ou une autre plage de teintes ne change pas le réglage
    bool same(const State& a, const State& b) const
    {
        if (a.table && b.table) {
            const auto &x = *a.table, &y = *b.table;
            return x.lutName == y.lutName && x.lutSize == y.lutSize && x.lutFormat == y.lutFormat && x.lutDataBgr == y.lutDataBgr && x.lutTableRgb == y.lutTableRgb &&
                   x.tetrahedral == y.tetrahedral && x.dither == y.dither && (x.lut == y.lut || (x.lut && y.lut && *x.lut == *y.lut));
        }
        return dialog_->adjustment() && !a.values.empty() && !b.values.empty() ? a.values.back() == b.values.back() : a.values == b.values;
    }
    void settle()
    {
        if (stepping_) return;
        State next = read();
        if (now_.empty() || same(next, now_)) {
            now_ = std::move(next);
            return;
        }
        // Un champ de texte a repris de lui-même la valeur d'avant
        if (!undo_.empty() && same(undo_.back(), next)) {
            undo_.pop_back();
            redo_.push_back(std::exchange(now_, std::move(next)));
            return;
        }
        if (undo_.size() >= 100) undo_.erase(undo_.begin());
        undo_.push_back(std::exchange(now_, std::move(next)));
        redo_.clear();
    }
    void show(const State& target)
    {
        const QVariant recorded = dialog_->property("recordedValues");
        const auto held = holdViewBoxes();
        ActionsPanel::applyDialog(dialog_, target.values);
        release(held);
        dialog_->setProperty("recordedValues", recorded);
        if (dialog_->adjustment())
            if (const auto a = img::storedSmartAdjustment({target.values.back()})) dialog_->showAdjustment(*a);
        const auto lists = presetLists();
        for (qsizetype i = 0; i < std::min(lists.size(), target.presets.size()); ++i)
            if (const int row = lists[i]->findText(target.presets[i]); row >= 0) {
                const QSignalBlocker block(lists[i]);
                lists[i]->setCurrentIndex(row);
            }
    }
    void step(bool back)
    {
        settle_.stop();
        settle();
        auto &from = back ? undo_ : redo_, &to = back ? redo_ : undo_;
        if (from.empty()) return;
        const State target = std::move(from.back());
        from.pop_back();
        stepping_ = true;
        target.table ? dialog_->showAdjustment(*target.table) : show(target);
        stepping_ = false;
        to.push_back(std::exchange(now_, read()));
        dialog_->changed();
    }
    AdjustDialog* dialog_;
    QTimer settle_;
    State now_;
    std::vector<State> undo_, redo_;
    bool stepping_ = false;
};
} // namespace

void AdjustDialog::keepSteps()
{
    if (embedded_ || steps_) return;
    auto* steps = new DialogSteps(this);
    steps_ = [steps] { steps->changed(); };
}

// Une boîte déplacée se rouvre au même endroit, ramenée dans l'écran ; chacune a le sien (PhotoCraft #1822)
void AdjustDialog::keepPlace(QString name)
{
    const QString key = QStringLiteral("dialogPlaces/") + name.replace(QLatin1Char('/'), QLatin1Char('-'));
    if (const QVariant kept = QSettings().value(key); kept.canConvert<QPoint>()) {
        const QPoint at = kept.toPoint();
        const QScreen* screen = QGuiApplication::screenAt(at);
        if (!screen) screen = parentWidget() ? parentWidget()->screen() : QGuiApplication::primaryScreen();
        const QRect room = screen->availableGeometry();
        const QSize size = isVisible() || testAttribute(Qt::WA_Resized) ? this->size() : sizeHint();
        move(std::clamp(at.x(), room.left(), std::max(room.left(), room.right() + 1 - size.width())),
             std::clamp(at.y(), room.top(), std::max(room.top(), room.bottom() + 1 - size.height())));
    }
    // Le gestionnaire de fenêtres la place à l'ouverture : seul ce qui suit est un déplacement
    const auto opened = std::make_shared<std::optional<QPoint>>();
    QTimer::singleShot(200, this, [this, opened] { *opened = pos(); });
    connect(this, &QDialog::finished, this, [this, opened, key] {
        if (*opened && pos() != **opened) QSettings().setValue(key, pos());
    });
}

namespace {
// Les réglages d'une boîte plus haute que l'écran
class FormScroll final : public QScrollArea {
public:
    FormScroll(QGridLayout* form, int most) : most_(most)
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* body = new QWidget;
        body->setLayout(form);
        form->setContentsMargins(0, 0, 0, 0);
        setWidget(body);
    }
    QSize sizeHint() const override { return QSize(wide(widget()->sizeHint()), std::min(widget()->sizeHint().height(), most_)); }
    QSize minimumSizeHint() const override { return QSize(wide(widget()->minimumSizeHint()), std::min(sizeHint().height(), 120)); }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() == QEvent::LayoutRequest) updateGeometry(); // une ligne montrée ou cachée
        return QScrollArea::eventFilter(o, e);
    }

private:
    int wide(QSize s) const { return s.width() + verticalScrollBar()->sizeHint().width(); }
    int most_;
};
} // namespace

// Une boîte trop haute pour l'écran fait défiler ses réglages : l'aperçu, OK et Annuler restent en vue (PhotoCraft #1822)
void AdjustDialog::fitScreen()
{
    const QScreen* screen = isVisible() || !parentWidget() ? this->screen() : parentWidget()->screen();
    if (embedded_ || !screen || !layout()) return;
    const int bar = isVisible() ? frameGeometry().height() - height() : 40;
    const int room = screen->availableGeometry().height() - bar;
    auto* place = qobject_cast<QBoxLayout*>(form_->parent());
    if (place && layout()->totalMinimumSize().height() > room) {
        // Les actions relisent les champs dans l'ordre de leur création, que le changement de parent bouleverse
        QVariantList order;
        for (QWidget* w : findChildren<QWidget*>()) order << QVariant::fromValue<QObject*>(w);
        setProperty("fieldOrder", order);
        const int rest = sizeHint().height() - form_->sizeHint().height(), at = place->indexOf(form_), stretch = place->stretch(at);
        place->removeItem(form_);
        form_->setParent(nullptr);
        auto* scroll = new FormScroll(form_, std::max(120, room - rest));
        scroll->setObjectName(QStringLiteral("formScroll"));
        place->insertWidget(at, scroll, stretch);
        layout()->activate();
    }
    if (isVisible() ? height() > room : sizeHint().height() > room) resize(std::max(width(), sizeHint().width()), room);
}

bool AdjustDialog::event(QEvent* e)
{
    const bool done = QDialog::event(e);
    if (e->type() == QEvent::LayoutRequest && isVisible() && !embedded_ && qobject_cast<QBoxLayout*>(form_->parent()) &&
        layout()->totalMinimumSize().height() > screen()->availableGeometry().height()) // des lignes montrées en cours de route
        QTimer::singleShot(0, this, &AdjustDialog::fitScreen);
    return done;
}

bool AdjustDialog::run(const QString& label, bool layerCopy)
{
    fitScreen();
    if (pane_ && !findChild<QWidget*>(QStringLiteral("canvasDrag"), Qt::FindDirectChildrenOnly) &&
        !findChild<QWidget*>(QStringLiteral("canvasPick"), Qt::FindDirectChildrenOnly))
        imagepick::attachDrag(this, {[this] { return pane_ != nullptr; }, [this](QPointF p, Qt::KeyboardModifiers) { centerPane(p); }, [](QPointF) {}, {}, {},
                                     [cursor = locatorCursor()](QPointF) { return cursor; }});
    if (ownPreview_) {
        ownPreview_(true);
        const bool ok = exec() == QDialog::Accepted;
        if (live_) live_->stop();
        return ok;
    }
    if (adjustment_) keepSteps();
    if (!embedded_) keepPlace(label);
    if (embedded_) {
        // Le calque garde son réglage ; la boîte reste dans le panneau
        applied_ = committed_ = initial_ ? img::encodeAdjustment(*initial_) : std::vector<uint8_t>{};
        // Un préréglage a son propre état, le filtre d'un Filtre photo aussi (PhotoCraft #20598), sauf en Noir et blanc
        const bool photo = initial_ && initial_->kind == img::Adjustment::Kind::PhotoFilter;
        for (QComboBox* names : findChildren<QComboBox*>())
            if ((names->objectName().endsWith(QLatin1String("Preset")) && names->objectName() != QLatin1String("bwPreset")) ||
                (photo && names->objectName() == QLatin1String("filter")))
                connect(names, &QComboBox::activated, this, &AdjustDialog::startStep);
        return false;
    }
    if (layer_ >= 0) {
        // Calque de réglage : le réglage change en direct ; OK le garde en un état, Annuler rend celui d'avant
        preview_->hide();
        if (adjustment_) session_->setLayerAdjustment(layer_, adjustment_());
        const bool ok = exec() == QDialog::Accepted;
        if (ok && adjustment_) {
            const img::Adjustment now = adjustment_();
            session_->setLayerAdjustment(layer_, now);
            if (!initial_ || img::encodeAdjustment(now) != img::encodeAdjustment(*initial_)) session_->commit(label);
        } else if (initial_) {
            session_->setLayerAdjustment(layer_, *initial_);
        }
        return ok;
    }
    // Un nombre hors plage tapé dans une boîte de filtre donne le plus proche, et une alerte le dit ; quelques filtres y mettent leur nom
    if (build_ && !adjustment_)
        for (auto* field : findChildren<QAbstractSpinBox*>()) {
            if (!field->property("rangeAlert").toString().isEmpty() || field->wrapping()) continue;
            field->setProperty("rangeAlert", QStringLiteral("Imagine"));
            // Les limites portent alors l'unité du champ ; sous le nom d'un filtre, elles restent nues (PhotoCraft Alert::range)
            if (field->property("rangeUnit").isValid()) continue;
            const auto* number = qobject_cast<QDoubleSpinBox*>(field);
            const auto* whole = qobject_cast<QSpinBox*>(field);
            field->setProperty("rangeUnit", number ? number->suffix() : whole ? whole->suffix() : QString());
        }
    if (build_) previewNow();
    if (build_ && !preview_->isChecked()) hidePreview(); // la boîte rouvre sans aperçu
    const bool ok = exec() == QDialog::Accepted;
    if (ok && adjustment_ && ordinary()) {
        const img::Adjustment last = adjustment_();
        lastSettings().insert_or_assign(last.kind, last);
    }
    if (ok && liveBuild_ && session_->capturingFilter()) {
        LiveFilter live = liveBuild_();
        session_->capturePartial({std::move(live.partial), live.smallest, live.overlap});
    }
    // L'aperçu complet des derniers réglages est le résultat ; sinon (petite image, action enregistrée ou rejouée) il se calcule ici
    const bool made = live_ && live_->complete() && !previewBuild_ && !pending_ && session_->previewing();
    if (live_) live_->stop();
    if (ok && build_ && !made) {
        // Un aperçu à part, comme celui du Flou de l'objectif : le calcul complet se fait hors du fil de la fenêtre
        if (!layerCopy && session_->changesTargetLate()) {
            session_->endPreview(false, label);
            session_->applyFilterNow(build_(), label);
            return ok;
        }
        session_->previewFilter(build_());
    }
    session_->endPreview(ok, label, layerCopy);
    return ok;
}

namespace {

// Ce que règle la boîte, sans son aperçu. Un filtre dynamique rouvert se règle sur ce qui lui arrive, pas sur ce qu'il a
// déjà changé (PhotoCraft #9301)
std::optional<img::Plane> adjustmentInput(Session* s)
{
    return s->smartFilterPending() && s->smartFilterTarget() ? s->filterInput() : s->paintTargetBeforePreview();
}

// Histogramme de la luminosité (30 R + 59 G + 11 B) des pixels du calque cible, dans la sélection
std::array<int, 256> luminosityHistogram(Session* s)
{
    std::array<int, 256> hist{};
    const std::optional<img::Plane> target = adjustmentInput(s);
    if (!target) return hist;
    const img::Rect area = target->bounds().intersected(s->doc().bounds());
    if (area.empty()) return hist;
    std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4), cover(area.w, 255);
    const bool masked = s->doc().hasSelection();
    for (int y = area.y; y < area.bottom(); ++y) {
        target->pixels.readRect({area.x - target->x, y - target->y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        if (masked) s->doc().selection().readRow(y, area.x, area.w, cover.data());
        for (int x = 0; x < area.w; ++x) {
            const uint8_t* p = &row[static_cast<size_t>(x) * 4];
            if (p[3] == 0 || cover[x] < 128) continue; // sélectionné à moitié au moins (PhotoCraft #26669)
            const auto u = [p](int c) { return p[3] == 255 ? c : std::min(255, (c * 255 + p[3] / 2) / p[3]); };
            ++hist[(30 * u(p[0]) + 59 * u(p[1]) + 11 * u(p[2]) + 50) / 100];
        }
    }
    return hist;
}

// Histogrammes des couches rouge, vert, bleu et de leur somme (composite RVB), dans la sélection
// Calque de réglage : les pixels (non prémultipliés) de l'image sous le calque i, fusion des calques du dessous,
// comme les histogrammes de Photoshop dans Propriétés ; une ligne sur n au-delà de 4 millions de pixels
template <class F>
void belowPixels(Session* s, int i, F&& visit)
{
    img::Document d = s->doc();
    if (i < 0 || i >= d.layerCount()) return;
    std::vector<int> ancestors;
    for (int a = d.parentOf(i); a >= 0; a = d.parentOf(a)) ancestors.push_back(a);
    for (int j = i; j < d.layerCount(); ++j)
        if (std::find(ancestors.begin(), ancestors.end(), j) == ancestors.end()) d.layer(j).visible = false;
    const img::Rect b = d.bounds();
    const int step = std::max<int>(1, static_cast<int>(static_cast<int64_t>(b.w) * b.h / 4'000'000));
    std::vector<uint8_t> row(static_cast<size_t>(b.w) * 4);
    for (int y = 0; y < b.h; y += step) {
        d.composite({0, y, b.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        for (int x = 0; x < b.w; ++x) {
            const uint8_t* p = &row[static_cast<size_t>(x) * 4];
            if (p[3] == 0) continue;
            const auto u = [p](int c) { return p[3] == 255 ? p[c] : std::min(255, (p[c] * 255 + p[3] / 2) / p[3]); };
            visit(u(0), u(1), u(2));
        }
    }
}

std::array<std::array<int, 256>, 5> belowHistograms(Session* s, int i, Adjustment::ToneSpace space)
{
    std::array<std::array<int, 256>, 5> hist{};
    const bool ink = space == Adjustment::ToneSpace::Cmyk;
    if ((ink && s->doc().color.format.mode == img::ColorMode::Cmyk) ||
        (space == Adjustment::ToneSpace::Lab && s->doc().color.format.mode == img::ColorMode::Lab)) {
        img::Document d = s->doc();
        if (i < 0 || i >= d.layerCount()) return hist;
        d.hideLayersAbove(i);
        d.layer(i).visible = false;
        const auto b = d.bounds();
        const int stride = d.color.format.channels();
        const int step = std::max(1, int(int64_t(b.w) * b.h / 4'000'000));
        std::vector<float> row(size_t(b.w) * stride);
        for (int y = 0; y < b.h; y += step) {
            d.compositeChannels({0, y, b.w, 1}, row.data(), false);
            for (int x = 0; x < b.w; ++x) {
                const auto* px = &row[size_t(x) * stride];
                if (px[stride - 1] <= 0) continue;
                for (int k = 0; k < stride - 1; ++k) {
                    const int level = int(std::lround(255 * std::clamp(ink ? 1 - px[k] : px[k], 0.f, 1.f)));
                    ++hist[k + 1][level];
                    ++hist[0][level];
                }
            }
        }
        return hist;
    }
    belowPixels(s, i, [&](int r, int g, int b) {
        for (int c = 0; c < 3; ++c) {
            const int v = c == 0 ? r : c == 1 ? g : b;
            ++hist[c + 1][v];
            ++hist[0][v];
        }
    });
    return hist;
}

std::array<int, 256> belowLuminosity(Session* s, int i)
{
    std::array<int, 256> hist{};
    belowPixels(s, i, [&](int r, int g, int b) { ++hist[(30 * r + 59 * g + 11 * b + 50) / 100]; });
    return hist;
}

// Les couches choisies seules comptent dans la première entrée. Avec l'espace CMJN ou Lab, les valeurs exactes du calque
// (les encres mesurent la lumière du papier, comme leurs courbes) ; une ligne sur n au-delà de 4 millions de pixels.
std::array<std::array<int, 256>, 5> channelHistograms(Session* s, Adjustment::ToneSpace space = Adjustment::ToneSpace::Rgb)
{
    std::array<std::array<int, 256>, 5> hist{};
    const std::optional<img::Plane> target = adjustmentInput(s);
    if (!target) return hist;
    const img::Rect area = target->bounds().intersected(s->doc().bounds());
    if (area.empty()) return hist;
    const bool every = s->grayTarget() || s->allColorsTargeted();
    const auto counted = [&](int c) { return every || (s->colorTarget() >> c & 1); };
    if (const auto& color = target->pixels.color(); color && space != Adjustment::ToneSpace::Rgb &&
        color->format.mode == (space == Adjustment::ToneSpace::Cmyk ? img::ColorMode::Cmyk : img::ColorMode::Lab)) {
        const bool ink = space == Adjustment::ToneSpace::Cmyk, selected = s->doc().hasSelection();
        const int stride = color->format.channels(), colors = color->format.colors();
        const int step = std::max(1, static_cast<int>(static_cast<int64_t>(area.w) * area.h / 4'000'000));
        std::vector<float> values(static_cast<size_t>(area.w) * stride);
        std::vector<uint8_t> in(area.w, 255);
        for (int y = area.y; y < area.bottom(); y += step) {
            img::readNative(target->pixels, *color, {area.x - target->x, y - target->y, area.w, 1}, values.data());
            if (selected) s->doc().selection().readRow(y, area.x, area.w, in.data());
            for (int x = 0; x < area.w; ++x) {
                const float* px = &values[static_cast<size_t>(x) * stride];
                if (px[stride - 1] <= 0 || in[x] == 0) continue;
                for (int k = 0; k < colors; ++k) {
                    const auto level = static_cast<size_t>(std::lround(255 * std::clamp(ink ? 1 - px[k] : px[k], 0.f, 1.f)));
                    ++hist[static_cast<size_t>(k) + 1][level];
                    if (counted(k)) ++hist[0][level];
                }
            }
        }
        return hist;
    }
    const bool gray = s->doc().color.format.colors() == 1; // une seule couche : le gris
    std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4), cover(area.w, 255);
    const bool masked = s->doc().hasSelection();
    for (int y = area.y; y < area.bottom(); ++y) {
        target->pixels.readRect({area.x - target->x, y - target->y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        if (masked) s->doc().selection().readRow(y, area.x, area.w, cover.data());
        for (int x = 0; x < area.w; ++x) {
            const uint8_t* p = &row[static_cast<size_t>(x) * 4];
            if (p[3] == 0 || cover[x] == 0) continue;
            for (int c = 0; c < 3; ++c) {
                const int v = p[3] == 255 ? p[c] : std::min(255, (p[c] * 255 + p[3] / 2) / p[3]);
                ++hist[c + 1][v];
                if (gray || counted(c)) ++hist[0][v];
            }
        }
    }
    return hist;
}

// Curseurs triangulaires de Niveaux, sous un histogramme (entrée : noir, gris, blanc) ou un dégradé (sortie :
// noir, blanc). Valeurs en niveaux 0..255 ; le gris est un gamma, placé à 0,5^gamma entre noir et blanc.
// Seul l'affichage des vues de cette session change pendant le glisser.
// Les pixels et les réglages des calques continuent à suivre l'aperçu normal.
class ClippingDrag final : public QObject {
public:
    using Mode = img::ClippingPreview;

    ClippingDrag(QWidget* control, Session* session, std::function<bool()> option, std::function<Mode()> endpoint)
        : QObject(control), session_(session), option_(std::move(option)), endpoint_(std::move(endpoint))
    {
        control->installEventFilter(this);
    }

    ~ClippingDrag() override { setMode(Mode::None); }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::MouseButtonPress) {
            const auto* mouse = static_cast<QMouseEvent*>(e);
            armed_ = mouse->button() == Qt::LeftButton && (option_() || (mouse->modifiers() & Qt::AltModifier));
        } else if (e->type() == QEvent::MouseMove && armed_) {
            if (static_cast<QMouseEvent*>(e)->buttons() & Qt::LeftButton) setMode(endpoint_());
        } else if (e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::UngrabMouse || e->type() == QEvent::Hide ||
                   e->type() == QEvent::WindowDeactivate) {
            armed_ = false;
            setMode(Mode::None);
        }
        return false;
    }

private:
    void setMode(Mode mode)
    {
        if (mode_ == mode) return;
        mode_ = mode;
        if (session_) emit session_->clippingPreviewChanged(mode);
    }

    QPointer<Session> session_;
    std::function<bool()> option_; // sans Alt
    std::function<Mode()> endpoint_;
    Mode mode_ = Mode::None;
    bool armed_ = false;
};

class LevelsBar : public QWidget {
public:
    LevelsBar(bool input, std::function<void()> changed) : input_(input), changed_(std::move(changed))
    {
        setFixedSize(270, input ? 120 : 30);
        setMouseTracking(false);
    }
    void setHistogram(const std::array<int, 256>& h)
    {
        hist_ = h;
        update();
    }
    void set(float black, float white, float gamma)
    {
        black_ = black;
        white_ = white;
        gamma_ = gamma;
        update();
    }
    float black() const { return black_; }
    float white() const { return white_; }
    float gamma() const { return gamma_; }
    img::ClippingPreview endpoint() const
    {
        using Mode = img::ClippingPreview;
        return drag_ == 0 ? Mode::Shadows : drag_ == 2 ? Mode::Highlights : Mode::None;
    }

protected:
    QRect area() const { return {6, 0, width() - 12, input_ ? 100 : 12}; }
    double xOf(float level) const { return area().left() + level / 255.0 * area().width(); }
    float grayLevel() const { return black_ + (white_ - black_) * std::pow(0.5f, gamma_); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QRect r = area();
        if (input_) {
            p.fillRect(r, QColor(36, 36, 36));
            paintHistogram(p, r, hist_, QColor(200, 200, 200));
        } else {
            QLinearGradient g(r.topLeft(), r.topRight());
            g.setColorAt(0, Qt::black);
            g.setColorAt(1, Qt::white);
            p.fillRect(r, g);
        }
        p.setRenderHint(QPainter::Antialiasing);
        const auto handle = [&](float level, const QColor& fill) {
            const double x = xOf(level);
            const QPolygonF tri{{x, r.bottom() + 3.0}, {x - 5, r.bottom() + 12.0}, {x + 5, r.bottom() + 12.0}};
            p.setPen(QColor(160, 160, 160));
            p.setBrush(fill);
            p.drawPolygon(tri);
        };
        handle(black_, Qt::black);
        if (input_) handle(grayLevel(), QColor(128, 128, 128));
        handle(white_, Qt::white);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const double x = e->position().x();
        std::vector<std::pair<double, int>> d{{std::abs(x - xOf(black_)), 0}, {std::abs(x - xOf(white_)), 2}};
        if (input_) d.push_back({std::abs(x - xOf(grayLevel())), 1});
        drag_ = std::min_element(d.begin(), d.end())->second;
        mouseMoveEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (drag_ < 0) return;
        const float level = std::clamp(static_cast<float>((e->position().x() - area().left()) / area().width() * 255.0), 0.0f, 255.0f);
        if (drag_ == 0) black_ = std::min(std::round(level), input_ ? white_ - 2 : 255.0f);
        else if (drag_ == 2) white_ = std::max(std::round(level), input_ ? black_ + 2 : 0.0f);
        else if (white_ > black_) {
            const float t = std::clamp((level - black_) / (white_ - black_), 0.01f, 0.99f);
            gamma_ = std::clamp(std::round(std::log(t) / std::log(0.5f) * 100) / 100, 0.01f, 9.99f);
        }
        update();
        changed_();
    }
    void mouseReleaseEvent(QMouseEvent*) override { drag_ = -1; }

private:
    bool input_;
    std::function<void()> changed_;
    std::array<int, 256> hist_{};
    float black_ = 0, white_ = 255, gamma_ = 1;
    int drag_ = -1;
};

class HistogramView : public QWidget {
public:
    explicit HistogramView(std::array<int, 256> hist) : hist_(hist) { setFixedSize(258, 102); }
    void setMarker(int v)
    {
        marker_ = v;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(36, 36, 36));
        const int top = *std::max_element(hist_.begin(), hist_.end());
        p.setPen(QColor(200, 200, 200));
        for (int i = 0; i < 256 && top > 0; ++i) {
            const int h = static_cast<int>(std::lround(100.0 * hist_[i] / top));
            if (h) p.drawLine(i + 1, 101, i + 1, 101 - h);
        }
        if (marker_ >= 0) {
            p.setPen(QColor(55, 142, 240));
            p.drawLine(marker_ + 1, 0, marker_ + 1, 101);
        }
    }

private:
    std::array<int, 256> hist_;
    int marker_ = -1;
};

// Les deux barres de couleurs de Teinte/Saturation : le spectre, et ce qu'il devient
class HueBars final : public QWidget {
public:
    explicit HueBars(std::shared_ptr<Adjustment> state) : state_(std::move(state))
    {
        setObjectName(QStringLiteral("hueBars"));
        setFixedHeight(52);
        setMinimumWidth(180);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QObject::tr("Plage de teintes"));
    }

    std::function<void()> changed;

    void select(int index)
    {
        index_ = index;
        dragging_ = false;
        setToolTip(index ? QObject::tr("Glissez les poignées pour régler les fondus, un fondu pour déplacer son côté ou le centre pour déplacer la plage. Double-cliquez pour rétablir les bornes.")
                         : QObject::tr("Choisissez une famille de couleurs pour régler sa plage."));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const int w = width();
        for (int x = 0; x < w; ++x) {
            const QColor c = QColor::fromHslF(std::fmod(static_cast<float>(x) / w + 0.5f, 1.0f), 1.0f, 0.5f);
            const img::Rgba8 in{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
            const img::Rgba8 out = img::adjustColor(*state_, in);
            p.setPen(c);
            p.drawLine(x, 0, x, 12);
            p.setPen(QColor(out.r, out.g, out.b));
            p.drawLine(x, 39, x, 51);
            if (index_) {
                const float weight = current().weight(360.f * x / w - 180);
                p.setPen(QColor(160, 160, 160, qRound(weight * 220)));
                p.drawLine(x, 15, x, 36);
            }
        }
        if (!index_) return;
        p.setRenderHint(QPainter::Antialiasing);
        // Une poignée à la coupure de la rampe reste visible et saisissable des deux côtés.
        for (int i = 0; i < 4; ++i) {
            const bool inner = i == 1 || i == 2;
            for (int dx : {-w, 0, w}) {
                const double x = handleX(i) + dx;
                p.setPen(QPen(Qt::black, 1));
                p.setBrush(inner ? Qt::white : QColor(170, 170, 170));
                if (inner) p.drawRoundedRect(QRectF(x - 3, 17, 6, 17), 1, 1);
                else p.drawPolygon(QPolygonF{{x - 5, 35}, {x + 5, 35}, {x, 21}});
            }
        }
        if (hasFocus()) {
            p.setPen(palette().highlight().color());
            p.drawLine(0, 37, w, 37);
        }
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (!index_ || e->button() != Qt::LeftButton) return;
        handle_ = hit(e->position());
        if (handle_ == -2) return;
        start_ = e->position().x();
        original_ = current();
        dragging_ = true;
        setCursor(handle_ >= 0 && handle_ < 4 ? Qt::SizeHorCursor : Qt::ClosedHandCursor);
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!dragging_) {
            const int h = hit(e->position());
            setCursor(h == -2 ? Qt::ArrowCursor : h >= 0 && h < 4 ? Qt::SizeHorCursor : Qt::OpenHandCursor);
            return;
        }
        auto next = original_;
        next.slide(handle_, std::round((e->position().x() - start_) * 360 / width()));
        if (next.bounds == current().bounds) return;
        current().bounds = next.bounds;
        changed();
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (!dragging_ || e->button() != Qt::LeftButton) return;
        mouseMoveEvent(e);
        dragging_ = false;
        unsetCursor();
    }

    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (!index_ || e->button() != Qt::LeftButton) return;
        dragging_ = false;
        current().bounds = img::HueRange::neutral(index_ - 1).bounds;
        changed();
    }

    void keyPressEvent(QKeyEvent* e) override
    {
        if (!index_ || (e->key() != Qt::Key_Left && e->key() != Qt::Key_Right)) return QWidget::keyPressEvent(e);
        const int step = e->modifiers() & Qt::ShiftModifier ? 10 : 1;
        current().slide(-1, e->key() == Qt::Key_Right ? step : -step);
        changed();
    }

private:
    img::HueRange& current() const { return state_->ranges[index_ - 1]; }
    double handleX(int i) const
    {
        const double turn = (current().bounds[i] + 180.) / 360.;
        return (turn - std::floor(turn)) * width();
    }
    int hit(QPointF at) const
    {
        if (!index_) return -2;
        int nearest = -2;
        double distance = 7;
        for (int i = 0; i < 4; ++i) {
            const double dx = std::abs(handleX(i) - at.x());
            const double d = std::min(dx, width() - dx);
            if (d < distance || (d == distance && ((i == 0 || i == 3) == (at.y() > 28)))) {
                nearest = i;
                distance = d;
            }
        }
        if (nearest >= 0) return nearest;
        // Entre les poignées : la pleine prise emmène les quatre, un fondu ses deux
        const float angle = float(360 * at.x() / width() - 180), weight = current().weight(angle);
        if (weight <= 0 || weight >= 1) return weight > 0 ? -1 : -2;
        const double turn = (angle - current().bounds[0]) / 360, past = (turn - std::floor(turn)) * 360;
        const double fade = std::fmod(double(current().bounds[1]) - current().bounds[0] + 360, 360);
        return past <= fade ? 4 : 5;
    }
    std::shared_ptr<Adjustment> state_;
    int index_ = 0, handle_ = -1;
    double start_ = 0;
    bool dragging_ = false;
    img::HueRange original_;
};

// Réglages retenus d'une ouverture à l'autre (groupe « adjust »)
QVariant remembered(const QString& key, const QVariant& fallback)
{
    return QSettings().value(QStringLiteral("adjust/") + key, fallback);
}

void remember(const QString& key, const QVariant& value)
{
    QSettings().setValue(QStringLiteral("adjust/") + key, value);
}

// Un curseur de Balance des couleurs : un double-clic le remet à zéro ; la molette le bouge de 1 par cran, 10 avec Maj, dans la
// boîte, et fait défiler le panneau Propriétés (PhotoCraft #1256)
class BalanceSlider final : public QObject {
public:
    BalanceSlider(QSlider* slider, bool embedded) : QObject(slider), slider_(slider), embedded_(embedded) { slider->installEventFilter(this); }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
            slider_->setValue(0);
            return true;
        }
        if (e->type() != QEvent::Wheel) return false;
        auto* wheel = static_cast<QWheelEvent*>(e);
        if (embedded_) {
            wheel->ignore();
            return true;
        }
        const QPoint d = wheel->angleDelta();
        turned_ += d.y() ? d.y() : d.x(); // Maj peut tourner la molette sur l'autre axe
        const int notches = turned_ / 120;
        turned_ -= notches * 120;
        slider_->setValue(slider_->value() + notches * (wheel->modifiers() & Qt::ShiftModifier ? 10 : 1));
        wheel->accept();
        return true;
    }

private:
    QSlider* slider_;
    bool embedded_;
    int turned_ = 0;
};

} // namespace

bool runBrightnessContrast(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Luminosité/Contraste"));
    const AdjustDialog::Owner owner(dlg);
    const Adjustment init = dlg.start(Adjustment::Kind::BrightnessContrast);
    auto* legacy = new QCheckBox(QObject::tr("Utiliser l'ancienne version"));
    legacy->setChecked(init.legacy); // comme les autres réglages, elle ne garde rien d'une ouverture à l'autre (PhotoCraft adjust_dialog.rs)
    QDoubleSpinBox* brightness = dlg.addSlider(QObject::tr("Luminosité :"), -150, 150, init.brightness);
    QDoubleSpinBox* contrast = dlg.addSlider(QObject::tr("Contraste :"), -100, 100, init.contrast);
    for (QDoubleSpinBox* f : {brightness, contrast}) setHomeValue(f, 0);
    dlg.addRow(legacy);
    auto* autoButton = new QPushButton(QObject::tr("Auto"));
    autoButton->setEnabled(false); // pas encore fait
    dlg.buttons()->insertWidget(2, autoButton);
    // L'ancienne version accepte -100..100 pour les deux réglages
    const auto ranges = [=] {
        brightness->setRange(legacy->isChecked() ? -100 : -150, legacy->isChecked() ? 100 : 150);
        contrast->setRange(legacy->isChecked() ? -100 : -50, 100);
    };
    ranges();
    QObject::connect(legacy, &QCheckBox::toggled, &dlg, [&dlg, ranges] {
        ranges();
        dlg.changed();
    });
    dlg.setReset([=] {
        legacy->setChecked(false);
        brightness->setValue(0);
        contrast->setValue(0);
    });
    dlg.setAdjustment([=] {
        return Adjustment{.kind = Adjustment::Kind::BrightnessContrast, .brightness = static_cast<float>(brightness->value()),
                          .contrast = static_cast<float>(contrast->value()), .legacy = legacy->isChecked()};
    });
    return dlg.run(QObject::tr("Luminosité/Contraste"));
}

bool runPosterize(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Isohélie"));
    const AdjustDialog::Owner owner(dlg);
    // Champ et curseur, comme dans la boîte Exposition (PhotoCraft #25894)
    QDoubleSpinBox* levels = dlg.addSlider(QObject::tr("Niveaux :"), 2, 255, dlg.start(Adjustment::Kind::Posterize).levels);
    setHomeValue(levels, Adjustment{}.levels);
    dlg.setReset([=] {
        levels->setValue(Adjustment{}.levels);
    });
    dlg.setAdjustment([=] { return Adjustment{.kind = Adjustment::Kind::Posterize, .levels = static_cast<int>(levels->value())}; });
    return dlg.run(QObject::tr("Isohélie"));
}

bool runThreshold(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Seuil"));
    const AdjustDialog::Owner owner(dlg);
    auto* histogram = new HistogramView(dlg.editingLayer() ? belowLuminosity(session, dlg.editedLayer()) : luminosityHistogram(session));
    dlg.addRow(histogram);
    QDoubleSpinBox* level = dlg.addSlider(QObject::tr("Seuil :"), 1, 255, dlg.start(Adjustment::Kind::Threshold).threshold);
    setHomeValue(level, Adjustment{}.threshold);
    histogram->setMarker(static_cast<int>(level->value()));
    QObject::connect(level, &QDoubleSpinBox::valueChanged, histogram, [histogram](double v) { histogram->setMarker(static_cast<int>(v)); });
    dlg.setReset([=] {
        level->setValue(Adjustment{}.threshold);
    });
    dlg.setAdjustment([=] { return Adjustment{.kind = Adjustment::Kind::Threshold, .threshold = static_cast<int>(level->value())}; });
    return dlg.run(QObject::tr("Seuil"));
}

bool runExposure(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Exposition"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::Exposure));
    auto* presets = new QWidget;
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    auto* exposure = dlg.addSlider(QObject::tr("Exposition :"), -20, 20, state->exposure, 2);
    auto* offset = dlg.addSlider(QObject::tr("Décalage :"), -0.5, 0.5, state->offset, 4);
    auto* gamma = dlg.addSlider(QObject::tr("Correction gamma :"), 0.01, 9.99, state->gamma, 2);
    // Une flèche change la dernière décimale montrée (PhotoCraft #5914)
    exposure->setSingleStep(.01);
    offset->setSingleStep(.0001);
    gamma->setSingleStep(.01);
    for (QDoubleSpinBox* f : {exposure, offset}) setHomeValue(f, 0);
    setHomeValue(gamma, 1);
    const Shared<bool> loading(false);
    const auto current = [state] { return *state; };
    auto* recorded = new QLineEdit(&dlg);
    recorded->setObjectName(QStringLiteral("exposureRecorded"));
    recorded->hide();
    const auto record = [=] {
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto apply = [=, &dlg](const Adjustment& a) {
        loading = true;
        *state = a;
        exposure->setValue(a.exposure);
        offset->setValue(a.offset);
        gamma->setValue(a.gamma);
        loading = false;
        record();
        dlg.changed();
    };
    adjustmentpresets::exposure(presets, current, apply);
    // Garder les flottants du fichier à pleine précision tant que leur champ reste intact.
    const auto bind = [=, &dlg](QDoubleSpinBox* field, float Adjustment::*member) {
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, [=](double value) {
            if (loading) return;
            (*state).*member = static_cast<float>(value);
            record();
            adjustmentpresets::matchExposure(presets, *state);
        });
    };
    bind(exposure, &Adjustment::exposure);
    bind(offset, &Adjustment::offset);
    bind(gamma, &Adjustment::gamma);
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::Exposure) return;
        apply(*a);
        adjustmentpresets::matchExposure(presets, *a);
    });
    record();
    dlg.setReset([=] {
        apply(Adjustment{.kind = Adjustment::Kind::Exposure});
        adjustmentpresets::matchExposure(presets, *state);
    });
    dlg.setAdjustment(current);
    dlg.toggleWithAltP();
    return dlg.run(QObject::tr("Exposition"));
}

namespace {

QColor adjustedColor(const Adjustment& a, const QColor& c)
{
    const img::Rgba8 out = img::adjustColor(a, {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255});
    return {out.r, out.g, out.b};
}

// Centre d'une plage : le milieu de sa partie pleine, de 0 à 360
float rangeCentre(const img::HueRange& r)
{
    const auto b = img::canonicalHueBounds(r.bounds);
    const float c = std::fmod((b[1] + b[2]) / 2, 360.0f);
    return c < 0 ? c + 360 : c;
}

// Pastille d'une plage de Teinte/Saturation (PhotoCraft #14753) : Global est une roue des teintes ; une plage modifiée montre
// sa couleur avant et après, un point dessous. index -1 : la couleur de Redéfinir, sans choix.
class HueSwatch final : public QToolButton {
public:
    HueSwatch(std::shared_ptr<Adjustment> state, int index, const QString& name) : state_(std::move(state)), index_(index)
    {
        setObjectName(index < 0 ? QStringLiteral("hueColorize") : QStringLiteral("hueRange%1").arg(index));
        setFixedSize(22, 26);
        setCheckable(index >= 0);
        setFocusPolicy(index >= 0 ? Qt::StrongFocus : Qt::NoFocus);
        setAccessibleName(name);
        setToolTip(name);
    }
    // Couleur au centre de la plage et, si la plage est modifiée, ce que cette plage seule en fait
    std::pair<QColor, std::optional<QColor>> colors() const
    {
        if (index_ < 0) return {adjustedColor(*state_, QColor(128, 128, 128)), {}};
        const img::HueRange& r = state_->ranges[static_cast<size_t>(index_ - 1)];
        const QColor before = QColor::fromHsvF(rangeCentre(r) / 360, 1, 1);
        if (r.isNeutral()) return {before, {}};
        Adjustment only{.kind = Adjustment::Kind::HueSaturation};
        only.ranges[static_cast<size_t>(index_ - 1)] = r;
        return {before, adjustedColor(only, before)};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF disc(4, 4, 14, 14);
        p.setPen(Qt::NoPen);
        if (index_ == 0) {
            QConicalGradient wheel(disc.center(), 90);
            for (int k = 0; k <= 6; ++k) wheel.setColorAt(k / 6.0, QColor::fromHsv((360 - k * 60) % 360, 255, 255));
            p.setBrush(wheel);
            p.drawEllipse(disc);
        } else {
            const auto [before, after] = colors();
            p.setBrush(before);
            p.drawEllipse(disc);
            if (after) {
                p.setBrush(*after);
                p.drawPie(disc, -90 * 16, 180 * 16);
                p.setBrush(palette().color(QPalette::PlaceholderText));
                p.drawEllipse(QPointF(disc.center().x(), 24), 1.5, 1.5);
            }
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(isChecked() ? QPen(palette().color(QPalette::WindowText), 2) : QPen(palette().color(QPalette::Mid), 1));
        p.drawEllipse(isChecked() ? disc.adjusted(-1, -1, 1, 1) : disc);
        if (hasFocus()) {
            p.setPen(QPen(palette().color(QPalette::Highlight), 1));
            p.drawEllipse(disc.adjusted(-3, -3, 3, 3));
        }
    }

private:
    std::shared_ptr<Adjustment> state_;
    int index_;
};

} // namespace

bool runHueSaturation(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Teinte/Saturation"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::HueSaturation));
    auto* presets = new QWidget;
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    auto* range = new QComboBox;
    range->addItems({QObject::tr("Global"), QObject::tr("Rouges"), QObject::tr("Jaunes"), QObject::tr("Verts"), QObject::tr("Cyans"), QObject::tr("Bleus"),
                     QObject::tr("Magentas")});
    range->setObjectName(QStringLiteral("range"));
    auto* rangeRow = new QWidget;
    auto* rangeLayout = new QHBoxLayout(rangeRow);
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    // La liste garde le choix (et celui des actions enregistrées) ; les pastilles le montrent (PhotoCraft #14753)
    rangeLayout->addWidget(range);
    range->hide();
    rangeLayout->setSpacing(2);
    auto* swatches = new QButtonGroup(rangeRow);
    const QStringList swatchNames{range->itemText(0), QObject::tr("Rouge"), QObject::tr("Jaune"), QObject::tr("Vert"), QObject::tr("Cyan"), QObject::tr("Bleu"), QObject::tr("Magenta")};
    for (int i = 0; i < 7; ++i) {
        auto* swatch = new HueSwatch(state, i, swatchNames[i]);
        swatches->addButton(swatch, i);
        rangeLayout->addWidget(swatch);
    }
    auto* colorized = new HueSwatch(state, -1, QObject::tr("Redéfinir"));
    rangeLayout->addWidget(colorized);
    rangeLayout->addStretch(1);
    const QStringList tips{QObject::tr("Centrer la plage sur une couleur"), QObject::tr("Ajouter une couleur à la plage (Maj)"),
                           QObject::tr("Retirer une couleur de la plage (Alt)")};
    const QStringList iconsList{QStringLiteral("pipette"), QStringLiteral("plus"), QStringLiteral("minus")};
    std::array<QToolButton*, 3> tools;
    for (int i = 0; i < 3; ++i) {
        auto* b = tools[i] = new QToolButton;
        b->setObjectName(QStringLiteral("huePick%1").arg(i));
        b->setIcon(icons::get(iconsList[i]));
        b->setToolTip(tips[i]);
        b->setCheckable(true);
        rangeLayout->addWidget(b);
    }
    dlg.addRow(rangeRow);
    auto* centre = new QLabel;
    centre->setObjectName(QStringLiteral("hueCentre"));
    centre->setAlignment(Qt::AlignRight);
    dlg.addRow(centre);
    auto* hue = dlg.addSlider(QObject::tr("Teinte :"), -180, 180, 0);
    auto* hueSlider = qobject_cast<QSlider*>(dlg.form()->itemAtPosition(dlg.rowCount() - 1, 0)->widget());
    auto* saturation = dlg.addSlider(QObject::tr("Saturation :"), -100, 100, 0);
    auto* satSlider = qobject_cast<QSlider*>(dlg.form()->itemAtPosition(dlg.rowCount() - 1, 0)->widget());
    auto* lightness = dlg.addSlider(QObject::tr("Luminosité :"), -100, 100, 0);
    setHomeValue(lightness, 0);
    // Les rails montrent ce que fait chaque curseur : les teintes, du gris à la teinte réglée, du noir au blanc
    // (PhotoCraft #1863, #6539)
    colorSliderTrack(qobject_cast<QSlider*>(dlg.form()->itemAtPosition(dlg.rowCount() - 1, 0)->widget()), {Qt::black, QColor(128, 128, 128), Qt::white});
    auto* bars = new HueBars(state);
    dlg.addRow(bars);
    auto* bounds = new QLabel;
    bounds->setObjectName(QStringLiteral("hueBounds"));
    bounds->setAlignment(Qt::AlignCenter);
    dlg.addRow(bounds);
    auto* colorize = new QCheckBox(QObject::tr("Redéfinir"));
    colorize->setObjectName(QStringLiteral("colorize"));
    dlg.addRow(colorize);

    // Les actions plus anciennes ne contiennent que les valeurs de la famille visible.
    // À la fin des champs existants, conserver aussi le réglage entier pour les six familles.
    auto* recorded = new QLineEdit(&dlg);
    recorded->hide();
    const auto display = [=] {
        const int r = range->currentIndex();
        for (int i = 0; i < 7; ++i) {
            swatches->button(i)->setVisible(!state->colorize);
            swatches->button(i)->setChecked(i == std::max(0, r));
            swatches->button(i)->update();
        }
        colorized->setVisible(state->colorize);
        colorized->update();
        centre->setVisible(r > 0);
        bounds->setVisible(r > 0);
        if (r > 0) {
            // Centre de la plage et, si sa Teinte le déplace, où il va
            const int from = qRound(rangeCentre(state->ranges[r - 1])) % 360, turn = qRound(state->ranges[r - 1].hue);
            centre->setText(turn ? QStringLiteral("%1° / %2°").arg(from).arg(((from + turn) % 360 + 360) % 360) : QStringLiteral("%1°").arg(from));
            const auto& b = state->ranges[r - 1].bounds;
            const auto angle = [](float x) { return (qRound(x) % 360 + 360) % 360; };
            bounds->setText(QStringLiteral("%1°  /  %2°     —     %3°  /  %4°")
                                .arg(angle(b[0])).arg(angle(b[1])).arg(angle(b[2])).arg(angle(b[3])));
        }
        QList<QColor> hues;
        for (int i = 0; i <= 6; ++i) hues << QColor::fromHsv((i * 60 + (state->colorize ? 0 : 180)) % 360, 255, 255);
        colorSliderTrack(hueSlider, hues);
        const int shown = qRound(r > 0 ? rangeCentre(state->ranges[r - 1]) + state->ranges[r - 1].hue : state->hue);
        colorSliderTrack(satSlider, {QColor(128, 128, 128), QColor::fromHsv((shown % 360 + 360) % 360, 255, 255)});
        bars->update();
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto edited = [=, &dlg] {
        adjustmentpresets::edited(presets);
        display();
        dlg.changed();
    };
    bars->changed = edited;

    const Shared<bool> loading(false);
    const auto load = [=] {
        loading = true;
        const int r = std::max(0, range->currentIndex());
        const QSignalBlocker block(colorize);
        colorize->setChecked(state->colorize);
        range->setEnabled(!state->colorize);
        for (int i = 0; i < 3; ++i) tools[i]->setEnabled(!state->colorize && (i == 0 || r > 0));
        hue->setRange(state->colorize ? 0 : -180, state->colorize ? 360 : 180);
        saturation->setRange(state->colorize ? 0 : -100, 100);
        hueSlider->setRange(int(hue->minimum()), int(hue->maximum()));
        satSlider->setRange(int(saturation->minimum()), int(saturation->maximum()));
        setHomeValue(hue, 0);
        setHomeValue(saturation, state->colorize ? 25 : 0);
        hue->setValue(r ? state->ranges[r - 1].hue : state->hue);
        saturation->setValue(r ? state->ranges[r - 1].saturation : state->saturation);
        lightness->setValue(r ? state->ranges[r - 1].lightness : state->lightness);
        bars->select(r);
        display();
        loading = false;
    };
    const auto store = [=] {
        if (loading) return;
        const int r = std::max(0, range->currentIndex());
        (r ? state->ranges[r - 1].hue : state->hue) = static_cast<float>(hue->value());
        (r ? state->ranges[r - 1].saturation : state->saturation) = static_cast<float>(saturation->value());
        (r ? state->ranges[r - 1].lightness : state->lightness) = static_cast<float>(lightness->value());
        edited();
    };
    load();
    for (QDoubleSpinBox* f : {hue, saturation, lightness}) QObject::connect(f, &QDoubleSpinBox::valueChanged, &dlg, store);
    QObject::connect(range, &QComboBox::currentIndexChanged, &dlg, load);
    QObject::connect(swatches, &QButtonGroup::idClicked, range, &QComboBox::setCurrentIndex);
    QObject::connect(colorize, &QCheckBox::toggled, &dlg, [=](bool on) {
        const QSignalBlocker block(range);
        range->setCurrentIndex(0);
        img::setColorize(*state, on);
        load();
        edited();
    });
    const auto applyPreset = [=, &dlg](const Adjustment& a) {
        *state = a;
        const QSignalBlocker block(range);
        range->setCurrentIndex(0);
        load();
        dlg.changed();
    };
    adjustmentpresets::hue(presets, [state] { return *state; }, applyPreset);
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=, &dlg](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::HueSaturation) return;
        *state = *a;
        if (a->colorize) range->setCurrentIndex(0);
        load();
        dlg.changed();
    });
    for (int i = 0; i < 3; ++i) {
        QObject::connect(tools[i], &QToolButton::toggled, &dlg, [=, &dlg](bool on) {
            if (!on) return imagepick::stop();
            imagepick::start(&dlg, [=, &dlg](QPoint p, Qt::KeyboardModifiers mods) {
                const auto c = dlg.sampleImage(p);
                if (!c || state->colorize) return;
                const int angle = QColor::fromRgbF((*c)[0], (*c)[1], (*c)[2]).hslHue();
                if (angle < 0) return; // gris sans teinte
                if (range->currentIndex() <= 0) range->setCurrentIndex((angle + 30) / 60 % 6 + 1);
                using Pick = img::HueRange::Pick;
                const auto mode = mods & Qt::ShiftModifier ? Pick::Add : mods & Qt::AltModifier ? Pick::Subtract : static_cast<Pick>(i);
                state->ranges[range->currentIndex() - 1].sample(angle, mode);
                edited();
            }, [button = QPointer<QToolButton>(tools[i])] {
                if (button) {
                    const QSignalBlocker block(button);
                    button->setChecked(false);
                }
            });
        });
    }
    // La famille de la couleur cliquée ; le glisser à l'horizontale règle sa saturation, avec Ctrl sa teinte
    const auto from = std::make_shared<std::pair<double, double>>();
    auto* onImage = dlg.imageTool(QObject::tr("Cliquer et faire glisser dans l'image pour modifier la saturation, ou la teinte avec Ctrl"), [=, &dlg](QPoint p) {
        const auto c = dlg.sampleImage(p);
        if (!c) return false;
        if (!state->colorize) {
            const int angle = QColor::fromRgbF((*c)[0], (*c)[1], (*c)[2]).hslHue();
            if (angle < 0) return false; // gris sans teinte
            int best = (angle + 30) / 60 % 6;
            for (int i = 0; i < 6; ++i)
                if (state->ranges[size_t(i)].weight(float(angle)) > state->ranges[size_t(best)].weight(float(angle))) best = i;
            range->setCurrentIndex(best + 1);
        }
        *from = {hue->value(), saturation->value()};
        return true;
    }, [=](QPoint by, Qt::KeyboardModifiers mods) {
        if (mods & Qt::ControlModifier) hue->setValue(from->first + by.x());
        else saturation->setValue(from->second + by.x());
    });
    rangeLayout->insertWidget(0, onImage);
    dlg.setReset([=] {
        presets->findChild<QComboBox*>()->setCurrentIndex(0);
        applyPreset(Adjustment{.kind = Adjustment::Kind::HueSaturation});
    });
    dlg.setAdjustment([state] { return *state; });
    return dlg.run(QObject::tr("Teinte/Saturation"));
}

// Liste des couches de Niveaux et de Courbes ; donnée : 0 la composite, 1 à 3 rouge, vert, bleu. Une cible à une seule
// couche (gris, masque, couche alpha, couche choisie dans le panneau Couches) est seule dans la liste ; plusieurs couches
// choisies : leurs initiales, puis chacune (PhotoCraft).
QStringList toneNames(Adjustment::ToneSpace space)
{
    if (space == Adjustment::ToneSpace::Cmyk) return {QObject::tr("Cyan"), QObject::tr("Magenta"), QObject::tr("Jaune"), QObject::tr("Noir")};
    if (space == Adjustment::ToneSpace::Lab) return {QObject::tr("Luminosité"), QStringLiteral("a"), QStringLiteral("b")};
    return {QObject::tr("Rouge"), QObject::tr("Vert"), QObject::tr("Bleu")};
}

void fillChannels(QComboBox* c, const Session* s, bool adjustmentLayer, Adjustment::ToneSpace space)
{
    const QSignalBlocker block(c);
    c->clear();
    const img::Document& d = s->doc();
    const img::ColorMode mode = d.color.format.mode;
    const bool rgb = space == Adjustment::ToneSpace::Rgb, ink = space == Adjustment::ToneSpace::Cmyk;
    if (rgb && !adjustmentLayer && s->grayTarget()) {
        c->addItem(s->alphaTarget() >= 0 ? QString::fromStdString(d.channels[static_cast<size_t>(s->alphaTarget())].name)
                                         : QObject::tr("%1 Masque").arg(QString::fromStdString(d.activeLayer()->name)), 0);
        return;
    }
    if (rgb && d.color.format.colors() == 1) {
        c->addItem(QObject::tr("Gris"), 0);
        return;
    }
    const bool chosen = !adjustmentLayer && !s->grayTarget() && !s->allColorsTargeted() &&
                        mode == (rgb ? img::ColorMode::Rgb : ink ? img::ColorMode::Cmyk : img::ColorMode::Lab);
    const QStringList names = toneNames(space);
    QString initials;
    for (int k = 0; k < names.size(); ++k) {
        if (chosen && !(s->colorTarget() >> k & 1)) continue;
        c->addItem(names[k], k + 1);
        initials += names[k].size() > 1 ? names[k].left(1).toUpper() : names[k];
    }
    // La composite d'une image Lab entière n'est que sa luminosité ; plusieurs composantes choisies ont la leur (PhotoCraft)
    if (c->count() > 1 && (chosen || rgb || ink)) c->insertItem(0, chosen ? initials : rgb ? QObject::tr("RVB") : QObject::tr("CMJN"), 0);
    c->setCurrentIndex(0);
}

QComboBox* channelCombo(const Session* s, bool adjustmentLayer, Adjustment::ToneSpace space)
{
    auto* c = new QComboBox;
    c->setObjectName(QStringLiteral("channel"));
    fillChannels(c, s, adjustmentLayer, space);
    return c;
}

QSpinBox* levelField(int min, int max, int value)
{
    auto* f = new QSpinBox;
    f->setRange(min, max);
    f->setValue(value);
    f->setButtonSymbols(QAbstractSpinBox::NoButtons);
    f->setFixedWidth(56);
    return f;
}

namespace {

// Les histogrammes que lit Auto : l'image sous le calque de réglage, ou le calque (dans le cadre de la sélection)
img::ChannelHistograms autoHistograms(AdjustDialog& dlg, Session* s)
{
    img::ChannelHistograms h{};
    if (dlg.editingLayer()) {
        belowPixels(s, dlg.editedLayer(), [&](int r, int g, int b) {
            h.add(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
        });
        return h;
    }
    const std::optional<img::Plane> target = adjustmentInput(s);
    if (!target) return h;
    const img::Document& d = s->doc();
    const img::Rect area = (d.hasSelection() ? d.selection().bounds() : d.bounds()).intersected(d.bounds());
    return img::layerHistograms(*target, area);
}

// « Rechercher les couleurs claires et foncées » compare des couleurs entières : un masque ou une seule couche n'en a pas (PhotoCraft #28043)
bool autoSeesColors(AdjustDialog& dlg, const Session* s) { return dlg.editingLayer() || (!s->grayTarget() && s->allColorsTargeted()); }

img::AutoOptions autoOptionsFor(AdjustDialog& dlg, const Session* s, bool levels = false)
{
    img::AutoOptions o = savedAutoOptions({}, levels);
    if (o.algorithm == img::AutoLevels::DarkLight && !autoSeesColors(dlg, s)) o.algorithm = img::AutoLevels::Tone;
    return o;
}

// La boîte de Photoshop ; changed est appelé à chaque réglage (le résultat suit en direct)
std::optional<img::AutoOptions> askAutoOptions(AdjustDialog* parent, const Session* session, img::AutoOptions o, const std::function<void(const img::AutoOptions&)>& changed)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("autoOptions"));
    dlg.setWindowTitle(QObject::tr("Options de correction automatique des couleurs"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left);
    auto* algorithms = new QGroupBox(QObject::tr("Algorithmes"));
    auto* al = new QVBoxLayout(algorithms);
    auto* group = new QButtonGroup(&dlg);
    const QString names[4] = {QObject::tr("Améliorer le contraste monochrome"), QObject::tr("Améliorer le contraste par couche"),
                              QObject::tr("Rechercher les couleurs claires et foncées"), QObject::tr("Améliorer la luminosité et le contraste")};
    const img::AutoLevels kinds[4] = {img::AutoLevels::Contrast, img::AutoLevels::Tone, img::AutoLevels::DarkLight, img::AutoLevels::BrightnessContrast};
    for (int k = 0; k < 4; ++k) {
        auto* r = new QRadioButton(names[k]);
        r->setObjectName(QStringLiteral("autoAlgorithm%1").arg(k));
        group->addButton(r, k);
        al->addWidget(r);
        r->setChecked(kinds[k] == o.algorithm);
        r->setEnabled(kinds[k] != img::AutoLevels::DarkLight || autoSeesColors(*parent, session));
    }
    auto* snap = new QCheckBox(QObject::tr("Aligner les tons moyens neutres"));
    snap->setObjectName(QStringLiteral("autoSnapNeutral"));
    snap->setChecked(o.snapNeutral);
    al->addWidget(snap);
    left->addWidget(algorithms);
    auto* targets = new QGroupBox(QObject::tr("Couleurs cibles et écrêtage"));
    auto* tg = new QGridLayout(targets);
    const auto clipField = [](float v) {
        auto* f = new QDoubleSpinBox;
        f->setRange(0, 9.99);
        f->setDecimals(2);
        f->setSingleStep(0.01);
        f->setSuffix(QStringLiteral(" %"));
        f->setValue(v);
        return f;
    };
    const auto qcolor = [](const std::array<float, 3>& c) { return QColor::fromRgbF(c[0], c[1], c[2]); };
    const auto floats = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
    QDoubleSpinBox* shadowClip = clipField(o.shadowClip);
    shadowClip->setObjectName(QStringLiteral("autoShadowClip"));
    QDoubleSpinBox* highlightClip = clipField(o.highlightClip);
    highlightClip->setObjectName(QStringLiteral("autoHighlightClip"));
    const auto read = [&] {
        img::AutoOptions r = o;
        const int id = group->checkedId();
        if (id >= 0) r.algorithm = kinds[id];
        r.snapNeutral = snap->isChecked();
        r.shadowClip = static_cast<float>(shadowClip->value());
        r.highlightClip = static_cast<float>(highlightClip->value());
        return r;
    };
    std::function<void()> refresh; // posé plus bas : les échantillons en ont besoin avant
    auto* shadow = new ColorSwatch(qcolor(o.shadow), [&] { if (refresh) refresh(); });
    auto* midtone = new ColorSwatch(qcolor(o.midtone), [&] { if (refresh) refresh(); });
    auto* highlight = new ColorSwatch(qcolor(o.highlight), [&] { if (refresh) refresh(); });
    for (ColorSwatch* s : {shadow, midtone, highlight}) s->setLive();
    shadow->setObjectName(QStringLiteral("autoShadow"));
    midtone->setObjectName(QStringLiteral("autoMidtone"));
    highlight->setObjectName(QStringLiteral("autoHighlight"));
    const auto readColors = [&](img::AutoOptions& r) {
        r.shadow = floats(shadow->color());
        r.midtone = floats(midtone->color());
        r.highlight = floats(highlight->color());
    };
    const auto finalOptions = [&] {
        img::AutoOptions r = read();
        readColors(r);
        return r;
    };
    const auto updateAll = [&] {
        o = finalOptions();
        changed(o);
    };
    refresh = updateAll;
    tg->addWidget(new QLabel(QObject::tr("Ombres :")), 0, 0);
    tg->addWidget(shadow, 0, 1);
    tg->addWidget(new QLabel(QObject::tr("Écrêtage :")), 0, 2);
    tg->addWidget(shadowClip, 0, 3);
    tg->addWidget(new QLabel(QObject::tr("Tons moyens :")), 1, 0);
    tg->addWidget(midtone, 1, 1);
    tg->addWidget(new QLabel(QObject::tr("Tons clairs :")), 2, 0);
    tg->addWidget(highlight, 2, 1);
    tg->addWidget(new QLabel(QObject::tr("Écrêtage :")), 2, 2);
    tg->addWidget(highlightClip, 2, 3);
    left->addWidget(targets);
    auto* save = new QCheckBox(QObject::tr("Enregistrer comme valeurs par défaut"));
    save->setObjectName(QStringLiteral("autoSave"));
    left->addWidget(save);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    root->addWidget(buttons, 0, Qt::AlignTop);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(group, &QButtonGroup::idClicked, &dlg, updateAll);
    QObject::connect(snap, &QCheckBox::toggled, &dlg, updateAll);
    for (QDoubleSpinBox* f : {shadowClip, highlightClip}) QObject::connect(f, &QDoubleSpinBox::valueChanged, &dlg, updateAll);
    changed(o); // l'ouverture applique déjà les options (comme Photoshop)
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const img::AutoOptions r = finalOptions();
    if (save->isChecked()) saveAutoOptions(r);
    return r;
}

} // namespace

bool runLevels(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Niveaux"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::Levels));
    const auto hist = dlg.editingLayer() ? belowHistograms(session, dlg.editedLayer(), state->toneSpace) : channelHistograms(session, state->toneSpace);
    auto* presets = new QWidget;
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    QComboBox* channel = channelCombo(session, dlg.editingLayer(), state->toneSpace);
    dlg.addRow(QObject::tr("Couche :"), channel);
    // Dans la boîte, les niveaux sont encadrés sous Couche (PhotoCraft #25727) ; dans Propriétés, ils ne le sont pas
    QVBoxLayout* framed = nullptr;
    if (!dlg.embedded()) {
        auto* frame = new QGroupBox;
        frame->setObjectName(QStringLiteral("levelsFrame"));
        framed = new QVBoxLayout(frame);
        dlg.addRow(frame);
    }
    const auto addRow = [framed, &dlg](QWidget* row) { framed ? framed->addWidget(row) : dlg.addRow(row); };
    addRow(new QLabel(QObject::tr("Niveaux d'entrée :")));
    const Shared<bool> loading(false);
    const Shared<bool> foreign(false); // une action d'un autre mode vient de poser ses couches
    QSpinBox *inBlack = levelField(0, 253, 0), *inWhite = levelField(2, 255, 255), *outBlack = levelField(0, 255, 0), *outWhite = levelField(0, 255, 255);
    auto* gamma = new QDoubleSpinBox;
    gamma->setRange(0.01, 9.99);
    gamma->setDecimals(2);
    gamma->setValue(1);
    gamma->setButtonSymbols(QAbstractSpinBox::NoButtons);
    gamma->setFixedWidth(56);
    const Shared<LevelsBar*> input(nullptr);
    const Shared<LevelsBar*> output(nullptr);
    const auto current = [=]() -> img::LevelsChannel& {
        const int k = channel->currentData().toInt();
        return k == 0 ? state->levelsMaster : k == 4 ? state->levelsBlack : state->levelsChannels[static_cast<size_t>(k - 1)];
    };
    // Les anciennes actions gardent les champs de la couche affichée. Les nouvelles gardent aussi
    // les autres couches, indépendamment du nom du préréglage et de sa présence dans la liste.
    auto* recorded = new QLineEdit(&dlg);
    recorded->setObjectName(QStringLiteral("levelsRecorded"));
    recorded->hide();
    const auto record = [=] {
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto edited = [=, &dlg] {
        adjustmentpresets::edited(presets);
        record();
        dlg.changed();
    };
    // Les champs et les curseurs écrivent la couche affichée
    const auto store = [=, &dlg] {
        if (loading || foreign) return;
        img::LevelsChannel& c = current();
        c.inBlack = inBlack->value() / 255.0f;
        c.inWhite = inWhite->value() / 255.0f;
        c.gamma = static_cast<float>(gamma->value());
        c.outBlack = outBlack->value() / 255.0f;
        c.outWhite = outWhite->value() / 255.0f;
        input->set(static_cast<float>(inBlack->value()), static_cast<float>(inWhite->value()), c.gamma);
        output->set(static_cast<float>(outBlack->value()), static_cast<float>(outWhite->value()), 1);
        edited();
    };
    input = new LevelsBar(true, [=] {
        loading = true;
        inBlack->setValue(static_cast<int>(input->black()));
        inWhite->setValue(static_cast<int>(input->white()));
        gamma->setValue(input->gamma());
        loading = false;
        store();
    });
    output = new LevelsBar(false, [=] {
        loading = true;
        outBlack->setValue(static_cast<int>(output->black()));
        outWhite->setValue(static_cast<int>(output->white()));
        loading = false;
        store();
    });
    input->setObjectName(QStringLiteral("levelsInputBar"));
    new ClippingDrag(input, session, [embedded = dlg.embedded()] { return embedded && PropertiesPanel::levelsClipping(); }, [input] { return input->endpoint(); });
    input->setHistogram(hist[0]);
    addRow(input);
    auto* inRow = new QWidget;
    auto* inLayout = new QHBoxLayout(inRow);
    inLayout->setContentsMargins(0, 0, 0, 0);
    inLayout->addWidget(inBlack);
    inLayout->addStretch(1);
    inLayout->addWidget(gamma);
    inLayout->addStretch(1);
    inLayout->addWidget(inWhite);
    addRow(inRow);
    addRow(new QLabel(QObject::tr("Niveaux de sortie :")));
    addRow(output);
    auto* outRow = new QWidget;
    auto* outLayout = new QHBoxLayout(outRow);
    outLayout->setContentsMargins(0, 0, 0, 0);
    outLayout->addWidget(outBlack);
    outLayout->addStretch(1);
    outLayout->addWidget(outWhite);
    addRow(outRow);
    for (QSpinBox* f : {inBlack, inWhite, outBlack, outWhite}) QObject::connect(f, &QSpinBox::valueChanged, &dlg, store);
    QObject::connect(gamma, &QDoubleSpinBox::valueChanged, &dlg, store);
    QObject::connect(channel, &QComboBox::currentIndexChanged, &dlg, [=] {
        const img::LevelsChannel& c = current();
        loading = true;
        inBlack->setValue(static_cast<int>(std::lround(c.inBlack * 255)));
        inWhite->setValue(static_cast<int>(std::lround(c.inWhite * 255)));
        gamma->setValue(c.gamma);
        outBlack->setValue(static_cast<int>(std::lround(c.outBlack * 255)));
        outWhite->setValue(static_cast<int>(std::lround(c.outWhite * 255)));
        loading = false;
        input->setHistogram(hist[static_cast<size_t>(channel->currentData().toInt())]);
        input->set(static_cast<float>(inBlack->value()), static_cast<float>(inWhite->value()), c.gamma);
        output->set(static_cast<float>(outBlack->value()), static_cast<float>(outWhite->value()), 1);
    });
    const auto applyPreset = [=, &dlg](const Adjustment& a) {
        // Une action enregistrée dans un autre mode garde l'espace de ses réglages, et montre ses couches
        if (a.toneSpace != state->toneSpace) fillChannels(channel, session, dlg.editingLayer(), a.toneSpace);
        *state = a;
        channel->currentIndexChanged(channel->currentIndex());
        record();
        dlg.changed();
    };
    adjustmentpresets::levels(presets, channel, [state] { return *state; }, applyPreset);
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=, &dlg](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::Levels || (dlg.editingLayer() && a->toneSpace != state->toneSpace)) return;
        adjustmentpresets::edited(presets);
        if (a->toneSpace != state->toneSpace) {
            // Les champs qui suivent dans l'action montrent une couche de son mode : le réglage entier les contient déjà
            foreign = true;
            QTimer::singleShot(0, &dlg, [=] {
                foreign = false;
                channel->currentIndexChanged(channel->currentIndex());
            });
        }
        applyPreset(*a);
    });
    record();
    const bool bytes = session->doc().color.format.sample == img::SampleType::U8;
    // Auto : les options de correction automatique enregistrées ; Options… les règle, avec le résultat en direct
    const auto applyAuto = [=, &dlg](const img::AutoOptions& o) {
        const img::Adjustment before = *state;
        const img::Adjustment a = img::autoLevels(autoHistograms(dlg, session), o);
        state->levelsChannels = a.levelsChannels;
        // La ligne composite garde ses sorties et les couches leurs réglages quand Auto ne règle qu'elle
        if (o.algorithm == img::AutoLevels::BrightnessContrast) {
            state->levelsChannels = before.levelsChannels;
            state->levelsMaster = a.levelsMaster;
            state->levelsMaster.outBlack = before.levelsMaster.outBlack;
            state->levelsMaster.outWhite = before.levelsMaster.outWhite;
        } else state->levelsMaster = img::LevelsChannel{};
        channel->currentIndexChanged(channel->currentIndex()); // champs et curseurs
        edited();
    };
    auto* autoButton = new QPushButton(QObject::tr("Auto"));
    autoButton->setObjectName(QStringLiteral("levelsAuto"));
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, autoButton);
    auto* optionsButton = new QPushButton(QObject::tr("Options…"));
    optionsButton->setObjectName(QStringLiteral("levelsAutoOptions"));
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, optionsButton);
    QObject::connect(autoButton, &QPushButton::clicked, &dlg, [=, &dlg] {
        if (state->toneSpace != Adjustment::ToneSpace::Rgb) {
            // CMJN et Lab : la couche affichée seule, d'après son histogramme (PhotoCraft)
            current() = img::autoLevelsChannel(current(), hist[static_cast<size_t>(channel->currentData().toInt())]);
            channel->currentIndexChanged(channel->currentIndex()); // champs et curseurs
            edited();
        } else if (QApplication::keyboardModifiers().testFlag(Qt::AltModifier)) optionsButton->click();
        else applyAuto(autoOptionsFor(dlg, session, bytes));
    });
    QObject::connect(optionsButton, &QPushButton::clicked, &dlg, [=, &dlg] {
        const img::Adjustment before = *state;
        auto* names = presets->findChild<QComboBox*>(QStringLiteral("levelsPreset"));
        const int initial = names->currentIndex();
        if (!askAutoOptions(&dlg, session, autoOptionsFor(dlg, session, bytes), applyAuto)) {
            names->setCurrentIndex(initial);
            applyPreset(before);
        }
    });
    // Pipettes : point noir, gris, blanc (règles de PhotoCraft)
    // En CMJN et en Lab, Options… n'existe pas et les pipettes lisent les encres ou le Lab du document (PhotoCraft #25748)
    const bool rgb = state->toneSpace == Adjustment::ToneSpace::Rgb;
    optionsButton->setVisible(rgb);
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, dlg.pointPickers(rgb ? AdjustDialog::Pickers::Image : AdjustDialog::Pickers::Rows, [=, &dlg](img::PointPicker picker, const std::array<float, 3>& c) {
        img::levelsEyedropper(*state, picker, c);
        channel->currentIndexChanged(channel->currentIndex()); // champs et curseurs
        edited();
    }));
    channel->currentIndexChanged(0); // champs et curseurs d'après les réglages de départ
    dlg.setReset([=] {
        presets->findChild<QComboBox*>(QStringLiteral("levelsPreset"))->setCurrentIndex(0);
        *state = Adjustment{.kind = Adjustment::Kind::Levels, .toneSpace = state->toneSpace};
        if (channel->currentIndex() == 0) channel->currentIndexChanged(0);
        else channel->setCurrentIndex(0);
        record();
    });
    dlg.setAdjustment([state] { return *state; });
    dlg.toggleWithAltP();
    return dlg.run(QObject::tr("Niveaux"));
}

bool runCurves(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Courbes"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::Curves));
    const auto hist = dlg.editingLayer() ? belowHistograms(session, dlg.editedLayer(), state->toneSpace) : channelHistograms(session, state->toneSpace);
    auto* presets = new QWidget;
    // Dans Propriétés, la liste et son menu disposent de toute la largeur du panneau.
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    QComboBox* channel = channelCombo(session, dlg.editingLayer(), state->toneSpace);
    dlg.addRow(QObject::tr("Couche :"), channel);
    // En 16 bits, Entrée et Sortie comptent en niveaux de 0 à 32768 (PhotoCraft #4657)
    const int top = session->doc().color.format.sample == img::SampleType::U16 ? 32768 : 255;
    QSpinBox *outField = levelField(0, top, 0), *inField = levelField(0, top, 0);
    outField->setObjectName(QStringLiteral("curveOutput"));
    inField->setObjectName(QStringLiteral("curveInput"));
    const Shared<bool> loading(false);
    const Shared<CurveEditor*> editor(nullptr);
    const auto current = [=]() -> img::CurvePoints& {
        const int k = channel->currentData().toInt();
        return k == 0 ? state->curveMaster : k == 4 ? state->curveBlack : state->curveChannels[static_cast<size_t>(k - 1)];
    };
    // Une action doit reproduire aussi les autres couches, même si la liste des préréglages a changé.
    auto* recorded = new QLineEdit(&dlg);
    recorded->setObjectName(QStringLiteral("curvesRecorded"));
    recorded->hide();
    const auto record = [=] {
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto edited = [=] {
        curvepresets::edited(presets);
        record();
    };
    editor = new CurveEditor([=, &dlg] {
        current() = editor->points();
        edited();
        dlg.changed();
    });
    // Sortie et Entrée montrent le point choisi
    editor->selectionChanged = [=] {
        const int i = editor->selected();
        loading = true;
        outField->setEnabled(i >= 0);
        inField->setEnabled(i >= 0);
        if (i >= 0) {
            outField->setValue(static_cast<int>(std::lround(editor->points()[i].second * top)));
            inField->setValue(static_cast<int>(std::lround(editor->points()[i].first * top)));
        }
        loading = false;
    };
    editor->selectionChanged();
    const auto typed = [=] {
        if (!loading) editor->setSelectedValue(inField->value() / static_cast<float>(top), outField->value() / static_cast<float>(top));
    };
    QObject::connect(outField, &QSpinBox::valueChanged, &dlg, typed);
    QObject::connect(inField, &QSpinBox::valueChanged, &dlg, typed);
    std::array<QColor, 5> colors{Qt::lightGray, QColor(240, 80, 80), QColor(80, 220, 80), QColor(90, 140, 255), Qt::gray};
    if (state->toneSpace == Adjustment::ToneSpace::Cmyk) colors = {Qt::lightGray, Qt::cyan, Qt::magenta, Qt::yellow, Qt::gray};
    if (state->toneSpace == Adjustment::ToneSpace::Lab) colors = {Qt::lightGray, Qt::lightGray, Qt::magenta, Qt::yellow, Qt::gray};
    editor->setHistogram(hist[0], colors[0]);
    editor->setObjectName(QStringLiteral("curve"));
    editor->setPencil(state->curvePencil);
    // À gauche de la courbe, comme Photoshop : « Modifier les points pour modifier la courbe » et « Dessiner pour
    // modifier la courbe »
    auto* graph = new QWidget;
    auto* gl = new QHBoxLayout(graph);
    gl->setContentsMargins(0, 0, 0, 0);
    auto* modes = new QVBoxLayout;
    auto* pointsMode = new QToolButton;
    pointsMode->setObjectName(QStringLiteral("curvePointsMode"));
    pointsMode->setIcon(icons::get(QStringLiteral("spline")));
    pointsMode->setToolTip(QObject::tr("Modifier les points pour modifier la courbe"));
    auto* pencilMode = new QToolButton;
    pencilMode->setObjectName(QStringLiteral("curvePencilMode"));
    pencilMode->setIcon(icons::get(QStringLiteral("pencil")));
    pencilMode->setToolTip(QObject::tr("Dessiner pour modifier la courbe"));
    for (QToolButton* b : {pointsMode, pencilMode}) {
        b->setCheckable(true);
        b->setAutoRaise(true);
        modes->addWidget(b);
    }
    auto* modeGroup = new QButtonGroup(graph);
    modeGroup->addButton(pointsMode);
    modeGroup->addButton(pencilMode);
    (state->curvePencil ? pencilMode : pointsMode)->setChecked(true);
    modes->addStretch(1);
    gl->addLayout(modes);
    gl->addWidget(editor);
    dlg.addRow(graph);
    editor->grow(dlg.embedded());
    if (!dlg.embedded()) {
        dlg.setSizeGripEnabled(true);
        if (const QSize last = remembered(QStringLiteral("curvesSize"), QSize()).toSize(); !last.isEmpty()) dlg.resize(last);
        QObject::connect(&dlg, &QDialog::finished, &dlg, [&dlg] { remember(QStringLiteral("curvesSize"), dlg.size()); });
    }
    auto* fields = new QWidget;
    auto* fl = new QHBoxLayout(fields);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->addWidget(new QLabel(QObject::tr("Sortie :")));
    fl->addWidget(outField);
    fl->addSpacing(12);
    fl->addWidget(new QLabel(QObject::tr("Entrée :")));
    fl->addWidget(inField);
    fl->addStretch(1);
    dlg.addRow(fields);
    auto* clipping = new QCheckBox(QObject::tr("Afficher l'écrêtage"));
    clipping->setObjectName(QStringLiteral("curvesClipping"));
    new ClippingDrag(editor, session, [clipping] { return clipping->isChecked(); }, [editor] {
        using Mode = img::ClippingPreview;
        if (editor->pencil() || editor->selected() < 0) return Mode::None;
        if (editor->selected() == 0) return Mode::Shadows;
        return editor->selected() == int(editor->points().size()) - 1 ? Mode::Highlights : Mode::None;
    });
    dlg.addRow(clipping);
    QObject::connect(channel, &QComboBox::currentIndexChanged, &dlg, [=] {
        const int i = channel->currentData().toInt();
        editor->setPoints(current());
        editor->setHistogram(hist[static_cast<size_t>(i)], colors[i]);
        editor->selectionChanged();
    });
    channel->currentIndexChanged(0); // la courbe de départ
    // Lisser : actif au crayon seulement, comme Photoshop
    auto* smooth = new QPushButton(QObject::tr("Lisser"));
    smooth->setObjectName(QStringLiteral("curvesSmooth"));
    smooth->setEnabled(state->curvePencil);
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, smooth);
    QObject::connect(smooth, &QPushButton::clicked, &dlg, [=, &dlg] {
        img::CurvePoints& c = current();
        if (c.size() != 256) c = img::curveToMap({{0, 0}, {1, 1}});
        img::smoothCurveMap(c);
        editor->setPoints(c);
        edited();
        dlg.changed();
    });
    // Passer d'un mode à l'autre convertit toutes les courbes (PhotoCraft)
    const auto setMode = [=, &dlg](bool pencil) {
        if (state->curvePencil == pencil) return;
        img::setCurvesPencil(*state, pencil);
        editor->setPencil(pencil);
        smooth->setEnabled(pencil);
        channel->currentIndexChanged(channel->currentIndex());
        edited();
        dlg.changed();
    };
    QObject::connect(pointsMode, &QToolButton::toggled, &dlg, [=](bool on) {
        if (on) setMode(false);
    });
    QObject::connect(pencilMode, &QToolButton::toggled, &dlg, [=](bool on) {
        if (on) setMode(true);
    });
    // Ce qui pose des points (Auto, pipettes) repasse en mode points
    const auto showPoints = [=] {
        pointsMode->setChecked(true);
        editor->setPencil(false);
        smooth->setEnabled(false);
    };
    // Auto et Options… : les mêmes options que Niveaux, rendues en courbes
    const auto applyAuto = [=, &dlg](const img::AutoOptions& o) {
        const img::Adjustment a = img::levelsToCurves(img::autoLevels(autoHistograms(dlg, session), o));
        state->curveChannels = a.curveChannels;
        state->curveMaster = {};
        state->curvePencil = false;
        showPoints();
        channel->currentIndexChanged(channel->currentIndex()); // la courbe affichée
        edited();
        dlg.changed();
    };
    auto* autoButton = new QPushButton(QObject::tr("Auto"));
    autoButton->setObjectName(QStringLiteral("curvesAuto"));
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, autoButton);
    auto* optionsButton = new QPushButton(QObject::tr("Options…"));
    optionsButton->setObjectName(QStringLiteral("curvesAutoOptions"));
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, optionsButton);
    QObject::connect(autoButton, &QPushButton::clicked, &dlg, &AdjustDialog::startStep);
    QObject::connect(autoButton, &QPushButton::clicked, &dlg, [=, &dlg] {
        if (QApplication::keyboardModifiers().testFlag(Qt::AltModifier)) optionsButton->click();
        else applyAuto(autoOptionsFor(dlg, session));
    });
    QObject::connect(optionsButton, &QPushButton::clicked, &dlg, [=, &dlg] {
        const img::Adjustment before = *state;
        if (!askAutoOptions(&dlg, session, autoOptionsFor(dlg, session), applyAuto)) {
            *state = before;
            channel->currentIndexChanged(channel->currentIndex());
            edited();
            dlg.changed();
        }
    });
    // Pipettes : point noir, gris, blanc (règles de PhotoCraft)
    // En CMJN et en Lab, Courbes n'a ni Auto ni Options… et les pipettes sont grisées, comme dans PhotoCraft
    const bool rgb = state->toneSpace == Adjustment::ToneSpace::Rgb;
    autoButton->setVisible(rgb);
    optionsButton->setVisible(rgb);
    dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, dlg.pointPickers(rgb ? AdjustDialog::Pickers::Image : AdjustDialog::Pickers::None, [=, &dlg](img::PointPicker picker, const std::array<float, 3>& c) {
        img::curvesEyedropper(*state, picker, c);
        showPoints();
        channel->currentIndexChanged(channel->currentIndex()); // la courbe affichée
        edited();
        dlg.changed();
    }));
    const auto applyPreset = [=, &dlg](const Adjustment& a) {
        // Une action enregistrée dans un autre mode garde l'espace de ses réglages, et montre ses couches
        if (a.toneSpace != state->toneSpace) fillChannels(channel, session, dlg.editingLayer(), a.toneSpace);
        *state = a;
        const QSignalBlocker stopPoints(pointsMode), stopPencil(pencilMode);
        (a.curvePencil ? pencilMode : pointsMode)->setChecked(true);
        editor->setPencil(a.curvePencil);
        smooth->setEnabled(a.curvePencil);
        channel->currentIndexChanged(channel->currentIndex());
        record();
        dlg.changed();
    };
    // Un point au ton de ce pixel sur la courbe montrée ; each : un sur chacune des trois couches
    if (rgb && (dlg.embedded() || !session->grayTarget())) { // un calque de réglage neuf a son masque pour cible
        const auto pointAt = [=, &dlg](QPoint at, bool each) {
            const auto c = dlg.sampleImage(at);
            if (!c) return false;
            const auto level = [](double v) { return static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
            const int k = channel->currentData().toInt();
            int point = -1;
            if (each && channel->count() > 3) {
                for (int i = 0; i < 3; ++i) {
                    const int added = CurveEditor::addPoint(state->curveChannels[static_cast<size_t>(i)], level((*c)[static_cast<size_t>(i)]));
                    if (k == i + 1) point = added;
                }
            } else {
                const double tone = k >= 1 && k <= 3 ? (*c)[static_cast<size_t>(k - 1)] : 0.2126 * (*c)[0] + 0.7152 * (*c)[1] + 0.0722 * (*c)[2];
                point = CurveEditor::addPoint(current(), level(tone));
            }
            editor->setPoints(current());
            editor->select(point);
            edited();
            dlg.changed();
            return point >= 0;
        };
        // Cliquer et faire glisser : le point suit le pointeur vers le haut ou le bas, un niveau par pixel
        const auto from = std::make_shared<int>(0);
        modes->insertWidget(0, dlg.imageTool(QObject::tr("Cliquer et faire glisser dans l'image pour modifier la courbe"), [=](QPoint p) {
            showPoints();
            setMode(false);
            if (!pointAt(p, false)) return false;
            *from = outField->value();
            return true;
        }, [=](QPoint by, Qt::KeyboardModifiers) { outField->setValue(*from - by.y()); }));
        // Ctrl + clic sur l'image, avec Maj pour les trois couches (PhotoCraft #7473, #7325)
        const auto pick = [=](QPointF at, Qt::KeyboardModifiers mods) {
            if (mods & Qt::ControlModifier) pointAt({static_cast<int>(std::floor(at.x())), static_cast<int>(std::floor(at.y()))}, mods & Qt::ShiftModifier);
        };
        if (!dlg.embedded()) imagepick::attachDrag(&dlg, {[editor] { return !editor->pencil(); }, pick, [](QPointF) {}, {}, {}, [](QPointF) {
                                         return QApplication::keyboardModifiers() & Qt::ControlModifier ? QCursor(icons::pixmap(QStringLiteral("pipette"), 22, Qt::white), 2, 20)
                                                                                                        : QCursor(Qt::ArrowCursor);
                                     }});
    }
    curvepresets::populate(presets, channel, [state] { return *state; }, applyPreset);
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=, &dlg](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::Curves || (dlg.editingLayer() && a->toneSpace != state->toneSpace)) return;
        curvepresets::edited(presets);
        applyPreset(*a);
    });
    record();
    dlg.setReset([=] {
        presets->findChild<QComboBox*>(QStringLiteral("curvePreset"))->setCurrentIndex(0);
        showPoints();
        *state = Adjustment{.kind = Adjustment::Kind::Curves, .toneSpace = state->toneSpace};
        if (channel->currentIndex() == 0) channel->currentIndexChanged(0);
        else channel->setCurrentIndex(0);
        record();
    });
    dlg.setAdjustment([state] { return *state; });
    return dlg.run(QObject::tr("Courbes"));
}

std::array<float, 3> toFloats(const QColor& c)
{
    return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
}

bool runLight(QWidget* parent, Session* session)
{
    const auto title = QObject::tr("Lumière");
    AdjustDialog& dlg = AdjustDialog::create(parent, session, title);
    const AdjustDialog::Owner owner(dlg);
    const auto init = dlg.start(Adjustment::Kind::Light);
    auto* exposure = dlg.addSlider(QObject::tr("Exposition"), -5, 5, init.exposure, 2, Readout::Signed);
    exposure->setSingleStep(.01);
    exposure->setObjectName("adjustLightExposure");
    auto* contrast = dlg.addSlider(QObject::tr("Contraste"), -100, 100, init.contrast, 0, Readout::Signed);
    auto* highlights = dlg.addSlider(QObject::tr("Tons clairs"), -100, 100, init.highlights, 0, Readout::Signed);
    auto* shadows = dlg.addSlider(QObject::tr("Ombres"), -100, 100, init.shadows, 0, Readout::Signed);
    auto* whites = dlg.addSlider(QObject::tr("Blancs"), -100, 100, init.whites, 0, Readout::Signed);
    auto* blacks = dlg.addSlider(QObject::tr("Noirs"), -100, 100, init.blacks, 0, Readout::Signed);
    for (QDoubleSpinBox* f : {exposure, contrast, highlights, shadows, whites, blacks}) setHomeValue(f, 0);
    dlg.setReset([=] {
        for (auto* field : {exposure, contrast, highlights, shadows, whites, blacks}) field->setValue(0);
    });
    dlg.setAdjustment([=] {
        Adjustment a{.kind = Adjustment::Kind::Light};
        a.exposure = float(exposure->value());
        a.contrast = float(contrast->value());
        a.highlights = float(highlights->value());
        a.shadows = float(shadows->value());
        a.whites = float(whites->value());
        a.blacks = float(blacks->value());
        return a;
    });
    return dlg.run(title);
}

bool runClarityDehaze(QWidget* parent, Session* session)
{
    const auto title = QObject::tr("Clarté et correction du voile");
    AdjustDialog& dlg = AdjustDialog::create(parent, session, title);
    const AdjustDialog::Owner owner(dlg);
    const auto init = dlg.start(Adjustment::Kind::ClarityDehaze);
    auto* clarity = dlg.addSlider(QObject::tr("Clarté", "contraste local"), -100, 100, init.clarity, 0, Readout::Signed);
    auto* dehaze = dlg.addSlider(QObject::tr("Correction du voile"), -100, 100, init.dehaze, 0, Readout::Signed);
    for (QDoubleSpinBox* f : {clarity, dehaze}) setHomeValue(f, 0);
    clarity->setObjectName("adjustClarity");
    dehaze->setObjectName("adjustDehaze");
    dlg.setReset([=] { clarity->setValue(0); dehaze->setValue(0); });
    dlg.setAdjustment([=] {
        Adjustment a{.kind = Adjustment::Kind::ClarityDehaze};
        a.clarity = float(clarity->value());
        a.dehaze = float(dehaze->value());
        return a;
    });
    return dlg.run(title);
}

bool runGrain(QWidget* parent, Session* session)
{
    const auto title = QObject::tr("Grain");
    AdjustDialog& dlg = AdjustDialog::create(parent, session, title);
    const AdjustDialog::Owner owner(dlg);
    const auto init = dlg.start(Adjustment::Kind::Grain);
    const int seed = init.grainSeed;
    auto* amount = dlg.addSlider(QObject::tr("Quantité"), 0, 100, init.grainAmount);
    const int rows = dlg.rowCount();
    auto* size = dlg.addSlider(QObject::tr("Taille du grain"), 0, 100, init.grainSize);
    auto* roughness = dlg.addSlider(QObject::tr("Rugosité du grain"), 0, 100, init.grainRoughness);
    setHomeValue(amount, Adjustment{}.grainAmount);
    setHomeValue(size, Adjustment{}.grainSize);
    setHomeValue(roughness, Adjustment{}.grainRoughness);
    amount->setObjectName("adjustGrainAmount");
    size->setObjectName("adjustGrainSize");
    roughness->setObjectName("adjustGrainRoughness");
    // Sans quantité, la taille et la rugosité ne changent rien (PhotoCraft #1748)
    const auto enable = [&dlg, rows, end = dlg.rowCount(), amount] { dlg.enableRows(rows, end, amount->value() > 0); };
    enable();
    QObject::connect(amount, &QDoubleSpinBox::valueChanged, &dlg, enable);
    dlg.setReset([=] { amount->setValue(0); size->setValue(25); roughness->setValue(50); });
    dlg.setAdjustment([=] {
        Adjustment a{.kind = Adjustment::Kind::Grain};
        a.grainAmount = float(amount->value());
        a.grainSize = float(size->value());
        a.grainRoughness = float(roughness->value());
        a.grainSeed = seed;
        return a;
    });
    return dlg.run(title);
}

bool runVibrance(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Vibrance"));
    const AdjustDialog::Owner owner(dlg);
    const Adjustment init = dlg.start(Adjustment::Kind::Vibrance);
    const auto format = dlg.embedded() ? Readout::Signed : Readout::Standard;
    QDoubleSpinBox *temperature = nullptr, *tint = nullptr;
    if (dlg.embedded()) {
        temperature = dlg.addSlider(QObject::tr("Température"), -100, 100, init.temperature, 0, format);
        tint = dlg.addSlider(QObject::tr("Teinte", "balance des blancs"), -100, 100, init.tint, 0, format);
        for (QDoubleSpinBox* f : {temperature, tint}) setHomeValue(f, 0);
        temperature->setObjectName("adjustTemperature");
        tint->setObjectName("adjustTint");
    }
    QDoubleSpinBox* vibrance = dlg.addSlider(QObject::tr("Vibrance :"), -100, 100, init.vibrance, 0, format);
    QDoubleSpinBox* saturation = dlg.addSlider(QObject::tr("Saturation :"), -100, 100, init.vibranceSaturation, 0, format);
    for (QDoubleSpinBox* f : {vibrance, saturation}) setHomeValue(f, 0);
    QCheckBox* legacy = nullptr;
    if (dlg.embedded()) {
        auto* row = new QWidget;
        auto* line = new QVBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        legacy = new QCheckBox(QObject::tr("Utiliser l'ancienne version"));
        legacy->setObjectName(QStringLiteral("vibranceLegacy"));
        legacy->setChecked(init.legacy);
        line->addWidget(legacy);
        line->addWidget(dlg.whiteBalancePicker([=, &dlg](const std::array<float, 3>& c) {
            const auto found = img::vibrancetable::whiteBalance(c, Adjustment{.kind = Adjustment::Kind::Vibrance, .legacy = legacy->isChecked(), .vibrance = float(vibrance->value()), .vibranceSaturation = float(saturation->value())});
            if (!found) return;
            const QSignalBlocker block(temperature);
            temperature->setValue(found->first);
            tint->setValue(found->second);
            dlg.changed();
        }), 0, Qt::AlignLeft);
        dlg.addRow(row);
        QObject::connect(legacy, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    }
    dlg.setReset([=] {
        if (legacy) legacy->setChecked(false);
        if (temperature) temperature->setValue(0);
        if (tint) tint->setValue(0);
        vibrance->setValue(0);
        saturation->setValue(0);
    });
    dlg.setAdjustment([=] {
        // Image › Réglages garde l'ancienne méthode (PhotoCraft #18837)
        Adjustment a{.kind = Adjustment::Kind::Vibrance, .legacy = !legacy || legacy->isChecked()};
        if (temperature) a.temperature = float(temperature->value());
        if (tint) a.tint = float(tint->value());
        a.vibrance = static_cast<float>(vibrance->value());
        a.vibranceSaturation = static_cast<float>(saturation->value());
        return a;
    });
    return dlg.run(QObject::tr("Vibrance"));
}

bool runColorBalance(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Balance des couleurs"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::ColorBalance));
    if (dlg.ordinary() && !dlg.atLastSettings()) state->preserveLuminosity = colorBalanceKeepsLuminosity.value_or(true);
    const Shared<int> tone(1); // tons moyens
    const Shared<bool> loading(false);
    // Groupe « Balance des couleurs » : Niveaux (trois champs), puis les trois curseurs entre couleurs opposées
    auto* balance = new QGroupBox(QObject::tr("Balance des couleurs"));
    auto* grid = new QGridLayout(balance);
    grid->addWidget(new QLabel(QObject::tr("Niveaux :")), 0, 0);
    auto* fieldsRow = new QHBoxLayout;
    std::array<QSpinBox*, 3> fields{};
    std::array<QSlider*, 3> sliders{};
    for (int i = 0; i < 3; ++i) {
        fields[i] = levelField(-100, 100, 0);
        fields[i]->setObjectName(QStringLiteral("balance%1").arg(i));
        fieldsRow->addWidget(fields[i]);
    }
    fieldsRow->addStretch(1);
    grid->addLayout(fieldsRow, 0, 1, 1, 3);
    const QString ends[3][2] = {{QObject::tr("Cyan"), QObject::tr("Rouge")}, {QObject::tr("Magenta"), QObject::tr("Vert")},
                                {QObject::tr("Jaune"), QObject::tr("Bleu")}};
    for (int i = 0; i < 3; ++i) {
        sliders[i] = new QSlider(Qt::Horizontal);
        sliders[i]->setRange(-100, 100);
        sliders[i]->setObjectName(QStringLiteral("balanceSlider%1").arg(i));
        sliders[i]->setMinimumWidth(dlg.embedded() ? 64 : 200);
        new BalanceSlider(sliders[i], dlg.embedded());
        grid->addWidget(new QLabel(ends[i][0]), i + 1, 0, Qt::AlignRight);
        grid->addWidget(sliders[i], i + 1, 1, 1, 2);
        grid->addWidget(new QLabel(ends[i][1]), i + 1, 3);
        QObject::connect(sliders[i], &QSlider::valueChanged, fields[i], &QSpinBox::setValue);
        QObject::connect(fields[i], &QSpinBox::valueChanged, &dlg, [=, &dlg](int v) {
            const QSignalBlocker block(sliders[i]);
            sliders[i]->setValue(v);
            if (loading) return;
            state->balance[tone.get()][i] = static_cast<float>(v);
            dlg.changed();
        });
    }
    dlg.addRow(balance);
    // Groupe « Balance des tons »
    auto* tones = new QGroupBox(QObject::tr("Balance des tons"));
    tones->setObjectName(QStringLiteral("balanceTones"));
    auto* tl = new QVBoxLayout(tones);
    auto* radios = new QGridLayout;
    const int columns = dlg.embedded() ? 2 : 3;
    const QString names[3] = {QObject::tr("Tons foncés"), QObject::tr("Tons moyens"), QObject::tr("Tons clairs")};
    QRadioButton* midtones = nullptr;
    const auto showTone = [=](int t) {
        tone = t;
        loading = true;
        for (int i = 0; i < 3; ++i) fields[i]->setValue(static_cast<int>(state->balance[t][i]));
        loading = false;
    };
    for (int t = 0; t < 3; ++t) {
        auto* r = new QRadioButton(names[t]);
        if (t == 1) midtones = r;
        r->setChecked(t == 1);
        radios->addWidget(r, t / columns, t % columns);
        QObject::connect(r, &QRadioButton::toggled, &dlg, [=](bool on) {
            if (on) showTone(t);
        });
    }
    radios->setColumnStretch(columns, 1);
    tl->addLayout(radios);
    auto* preserve = new QCheckBox(QObject::tr("Conserver la luminosité"));
    preserve->setObjectName(QStringLiteral("colorBalanceLuminosity"));
    preserve->setChecked(state->preserveLuminosity);
    tl->addWidget(preserve);
    showTone(1);
    dlg.setRestore([=](const Adjustment& a) {
        *state = a;
        const QSignalBlocker block(preserve);
        preserve->setChecked(a.preserveLuminosity);
        showTone(tone);
    });
    dlg.setReset([=] {
        // La luminosité conserve le choix courant, même après plusieurs réinitialisations.
        state->balance = {};
        if (midtones->isChecked()) showTone(1);
        else midtones->setChecked(true);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && QT_CONFIG(accessibility)
        QAccessibleAnnouncementEvent message(tones, QObject::tr("Balance des couleurs réinitialisée. Tons moyens sélectionnés."));
        QAccessible::updateAccessibility(&message);
#endif
    });
    QObject::connect(preserve, &QCheckBox::toggled, &dlg, [=, &dlg](bool on) {
        state->preserveLuminosity = on;
        dlg.changed();
    });
    if (dlg.embedded()) QObject::connect(preserve, &QCheckBox::clicked, &dlg, [](bool on) { colorBalanceKeepsLuminosity = on; });
    dlg.addRow(tones);
    dlg.setAdjustment([state] { return *state; });
    // L'état d'Aperçu est une préférence de cette boîte (PhotoCraft)
    const QString previewKey = QStringLiteral("dialogs/colorBalancePreview");
    if (dlg.ordinary()) dlg.previewBox()->setChecked(QSettings().value(previewKey, true).toBool());
    const bool ok = dlg.run(QObject::tr("Balance des couleurs"));
    if (dlg.ordinary()) QSettings().setValue(previewKey, dlg.previewBox()->isChecked());
    if (ok) colorBalanceKeepsLuminosity = state->preserveLuminosity;
    return ok;
}

bool runBlackWhite(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Noir et blanc"));
    const AdjustDialog::Owner owner(dlg);
    auto* presets = new QWidget;
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::BlackWhite));
    const QString names[6] = {QObject::tr("Rouges :"), QObject::tr("Jaunes :"), QObject::tr("Verts :"), QObject::tr("Cyans :"), QObject::tr("Bleus :"),
                              QObject::tr("Magentas :")};
    std::array<QDoubleSpinBox*, 6> weights{};
    for (int i = 0; i < 6; ++i) {
        weights[i] = dlg.addSlider(names[i], -200, 300, state->bwWeights[i]);
        setHomeValue(weights[i], Adjustment{}.bwWeights[size_t(i)]);
        weights[i]->setSuffix(QStringLiteral(" %"));
    }
    // Le curseur de la couleur cliquée suit le glisser à l'horizontale, un point par pixel
    const auto from = std::make_shared<std::pair<int, double>>();
    dlg.buttons()->insertWidget(2, dlg.imageTool(QObject::tr("Cliquer et faire glisser dans l'image pour modifier un curseur"), [=, &dlg](QPoint p) {
        const auto c = dlg.sampleImage(p);
        const int angle = c ? QColor::fromRgbF((*c)[0], (*c)[1], (*c)[2]).hslHue() : -1;
        if (angle < 0) return false; // gris sans teinte
        const int i = (angle + 30) / 60 % 6;
        *from = {i, weights[i]->value()};
        weights[i]->setFocus();
        return true;
    }, [=](QPoint by, Qt::KeyboardModifiers) { weights[from->first]->setValue(from->second + by.x()); }));
    auto* tint = new QCheckBox(QObject::tr("Teinte"));
    tint->setObjectName(QStringLiteral("tint"));
    // Teinte et saturation de la couleur de teinte (TSV), défaut de Photoshop : 42°, 20 %
    const Shared<QDoubleSpinBox*> hue(nullptr);
    const Shared<QDoubleSpinBox*> sat(nullptr);
    const Shared<ColorSwatch*> swatch(nullptr);
    const Shared<bool> syncing(false);
    auto* recorded = new QLineEdit;
    recorded->setObjectName(QStringLiteral("bwRecorded"));
    const auto record = [=] {
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto edited = [=, &dlg] {
        adjustmentpresets::edited(presets);
        record();
        dlg.changed();
    };
    const QColor tintStart = QColor::fromRgbF(state->tintColor[0], state->tintColor[1], state->tintColor[2]);
    swatch = new ColorSwatch(tintStart, [=, &dlg] {
        if (syncing || !hue.get()) return;
        syncing = true;
        const QColor c = swatch->color().toHsv();
        hue->setValue(std::max(0, c.hsvHue()));
        sat->setValue(std::lround(c.hsvSaturationF() * 100));
        syncing = false;
        state->tintColor = toFloats(swatch->color());
        edited();
    });
    // La teinte du sélecteur ouvert se voit dans l'image ; Annuler rend le réglage exact et le préréglage montré (PhotoCraft #8725)
    swatch->setTrial([=, &dlg] {
        return [=, &dlg, start = swatch->color(), kept = state->tintColor](const QColor& c) {
            state->tintColor = c == start ? kept : toFloats(c);
            swatch->setColorQuietly(c);
            dlg.changed();
        };
    });
    auto* tintRow = new QWidget;
    auto* tr = new QHBoxLayout(tintRow);
    tr->setContentsMargins(0, 0, 0, 0);
    tr->addWidget(tint);
    tr->addStretch(1);
    tr->addWidget(swatch);
    dlg.addRow(tintRow);
    hue = dlg.addSlider(QObject::tr("Teinte :"), 0, 359, std::max(0, tintStart.toHsv().hsvHue()));
    hue->setSuffix(QStringLiteral(" °"));
    sat = dlg.addSlider(QObject::tr("Saturation :"), 0, 100, std::lround(tintStart.toHsv().hsvSaturationF() * 100));
    const auto neutral = Adjustment{}.tintColor;
    const QColor usual = QColor::fromRgbF(neutral[0], neutral[1], neutral[2]).toHsv();
    setHomeValue(hue, std::max(0, usual.hsvHue()));
    setHomeValue(sat, std::lround(usual.hsvSaturationF() * 100));
    sat->setSuffix(QStringLiteral(" %"));
    const auto fromSliders = [=] {
        if (syncing) return;
        syncing = true;
        swatch->setColorQuietly(QColor::fromHsvF(static_cast<float>(hue->value() / 360.0), static_cast<float>(sat->value() / 100.0), 0.882f));
        syncing = false;
        state->tintColor = toFloats(swatch->color());
        edited();
    };
    QObject::connect(hue.get(), &QDoubleSpinBox::valueChanged, &dlg, fromSliders);
    QObject::connect(sat.get(), &QDoubleSpinBox::valueChanged, &dlg, fromSliders);
    const auto enableTint = [=](bool on) {
        hue->setEnabled(on);
        sat->setEnabled(on);
        swatch->setEnabled(on);
    };
    tint->setChecked(state->bwTint);
    enableTint(state->bwTint);
    for (int i = 0; i < 6; ++i) {
        QObject::connect(weights[i], &QDoubleSpinBox::valueChanged, &dlg, [=](double v) {
            if (syncing) return;
            state->bwWeights[i] = static_cast<float>(v);
            edited();
        });
    }
    QObject::connect(tint, &QCheckBox::toggled, &dlg, [=](bool on) {
        enableTint(on);
        if (syncing) return;
        state->bwTint = on;
        edited();
    });
    const auto apply = [=, &dlg](const Adjustment& a) {
        syncing = true;
        *state = a;
        for (int i = 0; i < 6; ++i) weights[i]->setValue(a.bwWeights[i]);
        tint->setChecked(a.bwTint);
        const auto color = QColor::fromRgbF(a.tintColor[0], a.tintColor[1], a.tintColor[2]);
        swatch->setColorQuietly(color);
        hue->setValue(std::max(0, color.hsvHue()));
        sat->setValue(std::lround(color.hsvSaturationF() * 100));
        syncing = false;
        record();
        dlg.changed();
    };
    const auto current = [state] { return *state; };
    adjustmentpresets::blackWhite(presets, current, apply);
    // Les curseurs seuls ne conservent ni la valeur TSV ni les fractions de degré de la teinte.
    recorded->setParent(&dlg);
    recorded->hide();
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::BlackWhite) return;
        adjustmentpresets::edited(presets);
        apply(*a);
    });
    record();
    // Auto (recherche de PhotoCraft) : d'après l'image sous le calque de réglage, ou les pixels du calque sur toute
    // la zone de travail (la sélection ne compte pas)
    auto* autoButton = new QPushButton(QObject::tr("Auto"));
    autoButton->setObjectName(QStringLiteral("bwAuto"));
    dlg.buttons()->insertWidget(2, autoButton);
    QObject::connect(autoButton, &QPushButton::clicked, &dlg, [=, &dlg] {
        std::vector<std::array<float, 3>> all;
        if (dlg.editingLayer()) {
            belowPixels(session, dlg.editedLayer(), [&](int r, int g, int b) { all.push_back({r / 255.0f, g / 255.0f, b / 255.0f}); });
        } else if (const std::optional<img::Plane> target = adjustmentInput(session)) {
            const img::Rect area = target->bounds().intersected(session->doc().bounds());
            std::vector<uint8_t> row(static_cast<size_t>(std::max(area.w, 0)) * 4);
            for (int y = area.y; y < area.bottom(); ++y) {
                target->pixels.readRect({area.x - target->x, y - target->y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
                for (int x = 0; x < area.w; ++x) {
                    const uint8_t* p = &row[static_cast<size_t>(x) * 4];
                    if (p[3] == 0) continue;
                    const auto u = [p](int c) { return (p[3] == 255 ? p[c] : std::min(255, (p[c] * 255 + p[3] / 2) / p[3])) / 255.0f; };
                    all.push_back({u(0), u(1), u(2)});
                }
            }
        }
        const auto w = img::autoBlackWhite(img::autoBlackWhiteSample(all.size(), [&](size_t i) { return all[i]; }));
        syncing = true;
        for (int i = 0; i < 6; ++i) weights[i]->setValue(w[static_cast<size_t>(i)]);
        syncing = false;
        for (int i = 0; i < 6; ++i) state->bwWeights[i] = static_cast<float>(weights[i]->value());
        edited();
    });
    dlg.setReset([=] {
        apply(Adjustment{.kind = Adjustment::Kind::BlackWhite});
        presets->findChild<QComboBox*>()->setCurrentIndex(0);
    });
    dlg.setAdjustment(current);
    return dlg.run(QObject::tr("Noir et blanc"));
}

// Les filtres de Photoshop, avec leur couleur
struct NamedFilter {
    const char* name;
    QRgb color;
};
constexpr NamedFilter kPhotoFilters[] = {
    {QT_TRANSLATE_NOOP("Filtre", "Filtre réchauffant (85)"), 0xec8a00}, {QT_TRANSLATE_NOOP("Filtre", "Filtre réchauffant (LBA)"), 0xfa9600},
    {QT_TRANSLATE_NOOP("Filtre", "Filtre réchauffant (81)"), 0xebb113}, {QT_TRANSLATE_NOOP("Filtre", "Filtre refroidissant (80)"), 0x006dff},
    {QT_TRANSLATE_NOOP("Filtre", "Filtre refroidissant (LBB)"), 0x005dff}, {QT_TRANSLATE_NOOP("Filtre", "Filtre refroidissant (82)"), 0x00b5ff},
    {QT_TRANSLATE_NOOP("Filtre", "Rouge"), 0xea1a1a}, {QT_TRANSLATE_NOOP("Filtre", "Orange"), 0xf38417},
    {QT_TRANSLATE_NOOP("Filtre", "Jaune"), 0xf9e31c}, {QT_TRANSLATE_NOOP("Filtre", "Vert"), 0x19c919},
    {QT_TRANSLATE_NOOP("Filtre", "Cyan"), 0x1dcbea}, {QT_TRANSLATE_NOOP("Filtre", "Bleu"), 0x1d35ea},
    {QT_TRANSLATE_NOOP("Filtre", "Violet"), 0x9b1dea}, {QT_TRANSLATE_NOOP("Filtre", "Magenta"), 0xe318e3},
    {QT_TRANSLATE_NOOP("Filtre", "Sépia"), 0xac7a33}, {QT_TRANSLATE_NOOP("Filtre", "Rouge profond"), 0xff0000},
    {QT_TRANSLATE_NOOP("Filtre", "Bleu profond"), 0x0022cd}, {QT_TRANSLATE_NOOP("Filtre", "Vert émeraude profond"), 0x008d00},
    {QT_TRANSLATE_NOOP("Filtre", "Jaune profond"), 0xffd500}, {QT_TRANSLATE_NOOP("Filtre", "Sous l'eau"), 0x00c2b1},
};

bool runPhotoFilter(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Filtre photo"));
    const AdjustDialog::Owner owner(dlg);
    auto* group = new QGroupBox(QObject::tr("Utiliser"));
    auto* g = new QGridLayout(group);
    auto* byFilter = new QRadioButton(QObject::tr("Filtre :"));
    byFilter->setChecked(true);
    auto* byColor = new QRadioButton(QObject::tr("Couleur :"));
    auto* filter = new QComboBox;
    filter->setObjectName(QStringLiteral("filter"));
    if (dlg.embedded()) {
        filter->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        g->setColumnStretch(1, 1);
        g->setContentsMargins(5, 5, 5, 5);
    }
    for (const NamedFilter& f : kPhotoFilters) filter->addItem(QCoreApplication::translate("Filtre", f.name));
    const Adjustment init = dlg.start(Adjustment::Kind::PhotoFilter);
    const QColor startColor = QColor::fromRgbF(init.filterColor[0], init.filterColor[1], init.filterColor[2]);
    int known = -1;
    for (int i = 0; i < static_cast<int>(std::size(kPhotoFilters)); ++i)
        if (QColor(kPhotoFilters[i].color).rgb() == startColor.rgb()) known = i;
    if (known >= 0) filter->setCurrentIndex(known);
    else byColor->setChecked(true);
    auto* swatch = new ColorSwatch(startColor, [&dlg] { dlg.changed(); });
    swatch->setLive();
    g->addWidget(byFilter, 0, 0);
    g->addWidget(filter, 0, 1);
    g->addWidget(byColor, 1, 0);
    g->addWidget(swatch, 1, 1, Qt::AlignLeft);
    dlg.addRow(group);
    QDoubleSpinBox* density = dlg.addSlider(QObject::tr("Densité :"), 0, 100, std::lround(init.density * 100));
    setHomeValue(density, std::lround(Adjustment{}.density * 100));
    density->setSuffix(QStringLiteral(" %"));
    auto* preserve = new QCheckBox(QObject::tr("Conserver la luminosité"));
    // D'une ouverture à l'autre, la boîte ne garde que cette case (PhotoCraft #9970)
    const bool ordinary = dlg.ordinary();
    static bool preserved = true;
    preserve->setObjectName(QStringLiteral("photoFilterLuminosity"));
    preserve->setChecked(ordinary ? preserved : init.preserveLuminosity);
    dlg.addRow(preserve);
    QObject::connect(preserve, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    if (dlg.embedded()) QObject::connect(preserve, &QCheckBox::clicked, &dlg, [](bool on) { photoFilterKeepsLuminosity = on; });
    QObject::connect(byFilter, &QRadioButton::toggled, &dlg, &AdjustDialog::changed);
    QObject::connect(filter, &QComboBox::currentIndexChanged, &dlg, [=, &dlg] {
        byFilter->setChecked(true);
        dlg.changed();
    });
    dlg.setRestore([=](const Adjustment& a) {
        if (byColor->isChecked()) swatch->setColorQuietly(QColor::fromRgbF(a.filterColor[0], a.filterColor[1], a.filterColor[2]));
    });
    dlg.setReset([=] {
        const Adjustment neutral;
        filter->setCurrentIndex(0);
        byFilter->setChecked(true);
        swatch->setColorQuietly(QColor::fromRgbF(neutral.filterColor[0], neutral.filterColor[1], neutral.filterColor[2]));
        density->setValue(std::lround(neutral.density * 100)); // « Conserver la luminosité » reste (PhotoCraft #25857)
    });
    dlg.setAdjustment([=] {
        Adjustment a{.kind = Adjustment::Kind::PhotoFilter};
        const QColor c = byFilter->isChecked() ? QColor(kPhotoFilters[std::max(0, filter->currentIndex())].color) : swatch->color();
        a.filterColor = toFloats(c);
        a.density = static_cast<float>(density->value() / 100);
        a.preserveLuminosity = preserve->isChecked();
        return a;
    });
    const bool ok = dlg.run(QObject::tr("Filtre photo"));
    if (ok && ordinary && dlg.ordinary()) preserved = preserve->isChecked();
    return ok;
}

bool runChannelMixer(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Mélangeur de couches"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::ChannelMixer));
    const Shared<bool> loading(false);
    auto* presets = new QWidget;
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    auto* output = new QComboBox;
    output->setObjectName(QStringLiteral("output"));
    const auto labels = toneNames(state->toneSpace);
    const int count = int(labels.size());
    output->addItems(labels);
    dlg.addRow(QObject::tr("Couche de sortie :"), output);
    dlg.addRow(new QLabel(QObject::tr("Couches source")));
    std::array<QDoubleSpinBox*, 5> parts{};

    auto* total = new QLabel;
    total->setObjectName(QStringLiteral("total"));
    auto* recorded = new QLineEdit;
    recorded->setObjectName(QStringLiteral("mixerRecorded"));
    const auto record = [=] {
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto space = state->toneSpace; // celui des champs ; une action d'un autre mode se rejoue sans s'y modifier
    const auto row = [=] {
        const int i = state->monochrome ? 0 : std::max(0, output->currentIndex());
        return count == 4 ? state->inkMixer[i].data() : state->mixer[i].data();
    };
    const auto showTotal = [=] {
        const auto& r = row();
        const int sum = static_cast<int>(std::lround((r[0] + r[1] + r[2] + (count == 4 ? r[3] : 0)) * 100));
        // Photoshop signale un total au-delà de 100 % par un triangle d'avertissement
        total->setText(QObject::tr("Total : %1 %2 %").arg(sum > 100 ? QStringLiteral("⚠ ") : QString()).arg(sum));
    };
    for (int i = 0; i <= count; ++i) {
        if (i == count) {
            auto* totalRow = new QWidget;
            auto* trl = new QHBoxLayout(totalRow);
            trl->setContentsMargins(0, 0, 0, 0);
            trl->addStretch(1);
            trl->addWidget(total);
            dlg.addRow(totalRow);
        }
        parts[i] = dlg.addSlider(i == count ? QObject::tr("Constante :") : QObject::tr("%1 :").arg(labels[i]), -200, 200, i == 0 ? 100 : 0);
        parts[i]->setSuffix(QStringLiteral(" %"));
        QObject::connect(parts[i], &QDoubleSpinBox::valueChanged, &dlg, [=](double v) {
            if (loading) return;
            row()[i] = static_cast<float>(v / 100);
            adjustmentpresets::edited(presets);
            record();
            showTotal();
        });
    }
    const auto load = [=] {
        const bool own = state->toneSpace == space;
        for (QWidget* w : std::initializer_list<QWidget*>{output, total}) w->setEnabled(own);
        for (int i = 0; i <= count; ++i) parts[i]->setEnabled(own);
        if (!own) return;
        loading = true;
        for (int i = 0; i <= count; ++i) parts[i]->setValue(row()[i] * 100);
        loading = false;
        showTotal();
    };
    QObject::connect(output, &QComboBox::currentIndexChanged, &dlg, load);
    auto* mono = new QCheckBox(QObject::tr("Monochrome"));
    mono->setObjectName(QStringLiteral("monochrome"));
    dlg.addRow(mono);
    // Garder les champs des actions existantes à leur position, puis toutes les sorties du mélange.
    recorded->setParent(&dlg);
    recorded->hide();
    const auto refresh = [=, &dlg](int channel) {
        const QSignalBlocker block(mono), block2(output);
        mono->setChecked(state->monochrome);
        output->clear();
        if (state->monochrome) output->addItem(QObject::tr("Gris"));
        else output->addItems(labels);
        output->setCurrentIndex(std::clamp(channel, 0, output->count() - 1));
        load();
        record();
        dlg.changed();
    };
    QObject::connect(mono, &QCheckBox::toggled, &dlg, [=](bool on) {
        // La sortie « Gris » reprend les coefficients de la première couche.
        state->monochrome = on;
        adjustmentpresets::edited(presets);
        refresh(0);
    });
    const auto apply = [=](const Adjustment& a) {
        *state = a;
        refresh(output->currentIndex());
    };
    const auto current = [state] { return *state; };
    adjustmentpresets::mixer(presets, current, apply);
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=, &dlg](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::ChannelMixer || (dlg.editingLayer() && a->toneSpace != state->toneSpace)) return;
        adjustmentpresets::edited(presets);
        apply(*a);
    });
    refresh(0);
    dlg.setReset([=] {
        *state = Adjustment{.kind = Adjustment::Kind::ChannelMixer, .toneSpace = space};
        refresh(0);
        presets->findChild<QComboBox*>()->setCurrentIndex(0);
    });
    dlg.setAdjustment(current);
    return dlg.run(QObject::tr("Mélangeur de couches"));
}

// Aperçu cliquable d'un dégradé (cuit selon sa méthode) ; un clic ouvre l'éditeur de dégradé
class GradientStrip : public QWidget {
public:
    explicit GradientStrip(std::function<void()> clicked) : clicked_(std::move(clicked))
    {
        setFixedHeight(24);
        setCursor(Qt::PointingHandCursor);
    }
    void setStops(const std::vector<std::pair<float, std::array<float, 3>>>& opaque)
    {
        img::GradientStops stops;
        for (const auto& [t, c] : opaque) stops.push_back({t, {c[0], c[1], c[2], 1}});
        setStops(std::move(stops));
    }
    void setStops(img::GradientStops stops)
    {
        stops_ = std::move(stops);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QRect r = rect().adjusted(0, 0, -1, -1);
        if (!stops_.empty()) p.drawPixmap(r.topLeft(), gradientPresetIcon(stops_, r.size()).pixmap(r.size())); // damier sous la transparence
        p.setPen(QColor(120, 120, 120));
        p.drawRect(r);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && clicked_) clicked_();
    }

private:
    img::GradientStops stops_;
    std::function<void()> clicked_;
};

// Méthodes d'interpolation, dans l'ordre de la liste de Photoshop
constexpr img::GradientMethod kMethods[] = {img::GradientMethod::Perceptual, img::GradientMethod::Linear, img::GradientMethod::Classic,
                                            img::GradientMethod::Smooth};

QComboBox* methodCombo(img::GradientMethod current)
{
    auto* method = new QComboBox;
    method->setObjectName(QStringLiteral("gradientMethod"));
    method->addItems({QObject::tr("Perceptive"), QObject::tr("Linéaire"), QObject::tr("Classique"), QObject::tr("Lisse")});
    for (int k = 0; k < 4; ++k)
        if (kMethods[k] == current) method->setCurrentIndex(k);
    return method;
}

img::GradientMethod methodAt(const QComboBox* c) { return kMethods[std::clamp(c->currentIndex(), 0, 3)]; }

// Les couleurs et les positions d'un dégradé de la bibliothèque
static bool isGradientPreset(const std::vector<std::pair<float, std::array<float, 3>>>& stops, const QColor& from, const QColor& to)
{
    using Source = img::GradientPreset::Source;
    const std::function<bool(const std::vector<img::GradientGroup>&)> held = [&](const std::vector<img::GradientGroup>& groups) {
        return std::ranges::any_of(groups, [&](const img::GradientGroup& g) {
            return held(g.subgroups) || std::ranges::any_of(g.items, [&](const img::GradientPreset& p) {
                       return std::ranges::equal(p.colors, stops, [&](const img::GradientPreset::ColorStop& a, const auto& b) {
                           return a.location == b.first && (a.source == Source::Foreground ? toFloats(from) : a.source == Source::Background ? toFloats(to) : a.rgb) == b.second;
                       });
                   });
        });
    };
    return held(GradientStore::instance().groups());
}

bool runGradientMap(QWidget* parent, Session* session, const QColor& from, const QColor& to)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Courbe de transfert de dégradé"));
    const AdjustDialog::Owner owner(dlg);
    // Le dégradé par défaut va de la couleur de premier plan à celle d'arrière-plan, comme dans Photoshop
    const Adjustment init = dlg.start(Adjustment::Kind::GradientMap);
    auto state = std::make_shared<Adjustment>(init);
    const auto swatches = [=] { img::setGradientMapColors(*state, toFloats(from), toFloats(to)); };
    if ((!dlg.fromState() && !dlg.reopens(init.kind)) || init.gradientStops.empty()) swatches();
    const QString title = QObject::tr("Dégradé utilisé pour le mappage des niveaux de gris");
    auto* used = new QGroupBox(dlg.embedded() ? QObject::tr("Dégradé") : title);
    if (dlg.embedded()) used->setToolTip(title);
    auto* ul = new QVBoxLayout(used);
    const Shared<GradientStrip*> strip(nullptr);
    const Shared<QComboBox*> method(nullptr);
    const auto showStrip = [=] {
        if (strip) strip->setStops(img::bakeGradientColors(state->gradientStops, state->gradientMidpoints, state->gradientSmoothness, state->gradientMethod));
    };
    strip = new GradientStrip([=, &dlg] {
        // L'éditeur de dégradé ; le réglage suit en direct, Annuler rend le dégradé d'avant
        img::GradientPreset g;
        g.name = QObject::tr("Personnalisé").toStdString();
        for (const auto& [t, c] : state->gradientStops) g.colors.push_back({t, img::GradientPreset::Source::Rgb, c});
        g.colorMidpoints = state->gradientMidpoints;
        g.smoothness = state->gradientSmoothness;
        const Adjustment before = *state;
        const auto take = [=, &dlg](const img::GradientPreset& e) {
            // Premier plan et arrière-plan deviennent les couleurs du moment (la Courbe de transfert garde des couleurs)
            state->gradientStops.clear();
            for (const auto& c : e.colors)
                state->gradientStops.emplace_back(c.location, c.source == img::GradientPreset::Source::Foreground   ? toFloats(from)
                                                              : c.source == img::GradientPreset::Source::Background ? toFloats(to)
                                                                                                                    : c.rgb);
            state->gradientMidpoints = e.colorMidpoints;
            state->gradientSmoothness = e.smoothness;
            showStrip();
            dlg.changed();
        };
        dlg.holdSteps();
        const bool kept = editGradient(&dlg, g, from, to, state->gradientMethod, take).has_value();
        if (!kept) *state = before;
        // Un paramètre prédéfini a son propre état d'historique ; Annuler n'en laisse aucun (PhotoCraft #20598)
        dlg.releaseSteps(kept && state->gradientStops != before.gradientStops && isGradientPreset(state->gradientStops, from, to));
        showStrip();
        dlg.changed();
    });
    strip->setObjectName(QStringLiteral("gradientStrip"));
    strip->setMinimumWidth(dlg.embedded() ? 130 : 300);
    strip->setToolTip(QObject::tr("Cliquez pour modifier le dégradé"));
    ul->addWidget(strip);
    dlg.addRow(used);
    auto* options = new QGroupBox(QObject::tr("Options de dégradé"));
    auto* ol = new QVBoxLayout(options);
    auto* dither = new QCheckBox(QObject::tr("Simuler"));
    dither->setObjectName(QStringLiteral("dither"));
    auto* reverse = new QCheckBox(QObject::tr("Inverser"));
    reverse->setObjectName(QStringLiteral("reverse"));
    dither->setChecked(init.dither);
    reverse->setChecked(init.reverse);
    ol->addWidget(dither);
    ol->addWidget(reverse);
    auto* methodRow = new QHBoxLayout;
    methodRow->addWidget(new QLabel(QObject::tr("Méthode :")));
    method = methodCombo(state->gradientMethod);
    methodRow->addWidget(method);
    methodRow->addStretch(1);
    ol->addLayout(methodRow);
    dlg.addRow(options);
    showStrip();
    QObject::connect(dither, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    QObject::connect(reverse, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    QObject::connect(static_cast<QComboBox*>(method), &QComboBox::currentIndexChanged, &dlg, [=, &dlg] {
        state->gradientMethod = methodAt(method);
        showStrip();
        dlg.changed();
    });
    dlg.setRestore([=](const Adjustment& a) {
        *state = a;
        showStrip();
    });
    dlg.setReset([=] {
        *state = Adjustment{.kind = Adjustment::Kind::GradientMap};
        swatches();
        dither->setChecked(false);
        reverse->setChecked(false);
        for (int k = 0; k < method->count(); ++k)
            if (kMethods[k] == state->gradientMethod) method->setCurrentIndex(k);
        showStrip();
    });
    dlg.setAdjustment([=] {
        Adjustment a = *state;
        a.kind = Adjustment::Kind::GradientMap;
        a.dither = dither->isChecked();
        a.reverse = reverse->isChecked();
        return a;
    });
    return dlg.run(QObject::tr("Courbe de transfert de dégradé"));
}

bool runSelectiveColor(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Correction sélective"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::SelectiveColor));
    // La méthode du dernier OK et l'état d'Aperçu valent jusqu'à la fermeture du logiciel (PhotoCraft #26546)
    static std::optional<bool> lastRelative, lastPreview;
    const bool ordinary = dlg.ordinary();
    if (ordinary && lastRelative) state->relative = *lastRelative;
    if (ordinary && lastPreview) dlg.previewBox()->setChecked(*lastPreview);
    const Shared<bool> loading(false);
    auto* presets = new QWidget;
    if (dlg.embedded()) dlg.addRow(presets);
    else dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    auto* colors = new QComboBox;
    colors->setObjectName(QStringLiteral("colors"));
    colors->addItems({QObject::tr("Rouges"), QObject::tr("Jaunes"), QObject::tr("Verts"), QObject::tr("Cyans"), QObject::tr("Bleus"), QObject::tr("Magentas"),
                      QObject::tr("Blancs"), QObject::tr("Neutres"), QObject::tr("Noirs")});
    dlg.addRow(QObject::tr("Couleurs :"), colors);
    const QString inks[4] = {QObject::tr("Cyan :"), QObject::tr("Magenta :"), QObject::tr("Jaune :"), QObject::tr("Noir :")};
    std::array<QDoubleSpinBox*, 4> fields{};
    for (int i = 0; i < 4; ++i) {
        fields[i] = dlg.addSlider(inks[i], -100, 100, 0);
        setHomeValue(fields[i], 0);
        fields[i]->setSuffix(QStringLiteral(" %"));
    }
    QObject::connect(colors, &QComboBox::currentIndexChanged, &dlg, [=](int c) {
        loading = true;
        for (int i = 0; i < 4; ++i) fields[i]->setValue(state->selective[std::max(0, c)][i]);
        loading = false;
    });
    auto* method = new QWidget;
    auto* ml = new QHBoxLayout(method);
    ml->setContentsMargins(0, 0, 0, 0);
    ml->addWidget(new QLabel(QObject::tr("Méthode :")));
    auto* relative = new QRadioButton(QObject::tr("Relative"));
    auto* absolute = new QRadioButton(QObject::tr("Absolue"));
    absolute->setObjectName(QStringLiteral("absolute"));
    (state->relative ? relative : absolute)->setChecked(true);
    colors->currentIndexChanged(colors->currentIndex()); // les champs de départ
    ml->addWidget(relative);
    ml->addWidget(absolute);
    ml->addStretch(1);
    dlg.addRow(method);
    auto* recorded = new QLineEdit(&dlg);
    recorded->setObjectName(QStringLiteral("selectiveRecorded"));
    recorded->hide();
    const auto record = [=] {
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromStdString(img::smartAdjustmentValue(*state)));
    };
    const auto edited = [=, &dlg] {
        adjustmentpresets::edited(presets);
        record();
        dlg.changed();
    };
    for (int i = 0; i < 4; ++i) {
        QObject::connect(fields[i], &QDoubleSpinBox::valueChanged, &dlg, [=](double v) {
            if (loading) return;
            state->selective[std::max(0, colors->currentIndex())][i] = static_cast<float>(v);
            edited();
        });
    }
    QObject::connect(relative, &QRadioButton::toggled, &dlg, [=](bool on) {
        if (loading) return;
        state->relative = on;
        edited();
    });
    const auto apply = [=, &dlg](const Adjustment& a) {
        *state = a;
        loading = true;
        (a.relative ? relative : absolute)->setChecked(true);
        loading = false;
        colors->currentIndexChanged(colors->currentIndex());
        record();
        dlg.changed();
    };
    const auto current = [state] { return *state; };
    adjustmentpresets::selective(presets, current, apply);
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [=](const QString& text) {
        const auto a = img::storedSmartAdjustment({text.toStdString()});
        if (!a || a->kind != Adjustment::Kind::SelectiveColor) return;
        adjustmentpresets::edited(presets);
        apply(*a);
    });
    record();
    dlg.setReset([=] {
        Adjustment a{.kind = Adjustment::Kind::SelectiveColor};
        if (ordinary) a.relative = state->relative; // seules les neuf couleurs reviennent à zéro
        else colors->setCurrentIndex(0);
        apply(a);
        presets->findChild<QComboBox*>()->setCurrentIndex(0);
    });
    dlg.setAdjustment(current);
    const bool ok = dlg.run(QObject::tr("Correction sélective"));
    if (ordinary && dlg.ordinary()) {
        lastPreview = dlg.previewBox()->isChecked();
        if (ok) lastRelative = state->relative;
    }
    return ok;
}

// Fichier de réglages .SHH de Photoshop : 56 octets gros-boutistes (PhotoCraft #26568). L'en-tête, les deux champs qui
// valent 50 et la fin sont écrits tels que relevés ; la lecture ne les contrôle pas. Une clé vide est un de ces 50.
constexpr std::array<const char*, 12> kShhFields{"shadowAmount", "", "shadowTone", "shadowRadius", "highlightAmount", "", "highlightTone",
                                                 "highlightRadius", "blackClip", "whiteClip", "midtone", "color"};
constexpr bool shhFloat(size_t i) { return i == 8 || i == 9; }

QByteArray toShh(const QJsonObject& values)
{
    QByteArray out;
    QDataStream s(&out, QIODevice::WriteOnly);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
    s << quint16(10) << quint8(1);
    for (size_t i = 0; i < kShhFields.size(); ++i) {
        const double v = *kShhFields[i] ? values.value(QLatin1String(kShhFields[i])).toDouble() : 50;
        if (shhFloat(i)) s << static_cast<float>(v);
        else s << static_cast<qint32>(std::lround(v));
    }
    out.append(56 - out.size(), '\0');
    return out;
}

// Vide si ce n'en est pas un ; les bornes se vérifient ensuite
QJsonObject fromShh(const QByteArray& bytes)
{
    if (bytes.size() != 56) return {};
    QDataStream s(bytes);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
    s.skipRawData(3);
    QJsonObject out;
    for (size_t i = 0; i < kShhFields.size(); ++i) {
        float f = 0;
        qint32 n = 0;
        if (shhFloat(i)) s >> f;
        else s >> n;
        if (!std::isfinite(f)) return {};
        if (*kShhFields[i]) out.insert(QLatin1String(kShhFields[i]), shhFloat(i) ? double(f) : double(n));
    }
    return out;
}

namespace {
// Écrêtages de Tons foncés/Tons clairs : au millième, arrondi au plus proche et sans zéros de fin. Une flèche avance de
// 0,001 et Maj + flèche de 0,01, jusqu'au multiple suivant (PhotoCraft #26556).
class ClipSpin final : public QDoubleSpinBox {
public:
    ClipSpin()
    {
        setSingleStep(0.001);
        setProperty("ownShiftArrows", true);
    }
    QString textFromValue(double v) const override
    {
        QString out = QDoubleSpinBox::textFromValue(v);
        const QString point = locale().decimalPoint();
        if (!out.contains(point)) return out;
        while (out.endsWith(locale().zeroDigit())) out.chop(1);
        if (out.endsWith(point)) out.chop(point.size());
        return out;
    }
    double valueFromText(const QString& text) const override { return std::floor(number(text).value_or(value()) * 1000 + 0.5) / 1000; }
    QValidator::State validate(QString& text, int& pos) const override
    {
        const auto v = number(text);
        return v && *v >= minimum() && *v <= maximum() ? QValidator::Acceptable : QDoubleSpinBox::validate(text, pos);
    }
    void stepBy(int steps) override { stepTo(steps, 1); }

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->modifiers().testFlag(Qt::ShiftModifier) && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down)) stepTo(e->key() == Qt::Key_Up ? 1 : -1, 10);
        else QDoubleSpinBox::keyPressEvent(e);
    }

private:
    std::optional<double> number(QString text) const
    {
        if (text.endsWith(suffix())) text.chop(suffix().size());
        bool ok = false;
        const double v = locale().toDouble(text.trimmed(), &ok);
        return ok ? std::optional(v) : std::nullopt;
    }
    void stepTo(int steps, int thousandths)
    {
        interpretText();
        const double at = value() * 1000 / thousandths;
        setValue(((steps > 0 ? std::floor(at + 1e-6) : std::ceil(at - 1e-6)) + steps) * thousandths / 1000);
        selectAll();
    }
};
} // namespace

bool runShadowsHighlights(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Tons foncés/Tons clairs"));
    const img::ShadowsHighlights defaults;
    // Une section par groupe de Photoshop ; sa grille reçoit les curseurs
    struct Section {
        QGroupBox* box;
        QGridLayout* grid;
        int rows = 0;
    };
    const auto section = [&](const QString& title) {
        auto* box = new QGroupBox(title);
        auto* grid = new QGridLayout(box);
        grid->setColumnStretch(0, 1);
        dlg.addRow(box);
        return Section{box, grid};
    };
    std::vector<QWidget*> more; // visibles avec « Afficher plus d'options »
    const auto slider = [&](Section& sec, const QString& label, double min, double max, double value, const QString& suffix, int decimals,
                            bool extra) {
        const double scale = std::pow(10.0, decimals);
        auto* name = new QLabel(label);
        // Couleur et Ton moyen s'écrivent avec leur signe : +20 (PhotoCraft #26567)
        auto* field = decimals == 3 ? static_cast<QDoubleSpinBox*>(new ClipSpin) : new AdjustmentField(min < 0 ? Readout::Signed : Readout::Standard);
        field->setDecimals(decimals);
        field->setRange(min, max);
        field->setValue(value);
        field->setSuffix(suffix);
        field->setAccessibleName(label);
        auto* bar = new ScaledSlider(max == 2500 ? TrackScale::Radius : trackScaleFor(min, max));
        bar->setRange(static_cast<int>(std::lround(min * scale)), static_cast<int>(std::lround(max * scale)));
        bar->setValue(static_cast<int>(std::lround(value * scale)));
        bar->setMinimumWidth(220);
        bar->bringsHome(field);
        setHomeValue(field, value);
        QObject::connect(bar, &QSlider::valueChanged, field, [field, scale](int v) { field->setValue(v / scale); });
        QObject::connect(field, &QDoubleSpinBox::valueChanged, bar, [bar, scale](double v) {
            const QSignalBlocker block(bar);
            bar->setValue(static_cast<int>(std::lround(v * scale)));
        });
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
        sec.grid->addWidget(name, sec.rows, 0);
        sec.grid->addWidget(field, sec.rows, 1);
        sec.grid->addWidget(bar, sec.rows + 1, 0, 1, 2);
        sec.rows += 2;
        if (extra) more.insert(more.end(), {name, field, bar});
        return field;
    };
    const QString pct = QStringLiteral(" %"), px = QStringLiteral(" px");
    Section shadows = section(QObject::tr("Tons foncés"));
    QDoubleSpinBox* sAmount = slider(shadows, QObject::tr("Quantité :"), 0, 100, defaults.shadowAmount, pct, 0, false);
    QDoubleSpinBox* sTone = slider(shadows, QObject::tr("Ton :"), 0, 100, defaults.shadowTone, pct, 0, true);
    QDoubleSpinBox* sRadius = slider(shadows, QObject::tr("Rayon :"), 0, 2500, defaults.shadowRadius, px, 0, true);
    Section highlights = section(QObject::tr("Tons clairs"));
    QDoubleSpinBox* hAmount = slider(highlights, QObject::tr("Quantité :"), 0, 100, defaults.highlightAmount, pct, 0, false);
    QDoubleSpinBox* hTone = slider(highlights, QObject::tr("Ton :"), 0, 100, defaults.highlightTone, pct, 0, true);
    QDoubleSpinBox* hRadius = slider(highlights, QObject::tr("Rayon :"), 0, 2500, defaults.highlightRadius, px, 0, true);
    Section settings = section(QObject::tr("Réglages"));
    more.push_back(settings.box);
    QDoubleSpinBox* color = slider(settings, QObject::tr("Couleur :"), -100, 100, defaults.color, QString(), 0, true);
    QDoubleSpinBox* midtone = slider(settings, QObject::tr("Ton moyen :"), -100, 100, defaults.midtone, QString(), 0, true);
    QDoubleSpinBox* blackClip = slider(settings, QObject::tr("Écrêtage des noirs :"), 0, 50, defaults.blackClip, pct, 3, true);
    QDoubleSpinBox* whiteClip = slider(settings, QObject::tr("Écrêtage des blancs :"), 0, 50, defaults.whiteClip, pct, 3, true);
    // Noms et plages de la commande image.adjustments.shadowsHighlights de PhotoCraft.
    const std::array<std::pair<QString, QDoubleSpinBox*>, 10> fields{{
        {QStringLiteral("shadowAmount"), sAmount}, {QStringLiteral("shadowTone"), sTone}, {QStringLiteral("shadowRadius"), sRadius},
        {QStringLiteral("highlightAmount"), hAmount}, {QStringLiteral("highlightTone"), hTone}, {QStringLiteral("highlightRadius"), hRadius},
        {QStringLiteral("color"), color}, {QStringLiteral("midtone"), midtone},
        {QStringLiteral("blackClip"), blackClip}, {QStringLiteral("whiteClip"), whiteClip},
    }};
    for (const auto& [key, field] : fields) field->setObjectName(key);
    const auto values = [fields] {
        QJsonObject data;
        for (const auto& [key, field] : fields) data.insert(key, field->value());
        return data;
    };
    const auto factory = values();
    const auto restore = [fields, factory](const QJsonObject& data) {
        if (data.isEmpty()) return false;
        // Vérifier tout le fichier avant de modifier le premier curseur.
        for (auto it = data.begin(); it != data.end(); ++it) {
            if (!factory.contains(it.key()) || !it.value().isDouble()) return false;
        }
        for (const auto& [key, field] : fields) {
            if (!data.contains(key)) continue;
            const double n = data.value(key).toDouble();
            if (!std::isfinite(n) || n < field->minimum() || n > field->maximum()) return false;
        }
        for (const auto& [key, field] : fields)
            field->setValue(data.value(key).toDouble(factory.value(key).toDouble()));
        return true;
    };
    const auto defaultsKey = QStringLiteral("adjustments/shadowsHighlights");
    restore(QJsonDocument::fromJson(QSettings().value(defaultsKey).toByteArray()).object());
    static QJsonObject last; // les réglages du dernier OK, pour Alt (PhotoCraft #8900)
    if (dlg.atLastSettings()) restore(last);
    dlg.setReset([=] { restore(factory); });
    auto* saveDefaults = new QPushButton(QObject::tr("Enregistrer par défaut"));
    saveDefaults->setObjectName(QStringLiteral("shadowsMakeDefault"));
    QObject::connect(saveDefaults, &QPushButton::clicked, &dlg, [=] {
        const auto data = values();
        if (data == factory) QSettings().remove(defaultsKey);
        else QSettings().setValue(defaultsKey, QJsonDocument(data).toJson(QJsonDocument::Compact));
    });
    more.push_back(saveDefaults);
    dlg.addRow(saveDefaults);
    auto* showMore = new QCheckBox(QObject::tr("Afficher plus d'options"));
    showMore->setObjectName(QStringLiteral("more"));
    showMore->setProperty("viewOnly", true);
    dlg.addRow(showMore);
    const auto apply = [&dlg, more](bool on) {
        for (QWidget* w : more) w->setVisible(on);
        dlg.adjustSize();
    };
    // La forme de la boîte est gardée d'une ouverture à l'autre, même après Annuler
    const auto moreKey = QStringLiteral("adjustments/shadowsHighlightsMore");
    showMore->setChecked(QSettings().value(moreKey, false).toBool());
    apply(showMore->isChecked());
    QObject::connect(showMore, &QCheckBox::toggled, &dlg, [=](bool on) {
        QSettings().setValue(moreKey, on);
        apply(on);
    });
    auto* load = new QPushButton(QObject::tr("Charger…"));
    load->setObjectName(QStringLiteral("shadowsLoad"));
    auto* save = new QPushButton(QObject::tr("Enregistrer…"));
    save->setObjectName(QStringLiteral("shadowsSave"));
    for (auto* b : {load, save}) dlg.buttons()->insertWidget(dlg.buttons()->count() - 2, b);
    const auto filter = QObject::tr("Réglages Tons foncés/Tons clairs (*.shh *.SHH *.json)");
    QObject::connect(load, &QPushButton::clicked, &dlg, [=, &dlg] {
        const QString path = QFileDialog::getOpenFileName(&dlg, load->text(), {}, filter);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), file.errorString());
            return;
        }
        constexpr int limit = 64 * 1024;
        if (presetTooLarge(&dlg, dlg.windowTitle(), file, limit)) return;
        const auto bytes = file.read(limit + 1);
        if (bytes.size() > limit || !restore(bytes.startsWith('{') ? QJsonDocument::fromJson(bytes).object() : fromShh(bytes)))
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Ce fichier de réglages Tons foncés/Tons clairs est invalide."));
    });
    QObject::connect(save, &QPushButton::clicked, &dlg, [=, &dlg] {
        const QString path = QFileDialog::getSaveFileName(&dlg, save->text(), QStringLiteral("Tons.SHH"), filter);
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const bool json = path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive);
        const QByteArray bytes = json ? QJsonDocument(values()).toJson() : toShh(values());
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(&dlg, dlg.windowTitle(), file.errorString());
    });
    const auto read = [=] {
        img::ShadowsHighlights p;
        p.shadowAmount = static_cast<float>(sAmount->value());
        p.shadowTone = static_cast<float>(sTone->value());
        p.shadowRadius = static_cast<float>(sRadius->value());
        p.highlightAmount = static_cast<float>(hAmount->value());
        p.highlightTone = static_cast<float>(hTone->value());
        p.highlightRadius = static_cast<float>(hRadius->value());
        p.color = static_cast<float>(color->value());
        p.midtone = static_cast<float>(midtone->value());
        p.blackClip = static_cast<float>(blackClip->value());
        p.whiteClip = static_cast<float>(whiteClip->value());
        return p;
    };
    const auto make = [](const img::ShadowsHighlights& p) -> Session::Filter {
        return [p](img::Plane& plane, const img::Rect& doc, const img::Mask& sel) { return img::shadowsHighlights(plane, doc, p, sel); };
    };
    dlg.setFilter([=] { return make(read()); });
    dlg.setLiveFilter([=] { // l'écrêtage lit toute l'image
        return LiveFilter{make(read()), [=, p = read()](double scale) mutable {
                              img::ShadowsHighlights small = p;
                              small.shadowRadius *= static_cast<float>(scale);
                              small.highlightRadius *= static_cast<float>(scale);
                              return make(small);
                          }, 0, -1};
    });
    dlg.keepSteps();
    if (!dlg.run(QObject::tr("Tons foncés/Tons clairs"))) return false;
    if (dlg.ordinary()) last = values();
    return true;
}

// Le document réduit au plus à max pixels de côté : un pixel de l'aperçu montre celui du milieu de son carré
struct ReducedDocument {
    int w, h, step;
    ReducedDocument(const img::Document& d, int max) : w(d.width()), h(d.height()), step((std::max(d.width(), d.height()) + max - 1) / max) {}
    QSize size() const { return {(w + step - 1) / step, (h + step - 1) / step}; }
    QPoint at(int x, int y) const { return {std::min(x * step + step / 2, w - 1), std::min(y * step + step / 2, h - 1)}; }
};

// Liste des tables 3D chargées (QSettings « adjust/luts »), plus récente en tête
QStringList knownLuts()
{
    return remembered(QStringLiteral("luts"), QStringList()).toStringList();
}

// Nom français d'un look intégré de PhotoCraft (identifiant de img::kBuiltinLooks)
QString builtinLookName(const char* id)
{
    static const std::pair<const char*, const char*> names[] = {
        {"warm", QT_TRANSLATE_NOOP("AdjustDialog", "Filtre chaud")},
        {"cool", QT_TRANSLATE_NOOP("AdjustDialog", "Filtre froid")},
        {"tealOrange", QT_TRANSLATE_NOOP("AdjustDialog", "Bleu canard et orange")},
        {"bleachBypass", QT_TRANSLATE_NOOP("AdjustDialog", "Sans blanchiment")},
        {"fadedFilm", QT_TRANSLATE_NOOP("AdjustDialog", "Film délavé")},
        {"dayForNight", QT_TRANSLATE_NOOP("AdjustDialog", "Nuit américaine")},
        {"monoContrast", QT_TRANSLATE_NOOP("AdjustDialog", "Noir et blanc contrasté")},
        {"crossProcess", QT_TRANSLATE_NOOP("AdjustDialog", "Traitement croisé")},
    };
    for (const auto& [known, name] : names)
        if (std::strcmp(known, id) == 0) return QCoreApplication::translate("AdjustDialog", name);
    return QString::fromUtf8(id);
}

namespace {
// Une liste fermée que parcourt la molette ou les flèches : sa ligne « Charger… » n'ouvre alors rien (PhotoCraft #3304)
class CycleWatch final : public QObject {
public:
    explicit CycleWatch(QComboBox* box) : QObject(box) { box->installEventFilter(this); }
    bool cycling = false;

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::Wheel) cycling = true;
        else if (e->type() == QEvent::MouseButtonPress) cycling = false;
        else if (e->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(e);
            const int k = key->key();
            cycling = !(key->modifiers() & Qt::AltModifier) &&
                      (k == Qt::Key_Up || k == Qt::Key_Down || k == Qt::Key_PageUp || k == Qt::Key_PageDown || k == Qt::Key_Home || k == Qt::Key_End);
        }
        return false;
    }
};
} // namespace

bool runColorLookup(QWidget* parent, Session* session)
{
    AdjustDialog& dlg = AdjustDialog::create(parent, session, QObject::tr("Correspondance de couleurs"));
    const AdjustDialog::Owner owner(dlg);
    auto state = std::make_shared<Adjustment>(dlg.start(Adjustment::Kind::ColorLookup));
    if (!dlg.fromState()) state->dither = remembered(QStringLiteral("lookupDither"), true).toBool();
    // La liste de PhotoCraft : Charger 3D LUT…, Aucun, les looks intégrés, les fichiers du dossier des tables 3D
    // (Préférences › Gestion des fichiers), puis ceux déjà chargés, et la table du calque si elle n'y est pas
    auto* files = new QComboBox;
    files->setObjectName(QStringLiteral("luts"));
    files->setMinimumWidth(dlg.embedded() ? 90 : 240);
    if (dlg.embedded()) {
        files->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        files->view()->setMinimumWidth(240);
    }
    const QString folder = Preferences::load().lutFolder;
    // Le choix de chaque ligne reste disponible pendant la session, y compris si le fichier disparaît.
    auto* group = new QGroupBox;
    auto* g = new QGridLayout(group);
    if (dlg.embedded()) {
        g->setColumnStretch(1, 1);
        g->setContentsMargins(4, 4, 4, 4);
    }
    auto* type = new QButtonGroup(group);
    type->setObjectName(QStringLiteral("lookupType"));
    const std::array<QString, 3> labels{QObject::tr("Fichier 3DLUT"), QObject::tr("Abstrait"), QObject::tr("Lien de périphérique")};
    const std::array<QString, 3> keys{QStringLiteral("luts"), QStringLiteral("lookupAbstract"), QStringLiteral("lookupDeviceLink")};
    const std::array<QComboBox*, 3> boxes{files, new QComboBox, new QComboBox};
    const std::array<img::LutFormat, 3> formats{img::LutFormat::Cube, img::LutFormat::Abstract, img::LutFormat::DeviceLink};
    const auto indexOf = [](img::LutFormat f) { return f == img::LutFormat::DeviceLink ? 2 : f == img::LutFormat::Abstract ? 1 : 0; };
    auto held = std::make_shared<std::array<Adjustment, 3>>();
    for (int i = 0; i < 3; ++i) {
        auto* radio = new QRadioButton(labels[i]);
        type->addButton(radio, i);
        g->addWidget(radio, i, 0);
        g->addWidget(boxes[i], i, 1);
        if (i == 0) continue;
        boxes[i]->setObjectName(keys[i]);
        if (dlg.embedded()) {
            boxes[i]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            boxes[i]->view()->setMinimumWidth(240);
        }
    }
    auto* dataOrder = new QComboBox;
    auto* tableOrder = new QComboBox;
    dataOrder->setObjectName(QStringLiteral("lutDataOrder"));
    tableOrder->setObjectName(QStringLiteral("lutTableOrder"));
    for (auto* order : {dataOrder, tableOrder}) {
        order->addItems({QObject::tr("RVB"), QObject::tr("BVR")});
        QObject::connect(order, &QComboBox::currentIndexChanged, &dlg, [=, &dlg] {
            if (img::setColorLookupOrder(*state, dataOrder->currentIndex() == 1, tableOrder->currentIndex() == 0)) {
                (*held)[0] = *state;
                dlg.changed();
            }
        });
    }
    const auto refresh = [=] {
        const int active = indexOf(state->lutFormat);
        type->button(active)->setChecked(true);
        (*held)[active] = *state;
        for (int i : {1, 2}) {
            auto* box = boxes[i];
            const QSignalBlocker blocked(box);
            box->clear();
            box->addItem(QObject::tr("Charger un profil ICC…"));
            const auto& choice = (*held)[i];
            if (choice.lut) box->addItem(QString::fromStdString(choice.lutName));
            for (const auto& path : remembered(keys[i], QStringList()).toStringList()) {
                const auto name = QFileInfo(path).fileName();
                if (choice.lut && name == QString::fromStdString(choice.lutName)) continue;
                box->addItem(name, path);
                box->setItemData(box->count() - 1, path, Qt::ToolTipRole);
            }
            box->setCurrentIndex(choice.lut ? 1 : 0);
        }
        // Une table 3D est RVB : sa ligne est grisée en CMJN et en Lab, le Lien de périphérique aussi en Lab (PhotoCraft #25617)
        const auto mode = session->doc().color.format.mode;
        const std::array<bool, 3> offered{mode != img::ColorMode::Cmyk && mode != img::ColorMode::Lab, true, mode != img::ColorMode::Lab};
        for (int i = 0; i < 3; ++i) {
            type->button(i)->setEnabled(offered[i]);
            boxes[i]->setEnabled(offered[i]);
        }
        const auto& table = (*held)[0];
        const QSignalBlocker block(files), blockData(dataOrder), blockTable(tableOrder);
        const bool available = offered[0] && img::canOrderColorLookup(*state);
        dataOrder->setEnabled(available);
        tableOrder->setEnabled(available);
        dataOrder->setCurrentIndex(state->lutDataBgr ? 1 : 0);
        tableOrder->setCurrentIndex(state->lutTableRgb ? 0 : 1);
        files->clear();
        files->addItem(QObject::tr("Charger 3D LUT…"));
        files->insertSeparator(1);
        files->addItem(QObject::tr("Aucun"), QStringList{QStringLiteral("none"), QString()});
        for (const img::BuiltinLook& look : img::kBuiltinLooks)
            files->addItem(builtinLookName(look.id), QStringList{QStringLiteral("look"), QString::fromUtf8(look.id)});
        QStringList listed;
        if (!folder.isEmpty())
            for (const auto& [name, path] : img::listLutFolder(folder.toStdString())) {
                files->addItem(QString::fromStdString(name), QStringList{QStringLiteral("file"), QString::fromStdString(path)});
                listed << QFileInfo(QString::fromStdString(path)).absoluteFilePath();
            }
        for (const QString& path : knownLuts())
            if (!listed.contains(QFileInfo(path).absoluteFilePath())) files->addItem(QFileInfo(path).fileName(), QStringList{QStringLiteral("file"), path});
        // Ce que tient le réglage : un look intégré, un fichier de la liste (d'après son nom), sinon sa propre ligne
        int at = files->findData(QStringList{QStringLiteral("none"), QString()});
        if (table.lut) {
            const QString name = QString::fromStdString(table.lutName);
            const img::BuiltinLook* look = table.lutSource ? nullptr : img::builtinLookByLabel(table.lutName);
            at = look ? files->findData(QStringList{QStringLiteral("look"), QString::fromUtf8(look->id)}) : -1;
            for (int i = 0; at < 0 && i < files->count(); ++i) {
                const QStringList data = files->itemData(i).toStringList();
                if (data.value(0) == QStringLiteral("file") && QFileInfo(data.value(1)).fileName() == name) at = i;
            }
            if (at < 0) {
                files->addItem(QObject::tr("%1 (%2³)").arg(name, QString::number(table.lutSize)), QStringList{QStringLiteral("held"), name});
                at = files->count() - 1;
            }
        }
        files->setCurrentIndex(at);
    };
    refresh();
    g->addWidget(new QLabel(QObject::tr("Ordre des données")), 3, 0);
    g->addWidget(dataOrder, 3, 1);
    g->addWidget(new QLabel(QObject::tr("Ordre de la table")), 4, 0);
    g->addWidget(tableOrder, 4, 1);
    dlg.addRow(group);
    auto* dither = new QCheckBox(QObject::tr("Simuler"));
    dither->setChecked(state->dither);
    dlg.addRow(dither);
    QObject::connect(dither, &QCheckBox::toggled, &dlg, [=, &dlg](bool on) {
        state->dither = on;
        dlg.changed();
    });
    // Les profils de la boîte sont filtrés par classe. Seule la ligne « Abstrait »
    // utilise l'espace RVB du document pour revenir du Lab ou XYZ.
    const auto load = [=, &dlg](const QString& path, int row, bool keep) {
        QFile f(path);
        std::string why;
        bool ok = false;
        if (!f.open(QIODevice::ReadOnly)) {
            why = QObject::tr("fichier illisible").toStdString();
        } else if (row && f.size() > img::kLookupProfileLimit) {
            why = QObject::tr("Le profil ICC dépasse 64 Mio.").toStdString();
        } else {
            const QByteArray bytes = row ? f.read(std::min<qint64>(f.size(), img::kLookupProfileLimit)) : f.readAll();
            const auto fmt = row ? std::optional(formats[row]) : std::nullopt;
            ok = img::loadColorLookup(*state, path.toStdString(), bytes.toStdString(), &why, fmt, session->doc().color.profile.get());
        }
        if (!ok) {
            QMessageBox::warning(&dlg, QObject::tr("Correspondance de couleurs"),
                                 QObject::tr("Impossible de charger « %1 » : %2.").arg(QFileInfo(path).fileName(), QString::fromStdString(why)));
            refresh();
            return;
        }
        if (keep) {
            const auto key = keys[indexOf(state->lutFormat)];
            auto list = remembered(key, QStringList()).toStringList();
            list.removeAll(path);
            list.prepend(path);
            while (list.size() > 20) list.removeLast();
            remember(key, list);
        }
        refresh();
        dlg.changed();
    };
    const std::array<const CycleWatch*, 3> watch{new CycleWatch(boxes[0]), new CycleWatch(boxes[1]), new CycleWatch(boxes[2])};
    const auto activate = [=, &dlg](int row, int item) {
        if (row && item == 0) {
            if (watch[size_t(row)]->cycling) return refresh();
            const auto path = QFileDialog::getOpenFileName(&dlg, labels[row], {}, QObject::tr("Profils ICC (*.icc *.icm *.ICC *.ICM)"));
            if (path.isEmpty()) refresh();
            else load(path, row, true);
            return;
        }
        const auto path = row ? boxes[row]->itemData(item).toString() : QString();
        if (!path.isEmpty()) {
            load(path, row, false);
            return;
        }
        const bool simulate = state->dither;
        *state = (*held)[row];
        state->kind = Adjustment::Kind::ColorLookup;
        state->dither = simulate;
        refresh();
        dlg.changed();
    };
    QObject::connect(type, &QButtonGroup::idClicked, &dlg, [=](int row) {
        if (row != indexOf(state->lutFormat)) activate(row, (*held)[row].lut ? 1 : 0);
    });
    for (int i : {1, 2})
        QObject::connect(boxes[i], &QComboBox::activated, &dlg, [=](int item) { activate(i, item); });
    QObject::connect(files, &QComboBox::activated, &dlg, [=, &dlg](int i) {
        const QStringList data = files->itemData(i).toStringList();
        if (i == 0) {
            if (watch[0]->cycling) return refresh();
            const QString path = QFileDialog::getOpenFileName(&dlg, QObject::tr("Charger 3D LUT"), folder,
                                                              QObject::tr("Tables 3D (*.cube *.3dl *.look *.CUBE *.3DL *.LOOK)"));
            if (path.isEmpty()) refresh();
            else load(path, 0, true);
        } else if (data.value(0) == QStringLiteral("file")) {
            load(data.value(1), 0, false);
        } else if (data.value(0) == QStringLiteral("none") || data.value(0) == QStringLiteral("look")) {
            img::setColorLookupLook(*state, data.value(1).toStdString());
            refresh();
            dlg.changed();
        } else if (data.value(0) == QStringLiteral("held")) {
            activate(0, i);
        }
    });
    dlg.setRestore([=](const Adjustment& a) {
        *state = a;
        const QSignalBlocker block(dither);
        dither->setChecked(a.dither);
        refresh();
    });
    dlg.setReset([=] {
        *held = {};
        *state = Adjustment{.kind = Adjustment::Kind::ColorLookup};
        state->tetrahedral = false;
        dither->setChecked(false);
        refresh();
    });
    dlg.setAdjustment([state] { return *state; });
    const bool direct = !dlg.fromState();
    const bool ok = dlg.run(QObject::tr("Correspondance de couleurs"));
    if (ok && direct) remember(QStringLiteral("lookupDither"), state->dither); // la table, elle, n'est pas reprise
    return ok;
}

namespace {

// Aperçu de Remplacement de couleur, le document entier : la sélection (gris) ou l'image ; un clic y prélève comme sur l'image
class PickPreview : public QWidget {
public:
    // picked : le pixel du document sous le clic
    PickPreview(QImage image, ReducedDocument reduced, std::function<void(QPoint, Qt::KeyboardModifiers)> picked)
        : image_(std::move(image)), reduced_(reduced), picked_(std::move(picked))
    {
        setFixedSize(200, 200);
    }
    void setShown(const QImage& shown)
    {
        shown_ = shown;
        update();
    }
    QRect imageRect() const
    {
        const QSize sz = reduced_.size().scaled(size(), Qt::KeepAspectRatio).expandedTo({1, 1});
        return QRect(QPoint((width() - sz.width()) / 2, (height() - sz.height()) / 2), sz);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(36, 36, 36));
        const QRect r = imageRect();
        const QImage& now = shown_.isNull() ? image_ : shown_;
        if (shown_.isNull()) p.fillRect(r, Qt::white);
        p.setRenderHint(QPainter::SmoothPixmapTransform, now.width() > r.width() || now.height() > r.height());
        p.drawImage(r, now);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const QRect r = imageRect();
        if (e->button() != Qt::LeftButton || !r.contains(e->position().toPoint())) return;
        const double fx = (e->position().x() - r.x()) / r.width(), fy = (e->position().y() - r.y()) / r.height();
        const QSize n = reduced_.size();
        picked_(reduced_.at(std::clamp(static_cast<int>(fx * n.width()), 0, n.width() - 1), std::clamp(static_cast<int>(fy * n.height()), 0, n.height() - 1)), e->modifiers());
    }

private:
    QImage image_, shown_;
    ReducedDocument reduced_;
    std::function<void(QPoint, Qt::KeyboardModifiers)> picked_;
};

std::array<float, 3> toLab(const QColor& c)
{
    const float rgb[3] = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
    return img::srgbToLab(rgb);
}

} // namespace

bool runReplaceColor(QWidget* parent, Session* session, const QColor& initial, const std::function<void(QColor)>& sampled)
{
    // Disposition de Photoshop : Sélection (pipettes, Couleurs localisées, Couleur, Tolérance, aperçu),
    // puis Remplacement (Teinte, Saturation, Luminosité, Résultat). Une seule couleur : la règle de proximité par
    // couche, ou une règle de couleur en Lab avec les couleurs localisées ; plusieurs échantillons ou une soustraction :
    // le comparateur de Plage de couleurs (règles de PhotoCraft)
    AdjustDialog dlg(parent, session, QObject::tr("Remplacement de couleur"));
    // L'aperçu montre le document entier (PhotoCraft #6281). Pour Sélection : les pixels visés d'avant le réglage, et ce que
    // la sélection du document en garde
    const ReducedDocument reduced(session->doc(), 400);
    const QSize thumb = reduced.size();
    std::vector<img::Rgba8> aimed(static_cast<size_t>(thumb.width()) * static_cast<size_t>(thumb.height()));
    std::vector<uint8_t> kept(aimed.size(), 255);
    if (const std::optional<img::Plane> target = adjustmentInput(session))
        for (int y = 0; y < thumb.height(); ++y)
            for (int x = 0; x < thumb.width(); ++x) {
                const QPoint at = reduced.at(x, y);
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(thumb.width()) + static_cast<size_t>(x);
                aimed[i] = target->pixelAt(at.x(), at.y());
                if (session->doc().hasSelection()) kept[i] = session->doc().selection().at(at.x(), at.y());
            }
    struct Samples {
        img::ColorRangeOptions range;   // boîte Lab et positions des échantillons
        int picked = 0;                 // prélèvements qui forment la plage
        bool several = false;           // ajout ou soustraction : le comparateur de Plage de couleurs
        bool updating = false;          // un prélèvement règle la case Couleur
    };
    Samples samples;
    samples.range.range = img::LabRange::point(toLab(initial));

    auto* selection = new QGroupBox(QObject::tr("Sélection"));
    auto* sl = new QGridLayout(selection);
    // Pipette, Ajouter à l'échantillon, Soustraire de l'échantillon
    auto* toolsRow = new QWidget;
    auto* tl = new QHBoxLayout(toolsRow);
    tl->setContentsMargins(0, 0, 0, 0);
    tl->setSpacing(2);
    auto* group = new QButtonGroup(&dlg);
    const char* iconNames[3] = {"pipette", "plus", "minus"};
    const QString tips[3] = {QObject::tr("Pipette"), QObject::tr("Ajouter à l'échantillon"), QObject::tr("Soustraire de l'échantillon")};
    QToolButton* tools[3];
    for (int k = 0; k < 3; ++k) {
        tools[k] = new QToolButton;
        tools[k]->setObjectName(QStringLiteral("replacePick%1").arg(k));
        tools[k]->setIcon(icons::get(QLatin1String(iconNames[k])));
        tools[k]->setToolTip(tips[k]);
        tools[k]->setCheckable(true);
        tools[k]->setAutoRaise(true);
        group->addButton(tools[k], k);
        tl->addWidget(tools[k]);
    }
    tools[0]->setChecked(true);
    imagepick::SampleTools keys(group);
    tl->addSpacing(12);
    auto* localized = new QCheckBox(QObject::tr("Couleurs localisées"));
    localized->setObjectName(QStringLiteral("replaceLocalized"));
    tl->addWidget(localized);
    tl->addStretch(1);
    sl->addWidget(toolsRow, 0, 0, 1, 3);
    ColorSwatch* swatch = nullptr;
    PickPreview* preview = nullptr;
    QRadioButton* showSelection = nullptr;
    QDoubleSpinBox* fuzz = nullptr;
    QDoubleSpinBox* hue = nullptr;
    QDoubleSpinBox* sat = nullptr;
    QDoubleSpinBox* light = nullptr;
    ColorSwatch* result = nullptr;
    // Les options du comparateur, la tolérance et la plage comprises
    const auto options = [&]() -> img::ColorRangeOptions {
        img::ColorRangeOptions o = samples.range;
        o.fuzziness = static_cast<float>(fuzz->value());
        if (localized->isChecked() && !samples.several) o.cluster = toFloats(swatch->color());
        return o;
    };
    const auto byRange = [&] { return samples.several || localized->isChecked(); };
    // Aperçu de la sélection : la couverture de chaque pixel, en gris
    const auto refreshPreview = [&] {
        if (!preview || !showSelection || !fuzz) return;
        if (showSelection->isChecked() == keys.mods.testFlag(Qt::ControlModifier)) {
            preview->setShown({});
            return;
        }
        QImage mask(thumb, QImage::Format_Grayscale8);
        const QColor c = swatch->color();
        const float f = static_cast<float>(fuzz->value()) + 1;
        const bool matcher = byRange();
        const img::ColorRangeOptions o = options();
        for (int y = 0; y < thumb.height(); ++y) {
            uchar* out = mask.scanLine(y);
            for (int x = 0; x < thumb.width(); ++x) {
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(thumb.width()) + static_cast<size_t>(x);
                const img::Rgba8 px = aimed[i];
                if (!px.a) { // rien à remplacer
                    out[x] = 0;
                    continue;
                }
                const QColor q(px.r, px.g, px.b);
                float k;
                if (matcher) {
                    const QPoint at = reduced.at(x, y);
                    k = img::sampledCoverage({static_cast<float>(q.redF()), static_cast<float>(q.greenF()), static_cast<float>(q.blueF())},
                                             static_cast<float>(at.x()), static_cast<float>(at.y()), o);
                } else {
                    const float d = std::max({std::abs(q.red() - c.red()), std::abs(q.green() - c.green()), std::abs(q.blue() - c.blue())}) * 1.0f;
                    k = std::clamp(1 - d / f, 0.0f, 1.0f);
                }
                out[x] = static_cast<uchar>(std::lround(k * static_cast<float>(kept[i])));
            }
        }
        preview->setShown(mask);
    };
    const auto showResult = [&] {
        if (!result) return;
        Adjustment a{.kind = Adjustment::Kind::ReplaceColor};
        const QColor c = swatch->color();
        a.replaceColor = toFloats(c);
        a.hue = static_cast<float>(hue->value());
        a.saturation = static_cast<float>(sat->value());
        a.lightness = static_cast<float>(light->value());
        const img::Rgba8 o = img::adjustColor(a, {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255});
        result->setColorQuietly(QColor(o.r, o.g, o.b));
    };
    std::function<void()> recording; // la couleur ou les échantillons viennent de changer
    // La couleur choisie dans le sélecteur : une seule couleur, sans position
    swatch = new ColorSwatch(initial, [&] {
        if (!samples.updating) {
            Samples fresh;
            fresh.range.range = img::LabRange::point(toLab(swatch->color()));
            samples = fresh;
        }
        if (recording) recording();
        refreshPreview();
        showResult();
        dlg.changed();
    });
    swatch->setObjectName(QStringLiteral("color"));
    sl->addWidget(new QLabel(QObject::tr("Couleur :")), 0, 3); // à droite des pipettes (PhotoCraft #26058)
    sl->addWidget(swatch, 0, 4, Qt::AlignRight);
    dlg.addRow(selection);
    // Tolérance et Couleurs localisées reviennent telles que validées ; Réinitialiser rend la tolérance d'ouverture et éteint
    // les couleurs localisées (PhotoCraft #26053)
    const int openingFuzz = std::clamp(remembered(QStringLiteral("replaceFuzziness"), 40).toInt(), 0, 200);
    localized->setChecked(remembered(QStringLiteral("replaceLocalized"), false).toBool());
    fuzz = dlg.addSlider(QObject::tr("Tolérance :"), 0, 200, openingFuzz);
    setHomeValue(fuzz, 40);
    // Un prélèvement : outil choisi, Maj ajoute, Alt soustrait ; at : pixel du document (absent : pas de position)
    const auto pick = [&](QColor c, std::optional<QPointF> at, Qt::KeyboardModifiers mods) {
        const int tool = keys.toolFor(mods);
        Samples next = samples;
        const auto lab = toLab(c);
        QColor shown = c;
        if (tool == 0) {
            next = Samples{};
            next.range.range = img::LabRange::point(lab);
            next.picked = 1;
            if (sampled) sampled(c); // la pipette simple change aussi le premier plan (PhotoCraft #26050)
            if (at) next.range.at = {{static_cast<float>(at->x()), static_cast<float>(at->y())}};
        } else if (tool == 1) {
            next.range.range = next.range.range.grow(lab);
            if (at) next.range.at.push_back({static_cast<float>(at->x()), static_cast<float>(at->y())});
            next.several = true;
            // À partir du deuxième, la case montre le milieu de la plage Lab (PhotoCraft #26056)
            if (++next.picked > 1) {
                std::array<float, 3> middle;
                for (size_t k = 0; k < 3; ++k) middle[k] = (next.range.range.lo[k] + next.range.range.hi[k]) / 2;
                const auto rgb = img::labToSrgb(middle.data());
                shown = QColor::fromRgbF(std::clamp(rgb[0], 0.f, 1.f), std::clamp(rgb[1], 0.f, 1.f), std::clamp(rgb[2], 0.f, 1.f));
            }
        } else {
            next.range.range = next.range.range.subtract(lab, static_cast<float>(fuzz->value()));
            next.several = true;
        }
        next.updating = true;
        samples = next;
        if (tool != 2) swatch->setColor(shown);
        else {
            if (recording) recording();
            refreshPreview();
            dlg.changed();
        }
        samples.updating = false;
    };
    // Sur l'aperçu comme sur l'image ; là où tout est transparent, rien à prélever
    const auto sampleAt = [&dlg, pick](QPoint at, Qt::KeyboardModifiers mods) {
        if (const auto c = dlg.sampleImage(at))
            pick(QColor::fromRgbF((*c)[0], (*c)[1], (*c)[2]), QPointF(at), mods);
    };
    preview = new PickPreview(session->thumbnail(400), reduced, sampleAt);
    preview->setObjectName(QStringLiteral("replacePreview"));
    auto* overlay = imagepick::attachPick(&dlg, sampleAt);
    const auto updateCursor = [&] {
        preview->setCursor(keys.cursor());
        if (overlay) imagepick::setPipette(overlay, keys.cursor());
    };
    QObject::connect(group, &QButtonGroup::idClicked, &dlg, updateCursor);
    auto* previewRow = new QWidget;
    auto* pl = new QHBoxLayout(previewRow);
    pl->setContentsMargins(0, 0, 0, 0);
    pl->addStretch(1);
    pl->addWidget(preview);
    pl->addStretch(1);
    dlg.addRow(previewRow);
    auto* radios = new QWidget;
    auto* rl = new QHBoxLayout(radios);
    rl->setContentsMargins(0, 0, 0, 0);
    showSelection = new QRadioButton(QObject::tr("Sélection"));
    showSelection->setChecked(true);
    auto* showImage = new QRadioButton(QObject::tr("Image"));
    rl->addStretch(1);
    rl->addWidget(showSelection);
    rl->addWidget(showImage);
    rl->addStretch(1);
    dlg.addRow(radios);
    QObject::connect(showSelection, &QRadioButton::toggled, &dlg, refreshPreview);
    QObject::connect(fuzz, &QDoubleSpinBox::valueChanged, &dlg, refreshPreview);
    QObject::connect(localized, &QCheckBox::toggled, &dlg, [&] {
        refreshPreview();
        dlg.changed();
    });
    auto* replacement = new QGroupBox(QObject::tr("Remplacement"));
    replacement->setFlat(true);
    dlg.addRow(replacement);
    hue = dlg.addSlider(QObject::tr("Teinte :"), -180, 180, 0);
    sat = dlg.addSlider(QObject::tr("Saturation :"), -100, 100, 0);
    light = dlg.addSlider(QObject::tr("Luminosité :"), -100, 100, 0);
    for (QDoubleSpinBox* f : {hue, sat, light}) setHomeValue(f, 0);
    // Résultat : la couleur choisie après le déplacement ; le sélecteur règle les trois curseurs (Photoshop)
    result = new ColorSwatch(initial, [&] {
        const auto toF = [](const QColor& c) { return std::array<float, 3>{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; };
        const auto shift = img::replaceColorShift(toF(swatch->color()), toF(result->color()));
        const QSignalBlocker b1(hue), b2(sat), b3(light);
        hue->setValue(shift[0]);
        sat->setValue(shift[1]);
        light->setValue(shift[2]);
        showResult();
        dlg.changed();
    });
    result->setObjectName(QStringLiteral("replaceResult"));
    auto* resultRow = new QWidget;
    auto* rr = new QVBoxLayout(resultRow);
    rr->setContentsMargins(8, 0, 0, 0);
    rr->addWidget(result, 0, Qt::AlignHCenter);
    rr->addWidget(new QLabel(QObject::tr("Résultat")), 0, Qt::AlignHCenter);
    dlg.addBeside(resultRow, 6); // à droite des trois curseurs, qui prennent deux lignes chacun (PhotoCraft #26058)
    for (QDoubleSpinBox* f : {hue, sat, light, fuzz}) QObject::connect(f, &QDoubleSpinBox::valueChanged, &dlg, showResult);
    // Les réglages du dernier OK, pour Alt (PhotoCraft #8900)
    struct Last {
        Samples samples;
        QColor color;
        std::array<double, 4> values;
        bool localized;
        QSize size;
    };
    static std::optional<Last> last;
    const std::array<QDoubleSpinBox*, 4> fields{fuzz, hue, sat, light};
    const QSize size(session->doc().width(), session->doc().height());
    if (dlg.atLastSettings() && last) {
        localized->setChecked(last->localized);
        swatch->setColor(last->color); // efface les échantillons, remis ensuite
        samples = last->samples;
        if (last->size != size) samples.range.at.clear(); // leurs places n'ont de sens que dans la même image
        for (size_t k = 0; k < fields.size(); ++k) fields[k]->setValue(last->values[k]);
    }
    // Pour une action et un filtre dynamique : la couleur, ou la boîte Lab de plusieurs échantillons. En dernier : une étape déjà
    // enregistrée, sans lui, garde ses rangs
    auto* recorded = new QLineEdit(&dlg);
    recorded->setObjectName(QStringLiteral("replaceRecorded"));
    recorded->hide();
    const auto record = [&, recorded] {
        QJsonArray v;
        if (samples.several)
            for (const auto& corner : {samples.range.range.lo, samples.range.range.hi})
                for (const float c : corner) v.append(double(c));
        else
            for (const float c : toFloats(swatch->color())) v.append(double(c));
        const QSignalBlocker block(recorded);
        recorded->setText(QString::fromUtf8(QJsonDocument(v).toJson(QJsonDocument::Compact)));
    };
    QObject::connect(recorded, &QLineEdit::textChanged, &dlg, [&](const QString& text) {
        const QJsonArray v = QJsonDocument::fromJson(text.toUtf8()).array();
        if ((v.size() != 3 && v.size() != 6) || !std::ranges::all_of(v, [](const QJsonValue& n) { return n.isDouble(); })) return;
        const auto at = [&](qsizetype i) { return static_cast<float>(v[i].toDouble()); };
        const auto color = [](const std::array<float, 3>& c) {
            return QColor::fromRgbF(std::clamp(c[0], 0.f, 1.f), std::clamp(c[1], 0.f, 1.f), std::clamp(c[2], 0.f, 1.f));
        };
        if (v.size() == 3) return swatch->setColor(color({at(0), at(1), at(2)}));
        Samples given;
        given.range.range = {{at(0), at(1), at(2)}, {at(3), at(4), at(5)}};
        given.picked = 2;
        given.several = given.updating = true;
        samples = given;
        const float middle[3] = {(at(0) + at(3)) / 2, (at(1) + at(4)) / 2, (at(2) + at(5)) / 2};
        swatch->setColor(color(img::labToSrgb(middle)));
        samples.updating = false;
    });
    refreshPreview();
    showResult();
    record();
    recording = record;
    const auto recolored = [&](double scale) -> Session::Filter {
        const float h = static_cast<float>(hue->value()), sa = static_cast<float>(sat->value()), li = static_cast<float>(light->value());
        if (byRange()) {
            img::ColorRangeOptions o = options();
            for (auto& at : o.at)
                for (float& v : at) v *= static_cast<float>(scale);
            return [o, h, sa, li](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::replaceColorRange(p, doc, sel, o, h, sa, li); };
        }
        Adjustment a{.kind = Adjustment::Kind::ReplaceColor};
        a.replaceColor = toFloats(swatch->color());
        a.fuzziness = static_cast<float>(fuzz->value());
        a.hue = h;
        a.saturation = sa;
        a.lightness = li;
        return [a](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::applyAdjustment(p, doc, a, sel); };
    };
    dlg.setFilter([&] { return recolored(1); });
    // Chaque pixel seul ; les groupes localisés suivent la réduction
    dlg.setLiveFilter([&] {
        const Session::Filter filter = recolored(1);
        return LiveFilter{filter, [filter, recolored, several = byRange()](double scale) { return several ? recolored(scale) : filter; }, 0, 0};
    });
    keys.changed = [&] { updateCursor(); refreshPreview(); };
    keys.watch(&dlg);
    updateCursor();
    dlg.setReset([&] {
        localized->setChecked(false);
        fuzz->setValue(openingFuzz);
        for (QDoubleSpinBox* f : {hue, sat, light}) f->setValue(0);
        swatch->setColor(initial);
    });
    const bool ok = dlg.run(QObject::tr("Remplacement de couleur"));
    if (ok) {
        remember(QStringLiteral("replaceFuzziness"), static_cast<int>(fuzz->value()));
        remember(QStringLiteral("replaceLocalized"), localized->isChecked());
    }
    if (ok && dlg.ordinary()) last = Last{samples, swatch->color(), {fuzz->value(), hue->value(), sat->value(), light->value()}, localized->isChecked(), size};
    return ok;
}

namespace {

// Les mesures du transfert : moyennes et écarts Lab D50, puis, mesurées en 8 bits, celles des axes opposés. Un fichier
// d'avant, sans elles, garde le transfert Lab ; une version d'avant les ignore.
QByteArray matchStatistics(const img::LabStats& stats)
{
    const auto triplet = [](const std::array<float, 3>& a) { return QJsonArray{a[0], a[1], a[2]}; };
    QJsonObject data{{QStringLiteral("format"), QStringLiteral("imagine.matchColor")},
                     {QStringLiteral("version"), 1},
                     {QStringLiteral("mean"), triplet(stats.mean)},
                     {QStringLiteral("stddev"), triplet(stats.std)}};
    if (stats.exact8) {
        data.insert(QStringLiteral("opponentMean"), triplet(stats.opponentMean));
        data.insert(QStringLiteral("opponentStddev"), triplet(stats.opponentStd));
        if (stats.rgb8) data.insert(QStringLiteral("rgb"), true); // sans elle, Intensité et Neutraliser gardent leur règle Lab
    }
    return QJsonDocument(data).toJson();
}

std::optional<img::LabStats> readMatchStatistics(const QByteArray& bytes)
{
    const auto data = QJsonDocument::fromJson(bytes).object();
    if (data.value(QStringLiteral("format")) != QStringLiteral("imagine.matchColor") || data.value(QStringLiteral("version")) != 1) return {};
    const auto read = [&data](const QString& meanKey, const QString& deviationKey, std::array<float, 3>& means, std::array<float, 3>& deviations) {
        const auto mean = data.value(meanKey).toArray(), deviation = data.value(deviationKey).toArray();
        if (mean.size() != 3 || deviation.size() != 3) return false;
        for (int c = 0; c < 3; ++c) {
            if (!mean[c].isDouble() || !deviation[c].isDouble()) return false;
            const double m = mean[c].toDouble(), s = deviation[c].toDouble();
            // Laisser de la marge pour les sources flottantes hors de l'intervalle d'affichage.
            if (!std::isfinite(m) || !std::isfinite(s) || s < 0 || std::abs(m) > 1e6 || s > 1e6) return false;
            means[static_cast<size_t>(c)] = static_cast<float>(m);
            deviations[static_cast<size_t>(c)] = static_cast<float>(s);
        }
        return true;
    };
    img::LabStats stats;
    if (!read(QStringLiteral("mean"), QStringLiteral("stddev"), stats.mean, stats.std)) return {};
    if (const QString opponent = QStringLiteral("opponentMean"); data.contains(opponent)) {
        if (!read(opponent, QStringLiteral("opponentStddev"), stats.opponentMean, stats.opponentStd)) return {};
        stats.exact8 = true;
        stats.rgb8 = data.value(QStringLiteral("rgb")).toBool();
    }
    return stats;
}

} // namespace

bool runMatchColor(QWidget* parent, Session* session, const std::vector<std::pair<QString, Session*>>& documents)
{
    AdjustDialog dlg(parent, session, QObject::tr("Correspondance de la couleur"));
    const bool hasSelection = session->doc().hasSelection();
    // Image de destination
    auto* destination = new QGroupBox(QObject::tr("Image de destination"));
    auto* dl = new QVBoxLayout(destination);
    const img::Layer& active = session->doc().layer(session->doc().active());
    dl->addWidget(new QLabel(QObject::tr("Cible : %1 (%2)").arg(session->title(), QString::fromStdString(active.name))));
    auto* ignoreSelection = new QCheckBox(QObject::tr("Ignorer la sélection lors de l'application du réglage"));
    ignoreSelection->setEnabled(hasSelection);
    dl->addWidget(ignoreSelection);
    dlg.addRow(destination);
    // Options d'image
    dlg.addRow(new QLabel(QObject::tr("Options d'image")));
    QDoubleSpinBox* luminance = dlg.addSlider(QObject::tr("Luminance :"), 1, 200, 100);
    QDoubleSpinBox* intensity = dlg.addSlider(QObject::tr("Intensité des couleurs :"), 1, 200, 100);
    QDoubleSpinBox* fade = dlg.addSlider(QObject::tr("Fondu :"), 0, 100, 0);
    for (QDoubleSpinBox* f : {luminance, intensity}) setHomeValue(f, 100);
    setHomeValue(fade, 0);
    for (QDoubleSpinBox* field : {luminance, intensity, fade}) field->setProperty("rangeAlert", QObject::tr("Correspondance de la couleur")); // PhotoCraft #25778
    auto* neutralize = new QCheckBox(QObject::tr("Neutraliser"));
    neutralize->setObjectName(QStringLiteral("neutralize"));
    dlg.addRow(neutralize);
    // Statistiques d'image
    auto* stats = new QGroupBox(QObject::tr("Statistiques d'image"));
    auto* st = new QGridLayout(stats);
    auto* useSourceSelection = new QCheckBox(QObject::tr("Utiliser la sélection de la source pour calculer les couleurs"));
    auto* useTargetSelection = new QCheckBox(QObject::tr("Utiliser la sélection de la cible pour calculer le réglage"));
    st->addWidget(useSourceSelection, 0, 0, 1, 2);
    st->addWidget(useTargetSelection, 1, 0, 1, 2);
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("source"));
    source->addItem(QObject::tr("Aucun"));
    for (const auto& [name, doc] : documents) source->addItem(name, QVariant::fromValue(static_cast<void*>(doc)));
    auto* layer = new QComboBox;
    layer->setObjectName(QStringLiteral("layer"));
    st->addWidget(new QLabel(QObject::tr("Source :")), 2, 0);
    st->addWidget(source, 2, 1);
    st->addWidget(new QLabel(QObject::tr("Calque :")), 3, 0);
    st->addWidget(layer, 3, 1);
    auto* loadStats = new QPushButton(QObject::tr("Charger les statistiques…"));
    auto* saveStats = new QPushButton(QObject::tr("Enregistrer les statistiques…"));
    loadStats->setObjectName(QStringLiteral("matchLoad"));
    saveStats->setObjectName(QStringLiteral("matchSave"));
    useSourceSelection->setObjectName(QStringLiteral("matchSourceSelection"));
    useTargetSelection->setObjectName(QStringLiteral("matchTargetSelection"));
    st->addWidget(loadStats, 4, 0, 1, 2);
    st->addWidget(saveStats, 5, 0, 1, 2);
    dlg.addRow(stats);
    // Les trois cases de sélection du dernier OK (PhotoCraft) ; une case grisée garde son choix
    const QString ignoreKey = QStringLiteral("dialogs/matchIgnoreSelection");
    ignoreSelection->setChecked(QSettings().value(ignoreKey, false).toBool());
    struct SelectionBox {
        QString key;
        QCheckBox* box;
        bool choice, edited = false;
    };
    std::array<SelectionBox, 2> selectionBoxes{{{QStringLiteral("dialogs/matchSourceSelection"), useSourceSelection, false},
                                                {QStringLiteral("dialogs/matchTargetSelection"), useTargetSelection, false}}};
    for (SelectionBox& b : selectionBoxes) b.choice = QSettings().value(b.key, false).toBool();
    const auto sourceSession = [source]() -> Session* {
        const auto data = source->currentData();
        return data.metaType() == QMetaType::fromType<void*>() ? static_cast<Session*>(data.value<void*>()) : nullptr;
    };
    // Ce que montrent les cases de sélection (mesuré par PhotoCraft sur Photoshop) : sans source, grisées et cochées si la
    // cible a une sélection ; aucun document sélectionné, grisées et vides ; cible et source sélectionnées, cochées
    // tant qu'on n'y touche pas ; sinon le choix gardé
    const auto showSelections = [&selectionBoxes, &documents, hasSelection, sourceSession, source] {
        const Session* src = sourceSession();
        const bool loaded = !src && source->currentIndex() > 0; // statistiques lues d'un fichier : pas de sélection de source
        const bool any = std::any_of(documents.begin(), documents.end(), [](const auto& d) { return d.second->doc().hasSelection(); });
        for (SelectionBox& b : selectionBoxes) {
            const bool target = &b == &selectionBoxes[1];
            const QSignalBlocker block(b.box);
            b.box->setEnabled(src ? any : loaded && target && hasSelection);
            if (loaded) b.box->setChecked(target && hasSelection && b.choice);
            else if (!src) b.box->setChecked(hasSelection);
            else b.box->setChecked(any && (b.choice || (!b.edited && hasSelection && src->doc().hasSelection())));
        }
    };
    // Calques de la source : « Fusionné » puis chaque calque de pixels, du haut vers le bas
    const auto fillLayers = [=] {
        layer->clear();
        Session* src = sourceSession();
        layer->setEnabled(src != nullptr);
        showSelections();
        if (!src) return;
        layer->addItem(QObject::tr("Fusionné"), -1);
        for (int i = src->doc().layerCount() - 1; i >= 0; --i)
            if (!src->doc().layer(i).group) layer->addItem(QString::fromStdString(src->doc().layer(i).name), i);
    };
    fillLayers();
    QObject::connect(source, &QComboBox::currentIndexChanged, &dlg, [&, fillLayers] {
        fillLayers();
        dlg.changed();
    });
    QObject::connect(layer, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    for (SelectionBox& b : selectionBoxes)
        QObject::connect(b.box, &QCheckBox::toggled, &dlg, [&b](bool on) {
            b.choice = on;
            b.edited = true;
        });
    for (QCheckBox* c : {ignoreSelection, neutralize, useSourceSelection, useTargetSelection}) QObject::connect(c, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    // L'aperçu peut déjà avoir modifié le calque cible quand il sert aussi de source.
    // Les tuiles d'origine restent partagées jusqu'à la première écriture.
    const img::Document original = session->doc();
    struct Cached {
        int source = -1, layer = -1;
        bool selected = false;
        std::optional<img::LabStats> stats;
    } cache;
    const auto sourceStats = [=, &cache, &original]() -> std::optional<img::LabStats> {
        const auto choice = source->currentData();
        if (choice.metaType() == QMetaType::fromType<img::LabStats>()) return choice.value<img::LabStats>();
        auto* src = sourceSession();
        if (!src) return {};
        const auto& doc = src == session ? original : src->doc();
        const int index = layer->currentData().toInt();
        const bool selected = useSourceSelection->isChecked() && doc.hasSelection();
        if (cache.source == source->currentIndex() && cache.layer == index && cache.selected == selected) return cache.stats;
        cache = {source->currentIndex(), index, selected, {}};
        const img::Mask* sel = selected ? &doc.selection() : nullptr;
        if (index >= 0 && index < doc.layerCount()) {
            cache.stats = img::labStats(doc.layer(index), doc.bounds(), sel);
        } else {
            img::Plane merged;
            const auto b = doc.bounds();
            const auto stride = static_cast<std::ptrdiff_t>(b.w) * 4;
            std::vector<uint8_t> buf(static_cast<size_t>(stride) * b.h);
            doc.composite(b, buf.data(), stride);
            merged.pixels.writeRect(b, buf.data(), stride);
            cache.stats = img::labStats(merged, b, sel);
            if (cache.stats) {
                cache.stats->exact8 = doc.color.format.sample == img::SampleType::U8; // la fusion, elle, est toujours en 8 bits
                cache.stats->rgb8 = cache.stats->exact8 && doc.color.format.mode == img::ColorMode::Rgb;
            }
        }
        return cache.stats;
    };
    const auto filter = QObject::tr("Statistiques de couleur Imagine (*.json)");
    QObject::connect(saveStats, &QPushButton::clicked, &dlg, [=, &dlg, &original] {
        const auto values = source->currentIndex() != 0 ? sourceStats() :
            img::labStats(original.layer(original.active()), original.bounds(), useTargetSelection->isChecked() && hasSelection ? &original.selection() : nullptr);
        if (!values) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Aucun pixel visible pour calculer les statistiques."));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(&dlg, saveStats->text(), QStringLiteral("Couleurs.json"), filter);
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const auto bytes = matchStatistics(*values);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(&dlg, dlg.windowTitle(), file.errorString());
    });
    QObject::connect(loadStats, &QPushButton::clicked, &dlg, [=, &dlg] {
        const auto path = QFileDialog::getOpenFileName(&dlg, loadStats->text(), {}, filter);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), file.errorString());
            return;
        }
        constexpr int limit = 64 * 1024;
        const auto bytes = file.read(limit + 1);
        const auto values = bytes.size() <= limit ? readMatchStatistics(bytes) : std::nullopt;
        if (!values) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Le fichier de statistiques de couleur est invalide."));
            return;
        }
        const auto info = QFileInfo(path);
        const int found = source->findData(info.absoluteFilePath(), Qt::ToolTipRole);
        if (found >= 0) source->removeItem(found);
        source->addItem(info.fileName(), QVariant::fromValue(*values));
        const int row = source->count() - 1;
        source->setItemData(row, info.absoluteFilePath(), Qt::ToolTipRole);
        source->setCurrentIndex(row);
    });
    dlg.setFilter([=]() -> Session::Filter {
        img::MatchColor o;
        o.luminance = static_cast<float>(luminance->value());
        o.intensity = static_cast<float>(intensity->value());
        o.fade = static_cast<float>(fade->value());
        o.neutralize = neutralize->isChecked();
        const auto src = sourceStats();
        const bool targetSel = useTargetSelection->isEnabled() && useTargetSelection->isChecked() && hasSelection;
        const bool ignore = ignoreSelection->isChecked();
        const bool composite = (session->colorTarget() & 7) == 7;
        o.partial = (hasSelection && (!ignore || targetSel)) || (src && sourceSession() && useSourceSelection->isChecked() && sourceSession()->doc().hasSelection());
        return [=](img::Plane& plane, const img::Rect& doc, const img::Mask& sel) -> img::Rect {
            auto target = img::labStats(plane, doc, targetSel ? &sel : nullptr);
            if (!target) return {};
            target->rgb8 &= composite;
            return img::matchColor(plane, doc, *target, src, o, ignore ? img::Mask() : sel);
        };
    });
    // Les réglages du dernier OK, pour Alt (PhotoCraft #8900) ; la source seulement si son document est encore ouvert
    struct Last {
        double luminance, intensity, fade;
        bool neutralize;
        void* source;
        QString name, layer;
    };
    static std::optional<Last> last;
    if (dlg.atLastSettings() && last) {
        luminance->setValue(last->luminance);
        intensity->setValue(last->intensity);
        fade->setValue(last->fade);
        neutralize->setChecked(last->neutralize);
        for (int i = 1; i < source->count(); ++i)
            if (last->source && source->itemData(i).value<void*>() == last->source && source->itemText(i) == last->name) source->setCurrentIndex(i);
        if (const int i = sourceSession() ? layer->findText(last->layer) : -1; i >= 0) layer->setCurrentIndex(i);
    }
    if (!dlg.run(QObject::tr("Correspondance de la couleur"))) return false;
    if (dlg.ordinary()) {
        last = Last{luminance->value(), intensity->value(), fade->value(), neutralize->isChecked(), sourceSession(), source->currentText(), layer->currentText()};
        QSettings().setValue(ignoreKey, ignoreSelection->isChecked());
        for (const SelectionBox& b : selectionBoxes) QSettings().setValue(b.key, b.box->isEnabled() ? b.box->isChecked() : b.choice);
    }
    return true;
}

bool runHdrToning(QWidget* parent, Session* session)
{
    // Comme Photoshop : le virage aplatit le document, ce qu'il demande d'abord s'il y a plusieurs calques
    if (session->doc().layerCount() > 1 &&
        QMessageBox::question(parent, QObject::tr("Virage HDR"), QObject::tr("Le virage HDR va aplatir le document. Voulez-vous continuer ?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
        return false;
    session->beginFlatPreview();
    AdjustDialog dlg(parent, session, QObject::tr("Virage HDR"));
    const img::HdrToning defaults;
    const auto controls = hdrpresets::create();
    auto* presets = controls.names;
    dlg.addRow(QObject::tr("Paramètre prédéfini :"), controls.row);
    bool restoring = false;
    const auto edited = [presets, &restoring] {
        if (!restoring) presets->setCurrentIndex(1);
    };
    auto* method = new QComboBox;
    method->setObjectName(QStringLiteral("method"));
    using Method = img::HdrToning::Method;
    // L'ordre de Photoshop (PhotoCraft #14725) ; une action garde le rang d'avant, celui de HdrToning::Method
    for (const auto& [name, m] : {std::pair{QObject::tr("Exposition et gamma"), Method::ExposureGamma},
                                  {QObject::tr("Compression des tons clairs"), Method::HighlightCompression},
                                  {QObject::tr("Égaliser l'histogramme"), Method::EqualizeHistogram},
                                  {QObject::tr("Adaptation locale"), Method::LocalAdaptation}})
        method->addItem(name, static_cast<int>(m));
    method->setProperty(kRankIsData, true);
    method->setCurrentIndex(method->findData(static_cast<int>(defaults.method)));
    dlg.addRow(QObject::tr("Méthode :"), method);
    const int glowRows = dlg.rowCount();
    dlg.addRow(new QLabel(QObject::tr("Lueur des contours")));
    QDoubleSpinBox* radius = dlg.addSlider(QObject::tr("Rayon :"), 1, 500, defaults.radius, 2, Readout::Integer);
    radius->setSuffix(QStringLiteral(" px"));
    QDoubleSpinBox* strength = dlg.addSlider(QObject::tr("Intensité :"), 0.1, 4, defaults.strength, 4, Readout::Hundredths);
    auto* smooth = new QCheckBox(QObject::tr("Contours plus lisses"));
    smooth->setObjectName(QStringLiteral("hdrSmooth"));
    dlg.addRow(smooth);
    dlg.addRow(new QLabel(QObject::tr("Tonalité et détails")));
    const int gammaRows = dlg.rowCount();
    QDoubleSpinBox* gamma = dlg.addSlider(QObject::tr("Gamma :"), 0.01, 9.99, defaults.gamma, 2);
    QDoubleSpinBox* exposure = dlg.addSlider(QObject::tr("Exposition :"), -5, 5, defaults.exposure, 2);
    strength->setSingleStep(.01);
    gamma->setSingleStep(.01);
    exposure->setSingleStep(.1);
    const int detailRows = dlg.rowCount();
    QDoubleSpinBox* detail = dlg.addSlider(QObject::tr("Détails :"), -100, 300, defaults.detail);
    detail->setSuffix(QStringLiteral(" %"));
    dlg.addRow(new QLabel(QObject::tr("Avancé")));
    QDoubleSpinBox* shadow = dlg.addSlider(QObject::tr("Ton foncé :"), -100, 100, defaults.shadow);
    QDoubleSpinBox* highlight = dlg.addSlider(QObject::tr("Ton clair :"), -100, 100, defaults.highlight);
    QDoubleSpinBox* vibrance = dlg.addSlider(QObject::tr("Vibrance :"), -100, 100, defaults.vibrance);
    QDoubleSpinBox* saturation = dlg.addSlider(QObject::tr("Saturation :"), -100, 100, defaults.saturation);
    for (const auto& [f, v] : {std::pair(radius, defaults.radius), std::pair(strength, defaults.strength), std::pair(gamma, defaults.gamma), std::pair(exposure, defaults.exposure),
                               std::pair(detail, defaults.detail), std::pair(shadow, defaults.shadow), std::pair(highlight, defaults.highlight), std::pair(vibrance, defaults.vibrance),
                               std::pair(saturation, defaults.saturation)})
        setHomeValue(f, double(v));
    for (QDoubleSpinBox* f : {shadow, highlight, vibrance, saturation}) f->setSuffix(QStringLiteral(" %"));
    // Courbe de tonalité et histogramme
    auto* curveBox = new QGroupBox(QObject::tr("Courbe de tonalité et histogramme"));
    curveBox->setCheckable(true);
    curveBox->setChecked(false);
    auto* cl = new QVBoxLayout(curveBox);
    CurveEditor* editor = nullptr;
    editor = new CurveEditor([&dlg, edited] {
        edited();
        dlg.changed();
    });
    editor->setObjectName(QStringLiteral("hdrCurve"));
    editor->setCorners({});
    editor->setHistogram(channelHistograms(session)[0], QColor(220, 220, 220));
    editor->setVisible(false);
    auto* corner = hdrpresets::bindCorner(editor);
    corner->hide();
    cl->addWidget(editor);
    cl->addWidget(corner);
    QObject::connect(curveBox, &QGroupBox::toggled, editor, [&dlg, editor, corner](bool on) {
        editor->setVisible(on);
        corner->setVisible(on);
        dlg.adjustSize();
    });
    dlg.addRow(curveBox);
    const int noteRow = dlg.rowCount();
    dlg.addRow(new QLabel(QObject::tr("Cette méthode n'a pas d'option")));
    // Chaque méthode ne montre que ses réglages : l'adaptation locale tous, Exposition et gamma ces deux-là, les
    // autres aucun
    const auto showMethod = [=, &dlg] {
        const auto m = static_cast<Method>(method->currentData().toInt());
        const bool local = m == img::HdrToning::Method::LocalAdaptation, both = m == img::HdrToning::Method::ExposureGamma;
        dlg.showRows(glowRows, gammaRows, local);
        dlg.showRows(gammaRows, detailRows, local || both);
        dlg.showRows(detailRows, noteRow, local);
        dlg.showRows(noteRow, noteRow + 1, !local && !both);
        dlg.adjustSize();
    };
    showMethod();
    img::HdrPreset state;
    const auto current = [&] {
        auto result = state;
        auto& t = result.tone;
        t.radius = static_cast<float>(radius->value());
        t.strength = static_cast<float>(strength->value());
        t.smoothEdges = smooth->isChecked();
        t.detail = static_cast<float>(detail->value());
        t.shadow = static_cast<float>(shadow->value());
        t.highlight = static_cast<float>(highlight->value());
        t.vibrance = static_cast<float>(vibrance->value());
        t.saturation = static_cast<float>(saturation->value());
        t.curve = editor->points();
        t.corners = editor->corners();
        return result;
    };
    const auto displayPair = [&] {
        const bool global = state.tone.method == Method::ExposureGamma;
        gamma->setValue(global ? state.globalGamma : state.tone.gamma);
        exposure->setValue(global ? state.globalExposure : state.tone.exposure);
    };
    const auto restore = [&](const img::HdrPreset& preset) {
        restoring = true;
        state = preset;
        const auto& t = state.tone;
        method->setCurrentIndex(method->findData(static_cast<int>(t.method)));
        displayPair();
        radius->setValue(t.radius);
        strength->setValue(t.strength);
        smooth->setChecked(t.smoothEdges);
        detail->setValue(t.detail);
        shadow->setValue(t.shadow);
        highlight->setValue(t.highlight);
        vibrance->setValue(t.vibrance);
        saturation->setValue(t.saturation);
        editor->setPoints(t.curve);
        editor->setCorners(t.corners);
        editor->selectionChanged();
        showMethod();
        restoring = false;
        dlg.changed();
    };
    QObject::connect(method, &QComboBox::currentIndexChanged, &dlg, [&] {
        if (restoring) return;
        state.tone.method = static_cast<Method>(method->currentData().toInt());
        restoring = true;
        displayPair();
        restoring = false;
        showMethod();
        edited();
        dlg.changed();
    });
    for (auto* field : {radius, strength, gamma, exposure, detail, shadow, highlight, vibrance, saturation})
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, [&, field](double value) {
            if (restoring) return;
            const bool global = state.tone.method == Method::ExposureGamma;
            if (field == gamma) (global ? state.globalGamma : state.tone.gamma) = static_cast<float>(value);
            if (field == exposure) (global ? state.globalExposure : state.tone.exposure) = static_cast<float>(value);
            edited();
        });
    QObject::connect(smooth, &QCheckBox::toggled, &dlg, [&] {
        edited();
        dlg.changed();
    });
    dlg.setReset([&] {
        presets->setCurrentIndex(0);
        restore({});
    });
    hdrpresets::bind(controls, current, restore);
    const auto toning = [&] {
        const auto preset = current();
        auto p = preset.tone;
        if (p.method == Method::ExposureGamma) {
            p.gamma = preset.globalGamma;
            p.exposure = preset.globalExposure;
        }
        return p;
    };
    const auto make = [](const img::HdrToning& p) -> Session::Filter {
        return [p](img::Plane& plane, const img::Rect& doc, const img::Mask&) { return img::hdrToning(plane, doc, p); };
    };
    dlg.setFilter([&] { return make(toning()); });
    dlg.setLiveFilter([&] { // l'égalisation lit toute l'image
        return LiveFilter{make(toning()), [make, p = toning()](double scale) {
                              img::HdrToning small = p;
                              small.radius *= static_cast<float>(scale);
                              return make(small);
                          }, 0, -1};
    });
    static std::optional<img::HdrPreset> last; // les réglages du dernier OK, pour Alt (PhotoCraft #8900)
    if (dlg.atLastSettings() && last) {
        restore(*last);
        edited();
    }
    const bool ok = dlg.run(QObject::tr("Virage HDR"));
    if (ok && dlg.ordinary()) last = current();
    session->endFlatPreview(ok);
    return ok;
}

bool runSolidColorFill(QWidget* parent, Session* session, int index, const QString& label)
{
    if (index < 0 || index >= session->doc().layerCount() || !session->doc().layer(index).fill) return false;
    const img::FillContent before = *session->doc().layer(index).fill;
    // Le sélecteur de couleurs de Photoshop, titré comme lui ; le calque suit la couleur choisie
    ColorPickerDialog dlg(codedColor(before.color), parent, QObject::tr("Sélecteur de couleurs (couleur unie)"));
    dlg.useLight();
    // Un document CMJN garde les encres mêmes dont vient la couleur (PhotoCraft #8568)
    const bool cmyk = session->doc().color.format.mode == img::ColorMode::Cmyk;
    if (const auto* held = cmyk ? before.inks.find(before.color) : nullptr) dlg.setPickedInks(*held);
    const auto apply = [&](const QColor& c) {
        img::FillContent f = before;
        f.kind = img::FillContent::Kind::Solid;
        f.color = toolRgb(c, true);
        f.inks = {};
        if (const auto inks = cmyk ? dlg.pickedInks() : std::nullopt) f.color = f.inks.add(f.color, *inks);
        session->setLayerFill(index, f);
    };
    QObject::connect(&dlg, &ColorPickerDialog::currentColorChanged, &dlg, apply);
    if (dlg.exec() != QDialog::Accepted) {
        session->setLayerFill(index, before);
        return false;
    }
    apply(dlg.color());
    session->commit(label);
    return true;
}

// Le fond et le contour partagent les mêmes éditeurs. Pour un contour, seul le tracé détermine
// le cadre de référence du dégradé et du motif, comme lors du rendu dans StrokeRow.
namespace {
struct FillTarget {
    Session* session; // nul : les réglages d'un outil, sans calque
    int index;
    bool stroke;
    img::FillContent* result = nullptr; // sans session : le remplissage modifié

    img::Layer source() const
    {
        const auto& layer = session->doc().layer(index);
        if (!stroke) return layer;
        img::Layer outline;
        outline.vmask = layer.vmask;
        if (layer.stroke) outline.fill = layer.stroke->paint;
        return outline;
    }

    void preview(const img::FillContent& fill) const
    {
        if (!session) {
            if (result) *result = fill;
            return;
        }
        if (!stroke) {
            session->setLayerFill(index, fill);
            return;
        }
        auto& current = session->doc().layer(index).stroke;
        if (!current) current.emplace();
        current->paint = std::make_shared<const img::FillContent>(fill);
        emit session->pixelsChanged(session->docRect());
    }
};

static bool editGradientFill(QWidget* parent, FillTarget target, const img::FillContent& initial)
{
    auto* session = target.session;
    const int index = target.index;
    auto state = std::make_shared<img::FillContent>(initial);
    state->kind = img::FillContent::Kind::Gradient;
    QDialog dlg(parent);
    dlg.setWindowTitle(target.stroke ? QObject::tr("Contour en dégradé") : QObject::tr("Remplissage en dégradé"));
    auto* outer = new QHBoxLayout(&dlg);
    auto* form = new QFormLayout;
    outer->addLayout(form, 1);
    // L'aperçu ouvre l'éditeur de dégradé ; le calque suit en direct
    const Shared<GradientStrip*> strip(nullptr);
    const auto showStrip = [=] {
        if (strip) strip->setStops(img::resolveGradient(img::fillGradientPreset(*state), {}, {}, state->method));
    };
    strip = new GradientStrip([=, &dlg] {
        img::GradientPreset g = img::fillGradientPreset(*state);
        g.name = QObject::tr("Personnalisé").toStdString();
        const img::FillContent kept = *state;
        const QColor fg = state->stops.empty() ? QColor(Qt::black) : codedColor(state->stops.front().second);
        const QColor bg = state->stops.empty() ? QColor(Qt::white) : codedColor(state->stops.back().second);
        const auto take = [=](const img::GradientPreset& e) {
            img::setFillGradient(*state, e, toolRgb(fg, true), toolRgb(bg, true));
            showStrip();
            target.preview(*state);
        };
        if (!editGradient(&dlg, g, fg, bg, state->method, take)) {
            *state = kept;
            showStrip();
            target.preview(*state);
        }
    });
    strip->setObjectName(QStringLiteral("gradientStrip"));
    strip->setMinimumWidth(220);
    strip->setToolTip(QObject::tr("Cliquez pour modifier le dégradé"));
    showStrip();
    form->addRow(QObject::tr("Dégradé :"), strip);
    auto* style = new QComboBox;
    style->setObjectName(QStringLiteral("style"));
    // Ordre de Photoshop ; GradientType suit Linéaire, Radial, Angle, Réfléchi, Losange
    style->addItems({QObject::tr("Linéaire"), QObject::tr("Radial"), QObject::tr("Angle"), QObject::tr("Réfléchi"), QObject::tr("Losange")});
    style->setCurrentIndex(static_cast<int>(state->style));
    form->addRow(QObject::tr("Style :"), style);
    auto* angle = new QDoubleSpinBox;
    angle->setObjectName(QStringLiteral("angle"));
    angle->setRange(-180, 180);
    angle->setDecimals(2);
    angle->setSuffix(QStringLiteral(" °"));
    angle->setValue(state->angle);
    form->addRow(QObject::tr("Angle :"), angle);
    auto* scale = new QSpinBox;
    scale->setObjectName(QStringLiteral("scale"));
    scale->setRange(1, 1000); // PhotoCraft #6797
    scale->setSuffix(QStringLiteral(" %"));
    scale->setValue(static_cast<int>(std::lround(state->scale * 100)));
    form->addRow(QObject::tr("Échelle :"), scale);
    QComboBox* method = methodCombo(state->method);
    form->addRow(QObject::tr("Méthode :"), method);
    auto* checks = new QHBoxLayout;
    auto* reverse = new QCheckBox(QObject::tr("Inverser"));
    reverse->setObjectName(QStringLiteral("reverse"));
    reverse->setChecked(state->reverse);
    auto* dither = new QCheckBox(QObject::tr("Simuler"));
    dither->setChecked(state->dither);
    auto* align = new QCheckBox(QObject::tr("Aligner sur le calque"));
    align->setChecked(state->align);
    checks->addWidget(reverse);
    checks->addWidget(dither);
    checks->addWidget(align);
    form->addRow(checks);
    auto* resetAlign = new QPushButton(QObject::tr("Réinitialiser l'alignement"));
    resetAlign->setObjectName(QStringLiteral("resetGradientAlignment"));
    resetAlign->setAutoDefault(false);
    align->setObjectName(QStringLiteral("alignGradient"));
    const auto movable = [=] {
        if (!session || index >= session->doc().layerCount()) return false;
        const auto& layer = session->doc().layer(index);
        return layer.fill && !(layer.allLocks() & (img::LockAll | img::LockPixels));
    };
    resetAlign->setEnabled(movable() && (state->offsetX != 0 || state->offsetY != 0));
    form->addRow(resetAlign);
    auto* buttons = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    buttons->addStretch(1);
    outer->addLayout(buttons);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    const auto update = [=] {
        state->style = static_cast<img::GradientType>(std::max(0, style->currentIndex()));
        state->angle = static_cast<float>(angle->value());
        state->scale = scale->value() / 100.0f;
        state->reverse = reverse->isChecked();
        state->dither = dither->isChecked();
        state->align = align->isChecked();
        state->method = methodAt(method);
        showStrip();
        target.preview(*state);
    };
    QObject::connect(method, &QComboBox::currentIndexChanged, &dlg, update);
    QObject::connect(style, &QComboBox::currentIndexChanged, &dlg, update);
    QObject::connect(angle, &QDoubleSpinBox::valueChanged, &dlg, update);
    QObject::connect(scale, &QSpinBox::valueChanged, &dlg, update);
    for (QCheckBox* c : {reverse, dither, align}) QObject::connect(c, &QCheckBox::toggled, &dlg, update);
    const auto moveCenter = [=](QPointF offset) {
        if (!movable() || !std::isfinite(offset.x()) || !std::isfinite(offset.y())) return;
        const float x = static_cast<float>(std::clamp(offset.x(), -100., 100.));
        const float y = static_cast<float>(std::clamp(offset.y(), -100., 100.));
        if (state->offsetX == x && state->offsetY == y) return;
        state->offsetX = x;
        state->offsetY = y;
        resetAlign->setEnabled(x != 0 || y != 0);
        target.preview(*state);
    };
    QObject::connect(resetAlign, &QPushButton::clicked, &dlg, [=] { moveCenter({}); });
    // Le décalage est relatif au cadre rendu (masque ou document). Garder celui du début du geste
    // évite de reparcourir le masque à chaque mouvement et de cumuler les arrondis.
    struct CenterDrag {
        QPointF from, offset;
        img::Rect frame;
    };
    auto held = std::make_shared<CenterDrag>();
    imagepick::attachDrag(&dlg, {movable,
                                 [=](QPointF at, Qt::KeyboardModifiers) {
                                     const auto& doc = session->doc();
                                     *held = {at, {state->offsetX, state->offsetY}, img::fillFrame(target.source(), doc.bounds())};
                                 },
                                 [=](QPointF at) {
                                     if (held->frame.empty()) return;
                                     const auto delta = at - held->from;
                                     moveCenter(held->offset + QPointF(delta.x() / held->frame.w, delta.y() / held->frame.h));
                                 },
                                 nullptr});
    imagepick::placeBeside(&dlg, parent);
    update();
    return dlg.exec() == QDialog::Accepted;
}

static bool editPatternFill(QWidget* parent, FillTarget target, const img::FillContent& initial)
{
    auto* session = target.session;
    const int index = target.index;
    auto state = std::make_shared<img::FillContent>(initial);
    QDialog dlg(parent);
    dlg.setWindowTitle(target.stroke ? QObject::tr("Contour en motif") : QObject::tr("Remplissage de motif"));
    auto* outer = new QHBoxLayout(&dlg);
    auto* form = new QFormLayout;
    outer->addLayout(form, 1);
    auto* button = new QToolButton;
    button->setObjectName(QStringLiteral("pattern"));
    button->setIconSize(QSize(48, 48));
    button->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(button);
    auto* picker = new PatternPicker;
    picker->setObjectName(QStringLiteral("patternPicker"));
    picker->setMinimumSize(240, 300);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(picker);
    menu->addAction(action);
    button->setMenu(menu);
    const auto showPattern = [=] {
        img::Pattern p{state->patternName, state->patternWidth, state->patternHeight, state->patternPixels, state->patternExact};
        button->setIcon(patternIcon(p, button->iconSize(), p.width != p.height));
        button->setToolTip(QString::fromStdString(p.name));
    };
    showPattern();
    form->addRow(button);
    auto* angle = new QDoubleSpinBox;
    angle->setObjectName(QStringLiteral("angle"));
    angle->setRange(-180, 180);
    angle->setSuffix(QStringLiteral(" °"));
    angle->setValue(state->patternAngle);
    form->addRow(QObject::tr("Angle :"), angle);
    auto* scale = new QSpinBox;
    scale->setObjectName(QStringLiteral("scale"));
    scale->setRange(1, 1000);
    scale->setSuffix(QStringLiteral(" %"));
    scale->setValue(static_cast<int>(std::lround(state->scale * 100)));
    form->addRow(QObject::tr("Échelle :"), scale);
    auto* link = new QCheckBox(QObject::tr("Lier au calque"));
    link->setObjectName(QStringLiteral("link"));
    link->setChecked(state->align);
    form->addRow(link);
    auto* snap = new QPushButton(QObject::tr("Aligner sur l'origine"));
    snap->setObjectName(QStringLiteral("snap"));
    form->addRow(snap);
    auto* buttons = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    buttons->addStretch(1);
    outer->addLayout(buttons);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    const auto update = [=] {
        state->scale = scale->value() / 100.0f;
        state->patternAngle = static_cast<float>(angle->value());
        // « Lier au calque » change le coin des carreaux, pas leur place (PhotoCraft #19912)
        if (state->align != link->isChecked()) {
            img::Layer l = target.source();
            l.fill = std::make_shared<const img::FillContent>(*state);
            const auto anchor = img::patternAnchor(l, session->doc().bounds());
            state->align = link->isChecked();
            l.fill = std::make_shared<const img::FillContent>(*state);
            img::keepPatternTiles(l, anchor, session->doc().bounds());
            *state = *l.fill;
        }
        target.preview(*state);
    };
    QObject::connect(angle, &QDoubleSpinBox::valueChanged, &dlg, update);
    QObject::connect(link, &QCheckBox::toggled, &dlg, update);
    QObject::connect(snap, &QPushButton::clicked, &dlg, [=] {
        // Les carreaux partent de l'origine du document (PhotoCraft : phase relative à l'origine)
        img::Layer l = target.source();
        l.fill = std::make_shared<const img::FillContent>(*state);
        const auto anchor = img::patternAnchor(l, session->doc().bounds()).value_or(std::array<int, 2>{0, 0});
        state->patternX = static_cast<float>(-anchor[0]);
        state->patternY = static_cast<float>(-anchor[1]);
        update();
    });
    QObject::connect(picker, &PatternPicker::chosen, &dlg, [=](const img::Pattern& p) {
        setFillPattern(*state, p);
        menu->close();
        showPattern();
        update();
    });
    QObject::connect(scale, &QSpinBox::valueChanged, &dlg, update);
    // Motif lié au calque : un glisser sur l'image le déplace (PhotoCraft #12834). La phase est celle du début plus le
    // trajet du pointeur ; une phase changée entre-temps (Aligner sur l'origine) repart d'elle
    struct PhaseDrag {
        QPointF base, from, shown, last;
    };
    auto held = std::make_shared<PhaseDrag>();
    constexpr double kMaxPhase = 1.0e7;
    const auto phase = [=] { return QPointF(state->patternX, state->patternY); };
    imagepick::attachDrag(&dlg, {[=] {
                                     if (!state->align || !std::isfinite(state->patternX) || !std::isfinite(state->patternY)) return false;
                                     if (std::abs(state->patternX) > kMaxPhase || std::abs(state->patternY) > kMaxPhase) return false;
                                     if (index >= session->doc().layerCount()) return false;
                                     const uint8_t locks = session->doc().layer(index).allLocks();
                                     return !(locks & (img::LockPixels | img::LockAll));
                                 },
                                 [=](QPointF at, Qt::KeyboardModifiers) { *held = {phase(), at, phase(), at}; },
                                 [=](QPointF at) {
                                     const QPointF current = phase();
                                     if (current != held->shown) {
                                         held->base = current;
                                         held->from = held->last;
                                     }
                                     const QPointF p = held->base + (at - held->from);
                                     state->patternX = static_cast<float>(std::clamp(p.x(), -kMaxPhase, kMaxPhase));
                                     state->patternY = static_cast<float>(std::clamp(p.y(), -kMaxPhase, kMaxPhase));
                                     held->shown = phase();
                                     held->last = at;
                                     if (held->shown != current) update();
                                 },
                                 nullptr});
    update();
    return dlg.exec() == QDialog::Accepted;
}

using FillEditor = bool (*)(QWidget*, FillTarget, const img::FillContent&);

bool editLayerFill(QWidget* parent, Session* session, int index, const QString& label, FillEditor editor)
{
    if (index < 0 || index >= session->doc().layerCount()) return false;
    const auto before = session->doc().layer(index).fill;
    if (!before) return false;
    if (!editor(parent, {session, index, false}, *before)) {
        session->setLayerFill(index, *before);
        return false;
    }
    session->commit(label);
    return true;
}
} // namespace

bool runGradientFill(QWidget* parent, Session* session, int index, const QString& label)
{
    return editLayerFill(parent, session, index, label, editGradientFill);
}

bool runPatternFill(QWidget* parent, Session* session, int index, const QString& label)
{
    return editLayerFill(parent, session, index, label, editPatternFill);
}

// Remplissage de motif : motif (sélecteur), Angle, Échelle, « Lier au calque », « Aligner sur l'origine », comme
// Photoshop ; l'aperçu suit chaque réglage
void setFillPattern(img::FillContent& f, const img::Pattern& p)
{
    f.kind = img::FillContent::Kind::Pattern;
    f.patternName = p.name;
    f.patternWidth = p.width;
    f.patternHeight = p.height;
    f.patternPixels = p.rgba;
    f.patternExact = p.exact;
}

// Même contour dans le panneau Propriétés et la barre contextuelle. L'éditeur travaille sur
// l'aperçu du trait, jamais sur le fond de la forme. Un seul état d'historique à la validation.
// Le dégradé en cours de l'outil, linéaire, à 90° et 100 % : celui d'une forme qui n'en a pas (PhotoCraft, default_fill)
static img::FillContent shapeGradient(const ToolState& tools)
{
    img::FillContent f;
    f.kind = img::FillContent::Kind::Gradient;
    img::setFillGradient(f, tools.gradient.preset, toolRgb(tools.foreground, true), toolRgb(tools.background, true));
    return f;
}

void editShapeStrokePaint(QWidget* parent, Session* session, int index, const ToolState& tools, img::FillContent::Kind kind)
{
    if (!session || index < 0 || index >= session->doc().layerCount() || session->isTransforming()) return;
    const auto& layer = session->doc().layer(index);
    if (!layer.shape || layer.pixelsLocked()) return;
    const auto before = layer.stroke;
    const auto uid = layer.uid;
    img::FillContent initial;
    if (before && before->paint && before->paint->kind == kind) {
        initial = *before->paint;
    } else if (kind == img::FillContent::Kind::Gradient) {
        initial = shapeGradient(tools);
    } else {
        setFillPattern(initial, tools.pattern);
    }
    const FillEditor editor = kind == img::FillContent::Kind::Gradient ? editGradientFill : editPatternFill;
    const bool accepted = editor(parent, {session, index, true}, initial);
    if (index >= session->doc().layerCount() || session->doc().layer(index).uid != uid) return;
    auto& stroke = session->doc().layer(index).stroke;
    auto edited = std::exchange(stroke, before);
    if (accepted)
        session->setShapeStroke(index, std::move(edited));
    else
        emit session->pixelsChanged(session->docRect());
}

void showShapeStrokePaint(QToolButton* button, const img::FillContent& paint)
{
    const img::Rect frame{0, 0, 20, 16};
    QImage image(frame.w, frame.h, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < frame.h; ++y) img::renderFillRow(paint, frame, 0, y, frame.w, image.scanLine(y));
    QPixmap chip(image.size());
    chip.fill(Qt::white);
    QPainter p(&chip);
    for (int y = 0; y < frame.h; y += 4)
        for (int x = y % 8; x < frame.w; x += 8) p.fillRect(x, y, 4, 4, QColor(194, 194, 194));
    p.drawImage(0, 0, image);
    p.end();
    button->setStyleSheet(QStringLiteral("QToolButton { border: 1px solid #888; }"));
    button->setIcon(QIcon(chip));
    button->setIconSize(chip.size());
}

std::optional<img::FillContent> editToolGradient(QWidget* parent, const img::FillContent* current, const ToolState& tools, bool stroke)
{
    img::FillContent edited = current && current->kind == img::FillContent::Kind::Gradient ? *current : shapeGradient(tools);
    if (!editGradientFill(parent, {nullptr, -1, stroke, &edited}, edited)) return std::nullopt;
    return edited;
}

void showNoPaint(QToolButton* button)
{
    QPixmap none(20, 16);
    none.fill(Qt::white);
    QPainter p(&none);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(220, 40, 40), 2));
    p.drawLine(QPointF(1, 15), QPointF(19, 1));
    p.end();
    button->setIcon(QIcon(none));
    button->setIconSize(none.size());
    button->setStyleSheet(QStringLiteral("QToolButton { border: 1px solid #888; }"));
}

// Un seul état d'historique à la validation ; l'aperçu change le fond du calque
void editShapeFillGradient(QWidget* parent, Session* session, int index, const ToolState& tools)
{
    if (!session || index < 0 || index >= session->doc().layerCount() || session->isTransforming()) return;
    const auto editable = [=, uid = session->doc().layer(index).uid, s = QPointer<Session>(session)] {
        if (!s || s->isTransforming() || index >= s->doc().layerCount()) return false;
        const auto& l = s->doc().layer(index);
        return l.uid == uid && l.shape && l.fill && !l.pixelsLocked();
    };
    if (!editable()) return;
    const auto before = session->doc().layer(index).fill;
    const uint8_t opacity = session->doc().layer(index).fillOpacity;
    if (opacity == 0) session->doc().layer(index).fillOpacity = 255;
    const bool accepted = editGradientFill(parent, {session, index, false}, before->kind == img::FillContent::Kind::Gradient ? *before : shapeGradient(tools));
    if (!editable()) return;
    img::Layer& l = session->doc().layer(index);
    const auto edited = std::exchange(l.fill, before);
    l.fillOpacity = opacity;
    if (accepted) session->setShapeFill(index, *edited);
    else emit session->pixelsChanged(session->docRect());
}

std::function<void(const QColor&)> shapeColorTrial(Session* session, int index, bool stroke, img::ShapeStroke outline)
{
    const img::Layer& layer = session->doc().layer(index);
    outline.paint.reset();
    return [=, s = QPointer<Session>(session), uid = layer.uid, fill = layer.fill, opacity = layer.fillOpacity, none = layer.noFill, was = layer.stroke](const QColor& c) {
        if (!s || s->isTransforming() || index >= s->doc().layerCount()) return;
        img::Layer& l = s->doc().layer(index);
        if (l.uid != uid || !l.shape || !l.fill || l.pixelsLocked()) return;
        l.fill = fill;
        l.fillOpacity = opacity;
        l.noFill = none;
        l.stroke = was;
        if (c.isValid() && stroke) {
            l.stroke = outline;
            l.stroke->color = toolRgb(c, true);
        } else if (c.isValid()) {
            img::FillContent f = *fill;
            f.kind = img::FillContent::Kind::Solid;
            f.color = img::codedRgb(s->docColor(toToolColor(c)));
            if (opacity == 0) l.fillOpacity = 255; // sans fond : la couleur lui en donne un
            l.noFill = false;
            return s->setLayerFill(index, f);
        }
        emit s->pixelsChanged(s->docRect());
    };
}

// Une forme sans fond garde le sien sous une opacité de fond nulle, comme à la lecture d'un PSD
void setupShapeFillMenu(QToolButton* button, QWidget* parent, Session* session, int index, const ToolState* tools, const QString& prefix)
{
    const auto& layer = session->doc().layer(index);
    if (layer.fillOpacity == 0) showNoPaint(button);
    else if (layer.fill && layer.fill->kind != img::FillContent::Kind::Solid) showShapeStrokePaint(button, *layer.fill);
    const auto target = [s = QPointer<Session>(session), index, uid = layer.uid]() -> Session* {
        if (!s || s->isTransforming() || index >= s->doc().layerCount()) return nullptr;
        const auto& current = s->doc().layer(index);
        return current.uid == uid && current.shape && current.fill && !current.pixelsLocked() ? s.data() : nullptr;
    };
    button->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(button);
    menu->addAction(QObject::tr("Aucune couleur"), parent, [=] {
        if (auto* s = target()) s->setShapeFill(index, std::nullopt);
    })->setObjectName(prefix + QStringLiteral("None"));
    const auto paint = [=](const QColor& c) {
        auto* s = target();
        if (!s) return;
        img::FillContent f = *s->doc().layer(index).fill;
        f.kind = img::FillContent::Kind::Solid;
        f.color = img::codedRgb(s->docColor(toToolColor(c)));
        s->setShapeFill(index, std::move(f));
    };
    menu->addAction(QObject::tr("Couleur…"), parent, [=] {
        auto* s = target();
        if (!s) return;
        const auto trial = shapeColorTrial(s, index, false);
        const QColor c = ColorPickerDialog::getColor(codedColor(s->doc().layer(index).fill->color), parent, QObject::tr("Sélecteur de couleurs (couleur de fond)"), trial, ColorPickerDialog::Light::Free);
        trial({});
        if (c.isValid()) paint(c);
    })->setObjectName(prefix + QStringLiteral("Solid"));
    menu->addAction(QObject::tr("Dégradé…"), parent, [=] {
        if (auto* s = target()) editShapeFillGradient(parent, s, index, *tools);
    })->setObjectName(prefix + QStringLiteral("Gradient"));
    addSwatches(menu, paint);
    button->setMenu(menu);
}

void setupShapeStrokeMenu(QToolButton* button, QWidget* parent, Session* session, int index, const ToolState* tools, const QString& prefix)
{
    const auto& layer = session->doc().layer(index);
    if (!layer.stroke) showNoPaint(button);
    if (layer.stroke && layer.stroke->paint) showShapeStrokePaint(button, *layer.stroke->paint);
    const auto target = [s = QPointer<Session>(session), index, uid = layer.uid]() -> Session* {
        if (!s || s->isTransforming() || index >= s->doc().layerCount()) return nullptr;
        const auto& current = s->doc().layer(index);
        return current.uid == uid && current.shape && !current.pixelsLocked() ? s.data() : nullptr;
    };
    button->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(button);
    menu->addAction(QObject::tr("Aucune couleur"), parent, [=] {
        if (auto* s = target()) s->setShapeStroke(index, std::nullopt);
    })->setObjectName(prefix + QStringLiteral("None"));
    const auto paint = [=](const QColor& c) {
        auto* s = target();
        if (!s) return;
        auto stroke = s->doc().layer(index).stroke.value_or(img::ShapeStroke{});
        stroke.paint.reset();
        stroke.color = toolRgb(c, true);
        s->setShapeStroke(index, std::move(stroke));
    };
    menu->addAction(QObject::tr("Couleur…"), parent, [=] {
        auto* s = target();
        if (!s) return;
        const auto rgb = s->doc().layer(index).stroke.value_or(img::ShapeStroke{}).color;
        const auto trial = shapeColorTrial(s, index, true, s->doc().layer(index).stroke.value_or(img::ShapeStroke{}));
        const QColor c = ColorPickerDialog::getColor(codedColor(rgb), parent, QObject::tr("Sélecteur de couleurs (couleur du contour)"), trial, ColorPickerDialog::Light::Free);
        trial({});
        if (c.isValid()) paint(c);
    })->setObjectName(prefix + QStringLiteral("Solid"));
    menu->addAction(QObject::tr("Dégradé…"), parent, [=] {
        if (auto* s = target()) editShapeStrokePaint(parent, s, index, *tools, img::FillContent::Kind::Gradient);
    })->setObjectName(prefix + QStringLiteral("Gradient"));
    menu->addAction(QObject::tr("Motif…"), parent, [=] {
        if (auto* s = target()) editShapeStrokePaint(parent, s, index, *tools, img::FillContent::Kind::Pattern);
    })->setObjectName(prefix + QStringLiteral("Pattern"));
    addSwatches(menu, paint);
    button->setMenu(menu);
}

std::optional<bool> askEqualize(QWidget* parent)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Egaliser"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* only = new QRadioButton(QObject::tr("Egaliser la zone sélectionnée uniquement"));
    auto* whole = new QRadioButton(QObject::tr("Egaliser toute l'image en fonction de la zone sélectionnée"));
    // Toute l'image d'abord, puis le choix du dernier OK jusqu'à la fin du programme (PhotoCraft #30381)
    static bool entire = true;
    (entire ? whole : only)->setChecked(true);
    layout->addWidget(only);
    layout->addWidget(whole);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(QObject::tr("OK"));
    box->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Annuler"));
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(box);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return entire = whole->isChecked();
}
