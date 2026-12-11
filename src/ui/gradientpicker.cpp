#include "gradientpicker.h"

#include <QHeaderView>
#include <QPainter>

namespace {
std::array<float, 3> rgbOf(const QColor& c)
{
    return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())};
}
} // namespace

QIcon gradientPresetIcon(const img::GradientStops& stops, QSize size)
{
    QImage im(size, QImage::Format_RGB32);
    for (int x = 0; x < size.width(); ++x) {
        const auto c = img::sampleGradient(stops, size.width() > 1 ? static_cast<float>(x) / static_cast<float>(size.width() - 1) : 0.0f);
        for (int y = 0; y < size.height(); ++y) {
            const float checker = ((x / 4 + y / 4) % 2) ? 1.0f : 0.8f;
            const auto ch = [&](int k) { return std::clamp(c[static_cast<size_t>(k)] * c[3] + checker * (1 - c[3]), 0.0f, 1.0f); };
            im.setPixelColor(x, y, QColor::fromRgbF(ch(0), ch(1), ch(2)));
        }
    }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    return QIcon(QPixmap::fromImage(im));
}

GradientPicker::GradientPicker(QWidget* parent) : QTreeWidget(parent), groups_(img::builtinGradients())
{
    setHeaderHidden(true);
    setIconSize(QSize(96, 18));
    setRootIsDecorated(true);
    setIndentation(14);
    for (size_t g = 0; g < groups_.size(); ++g) {
        auto* group = new QTreeWidgetItem(this, {QString::fromStdString(groups_[g].name)});
        group->setFlags(Qt::ItemIsEnabled);
        for (size_t i = 0; i < groups_[g].items.size(); ++i) {
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(groups_[g].items[i].name)});
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
            item->setToolTip(0, item->text(0));
        }
    }
    if (topLevelItemCount() > 0) topLevelItem(0)->setExpanded(true); // Basiques ouvert, comme dans Photoshop
    rebuildIcons();
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y());
    });
}

void GradientPicker::setColors(const QColor& foreground, const QColor& background)
{
    if (foreground == foreground_ && background == background_) return;
    foreground_ = foreground;
    background_ = background;
    rebuildIcons();
}

void GradientPicker::rebuildIcons()
{
    for (int g = 0; g < topLevelItemCount(); ++g) {
        QTreeWidgetItem* group = topLevelItem(g);
        for (int i = 0; i < group->childCount(); ++i)
            group->child(i)->setIcon(0, gradientPresetIcon(img::resolveGradient(groups_[static_cast<size_t>(g)].items[static_cast<size_t>(i)],
                                                                                  rgbOf(foreground_), rgbOf(background_)),
                                                           iconSize()));
    }
}

void GradientPicker::choose(int group, int index)
{
    if (group < 0 || group >= static_cast<int>(groups_.size())) return;
    const auto& items = groups_[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)]);
}
