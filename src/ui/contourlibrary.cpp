#include "contourlibrary.h"

#include "core/psd/shc.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {

constexpr qint64 kMaxFile = qint64{16} << 20;

QString libraryPath() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/contours.shc"); }

img::psd::ShcRead readFile(QFile& file)
{
    const QByteArray data = file.read(kMaxFile);
    return img::psd::readShc({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
}

} // namespace

ContourLibrary& ContourLibrary::instance()
{
    static ContourLibrary library;
    return library;
}

std::vector<img::FxContour> ContourLibrary::all() const
{
    std::vector<img::FxContour> out = img::builtinContours();
    out.insert(out.end(), contours_.begin(), contours_.end());
    return out;
}

// « Nom 2 », « Nom 3 »… ; le numéro tient dans la longueur permise
QString ContourLibrary::freeName(QString name, int except) const
{
    name = name.trimmed().left(kMaxName);
    const auto taken = [&](const QString& n) {
        for (const img::FxContour& c : img::builtinContours())
            if (!QString::fromStdString(c.name).compare(n, Qt::CaseInsensitive)) return true;
        for (int i = 0; i < static_cast<int>(contours_.size()); ++i)
            if (i != except && !QString::fromStdString(contours_[static_cast<size_t>(i)].name).compare(n, Qt::CaseInsensitive)) return true;
        return false;
    };
    QString out = name;
    for (int k = 2; taken(out); ++k) {
        const QString number = QStringLiteral(" %1").arg(k);
        out = name.left(kMaxName - number.size()) + number;
    }
    return out;
}

bool ContourLibrary::rename(int index, const QString& name)
{
    if (index < 0 || index >= static_cast<int>(contours_.size()) || name.trimmed().isEmpty()) return false;
    contours_[static_cast<size_t>(index)].name = freeName(name, index).toStdString();
    save();
    return true;
}

void ContourLibrary::remove(int index)
{
    if (index < 0 || index >= static_cast<int>(contours_.size())) return;
    contours_.erase(contours_.begin() + index);
    save();
}

void ContourLibrary::reset()
{
    contours_.clear();
    QFile::remove(libraryPath());
}

void ContourLibrary::reload()
{
    contours_.clear();
    if (QFile file(libraryPath()); file.open(QIODevice::ReadOnly)) contours_ = readFile(file).contours;
}

void ContourLibrary::save()
{
    const QString path = libraryPath();
    const img::psd::Bytes bytes = img::psd::writeShc(contours_);
    QSaveFile file(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) || !file.commit())
        qWarning("contours.shc: %s", qPrintable(file.errorString()));
}

bool ContourLibrary::importFile(const QString& path, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    const img::psd::ShcRead read = readFile(file);
    if (read.contours.empty()) {
        error = read.error.empty() ? tr("Ce fichier ne contient aucun contour.") : QString::fromStdString(read.error);
        return false;
    }
    const std::vector<img::FxContour> known = all();
    std::vector<img::FxContour> added;
    for (const img::FxContour& c : read.contours) // un contour standard, ou déjà chargé, n'est pas répété
        if (!c.linear() && std::ranges::none_of(known, [&](const img::FxContour& k) { return k.points == c.points && k.corners == c.corners && k.name == c.name; })) added.push_back(c);
    if (contours_.size() + added.size() > static_cast<size_t>(kMax)) {
        error = tr("La bibliothèque ne garde pas plus de %1 contours.").arg(kMax);
        return false;
    }
    for (img::FxContour& c : added) {
        const QString name = QString::fromStdString(c.name).trimmed();
        c.name = freeName(name.isEmpty() ? tr("Contour") : name, -1).toStdString();
        contours_.push_back(std::move(c));
    }
    save();
    return true;
}

bool ContourLibrary::askImport(QWidget* parent)
{
    const QString path = QFileDialog::getOpenFileName(parent, tr("Importer des contours"), {}, tr("Contours de Photoshop (*.shc *.SHC)"));
    if (path.isEmpty()) return false;
    QString error;
    if (importFile(path, error)) return true;
    QMessageBox::warning(parent, tr("Importer des contours"), error);
    return false;
}

// Petit aperçu d'un contour
QIcon contourIcon(const img::FxContour& c)
{
    QPixmap pm(28, 28);
    pm.fill(Qt::white);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    for (int k = 0; k <= 26; ++k) {
        const float x = k / 26.f;
        float y = x;
        if (!c.linear()) {
            // Même lecture que le rendu : segments droits pour les contours prédéfinis
            img::CurvePoints pts = c.points;
            std::sort(pts.begin(), pts.end());
            y = pts.back().second;
            if (x <= pts.front().first) y = pts.front().second;
            else
                for (size_t i = 1; i < pts.size(); ++i)
                    if (x <= pts[i].first) {
                        const float u = pts[i].first > pts[i - 1].first ? (x - pts[i - 1].first) / (pts[i].first - pts[i - 1].first) : 0;
                        y = pts[i - 1].second + (pts[i].second - pts[i - 1].second) * u;
                        break;
                    }
        }
        const QPointF pt(1 + k, 27 - y * 26);
        if (k == 0) path.moveTo(pt);
        else path.lineTo(pt);
    }
    QPainterPath fill = path;
    fill.lineTo(27, 27);
    fill.lineTo(1, 27);
    p.fillPath(fill, QColor(90, 90, 90));
    p.setPen(QPen(Qt::black, 1));
    p.drawPath(path);
    return QIcon(pm);
}
