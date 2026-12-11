#include "infopanel.h"

#include "icons.h"

#include "core/adjust.h"

#include <QMenu>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

const QString kDash = QStringLiteral("–");

QFrame* rule()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::HLine);
    f->setEnabled(false);
    return f;
}

} // namespace

InfoPanel::InfoPanel(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 8, 10, 8);
    v->setSpacing(6);
    // Deux moitiés : RVB à gauche, CMJN à droite ; puis X, Y à gauche, L, H à droite
    // Deux lectures sous le pointeur, chacune avec sa pipette : un clic choisit son mode (Photoshop : couleurs réelles
    // et CMJN par défaut), gardé dans les réglages
    auto* colors = new QHBoxLayout;
    colors->setSpacing(8);
    const QSettings settings;
    for (int k = 0; k < 2; ++k) {
        modes_[k] = std::clamp(settings.value(QStringLiteral("info/readout%1").arg(k + 1), k == 0 ? int(Actual) : int(Cmyk)).toInt(), 0, ReadoutCount - 1);
        auto* column = new QWidget;
        auto* g = new QGridLayout(column);
        g->setContentsMargins(0, 0, 0, 0);
        g->setHorizontalSpacing(4);
        g->setVerticalSpacing(1);
        auto* pick = new QToolButton;
        pick->setObjectName(QStringLiteral("readout%1").arg(k + 1));
        pick->setIcon(icons::get(QStringLiteral("pipette")));
        pick->setIconSize({14, 14});
        pick->setAutoRaise(true);
        pick->setToolTip(tr("Mode de la lecture"));
        connect(pick, &QToolButton::clicked, this, [this, pick, k] {
            QMenu menu;
            for (int m = 0; m < ReadoutCount; ++m) {
                QAction* a = menu.addAction(readoutName(m), this, [this, k, m] { setReadoutMode(k, m); });
                a->setCheckable(true);
                a->setChecked(m == modes_[k]);
                if (m == Proof || m == Rgb || m == Lab) menu.addSeparator();
            }
            menu.exec(pick->mapToGlobal(QPoint(0, pick->height())));
        });
        g->addWidget(pick, 0, 0, Qt::AlignTop);
        readouts_[k] = g;
        colors->addWidget(column, 1);
    }
    v->addLayout(colors);
    fillReadouts();
    v->addWidget(rule());
    auto* where = new QGridLayout;
    where->setHorizontalSpacing(8);
    where->setVerticalSpacing(1);
    x_ = cell(where, 0, 0, tr("X :"));
    yPos_ = cell(where, 1, 0, tr("Y :"));
    w_ = cell(where, 0, 2, tr("L :"));
    h_ = cell(where, 1, 2, tr("H :"));
    where->setColumnStretch(1, 1);
    where->setColumnStretch(3, 1);
    v->addLayout(where);
    v->addWidget(rule());
    doc_ = new QLabel;
    v->addWidget(doc_);
    samplers_ = new QWidget;
    auto* sv = new QVBoxLayout(samplers_);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->addWidget(rule());
    samplerGrid_ = new QGridLayout;
    samplerGrid_->setHorizontalSpacing(8);
    samplerGrid_->setVerticalSpacing(1);
    sv->addLayout(samplerGrid_);
    samplers_->hide();
    v->addWidget(samplers_);
    v->addStretch();
    setPointer({});
    setSelectionSize({});
    setDocumentSizes({});
}

QLabel* InfoPanel::cell(QGridLayout* g, int row, int col, const QString& name)
{
    g->addWidget(new QLabel(name), row, col);
    auto* value = new QLabel(kDash);
    value->setMinimumWidth(40);
    g->addWidget(value, row, col + 1);
    return value;
}

std::array<int, 4> InfoPanel::cmyk(const QColor& c)
{
    const double r = c.redF(), g = c.greenF(), b = c.blueF();
    const double k = 1 - std::max({r, g, b});
    if (k >= 1) return {0, 0, 0, 100};
    const auto pct = [](double v) { return static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 100)); };
    return {pct((1 - r - k) / (1 - k)), pct((1 - g - k) / (1 - k)), pct((1 - b - k) / (1 - k)), pct(k)};
}

QString InfoPanel::megabytes(qint64 bytes)
{
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb >= 1) return QLocale().toString(mb, 'f', 2) + tr(" Mo");
    return QLocale().toString(static_cast<double>(bytes) / 1024.0, 'f', 1) + tr(" Ko");
}

