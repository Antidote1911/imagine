// Sélecteur de formes commun à la barre d’options et au clic droit dans l’image.
#include "optionsbar.h"

#include "brushespanel.h"
#include "brushsettingspanel.h"
#include "icons.h"
#include "popupresize.h"
#include "scaledslider.h"
#include "tipellipse.h"

#include <QComboBox>
#include <QDialog>
#include <QCoreApplication>
#include <QFormLayout>
#include <QGridLayout>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPersistentModelIndex>
#include <QScreen>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QWidgetAction>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <utility>

namespace {
class BrushMenu final : public QMenu {
public:
    explicit BrushMenu(QToolButton* button) : QMenu(button), button_(button) {}

    std::function<void()> restore;
    bool cancelling = false;
    void openAt(QPoint pointer)
    {
        pointer_ = pointer;
        popup(pointer + QPoint(8, 0));
    }
    void watch(QWidget* popup)
    {
        popup->installEventFilter(this);
        for (auto* child : popup->findChildren<QWidget*>())
            if (child->window() == popup->window()) child->installEventFilter(this);
    }

protected:
    // Un clic droit hors du sélecteur le ferme sans le rouvrir sous le pointeur ; tout autre clic garde son effet (PhotoCraft #23076)
    void mousePressEvent(QMouseEvent* event) override
    {
        setAttribute(Qt::WA_NoMouseReplay, event->button() == Qt::RightButton && !rect().contains(event->position().toPoint()));
        QMenu::mousePressEvent(event);
    }
    void showEvent(QShowEvent* event) override
    {
        QMenu::showEvent(event);
        setAttribute(Qt::WA_NoMouseReplay, false);
        // Le menu connaît maintenant sa taille, y compris pour les outils à sélecteur compact.
        const QPoint anchor = pointer_.value_or(button_->mapToGlobal(QPoint(button_->width() / 2, button_->height())));
        QPoint at = anchor + QPoint(pointer_ ? 8 : -width() / 2, 0);
        pointer_.reset();
        if (const auto* screen = QGuiApplication::screenAt(anchor)) {
            const QRect r = screen->availableGeometry();
            at.setX(std::clamp(at.x(), r.left(), std::max(r.left(), r.right() + 1 - width())));
            at.setY(std::clamp(at.y(), r.top(), std::max(r.top(), r.bottom() + 1 - height())));
        }
        move(at);
    }

    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (isVisible() && event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape) {
                cancel();
                return true;
            }
            if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
                (qobject_cast<QTreeWidget*>(object) || object->objectName() == QLatin1String("brushPresetSearch"))) {
                close();
                return true;
            }
        }
        return QMenu::eventFilter(object, event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Escape) cancel();
        else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) close();
        else QMenu::keyPressEvent(event);
    }

private:
    void cancel()
    {
        const QScopedValueRollback<bool> hold(cancelling, true);
        close();
        if (restore) restore();
    }
    QToolButton* button_;
    std::optional<QPoint> pointer_;
};

// La rangée garde son ordre tant que le pointeur est dessus : ses vignettes ne bougent pas sous lui (PhotoCraft #25077)
class RecentRow final : public QWidget {
public:
    using QWidget::QWidget;
    std::function<void(bool)> hovered;

protected:
    void enterEvent(QEnterEvent*) override { hovered(true); }
    void leaveEvent(QEvent*) override { hovered(false); }
};

constexpr auto kPickerSearch = "brushes/pickerSearch", kPickerRecents = "brushes/pickerRecents";

// QSpinBox rejette d’ordinaire les lettres et les dépassements dès la frappe.
// Ici le sélecteur examine la saisie entière en quittant le champ.
class BrushNumber final : public QSpinBox {
public:
    explicit BrushNumber(BrushMenu* menu = nullptr, bool live = false) : menu_(menu)
    {
        setKeyboardTracking(live);
        if (menu) connect(menu, &QMenu::aboutToHide, this, [this] { submit(); });
    }

protected:
    QValidator::State validate(QString& text, int& pos) const override
    {
        // La validation native retire les espaces à la frappe et transformerait « 8 30 » en « 830 ».
        QString copy = text;
        int cursor = pos;
        return QSpinBox::validate(copy, cursor) == QValidator::Acceptable ? QValidator::Acceptable : QValidator::Intermediate;
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        submit();
        QSpinBox::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            if (submit()) {
                if (menu_) menu_->close();
                else if (qobject_cast<QDialog*>(window())) event->ignore(); // le bouton par défaut de la boîte
                else clearFocus();
            }
            return;
        }
        QSpinBox::keyPressEvent(event);
    }

