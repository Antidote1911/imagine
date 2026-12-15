#include "typetaskbar.h"

#include "colorpicker.h"
#include "icons.h"
#include "textrender.h"
#include "toolstate.h"

#include <QAbstractItemView>
#include <QBoxLayout>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontComboBox>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace {

QToolButton* barButton(const char* icon, const QString& tip)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFixedSize(28, 26);
    return b;
}

QFrame* divider()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::VLine);
    f->setFixedWidth(9);
    f->setStyleSheet(QStringLiteral("color: #4a4a4f;"));
    return f;
}

constexpr int kGap = 12;   // entre le texte et la barre
constexpr int kMargin = 6; // entre la barre et les bords de la vue

} // namespace

TypeTaskBar::TypeTaskBar(ToolState* tools, QWidget* parent) : QFrame(parent), tools_(tools)
{
    setObjectName(QStringLiteral("typeTaskBar"));
    setAccessibleName(tr("Barre des tâches contextuelle"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#typeTaskBar { background: #2b2b2f; border: 1px solid #45454b; border-radius: 6px; }"));
    setCursor(Qt::ArrowCursor);
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(4, 4, 6, 4);
    l->setSpacing(4);

    // 1. La poignée : glisser pour déplacer la barre
    auto* grip = new QLabel;
    grip->setObjectName(QStringLiteral("typeTaskBarGrip"));
    grip->setPixmap(icons::get(QStringLiteral("grip-vertical")).pixmap(16, 16));
    grip->setToolTip(tr("Déplacer la barre"));
    grip->setCursor(Qt::SizeAllCursor);
    grip->installEventFilter(this);
    grip_ = grip;
    l->addWidget(grip);

    // 2. La famille de polices
    family_ = new QFontComboBox;
    family_->setObjectName(QStringLiteral("typeTaskBarFamily"));
    family_->setToolTip(tr("Définir la famille de polices"));
    family_->setFixedWidth(180);
    family_->view()->setMinimumWidth(300);
    l->addWidget(family_);
    connect(family_, &QFontComboBox::currentFontChanged, this, [this](const QFont& f) {
        if (syncing_) return;
        tools_->setTextFamily(f.family());
        emit changed();
    });
    // Polices différentes : choisir celle du premier caractère ne change pas la police de la liste
    connect(family_, &QFontComboBox::activated, this, [this] {
        if (!tools_->mixedText(img::CharPatch::Family)) return;
        tools_->setTextFamily(family_->currentText());
        emit changed();
    });

    // 3. Le corps, en points
    size_ = new QDoubleSpinBox;
    size_->setObjectName(QStringLiteral("typeTaskBarSize"));
    size_->setToolTip(tr("Définir le corps de la police"));
    size_->setRange(0, 1296); // 0,01 à 1 296 dans Photoshop ; 0 : des corps différents, le champ est vide
    size_->setSpecialValueText(QStringLiteral(" "));
    size_->setDecimals(1);
    size_->setSuffix(tr(" pt"));
    size_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    size_->setKeyboardTracking(false);
    size_->setFixedWidth(78);
    l->addWidget(size_);
    connect(size_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (syncing_ || v <= 0) return; // 0 : champ vide
        tools_->setTextSize(v);
        emit changed();
    });
    l->addWidget(divider());

    // 4. La couleur du texte
    color_ = new QToolButton;
    color_->setObjectName(QStringLiteral("typeTaskBarColor"));
    color_->setToolTip(tr("Définir la couleur du texte"));
    color_->setFixedSize(26, 22);
    l->addWidget(color_);
    connect(color_, &QToolButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(tools_->textColor(), window(), tr("Sélecteur de couleurs (couleur du texte)"));
        if (!c.isValid()) return;
        tools_->setTextColor(c);
        refresh();
        emit changed();
    });
    l->addWidget(divider());

    // 5. Les trois alignements
    const char* alignIcons[3] = {"text-align-start", "text-align-center", "text-align-end"};
    for (int i = 0; i < 3; ++i) {
        align_[i] = barButton(alignIcons[i], QString());
        align_[i]->setObjectName(QStringLiteral("typeTaskBarAlign%1").arg(i));
        align_[i]->setCheckable(true);
        connect(align_[i], &QToolButton::clicked, this, [this, i] {
            tools_->text.align = static_cast<img::TextContent::Align>(i);
            tools_->text.justify = img::TextContent::Justify::None; // un alignement simple retire la justification
            refresh();
            emit changed();
        });
        l->addWidget(align_[i]);
    }
    l->addWidget(divider());

    // 6. Créer un texte déformé
    QToolButton* warp = barButton("spline", tr("Créer un texte déformé"));
    warp->setObjectName(QStringLiteral("typeTaskBarWarp"));
    connect(warp, &QToolButton::clicked, this, &TypeTaskBar::warpRequested);
    l->addWidget(warp);

    // 7. Le menu ⋯
    QToolButton* more = barButton("ellipsis", tr("Plus d'options"));
    more->setObjectName(QStringLiteral("typeTaskBarMore"));
    more->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(more);
    menu->setObjectName(QStringLiteral("typeTaskBarMenu"));
    menu->addAction(tr("Masquer la barre"), this, &TypeTaskBar::hideRequested);
    QAction* reset = menu->addAction(tr("Réinitialiser la position de la barre"), this, &TypeTaskBar::resetPosition);
    QAction* pin = menu->addAction(tr("Épingler la position de la barre"));
    pin->setCheckable(true);
    connect(pin, &QAction::toggled, this, [this](bool on) {
        pinned_ = on;
        emit pinnedChanged(on);
    });
    connect(menu, &QMenu::aboutToShow, this, [this, reset, pin] {
        reset->setEnabled(custom_);
        const QSignalBlocker b(pin);
        pin->setChecked(pinned_);
    });
    more->setMenu(menu);
    l->addWidget(more);

    adjustSize();
    refresh();
}