void InfoPanel::setReadoutMode(int k, int mode)
{
    if (k < 0 || k > 1 || mode < 0 || mode >= ReadoutCount) return;
    modes_[k] = mode;
    QSettings().setValue(QStringLiteral("info/readout%1").arg(k + 1), mode);
    fillReadouts();
}

// Les noms et les valeurs des deux lectures dans leur mode, puis « 8 bits » dessous
void InfoPanel::fillReadouts()
{
    for (int k = 0; k < 2; ++k) {
        QGridLayout* g = readouts_[k];
        if (!g) continue;
        for (int i = g->count() - 1; i >= 0; --i) {
            QLayoutItem* item = g->itemAt(i);
            if (item->widget() && !qobject_cast<QToolButton*>(item->widget())) {
                QWidget* w = item->widget();
                g->removeWidget(w);
                w->hide();
                w->deleteLater();
            }
        }
        const auto values = readout(pointer_, modes_[k]);
        int row = 0;
        for (const auto& [name, value] : values) {
            g->addWidget(new QLabel(name), row, 1);
            auto* l = new QLabel(value);
            l->setMinimumWidth(40);
            g->addWidget(l, row, 2);
            ++row;
        }
        g->addWidget(new QLabel(tr("8 bits")), row, 1, 1, 2);
        g->setColumnStretch(2, 1);
    }
}

void InfoPanel::setPointer(const Sample& s)
{
    if (s.color != pointer_) {
        pointer_ = s.color;
        fillReadouts();
    }
    if (s.position) {
        x_->setText(QString::number(static_cast<int>(std::floor(s.position->x()))));
        yPos_->setText(QString::number(static_cast<int>(std::floor(s.position->y()))));
    } else {
        x_->setText(kDash);
        yPos_->setText(kDash);
    }
}

void InfoPanel::setSelectionSize(std::optional<QSizeF> size)
{
    w_->setText(size ? QString::number(std::lround(size->width())) : kDash);
    h_->setText(size ? QString::number(std::lround(size->height())) : kDash);
}

void InfoPanel::setDocumentSizes(std::optional<std::pair<qint64, qint64>> sizes)
{
    doc_->setText(sizes ? tr("Doc : %1/%2").arg(megabytes(sizes->first), megabytes(sizes->second)) : tr("Doc : %1").arg(kDash));
}

QString InfoPanel::readoutName(int mode)
{
    switch (mode) {
    case Actual: return tr("Couleurs réelles");
    case Proof: return tr("Couleurs d'épreuve");
    case Gray: return tr("Niveaux de gris");
    case Rgb: return tr("Couleurs RVB");
    case Web: return tr("Couleurs Web");
    case Hsb: return tr("Couleurs TSL");
    case Cmyk: return tr("Couleurs CMJN");
    case Lab: return tr("Couleurs Lab");
    case TotalInk: return tr("Total d'encre");
    case Opacity: return tr("Opacité");
    default: return {};
    }
}

