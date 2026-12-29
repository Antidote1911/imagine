#include "contourlibrary.h"
#include "appfolders.h"

#include "curveeditor.h"
#include "core/psd/shc.h"
#include "presetguard.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStandardPaths>

#include <algorithm>

namespace {

constexpr qint64 kMaxFile = qint64{16} << 20;

QString libraryPath() { return appfolders::writable(QStandardPaths::AppDataLocation) + QStringLiteral("/contours.shc"); }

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
    emit changed();
}

void ContourLibrary::reload()
{
    contours_.clear();
    if (QFile file(libraryPath()); file.open(QIODevice::ReadOnly)) {
        img::psd::ShcRead read = readFile(file);
        if (!read.error.empty()) presetguard::keepFile(libraryPath(), QCoreApplication::translate("PresetGuard", "Contours"));
        contours_ = std::move(read.contours);
    }
}

void ContourLibrary::save()
{
    const QString path = libraryPath();
    if (!presetguard::mayWrite(path)) return;
    const img::psd::Bytes bytes = img::psd::writeShc(contours_);
    QSaveFile file(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) || !file.commit())
        qWarning("contours.shc: %s", qPrintable(file.errorString()));
    emit changed();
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
        if (!c.linear() && std::ranges::none_of(known, [&](const img::FxContour& k) { return k.sameCurve(c) && k.name == c.name; })) added.push_back(c);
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

bool ContourLibrary::add(img::FxContour contour)
{
    if (contours_.size() >= static_cast<size_t>(kMax)) return false;
    const QString name = QString::fromStdString(contour.name).trimmed();
    contour.name = freeName(name.isEmpty() ? tr("Contour") : name, -1).toStdString();
    contours_.push_back(std::move(contour));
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

// Le contour en cours, seul, sous le nom que Photoshop lui donne dans le fichier ; la bibliothèque n'en sait rien (PhotoCraft
// #30621)
static void saveContour(QWidget* parent, const img::FxContour& contour)
{
    const auto tr = [](const char* s) { return ContourLibrary::tr(s); };
    QString path = QFileDialog::getSaveFileName(parent, tr("Enregistrer le contour"), tr("Sans titre.shc"), tr("Contours de Photoshop (*.shc *.SHC)"));
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".shc");
    img::FxContour named = contour;
    named.name = tr("Personnalisé").toStdString();
    const img::psd::Bytes bytes = img::psd::writeShc({named});
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) ||
        !file.commit())
        QMessageBox::warning(parent, tr("Enregistrer le contour"), file.errorString());
}