private:
    BrushMenu* menu_;

    bool submit()
    {
        if (!lineEdit()->isModified()) return true;
        const QString input = cleanText().trimmed();
        lineEdit()->setModified(false);
        if (menu_ && menu_->cancelling) {
            setValue(value());
            return true;
        }
        bool ok = false;
        const double typed = std::trunc(QString(input).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok));
        ok = ok && std::isfinite(typed);
        const int entered = ok ? static_cast<int>(std::clamp(typed, double(minimum()), double(maximum()))) : value();
        setValue(entered);
        if (ok && typed == entered) return true;
        const auto message = ok
            ? QCoreApplication::translate("OptionsBar", "Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.")
            : QCoreApplication::translate("OptionsBar", "Saisie numérique incorrecte. Un entier compris entre %1 et %2 est requis. La dernière valeur valide a été rétablie.");
        QTimer::singleShot(0, this, [this, ok, text = message.arg(minimum()).arg(maximum())] {
            if (!ok && menu_) menu_->close();
            auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("Imagine"), text, QMessageBox::Ok, window());
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->setObjectName(QStringLiteral("brushEntryWarning"));
            // Une deuxième fenêtre de type Popup conserve le sélecteur sous l’avertissement.
            if (ok && menu_ && menu_->isVisible()) box->setWindowFlags(Qt::Popup);
            box->open();
        });
        return false;
    }
};
} // namespace

QSpinBox* newBrushNumber(bool live) { return new BrushNumber(nullptr, live); }

// Retirer n’a qu’une taille et une glissière, sans bibliothèque ni dureté (PhotoCraft #12547).
QSpinBox* OptionsBar::removeSizeField()
{
    auto* box = new BrushNumber;
    box->setObjectName(QStringLiteral("removeSize"));
    box->setRange(1, 5000);
    box->setSuffix(tr(" px"));
    box->setButtonSymbols(QAbstractSpinBox::NoButtons);
    box->setToolTip(tr("Définir la taille de la forme"));
    box->setAccessibleName(tr("Taille"));
    auto* field = box->findChild<QLineEdit*>();
    auto* arrow = field->addAction(icons::get(QStringLiteral("chevron-down")), QLineEdit::TrailingPosition);
    arrow->setText(tr("Curseur"));
    arrow->setObjectName(QStringLiteral("removeSizeArrow"));
    box->setFixedWidth(box->sizeHint().width() + 26);
    auto* menu = new QMenu(box);
    auto* action = new QWidgetAction(menu);
    auto* slider = new ScaledSlider(TrackScale::BrushSize);
    slider->setRange(1, 5000);
    slider->setMinimumWidth(210);
    slider->setAccessibleName(box->accessibleName());
    action->setDefaultWidget(slider);
    menu->addAction(action);
    connect(arrow, &QAction::triggered, menu, [box, menu, slider] {
        slider->setValue(box->value());
        menu->popup(box->mapToGlobal(QPoint(0, box->height())));
    });
    connect(slider, &QSlider::valueChanged, box, &QSpinBox::setValue);
    connect(slider, &QSlider::sliderReleased, menu, &QMenu::close);
    return box;
}

bool OptionsBar::popupBrushPreset(QPoint globalPos)
{
    // Une barre trop étroite peut masquer la page active. Le clic dans le canevas reste disponible.
    auto* button = stack_->currentWidget()->findChild<QToolButton*>(QStringLiteral("brushPresetButton"));
    if (!button) return false;
    auto* menu = static_cast<BrushMenu*>(button->menu());
    if (menu->isVisible()) menu->close();
    else menu->openAt(globalPos);
    return true;
}