std::vector<std::pair<QString, QString>> InfoPanel::readout(const std::optional<QColor>& c, int mode)
{
    const auto num = [&](auto get) { return c ? get(*c) : kDash; };
    const auto pct = [](double v) { return QStringLiteral("%1%").arg(std::lround(std::clamp(v, 0.0, 1.0) * 100)); };
    switch (mode) {
    case Gray:
        // Le gris de Photoshop : le pourcentage d'encre noire de la luminosité (0,3 R + 0,59 V + 0,11 B)
        return {{tr("N :"), num([&](const QColor& q) { return pct(1 - (0.3 * q.redF() + 0.59 * q.greenF() + 0.11 * q.blueF())); })}};
    case Web:
        return {{tr("R :"), num([](const QColor& q) { return QStringLiteral("%1").arg(q.red(), 2, 16, QLatin1Char('0')).toUpper(); })},
                {tr("V :"), num([](const QColor& q) { return QStringLiteral("%1").arg(q.green(), 2, 16, QLatin1Char('0')).toUpper(); })},
                {tr("B :"), num([](const QColor& q) { return QStringLiteral("%1").arg(q.blue(), 2, 16, QLatin1Char('0')).toUpper(); })}};
    case Hsb:
        return {{tr("T :"), num([](const QColor& q) { return QStringLiteral("%1°").arg(std::max(0, q.hsvHue())); })},
                {tr("S :"), num([&](const QColor& q) { return pct(q.hsvSaturationF()); })},
                {tr("L :"), num([&](const QColor& q) { return pct(q.valueF()); })}};
    case Cmyk: {
        const auto part = [&](int k) { return num([k](const QColor& q) { return QStringLiteral("%1%").arg(cmyk(q)[static_cast<size_t>(k)]); }); };
        return {{tr("C :"), part(0)}, {tr("M :"), part(1)}, {tr("J :"), part(2)}, {tr("N :"), part(3)}};
    }
    case Lab: {
        const auto lab = [](const QColor& q) {
            const float v[3] = {static_cast<float>(q.redF()), static_cast<float>(q.greenF()), static_cast<float>(q.blueF())};
            return img::srgbToLab(v);
        };
        return {{tr("L :"), num([&](const QColor& q) { return QString::number(std::lround(lab(q)[0])); })},
                {tr("a :"), num([&](const QColor& q) { return QString::number(std::lround(lab(q)[1])); })},
                {tr("b :"), num([&](const QColor& q) { return QString::number(std::lround(lab(q)[2])); })}};
    }
    case TotalInk:
        return {{tr("TE :"), num([](const QColor& q) {
                     const auto v = cmyk(q);
                     return QStringLiteral("%1%").arg(v[0] + v[1] + v[2] + v[3]);
                 })}};
    case Opacity: return {{tr("Op :"), num([&](const QColor& q) { return pct(q.alphaF()); })}};
    default: // couleurs réelles, d'épreuve, RVB
        return {{tr("R :"), num([](const QColor& q) { return QString::number(q.red()); })},
                {tr("V :"), num([](const QColor& q) { return QString::number(q.green()); })},
                {tr("B :"), num([](const QColor& q) { return QString::number(q.blue()); })}};
    }
}

void InfoPanel::setSamplers(const std::vector<std::optional<QColor>>& colors, const std::vector<int>& modes)
{
    // Les anciennes cases partent plus tard : le menu d'une d'elles peut être en cours
    while (QLayoutItem* item = samplerGrid_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->setObjectName(QString());
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    // Deux échantillons par rangée, comme dans Photoshop : « #1 », puis les valeurs dans le mode du point ; clic droit
    // sur « #n » : le mode, ou Supprimer
    for (size_t i = 0; i < colors.size(); ++i) {
        const int mode = i < modes.size() ? modes[i] : Actual;
        const int row = static_cast<int>(i / 2) * 5, col = static_cast<int>(i % 2) * 2;
        auto* head = new QLabel(QStringLiteral("#%1").arg(i + 1));
        head->setObjectName(QStringLiteral("sampler%1").arg(i + 1));
        head->setContextMenuPolicy(Qt::CustomContextMenu);
        const int index = static_cast<int>(i);
        connect(head, &QWidget::customContextMenuRequested, this, [this, head, index, mode](QPoint pos) {
            QMenu menu;
            for (int m = 0; m < ReadoutCount; ++m) {
                QAction* a = menu.addAction(readoutName(m), this, [this, index, m] { emit samplerModeChanged(index, m); });
                a->setCheckable(true);
                a->setChecked(m == mode);
                if (m == Proof || m == Opacity || m == Rgb) menu.addSeparator();
            }
            menu.addSeparator();
            menu.addAction(tr("Supprimer"), this, [this, index] { emit samplerDeleteRequested(index); });
            if (samplerChoice_ >= 0) { // tests : sans ouvrir le menu
                const QList<QAction*> all = menu.actions();
                int k = 0;
                for (QAction* a : all) {
                    if (a->isSeparator()) continue;
                    if (k++ == samplerChoice_) {
                        samplerChoice_ = -1;
                        a->trigger();
                        return;
                    }
                }
                return;
            }
            menu.exec(head->mapToGlobal(pos));
        });
        samplerGrid_->addWidget(head, row, col, 1, 2);
        const auto values = readout(colors[i], mode);
        for (size_t k = 0; k < values.size(); ++k) {
            samplerGrid_->addWidget(new QLabel(values[k].first), row + 1 + static_cast<int>(k), col);
            samplerGrid_->addWidget(new QLabel(values[k].second), row + 1 + static_cast<int>(k), col + 1);
        }
    }
    samplerGrid_->setColumnStretch(1, 1);
    samplerGrid_->setColumnStretch(3, 1);
    samplers_->setVisible(!colors.empty());
}

QString InfoPanel::text() const
{
    QStringList parts;
    for (const QLabel* l : findChildren<QLabel*>())
        if (!l->isHidden()) parts << l->text(); // pas les cases en attente de suppression
    return parts.join(QLatin1Char(' '));
}