void TypeTaskBar::refresh()
{
    const img::TextContent& t = tools_->text;
    syncing_ = true;
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    if (!family_->hasFocus()) {
        if (family_->currentFont().family() != family) family_->setCurrentFont(QFont(family));
        if (const QString shown = tools_->mixedText(img::CharPatch::Family) ? QString() : family; family_->currentText() != shown) family_->setEditText(shown);
    }
    const double size = tools_->mixedText(img::CharPatch::Size) ? 0 : t.size;
    if (!size_->hasFocus() && std::abs(size_->value() - size) > 1e-3) size_->setValue(size);
    const QColor c = QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
    const QString sheet = QStringLiteral("QToolButton { background: %1; border: 1px solid #222; border-radius: 2px; }").arg(c.name());
    if (color_->styleSheet() != sheet) color_->setStyleSheet(sheet);
    color_->setText(tools_->mixedText(img::CharPatch::Color) ? QStringLiteral("?") : QString()); // couleurs différentes
    // Texte vertical : en haut, au centre, en bas
    const bool vertical = t.vertical || tools_->tool == Tool::VerticalType || tools_->tool == Tool::VerticalTypeMask;
    const QString tips[3] = {vertical ? tr("Aligner le texte en haut") : tr("Aligner le texte à gauche"), tr("Centrer le texte"),
                             vertical ? tr("Aligner le texte en bas") : tr("Aligner le texte à droite")};
    for (int i = 0; i < 3; ++i) {
        align_[i]->setChecked(t.justify == img::TextContent::Justify::None && static_cast<int>(t.align) == i);
        if (align_[i]->toolTip() != tips[i]) {
            align_[i]->setToolTip(tips[i]);
            const char* name = i == 0 ? "text-align-start" : i == 1 ? "text-align-center" : "text-align-end";
            const QPixmap px = icons::get(QLatin1String(name)).pixmap(18, 18);
            align_[i]->setIcon(vertical ? QIcon(px.transformed(QTransform().rotate(90))) : icons::get(QLatin1String(name)));
        }
    }
    syncing_ = false;
}

void TypeTaskBar::place(QRectF anchor, QSize view, std::pair<const void*, int> context)
{
    if (context != context_) {
        context_ = context;
        if (!pinned_) custom_ = false; // un autre texte : la barre revient sous lui
    }
    anchor_ = anchor;
    view_ = view;
    const QSize s = sizeHint().expandedTo(minimumSizeHint());
    if (size() != s) resize(s);
    QPoint p;
    if (custom_) {
        p = customPos_;
    } else {
        // Sous le texte, centrée ; au-dessus quand la place manque en bas
        p = QPoint(static_cast<int>(std::lround(anchor.center().x() - s.width() / 2.0)), static_cast<int>(std::lround(anchor.bottom())) + kGap);
        if (p.y() + s.height() > view.height() - kMargin && anchor.top() - kGap - s.height() >= kMargin)
            p.setY(static_cast<int>(std::lround(anchor.top())) - kGap - s.height());
    }
    // Toujours dans la vue
    p.setX(std::clamp(p.x(), kMargin, std::max(kMargin, view.width() - s.width() - kMargin)));
    p.setY(std::clamp(p.y(), kMargin, std::max(kMargin, view.height() - s.height() - kMargin)));
    if (pos() != p) move(p);
}

void TypeTaskBar::resetPosition()
{
    custom_ = false;
    if (pinned_) {
        pinned_ = false;
        emit pinnedChanged(false);
    }
    place(anchor_, view_, context_);
}

bool TypeTaskBar::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == grip_) {
        if (e->type() == QEvent::MouseButtonPress) {
            auto* m = static_cast<QMouseEvent*>(e);
            if (m->button() == Qt::LeftButton) {
                dragging_ = true;
                dragStart_ = m->globalPosition().toPoint();
                dragOrigin_ = pos();
                return true;
            }
        } else if (e->type() == QEvent::MouseMove && dragging_) {
            auto* m = static_cast<QMouseEvent*>(e);
            custom_ = true;
            customPos_ = dragOrigin_ + (m->globalPosition().toPoint() - dragStart_);
            move(customPos_);
            return true;
        } else if (e->type() == QEvent::MouseButtonRelease && dragging_) {
            dragging_ = false;
            return true;
        }
    }
    return QFrame::eventFilter(watched, e);
}
