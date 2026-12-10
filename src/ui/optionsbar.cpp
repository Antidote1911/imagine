#include "optionsbar.h"

#include "icons.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QWidgetAction>

#include <cmath>

namespace {

QHBoxLayout* row(QWidget* page)
{
    auto* l = new QHBoxLayout(page);
    l->setContentsMargins(4, 0, 4, 0);
    l->setSpacing(6);
    return l;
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

QSpinBox* percent(int value, bool enabled = true)
{
    auto* s = new QSpinBox;
    s->setRange(1, 100);
    s->setValue(value);
    s->setSuffix(QStringLiteral(" %"));
    s->setEnabled(enabled);
    s->setFixedWidth(64);
    return s;
}

QComboBox* fixedCombo(const QStringList& items)
{
    auto* c = new QComboBox;
    c->addItems(items);
    c->setEnabled(false); // pas encore fait
    return c;
}

QCheckBox* fixedCheck(const QString& text)
{
    auto* c = new QCheckBox(text);
    c->setEnabled(false); // pas encore fait
    return c;
}

QFrame* separator()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::VLine);
    f->setStyleSheet(QStringLiteral("color: #1c1c1e;"));
    return f;
}

} // namespace

OptionsBar::OptionsBar(ToolState* tools, QWidget* parent) : QToolBar(tr("Options"), parent), tools_(tools)
{
    setObjectName(QStringLiteral("options"));
    setMovable(false);
    setFixedHeight(36);

    toolIcon_ = iconButton("brush", tr("Sélecteur d'outils prédéfinis"), false);
    addWidget(toolIcon_);
    addWidget(separator());

    stack_ = new QStackedWidget;
    stack_->addWidget(brushPage(brush_, &tools_->brush, false));
    stack_->addWidget(brushPage(eraser_, &tools_->eraser, true));
    stack_->addWidget(eyedropper_ = eyedropperPage());
    stack_->addWidget(hand_ = viewPage(false));
    stack_->addWidget(zoom_ = viewPage(true));
    stack_->addWidget(empty_ = new QWidget);
    addWidget(stack_);
    refresh();
}

QWidget* OptionsBar::brushPage(BrushPage& page, img::BrushSettings* settings, bool eraser)
{
    page.settings = settings;
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);

    // Sélecteur de forme prédéfinie : aperçu de la taille, menu avec Taille et Dureté
    page.preset = new QToolButton;
    page.preset->setToolTip(tr("Sélecteur de formes prédéfinies"));
    page.preset->setPopupMode(QToolButton::InstantPopup);
    page.preset->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    page.preset->setIcon(icons::get(QStringLiteral("circle")));
    auto* popup = new QWidget;
    auto* grid = new QGridLayout(popup);
    const auto slider = [&](int rowIndex, const QString& label, int min, int max, const QString& suffix) {
        auto* s = new QSlider(Qt::Horizontal);
        auto* spin = new QSpinBox;
        s->setRange(min, max);
        s->setMinimumWidth(220);
        spin->setRange(min, max);
        spin->setSuffix(suffix);
        connect(s, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, s, &QSlider::setValue);
        grid->addWidget(new QLabel(label), rowIndex, 0);
        grid->addWidget(spin, rowIndex, 1);
        grid->addWidget(s, rowIndex + 1, 0, 1, 2);
        return s;
    };
    page.size = slider(0, tr("Epaisseur :"), 1, 5000, tr(" px"));
    page.hardness = slider(2, tr("Dureté :"), 0, 100, QStringLiteral(" %"));
    auto* menu = new QMenu(page.preset);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(popup);
    menu->addAction(action);
    page.preset->setMenu(menu);
    l->addWidget(page.preset);
    l->addWidget(iconButton("settings", tr("Afficher ou masquer le panneau Paramètres de forme"), false));

    l->addWidget(new QLabel(tr("Mode :")));
    l->addWidget(fixedCombo(eraser ? QStringList{tr("Pinceau"), tr("Crayon"), tr("Carré")} : QStringList{tr("Normal")}));
    l->addWidget(new QLabel(tr("Opacité :")));
    l->addWidget(page.opacity = percent(100));
    l->addWidget(iconButton("pen", tr("Toujours utiliser la pression pour l'opacité"), false));
    l->addWidget(new QLabel(tr("Flux :")));
    l->addWidget(page.flow = percent(100));
    l->addWidget(iconButton("spray-can", tr("Activer l'effet de style aérographe"), false));
    l->addWidget(new QLabel(tr("Lissage :")));
    l->addWidget(percent(10, false));
    l->addWidget(iconButton("settings", tr("Options de lissage"), false));
    if (eraser) l->addWidget(fixedCheck(tr("Effacer de l'historique")));
    page.pressureSize = iconButton("pen", tr("Toujours utiliser la pression pour la taille"), true);
    page.pressureSize->setCheckable(true);
    l->addWidget(page.pressureSize);
    l->addWidget(iconButton("flip-horizontal-2", tr("Définir les options de symétrie pour la peinture"), false));
    l->addStretch();

    const auto apply = [this, &page] {
        if (syncing_) return;
        page.settings->size = static_cast<float>(page.size->value());
        page.settings->hardness = page.hardness->value() / 100.0f;
        page.settings->opacity = page.opacity->value() / 100.0f;
        page.settings->flow = page.flow->value() / 100.0f;
        page.settings->pressureSize = page.pressureSize->isChecked();
        page.preset->setText(QString::number(page.size->value()));
        emit changed();
    };
    connect(page.size, &QSlider::valueChanged, this, apply);
    connect(page.hardness, &QSlider::valueChanged, this, apply);
    connect(page.opacity, &QSpinBox::valueChanged, this, apply);
    connect(page.flow, &QSpinBox::valueChanged, this, apply);
    connect(page.pressureSize, &QToolButton::toggled, this, apply);
    return w;
}