// Sélecteur de forme prédéfinie : aperçu de la taille, menu avec Taille et Dureté
QToolButton* OptionsBar::presetButton(QSlider** size, QSlider** hardness)
{
    auto* preset = new QToolButton;
    preset->setObjectName(QStringLiteral("brushPresetButton"));
    preset->setToolTip(tr("Sélecteur de formes prédéfinies"));
    preset->setPopupMode(QToolButton::InstantPopup);
    preset->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    // La pointe elle-même : forme, dureté, angle et arrondi (PhotoCraft #8936)
    preset->setIconSize({22, 22});
    styleSyncs_.push_back([this, preset, shown = img::BrushSettings{.size = 0}, ink = QColor()]() mutable {
        const img::BrushSettings& b = tools_->activeBrush();
        const QColor text = preset->palette().color(QPalette::ButtonText);
        const bool aliased = tools_->tool == Tool::Pencil || b.aliased;
        const float size = std::min(b.size, 18.f); // plus grande, la vignette ne change pas
        if (shown.size == size && shown.hardness == b.hardness && shown.angle == b.angle && shown.roundness == b.roundness && shown.tip == b.tip &&
            shown.aliased == aliased && ink == text) return;
        shown = img::BrushSettings{.size = size, .hardness = b.hardness, .pressureSize = false, .aliased = aliased, .angle = b.angle, .roundness = b.roundness};
        shown.tip = b.tip;
        ink = text;
        preset->setIcon(brushTipThumbnail(shown, 22, ink));
    });
    auto* menu = new BrushMenu(preset);
    auto* popup = new QWidget;
    auto* grid = new QGridLayout(popup);
    grid->setContentsMargins(8, 8, 8, 8);
    grid->setVerticalSpacing(4);
    const auto slider = [&](int rowIndex, const QString& label, int min, int max, const QString& suffix) {
        auto* s = new ScaledSlider(max == 5000 ? TrackScale::BrushSize : TrackScale::Linear);
        auto* spin = new BrushNumber(menu);
        s->setRange(min, max);
        s->setMinimumWidth(150);
        spin->setObjectName(rowIndex ? QStringLiteral("brushPresetHardness") : QStringLiteral("brushPresetSize"));
        spin->setRange(min, max);
        spin->setSuffix(suffix);
        connect(s, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, s, &QSlider::setValue);
        s->setToolTip(rowIndex ? tr("Définir la dureté de la forme") : tr("Définir la taille de la forme"));
        spin->setToolTip(s->toolTip());
        s->setObjectName(spin->objectName() + QStringLiteral("Slider"));
        grid->addWidget(new QLabel(label), rowIndex, 1);
        grid->addWidget(spin, rowIndex, 3);
        grid->addWidget(s, rowIndex + 1, 1, 1, 3);
        return s;
    };
    *size = slider(0, tr("Taille :"), 1, 5000, tr(" px"));
    *hardness = slider(2, tr("Dureté :"), 0, 100, QStringLiteral(" %"));
    auto* tip = new TipEllipse;
    tip->setObjectName(QStringLiteral("brushTipEllipse"));
    grid->addWidget(tip, 0, 0, 4, 1, Qt::AlignTop);
    connect(tip, &TipEllipse::edited, this, [this](double degrees, double roundness) {
        tools_->activeBrush().angle = static_cast<float>(degrees);
        tools_->activeBrush().roundness = static_cast<float>(roundness);
        refresh();
        emit changed();
    });
    // Une pointe échantillonnée a sa taille d'origine, et pas de dureté : la rangée reste, grisée et vide (PhotoCraft #25078)
    auto* original = new QToolButton;
    original->setObjectName(QStringLiteral("brushOriginalSize"));
    original->setAutoRaise(true);
    original->setIcon(icons::get(QStringLiteral("rotate-ccw")));
    original->setToolTip(tr("Rétablir la taille d'origine"));
    original->setAccessibleName(original->toolTip());
    grid->addWidget(original, 0, 2);
    const auto ownSize = [this] {
        const auto& sampled = tools_->activeBrush().tip;
        return sampled ? std::clamp(std::max(sampled->width, sampled->height), 1, 5000) : 0;
    };
    connect(original, &QToolButton::clicked, this, [ownSize, s = *size] {
        if (const int own = ownSize()) s->setValue(own);
    });
    connect(*size, &QSlider::valueChanged, original, [original, ownSize](int value) { original->setEnabled(value != ownSize()); });
    auto* hardnessTrack = static_cast<ScaledSlider*>(*hardness);
    auto* hardnessField = popup->findChild<QSpinBox*>(QStringLiteral("brushPresetHardness"));
    styleSyncs_.push_back([this, tip, original, ownSize, hardnessTrack, hardnessField] {
        const img::BrushSettings& b = tools_->activeBrush();
        tip->setTip(std::lround(b.angle), b.roundness);
        const int own = ownSize();
        original->setVisible(own > 0);
        original->setEnabled(std::lround(b.size) != own);
        const QSignalBlocker block(hardnessField);
        hardnessField->setSpecialValueText(own ? QStringLiteral(" ") : QString());
        hardnessField->setSuffix(own ? QString() : QStringLiteral(" %"));
        hardnessField->setValue(own ? 0 : hardnessTrack->value()); // la dureté gardée reste celle du curseur
        hardnessField->setEnabled(own == 0);
        hardnessTrack->setEnabled(own == 0);
        hardnessTrack->setBlank(own > 0);
    });
    // Les formes prédéfinies, sous la taille et la dureté, comme dans Photoshop
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("brushPresetSearch"));
    search->setPlaceholderText(tr("Rechercher une forme"));
    search->setClearButtonEnabled(true);
    auto* list = new QTreeWidget;
    list->setObjectName(QStringLiteral("brushPresetList"));
    list->setHeaderHidden(true);
    list->setIconSize(QSize(84, 22));
    list->setIndentation(12);
    list->setMinimumSize(160, 115);
    connect(search, &QLineEdit::textChanged, list, [list](const QString& text) { searchBrushList(list, text, true); });
    fillBrushPresetList(list, 120, 30);
    connect(&BrushLibrary::instance(), &BrushLibrary::changed, list, [list] { fillBrushPresetList(list, 120, 30); });
    auto* gear = new QToolButton;
    gear->setAutoRaise(true);
    gear->setIcon(icons::get(QStringLiteral("settings")));
    gear->setToolTip(tr("Options des formes prédéfinies"));
    gear->setObjectName(QStringLiteral("brushPresetGear"));
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* library = new QMenu(gear);
    gear->setMenu(library);
    grid->addWidget(gear, 0, 4);
    grid->addWidget(search, 4, 0, 1, 5);
    // Les dernières formes employées, avec leur taille ; un clic les reprend, et revient à leur outil (PhotoCraft #11884, #25077)
    auto* recents = new RecentRow;
    recents->setObjectName(QStringLiteral("brushRecents"));
    recents->setAccessibleName(tr("Formes récentes"));
    auto* line = new QHBoxLayout(recents);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(2);
    std::array<QToolButton*, ToolState::kRecentBrushes> tiles;
    for (auto*& tile : tiles) {
        tile = new QToolButton;
        tile->setObjectName(QStringLiteral("brushRecent"));
        tile->setAutoRaise(true);
        tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        tile->setIconSize(QSize(26, 26));
        tile->setMinimumWidth(22);
        tile->setMaximumWidth(44);
        tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        line->addWidget(tile, 1);
    }
    line->addStretch();
    grid->addWidget(recents, 5, 0, 1, 5);
    const auto fillRecents = [this, tiles] {
        const BrushLibrary& lib = BrushLibrary::instance();
        bool any = false;
        for (size_t i = 0; i < tiles.size(); ++i) {
            const auto* r = i < tools_->recentBrushes.size() ? &tools_->recentBrushes[i] : nullptr;
            const int index = r ? lib.indexOf(r->name, r->rank) : -1;
            tiles[i]->setVisible(index >= 0);
            if (index < 0) continue;
            any = true;
            tiles[i]->setIcon(lib.thumbnail(index, 120, 30).pixmap(QSize(120, 30), 1).copy(0, 0, 30, 30)); // la pointe seule
            tiles[i]->setText(QString::number(std::lround(r->size)));
            tiles[i]->setToolTip(tr("%1 (%2)").arg(QString::fromStdString(r->name), toolName(r->tool)));
            tiles[i]->setAccessibleName(tiles[i]->toolTip());
        }
        return any;
    };
    // Une rangée absente à l'ouverture n'apparaît pas sous le pointeur : la liste ne bouge pas pendant un double-clic
    styleSyncs_.push_back([menu, recents, fillRecents] {
        if (menu->isVisible() && recents->isVisible()) fillRecents();
    });
    recents->hovered = [this, fillRecents](bool on) {
        if (on) tools_->holdRecentBrushes = true;
        else {
            tools_->releaseRecentBrushes();
            fillRecents();
        }
    };
    connect(menu, &QMenu::aboutToHide, this, [this] { tools_->releaseRecentBrushes(); });
    grid->addWidget(list, 6, 0, 1, 5);
    // Sans liste pour les outils à forme ronde : Pas, Angle, Arrondi et pilotage de la taille (PhotoCraft #11910, #11931,
    // #12107, #12928) ; le Pinceau de sélection n'a que la taille et la dureté
    auto* compact = new QWidget;
    compact->setObjectName(QStringLiteral("compactBrush"));
    auto* rows = new QFormLayout(compact);
    rows->setContentsMargins(0, 0, 0, 0);
    const auto number = [&](const char* name, const QString& label, int min, int max, const QString& suffix) {
        auto* box = new BrushNumber(menu);
        box->setObjectName(QLatin1String(name));
        box->setRange(min, max);
        box->setSuffix(suffix);
        rows->addRow(label, box);
        return box;
    };
    QSpinBox* spacing = number("compactSpacing", tr("Pas :"), 1, 1000, QStringLiteral(" %"));
    QSpinBox* angle = number("compactAngle", tr("Angle :"), -180, 180, QStringLiteral("°"));
    QSpinBox* roundness = number("compactRoundness", tr("Arrondi :"), 1, 100, QStringLiteral(" %"));
    auto* control = new QComboBox;
    control->setObjectName(QStringLiteral("compactSize"));
    control->addItem(tr("Désactivé"), static_cast<int>(img::BrushControl::Off));
    control->addItem(tr("Pression de la plume"), static_cast<int>(img::BrushControl::PenPressure));
    control->addItem(tr("Molette du stylet"), static_cast<int>(img::BrushControl::StylusWheel));
    auto* sizeControl = new QHBoxLayout;
    auto* warning = new QLabel;
    warning->setObjectName(QStringLiteral("compactPressureWarning"));
    warning->setPixmap(icons::get(QStringLiteral("triangle-alert")).pixmap(16, 16));
    warning->setToolTip(tr("Le contrôle par la pression de la plume nécessite une tablette sensible à la pression."));
    warning->setAccessibleName(warning->toolTip());
    sizeControl->addWidget(control, 1);
    sizeControl->addWidget(warning);
    rows->addRow(tr("Taille :"), sizeControl);
    const auto showWarning = [control, warning] {
        warning->setVisible(control->currentData().toInt() != int(img::BrushControl::Off)); // pression ou molette (PhotoCraft #18059)
    };
    connect(control, &QComboBox::currentIndexChanged, warning, showWarning);
    grid->addWidget(compact, 7, 0, 1, 4);
    connect(library, &QMenu::aboutToShow, list, [this, list, library, search, recents, fillRecents] {
        library->clear();
        BrushesPanel::fillLibraryMenu(*library, list, tools_, this);
        library->addSeparator();
        const auto part = [&](const QString& text, const char* name, const char* key, std::function<void(bool)> show) {
            QAction* a = library->addAction(text);
            a->setObjectName(QLatin1String(name));
            a->setCheckable(true);
            a->setChecked(QSettings().value(QLatin1String(key), true).toBool());
            connect(a, &QAction::toggled, a, [key, show](bool on) {
                QSettings().setValue(QLatin1String(key), on);
                show(on);
            });
        };
        part(tr("Afficher la barre de recherche"), "brushesShowSearch", kPickerSearch, [search](bool on) {
            search->clear();
            search->setVisible(on);
        });
        part(tr("Afficher les formes récentes"), "brushesShowRecents", kPickerRecents, [recents, fillRecents](bool on) { recents->setVisible(fillRecents() && on); });
    });
    connect(library, &QMenu::triggered, menu, [menu](QAction* a) {
        if (!a->isCheckable()) menu->close(); // les cases laissent le sélecteur ouvert
    });
    const auto edit = [this](auto change) {
        return [this, change] {
            if (syncing_) return;
            change(tools_->activeBrush());
            refresh();
            emit changed();
        };
    };
    connect(spacing, &QSpinBox::valueChanged, this, edit([spacing](img::BrushSettings& b) { b.spacing = static_cast<float>(spacing->value()) / 100; }));
    connect(angle, &QSpinBox::valueChanged, this, edit([angle](img::BrushSettings& b) { b.angle = static_cast<float>(angle->value()); }));
    connect(roundness, &QSpinBox::valueChanged, this, edit([roundness](img::BrushSettings& b) { b.roundness = static_cast<float>(roundness->value()) / 100; }));
    connect(control, &QComboBox::currentIndexChanged, this, edit([control](img::BrushSettings& b) {
        b.shapeDynamics.size.control = static_cast<img::BrushControl>(control->currentData().toInt());
        if (b.shapeDynamics.size.control != img::BrushControl::Off) b.shapeDynamics.enabled = true;
    }));
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(popup);
    menu->addAction(action);
    // Le bord droit l'élargit, le bord bas l'agrandit ; la taille est retenue (#26408)
    auto* resizer = new PopupResizer(menu, action, popup, QStringLiteral("brushes/pickerSize"), QSize(278, 358), QSize(200, 220));
    // Ce qu'Échap rend : l'outil tel qu'il est maintenant
    const auto remember = [this, menu, list] {
        const Tool t = tools_->tool;
        const auto initial = tools_->brushPreset();
        const int rank = tools_->brushPresetRank(t);
        markBrushPreset(list, initial, rank);
        const QPersistentModelIndex selected(list->currentIndex());
        menu->restore = [this, list, t, initial, rank, selected, saved = tools_->activeBrush(), toolPreset = tools_->toolPreset, mode = tools_->eraserMode] {
            if (tools_->tool != t) return;
            if (t == Tool::Eraser && mode != std::exchange(tools_->eraserMode, mode)) ++tools_->lineBreaks;
            tools_->activeBrush() = saved;
            if (initial.empty()) tools_->brushPresets.erase(t);
            else tools_->brushPresets[t] = initial;
            tools_->brushRanks[t] = rank;
            tools_->toolPreset = toolPreset;
            list->setCurrentIndex(selected);
            refresh();
            emit changed();
        };
    };
    connect(menu, &QMenu::aboutToShow, list, [=, this] {
        const Tool t = tools_->tool;
        const bool small = t == Tool::Healing || t == Tool::SpotHealing || t == Tool::QuickSelection || t == Tool::BackgroundEraser || t == Tool::ColorReplacement;
        const bool full = !small && t != Tool::SelectionBrush;
        list->setVisible(full);
        gear->setVisible(full);
        tip->setVisible(full); // les outils à forme ronde ont leurs champs Angle et Arrondi
        search->setVisible(full && QSettings().value(QLatin1String(kPickerSearch), true).toBool());
        search->clear();
        tools_->noteRecentBrush();
        recents->setVisible(full && fillRecents() && QSettings().value(QLatin1String(kPickerRecents), true).toBool());
        compact->setVisible(small);
        remember();
        const QScopedValueRollback<bool> hold(syncing_, true);
        const img::BrushSettings& b = tools_->activeBrush();
        spacing->setValue(static_cast<int>(std::lround(b.spacing * 100)));
        angle->setValue(static_cast<int>(std::lround(b.angle)));
        roundness->setMinimum(t == Tool::Healing ? 0 : 1);
        roundness->setValue(static_cast<int>(std::lround(b.roundness * 100)));
        const int at = b.shapeDynamics.enabled ? control->findData(static_cast<int>(b.shapeDynamics.size.control)) : 0;
        control->setCurrentIndex(std::max(0, at));
        showWarning();
        resizer->setEnabled(full);
        if (full) resizer->restore();
        else {
            popup->setMinimumSize(0, 0);
            popup->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            popup->adjustSize();
        }
    });
    connect(list, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant index = item->data(0, Qt::UserRole);
        if (index.isValid()) emit brushPresetChosen(index.toInt());
    });
    for (size_t i = 0; i < tiles.size(); ++i)
        connect(tiles[i], &QToolButton::clicked, this, [this, menu, remember, i] {
            const Tool before = tools_->tool;
            const QPoint at = menu->pos();
            emit recentBrushChosen(static_cast<int>(i));
            if (tools_->tool == before) return remember(); // Échap garde la forme récente choisie
            menu->close();
            QTimer::singleShot(0, this, [this, at] { popupBrushPreset(at - QPoint(8, 0)); }); // le sélecteur du nouvel outil, à la même place
        });
    connect(list, &QTreeWidget::itemDoubleClicked, menu, [menu](QTreeWidgetItem* item) {
        if (item->data(0, Qt::UserRole).isValid()) menu->close();
    });
    preset->setMenu(menu);
    menu->watch(popup);
    return preset;
}
