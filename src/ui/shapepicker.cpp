#include "shapepicker.h"

#include <QPainter>
#include <QSet>
#include <QSettings>

namespace {

QString mineName() { return QObject::tr("Mes formes"); }

} // namespace

ShapeLibrary& ShapeLibrary::instance()
{
    static ShapeLibrary library;
    return library;
}

ShapeLibrary::ShapeLibrary() : groups_(img::builtinShapes())
{
    // Formes créées lors des séances précédentes : « nom », « tracé »
    QSettings settings;
    const QStringList saved = settings.value(QStringLiteral("shapes/custom")).toStringList();
    img::ShapeGroup mine{mineName().toStdString(), {}};
    for (const QString& line : saved) {
        const qsizetype tab = line.indexOf(QLatin1Char('\t'));
        if (tab <= 0) continue;
        if (auto p = img::parseShape(line.mid(tab + 1).toStdString())) mine.items.push_back({line.left(tab).toStdString(), std::move(*p)});
    }
    if (!mine.items.empty()) groups_.push_back(std::move(mine));
}

void ShapeLibrary::add(img::ShapePreset shape)
{
    const std::string mine = mineName().toStdString();
    if (groups_.empty() || groups_.back().name != mine) groups_.push_back({mine, {}});
    groups_.back().items.push_back(std::move(shape));
    save();
    emit changed();
}

void ShapeLibrary::save() const
{
    QStringList lines;
    if (!groups_.empty() && groups_.back().name == mineName().toStdString())
        for (const img::ShapePreset& s : groups_.back().items)
            lines << QString::fromStdString(s.name) + QLatin1Char('\t') + QString::fromStdString(img::shapeToText(s.path));
    QSettings().setValue(QStringLiteral("shapes/custom"), lines);
}

QString ShapeLibrary::nextName() const
{
    for (int n = 1;; ++n) {
        const std::string name = tr("Forme %1").arg(n).toStdString();
        bool used = false;
        for (const auto& g : groups_)
            for (const auto& s : g.items) used = used || s.name == name;
        if (!used) return QString::fromStdString(name);
    }
}

QIcon shapeIcon(const img::Path& path, QSize size)
{
    // La forme en gris foncé sur fond clair, avec une petite marge
    const int w = size.width(), h = size.height();
    const double m = std::max(1.0, w * 0.08);
    const img::Path fitted = img::fitPath(path, m, m, w - 2 * m, h - 2 * m, true);
    const std::vector<float> cov = img::pathCoverage(fitted, {0, 0, w, h});
    QImage im(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int v = 230 - static_cast<int>(std::lround(cov[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] * 190));
            im.setPixel(x, y, qRgb(v, v, v));
        }
    QPainter p(&im);
    p.setPen(QColor(30, 30, 30));
    p.drawRect(0, 0, w - 1, h - 1);
    return QIcon(QPixmap::fromImage(im));
}

ShapePicker::ShapePicker(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setIconSize(QSize(32, 32));
    setIndentation(14);
    rebuild();
    connect(&ShapeLibrary::instance(), &ShapeLibrary::changed, this, &ShapePicker::rebuild);
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y());
    });
}

void ShapePicker::rebuild()
{
    QSet<QString> open;
    for (int g = 0; g < topLevelItemCount(); ++g)
        if (topLevelItem(g)->isExpanded()) open.insert(topLevelItem(g)->text(0));
    const bool first = topLevelItemCount() == 0;
    clear();
    const auto& groups = ShapeLibrary::instance().groups();
    for (size_t g = 0; g < groups.size(); ++g) {
        auto* group = new QTreeWidgetItem(this, {QString::fromStdString(groups[g].name)});
        group->setFlags(Qt::ItemIsEnabled);
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::ShapePreset& s = groups[g].items[i];
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(s.name)});
            item->setIcon(0, shapeIcon(s.path, iconSize()));
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
        }
        group->setExpanded(first ? g == 0 : open.contains(group->text(0)) || g + 1 == groups.size());
    }
}

void ShapePicker::choose(int group, int index)
{
    const auto& groups = ShapeLibrary::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const auto& items = groups[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)]);
}