QWidget* OptionsBar::eyedropperPage()
{
    auto* w = new QWidget;
    QHBoxLayout* l = row(w);
    l->addWidget(new QLabel(tr("Taille :")));
    l->addWidget(fixedCombo({tr("Echantillon ponctuel")}));
    l->addWidget(new QLabel(tr("Echantillon :")));
    l->addWidget(fixedCombo({tr("Tous les calques")}));
    l->addWidget(fixedCheck(tr("Afficher le cercle d'échantillonnage")));
    l->addStretch();
    return w;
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
        l->addWidget(fixedCheck(tr("Redimensionner les fenêtres")));
        l->addWidget(fixedCheck(tr("Zoom toutes fenêtres")));
        l->addWidget(fixedCheck(tr("Zoom dynamique")));
    } else {
        l->addWidget(fixedCheck(tr("Défilement de toutes les fenêtres")));
    }
    auto* actual = new QPushButton(QStringLiteral("100 %"));
    auto* fit = new QPushButton(tr("Taille écran"));
    auto* fill = new QPushButton(tr("Plein écran"));
    fill->setEnabled(false); // pas encore fait
    connect(actual, &QPushButton::clicked, this, &OptionsBar::zoomActualRequested);
    connect(fit, &QPushButton::clicked, this, &OptionsBar::fitOnScreenRequested);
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
}

void OptionsBar::refresh()
{
    syncing_ = true;
    syncBrush(brush_);
    syncBrush(eraser_);
    (tools_->zoomOut ? zoomOut_ : zoomIn_)->setChecked(true);
    syncing_ = false;

    toolIcon_->setIcon(icons::get(QLatin1String(toolInfo(tools_->tool).icon)));
    switch (tools_->tool) {
    case Tool::Brush: stack_->setCurrentIndex(0); break;
    case Tool::Eraser: stack_->setCurrentIndex(1); break;
    case Tool::Eyedropper: stack_->setCurrentWidget(eyedropper_); break;
    case Tool::Hand: stack_->setCurrentWidget(hand_); break;
    case Tool::Zoom: stack_->setCurrentWidget(zoom_); break;
    default: stack_->setCurrentWidget(empty_); break;
    }
}