bool editContour(QWidget* parent, img::FxContour& contour, const std::function<void(const img::FxContour&)>& live)
{
    const auto tr = [](const char* s) { return ContourLibrary::tr(s); };
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("contourEditor"));
    dlg.setWindowTitle(tr("Éditeur de contour"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    auto* form = new QFormLayout;
    left->addLayout(form);
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("contourPreset"));
    preset->setIconSize({28, 28});
    form->addRow(tr("Paramètre prédéfini :"), preset);
    CurveEditor* curve = nullptr;
    auto* input = new QDoubleSpinBox;
    auto* output = new QDoubleSpinBox;
    auto* corner = new QCheckBox(tr("Angle"));
    input->setObjectName(QStringLiteral("contourInput"));
    output->setObjectName(QStringLiteral("contourOutput"));
    corner->setObjectName(QStringLiteral("contourCorner"));
    for (QDoubleSpinBox* f : {input, output}) {
        f->setRange(0, 100);
        f->setDecimals(0);
        f->setSuffix(QStringLiteral(" %"));
        f->setKeyboardTracking(false);
    }
    // Reconnu par sa courbe, comme dans le style ; une courbe modifiée prend une ligne à elle
    const auto list = [&] {
        const QSignalBlocker quiet(preset);
        preset->clear();
        int found = -1;
        for (const img::FxContour& c : img::builtinContours()) {
            if (found < 0 && (c.linear() ? contour.linear() : c.sameCurve(contour))) found = preset->count();
            preset->addItem(contourIcon(c), QString::fromStdString(c.name));
        }
        if (found < 0) {
            found = preset->count();
            preset->addItem(contourIcon(contour), QString::fromStdString(contour.name));
        }
        preset->setCurrentIndex(found);
    };
    const auto fields = [&] {
        const int i = curve->selected();
        const bool any = i >= 0, inside = i > 0 && i + 1 < static_cast<int>(curve->points().size());
        const QSignalBlocker a(input), b(output), c(corner);
        input->setEnabled(any);
        output->setEnabled(any);
        corner->setEnabled(inside);
        const auto p = any ? curve->points()[static_cast<size_t>(i)] : std::pair{0.f, 0.f};
        input->setValue(p.first * 100);
        output->setValue(p.second * 100);
        corner->setChecked(inside && curve->corners()[static_cast<size_t>(i)]);
    };
    const auto show = [&] {
        const img::CurvePoints points = contour.points.size() < 2 ? img::CurvePoints{{0.f, 0.f}, {1.f, 1.f}} : contour.points;
        std::vector<uint8_t> corners(points.size());
        for (size_t i = 0; i < points.size(); ++i) corners[i] = contour.corner(i);
        curve->setPoints(points);
        curve->setCorners(corners);
        fields();
    };
    curve = new CurveEditor([&] {
        contour.points = curve->points();
        contour.setCorners(curve->corners());
        // Le nom d'un contour standard ne reste pas à la courbe modifiée
        const std::vector<img::FxContour> builtin = img::builtinContours();
        if (contour.name.empty() || std::ranges::any_of(builtin, [&](const img::FxContour& c) { return c.name == contour.name; }))
            contour.name = tr("Personnalisé").toStdString();
        list();
        fields();
        live(contour);
    });
    curve->setObjectName(QStringLiteral("contourCurve"));
    curve->setAccessibleName(tr("Contour"));
    curve->setMaxPoints(64);
    curve->selectionChanged = fields;
    left->addWidget(curve);
    auto* line = new QHBoxLayout;
    for (const auto& [text, field] : {std::pair{tr("Entrée :"), input}, {tr("Sortie :"), output}}) {
        auto* label = new QLabel(text);
        label->setBuddy(field);
        line->addWidget(label);
        line->addWidget(field);
    }
    line->addWidget(corner);
    left->addLayout(line);
    left->addStretch();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    const auto extra = [&](const QString& text, const char* name) {
        QPushButton* b = buttons->addButton(text, QDialogButtonBox::ActionRole);
        b->setObjectName(QLatin1String(name));
        b->setAutoDefault(false);
        return b;
    };
    QObject::connect(extra(tr("Charger…"), "contourLoad"), &QPushButton::clicked, &dlg, [&] { ContourLibrary::instance().askImport(&dlg); });
    QObject::connect(extra(tr("Enregistrer…"), "contourSave"), &QPushButton::clicked, &dlg, [&] { saveContour(&dlg, contour); });
    QObject::connect(extra(tr("Nouveau…"), "contourNew"), &QPushButton::clicked, &dlg, [&] {
        bool ok = false;
        const QString name = QInputDialog::getText(&dlg, tr("Nouveau contour"), tr("Nom :"), QLineEdit::Normal, tr("Contour"), &ok);
        if (!ok) return;
        if (!name.trimmed().isEmpty()) contour.name = name.trimmed().toStdString();
        if (!ContourLibrary::instance().add(contour))
            return void(QMessageBox::warning(&dlg, tr("Nouveau contour"), tr("La bibliothèque ne garde pas plus de %1 contours.").arg(ContourLibrary::kMax)));
        contour.name = ContourLibrary::instance().contours().back().name;
        list();
        live(contour);
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(buttons);

    QObject::connect(preset, &QComboBox::activated, &dlg, [&](int i) {
        const std::vector<img::FxContour> builtin = img::builtinContours();
        if (i < 0 || i >= static_cast<int>(builtin.size())) return;
        contour = builtin[static_cast<size_t>(i)];
        list();
        show();
        live(contour);
    });
    const auto typed = [&] {
        const int i = curve->selected(), n = static_cast<int>(curve->points().size());
        if (i < 0) return;
        const auto level = [](double v) { return static_cast<float>(std::round(v * 2.55) / 255); };
        const img::CurvePoints& p = curve->points();
        const float lo = i > 0 ? p[static_cast<size_t>(i) - 1].first + 1 / 255.f : 0, hi = i + 1 < n ? p[static_cast<size_t>(i) + 1].first - 1 / 255.f : 1;
        if (hi < lo) return;
        curve->setSelectedValue(std::clamp(level(input->value()), lo, hi), level(output->value()));
    };
    QObject::connect(input, &QDoubleSpinBox::valueChanged, &dlg, typed);
    QObject::connect(output, &QDoubleSpinBox::valueChanged, &dlg, typed);
    QObject::connect(corner, &QCheckBox::toggled, &dlg, [&](bool on) { curve->setSelectedCorner(on); });
    list();
    show();
    const img::FxContour before = contour;
    if (dlg.exec() == QDialog::Accepted) return true;
    contour = before;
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
    const std::vector<float> curve = img::contourSamples(c); // la même que le rendu
    for (int k = 0; k <= 26; ++k) {
        const float y = curve.empty() ? k / 26.f : curve[static_cast<size_t>(k) * (curve.size() - 1) / 26];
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
