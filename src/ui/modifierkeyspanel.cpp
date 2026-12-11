#include "modifierkeyspanel.h"

#include "canvaswidget.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QInputEvent>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QToolButton* key(const QString& label, const char* name)
{
    auto* b = new QToolButton;
    b->setText(label);
    b->setCheckable(true);
    b->setObjectName(QLatin1String(name));
    b->setMinimumSize(56, 40);
    b->setToolTip(QObject::tr("Garder la touche %1 enfoncée").arg(label));
    return b;
}

} // namespace

ModifierKeysPanel::ModifierKeysPanel(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("modifierKeysPanel"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(8, 8, 8, 8);
    auto* row = new QHBoxLayout;
    row->addWidget(shift_ = key(tr("Maj"), "modifierShift"));
    row->addWidget(ctrl_ = key(tr("Ctrl"), "modifierCtrl"));
    row->addWidget(alt_ = key(tr("Alt"), "modifierAlt"));
    v->addLayout(row);
    v->addStretch();
    qApp->installEventFilter(this);
}

Qt::KeyboardModifiers ModifierKeysPanel::latched() const
{
    Qt::KeyboardModifiers m;
    if (shift_->isChecked()) m |= Qt::ShiftModifier;
    if (ctrl_->isChecked()) m |= Qt::ControlModifier;
    if (alt_->isChecked()) m |= Qt::AltModifier;
    return m;
}

bool ModifierKeysPanel::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseButtonDblClick: case QEvent::MouseMove:
    case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease: case QEvent::Wheel:
        if (const Qt::KeyboardModifiers m = latched(); m && qobject_cast<CanvasWidget*>(watched)) {
            auto* input = static_cast<QInputEvent*>(event);
            input->setModifiers(input->modifiers() | m);
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}
