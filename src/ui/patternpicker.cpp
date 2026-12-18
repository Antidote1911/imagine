#include "patternpicker.h"

#include <QPainter>

PatternLibrary& PatternLibrary::instance()
{
    static PatternLibrary library;
    return library;
}

PatternLibrary::PatternLibrary() : groups_(img::builtinPatterns()) {}

const img::Pattern* PatternLibrary::find(const std::string& name) const
{
    for (const auto& g : groups_)
        for (const auto& p : g.items)
            if (p.name == name) return &p;
    return nullptr;
}

void PatternLibrary::add(img::Pattern pattern)
{
    const std::string mine = tr("Mes motifs").toStdString();
    if (groups_.empty() || groups_.back().name != mine) groups_.push_back({mine, {}});
    groups_.back().items.push_back(std::move(pattern));
    emit changed();
}

QStringList PatternLibrary::names() const
{
    QStringList out;
    for (const img::PatternGroup& g : groups_)
        for (const img::Pattern& p : g.items) out << QString::fromStdString(p.name);
    return out;
}

void PatternLibrary::rename(int index, const QString& name)
{
    const QString text = name.trimmed();
    if (text.isEmpty()) return;
    for (img::PatternGroup& g : groups_) {
        if (index < static_cast<int>(g.items.size())) {
            if (index < 0) return;
            g.items[static_cast<size_t>(index)].name = text.toStdString();
            emit changed();
            return;
        }
        index -= static_cast<int>(g.items.size());
    }
}

void PatternLibrary::remove(int index)
{
    for (size_t gi = 0; gi < groups_.size(); ++gi) {
        img::PatternGroup& g = groups_[gi];
        if (index < static_cast<int>(g.items.size())) {
            if (index < 0) return;
            g.items.erase(g.items.begin() + index);
            if (g.items.empty()) groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(gi));
            emit changed();
            return;
        }
        index -= static_cast<int>(g.items.size());
    }
}

void PatternLibrary::reset()
{
    groups_ = img::builtinPatterns();
    emit changed();
}

QIcon patternIcon(const img::Pattern& pattern, QSize size)
{
    QImage im(size, QImage::Format_RGB32);
    // Motif à l'échelle 1 (grands motifs : réduits pour tenir dans la vignette), sur damier pour la transparence
    const double scale = std::max({1.0, static_cast<double>(pattern.width) / size.width(), static_cast<double>(pattern.height) / size.height()});
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) {
            const img::Rgba8 c = pattern.at(static_cast<int>(x * scale), static_cast<int>(y * scale));
            const int checker = ((x / 4 + y / 4) % 2) ? 255 : 204;
            const auto ch = [&](uint8_t v) { return v + checker * (255 - c.a) / 255; };
            im.setPixel(x, y, qRgb(ch(c.r), ch(c.g), ch(c.b)));
        }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, size.width() - 1, size.height() - 1);
    return QIcon(QPixmap::fromImage(im));
}

PatternPicker::PatternPicker(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setIconSize(QSize(32, 32));
    setIndentation(14);
    rebuild();
    connect(&PatternLibrary::instance(), &PatternLibrary::changed, this, &PatternPicker::rebuild);
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y());
    });
}

void PatternPicker::rebuild()
{
    // Garde les groupes ouverts d'une reconstruction à l'autre
    QSet<QString> open;
    for (int g = 0; g < topLevelItemCount(); ++g)
        if (topLevelItem(g)->isExpanded()) open.insert(topLevelItem(g)->text(0));
    const bool first = topLevelItemCount() == 0;
    clear();
    const auto& groups = PatternLibrary::instance().groups();
    for (size_t g = 0; g < groups.size(); ++g) {
        auto* group = new QTreeWidgetItem(this, {QString::fromStdString(groups[g].name)});
        group->setFlags(Qt::ItemIsEnabled);
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::Pattern& p = groups[g].items[i];
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(p.name)});
            item->setIcon(0, patternIcon(p, iconSize()));
            item->setToolTip(0, tr("%1 (%2 × %3 pixels)").arg(item->text(0)).arg(p.width).arg(p.height));
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
        }
        group->setExpanded(first ? g == 0 : open.contains(group->text(0)) || g + 1 == groups.size());
    }
}

void PatternPicker::choose(int group, int index)
{
    const auto& groups = PatternLibrary::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const auto& items = groups[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)]);
}
