#include "memoryusage.h"

#include <QAccessible>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>

#include <algorithm>
#include <cmath>

int MemoryUsage::wholeMb(double mb) { return static_cast<int>(std::floor(mb + 1e-6)); }

int MemoryUsage::percentOf(double mb, int total)
{
    int p = 100;
    while (p > 1 && wholeMb(total * p / 100.0) > wholeMb(mb)) --p;
    return p;
}

MemoryUsage::MemoryUsage(int total, int percent, QSpinBox* field, QWidget* parent)
    : QWidget(parent), total_(total), percent_(std::clamp(percent, 1, 100)), first_(1), mb_(std::clamp(total * percent_ / 100.0, double(kLeast), double(total))), field_(field)
{
    // Le premier pourcentage au-dessus de la plus petite quantité : elle a son propre cran, juste avant
    while (first_ < 100 && total_ * first_ / 100.0 <= kLeast) ++first_;
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->addWidget(new QLabel(tr("RAM disponible : %1 Mo").arg(total_)));
    v->addWidget(new QLabel(tr("Plage idéale : %1-%2 Mo").arg(total_ * 55LL / 100).arg(total_ * 72LL / 100)));
    const QString name = tr("Laisser Imagine utiliser :");
    const QString tip = tr("La mémoire qu'Imagine peut prendre au plus pour les documents ouverts, leur historique et ses caches. Au-delà, d'anciens états d'historique passent sur le disque de travail. Prend effet aussitôt ; rien n'est réservé d'avance.");
    auto* label = new QLabel(name);
    label->setBuddy(field_);
    v->addWidget(label);
    field_->setObjectName(QStringLiteral("prefsMemoryAmount"));
    field_->setAccessibleName(name);
    field_->setToolTip(tip);
    share_ = new QLabel;
    share_->setObjectName(QStringLiteral("prefsMemoryShare"));
    auto* row = new QHBoxLayout;
    row->addWidget(field_);
    row->addWidget(share_);
    row->addStretch();
    v->addLayout(row);
    const auto button = [this](const QString& text, const char* id, const QString& accessible, const QString& hint, double by) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(id));
        b->setText(text);
        b->setAccessibleName(accessible);
        b->setToolTip(accessible + QLatin1Char('\n') + hint);
        connect(b, &QToolButton::clicked, this, [this, by] {
            setAmount(mb_ + by);
            // La quantité change loin du bouton qui a le focus
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && QT_CONFIG(accessibility)
            if (QAccessible::isActive()) {
                QAccessibleAnnouncementEvent message(field_, tr("%1 Mo (%2 %)").arg(wholeMb(mb_)).arg(percent_));
                QAccessible::updateAccessibility(&message);
            }
#endif
        });
        return b;
    };
    less_ = button(QStringLiteral("−"), "prefsMemoryLess", tr("Utiliser moins de mémoire"), tr("Baisse la quantité de 1 % de la RAM disponible."), -total_ / 100.0);
    more_ = button(QStringLiteral("+"), "prefsMemoryMore", tr("Utiliser plus de mémoire"), tr("Augmente la quantité de 1 % de la RAM disponible."), total_ / 100.0);
    bar_ = new QSlider(Qt::Horizontal);
    bar_->setObjectName(QStringLiteral("prefsMemoryBar"));
    bar_->setAccessibleName(name);
    bar_->setToolTip(tip);
    bar_->setRange(0, 100);
    bar_->setPageStep(10);
    auto* line = new QHBoxLayout;
    line->addWidget(less_);
    line->addWidget(bar_, 1);
    line->addWidget(more_);
    v->addLayout(line);
    // La barre va de 1 % en 1 %, aussi depuis une quantité saisie entre deux
    connect(bar_, &QSlider::valueChanged, this, [this](int at) { setAmount(total_ * at / 100.0); });
    connect(field_, &QSpinBox::valueChanged, this, [this](int mb) { setAmount(mb); });
    refresh();
}

void MemoryUsage::setAmount(double mb)
{
    mb_ = std::clamp(mb, double(kLeast), double(total_));
    percent_ = percentOf(mb_, total_);
    refresh();
}

void MemoryUsage::refresh()
{
    const QSignalBlocker field(field_), bar(bar_);
    field_->setValue(wholeMb(mb_));
    bar_->setValue(mb_ <= kLeast ? first_ - 1 : percent_);
    share_->setText(tr("Mo (%1 %)").arg(percent_));
    less_->setEnabled(mb_ > kLeast);
    more_->setEnabled(mb_ < total_);
}
