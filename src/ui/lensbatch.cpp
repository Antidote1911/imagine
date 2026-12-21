#include "lensbatch.h"
#include "lensprofile.h"
#include "lenssearch.h"
#include <QMessageBox>

#include "imageprocessor.h"
#include "session.h"
#include "psdfiles.h"

#include "core/exif.h"
#include "core/lens.h"
#include "imageio.h"

#include <QCheckBox>
#include <QColorSpace>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QSet>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <cstring>

namespace {

// Types de fichier de PhotoCraft, dans son ordre
struct FileType {
    const char* id;
    const char* label;
};
constexpr FileType kTypes[] = {{"jpg", "JPEG"}, {"png", "PNG"}, {"psd", "PSD"}, {"tif", "TIFF"}};

QImage loadFlat(const QString& path, QString& error)
{
    if (QFileInfo(path).suffix().toLower() == QLatin1String("imagine")) {
        img::Document doc;
        if (!Session::readNative(path, doc, error)) return {};
        QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
        doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
        return image;
    }
    img::Document doc;
    if (!(psdfiles::matches(path) ? psdfiles::read(path, doc, error) : imageio::read(path, {}, doc, error))) return {};
    QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
    doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
    imageio::tag(image, imageio::shownProfile(doc)); // le profil suit l'image jusqu'au fichier écrit
    return image;
}

} // namespace

void LensBatchSettings::load()
{
    const QSettings s;
    input = s.value(QStringLiteral("lensBatch/input")).toString();
    output = s.value(QStringLiteral("lensBatch/output")).toString();
    format = s.value(QStringLiteral("lensBatch/format"), format).toString();
    profilePath = s.value(QStringLiteral("lensBatch/profilePath")).toString();
    lensfunProfile = s.value("lensBatch/lensfunProfile").toByteArray();
    recursive = s.value("lensBatch/recursive", false).toBool();
    matchBest = s.value(QStringLiteral("lensBatch/matchBest"), matchBest).toBool();
    distortion = s.value(QStringLiteral("lensBatch/distortion"), distortion).toBool();
    ca = s.value(QStringLiteral("lensBatch/ca"), ca).toBool();
    vignette = s.value(QStringLiteral("lensBatch/vignette"), vignette).toBool();
    autoScale = s.value(QStringLiteral("lensBatch/autoScale"), autoScale).toBool();
    edge = std::clamp(s.value(QStringLiteral("lensBatch/edge"), edge).toInt(), 0, 3);
}

void LensBatchSettings::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("lensBatch/input"), input);
    s.setValue(QStringLiteral("lensBatch/output"), output);
    s.setValue(QStringLiteral("lensBatch/format"), format);
    s.setValue(QStringLiteral("lensBatch/profilePath"), profilePath);
    s.setValue("lensBatch/lensfunProfile", lensfunProfile);
    s.setValue("lensBatch/recursive", recursive);
    s.setValue(QStringLiteral("lensBatch/matchBest"), matchBest);
    s.setValue(QStringLiteral("lensBatch/distortion"), distortion);
    s.setValue(QStringLiteral("lensBatch/ca"), ca);
    s.setValue(QStringLiteral("lensBatch/vignette"), vignette);
    s.setValue(QStringLiteral("lensBatch/autoScale"), autoScale);
    s.setValue(QStringLiteral("lensBatch/edge"), edge);
}

void runLensBatch(const LensBatchSettings& st, QStringList& written, QStringList& errors)
{
    if (st.input.isEmpty() || st.output.isEmpty() || !QDir(st.input).exists() || !QDir().mkpath(st.output)) {
        errors << QObject::tr("le dossier « %1 » n'a pas pu être créé").arg(st.output);
        return;
    }
    img::LensCalibrations custom;
    if (!st.matchBest && !st.lensfunProfile.isEmpty()) {
        if (!readLensProfile(st.lensfunProfile)) {
            errors << QObject::tr("Le profil Lensfun choisi est illisible.");
            return;
        }
    } else if (!st.matchBest && !st.profilePath.isEmpty()) {
        custom = readLensCalibrations(lensProfileBytes(st.profilePath));
        if (custom.empty()) { errors << QObject::tr("Profil LCP non pris en charge ou illisible."); return; }
    }
    const QDir input(QDir(st.input).canonicalPath()), output(QDir(st.output).canonicalPath());
    const bool outputInside = output.path().startsWith(input.path() + '/');
    QSet<QString> targets;
    for (const QString& path : processorFolderFiles(input.path(), st.recursive)) {
        const QFileInfo info(path);
        if (outputInside && info.canonicalFilePath().startsWith(output.path() + '/')) continue;
        const QString stem = info.completeBaseName();
        QDir folder(output.filePath(input.relativeFilePath(info.absolutePath())));
        const QString target = folder.absoluteFilePath(stem + '.' + st.format);
        if (!folder.mkpath(".") || targets.contains(target) || QFileInfo(target) == info ||
            (QFileInfo::exists(target) && QFileInfo(target).canonicalFilePath().startsWith(input.path() + '/') && !outputInside)) {
            errors << QObject::tr("Destination indisponible ou en conflit avec une source (%1).").arg(target);
            continue;
        }
        targets.insert(target);
        QString error;
        const QImage source = loadFlat(path, error);
        if (source.isNull()) {
            errors << QStringLiteral("%1 : %2").arg(info.fileName(), error.isEmpty() ? QObject::tr("lecture impossible") : error);
            continue;
        }
        // Le profil d'après la focale du fichier (sans focale : aucun profil)
        img::LensCorrection lc;
        if (st.matchBest) {
            const auto cam = cameraInfoForFile(path);
            if (cam.bestFocal() > 0) lc.profile = img::genericLensProfile(cam.bestFocal());
        } else if (!st.lensfunProfile.isEmpty()) {
            lc.profile = readLensProfile(st.lensfunProfile, cameraInfoForFile(path));
            if (!lc.profile) {
                errors << QObject::tr("Le profil Lensfun ne s’applique pas au fichier « %1 ».").arg(info.fileName());
                continue;
            }
        } else if (!custom.empty()) {
            const auto cam = cameraInfoForFile(path);
            lc.profile = img::interpolateLens(custom, cam.focal > 0 ? cam.focal : cam.focal35, cam.fNumber, cam.subjectDistance);
        }
        lc.correctDistortion = st.distortion;
        lc.correctCa = st.ca;
        lc.correctVignette = st.vignette;
        lc.edge = static_cast<img::LensEdge>(st.edge);
        const int w = source.width(), h = source.height();
        if (st.autoScale && lc.edge != img::LensEdge::Extension && !lc.identity()) lc.scale = img::lensAutoScale(lc, {0, 0, w, h});
        QImage out = source.copy();
        if (!lc.identity()) {
            // Lignes de QImage alignées sur 4 octets : en RGBA, la largeur suffit
            std::vector<uint8_t> in(static_cast<size_t>(w) * static_cast<size_t>(h) * 4), res(in.size());
            for (int y = 0; y < h; ++y) std::memcpy(in.data() + static_cast<size_t>(y) * w * 4, source.constScanLine(y), static_cast<size_t>(w) * 4);
            img::lensCorrect(in.data(), w, h, lc, res.data());
            for (int y = 0; y < h; ++y) std::memcpy(out.scanLine(y), res.data() + static_cast<size_t>(y) * w * 4, static_cast<size_t>(w) * 4);
        }
        QString ext = st.format;
        // Le profil d'origine ; l'image corrigée est en 8 bits par couche
        const std::vector<uint8_t> profile = [&] {
            const QByteArray b = source.colorSpace().iccProfile();
            return std::vector<uint8_t>(b.begin(), b.end());
        }();
        if (ext == QLatin1String("psd")) {
            img::Document doc = Session::documentFromImage(out);
            if (!profile.empty()) doc.color.setProfile(img::IccProfile::parse(profile));
            if (psdfiles::write(target, doc, error)) written << target;
            else errors << QStringLiteral("%1 : %2").arg(info.fileName(), error);
            continue;
        }
        imageio::WriteOptions w2;
        w2.quality = jpegQuality(12);
        w2.embed = !profile.empty(); // une image sans profil le reste
        const QByteArray bytes = imageio::writeImage(out, profile.empty() ? nullptr : img::IccProfile::parse(profile), ext, w2, error);
        QSaveFile file(target);
        if (bytes.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            errors << QStringLiteral("%1 : %2").arg(info.fileName(), bytes.isEmpty() ? error : file.errorString());
            continue;
        }
        written << target;
    }
}

std::optional<LensBatchSettings> askLensBatch(QWidget* parent)
{
    LensBatchSettings st;
    st.load();
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("lensBatchDialog"));
    dlg.setWindowTitle(QObject::tr("Correction de l'objectif"));
    auto* root = new QVBoxLayout(&dlg);

    const auto folderRow = [&dlg](const QString& name, QString& path, const QString& title) {
        auto* row = new QHBoxLayout;
        auto* choose = new QPushButton(QObject::tr("Choisir..."));
        choose->setObjectName(name + QStringLiteral("Choose"));
        auto* label = new QLabel(path.isEmpty() ? QObject::tr("(aucun dossier)") : QDir::toNativeSeparators(path));
        label->setObjectName(name + QStringLiteral("Path"));
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        row->addWidget(choose);
        row->addWidget(label, 1);
        QObject::connect(choose, &QPushButton::clicked, &dlg, [&dlg, &path, label, title] {
            const QString dir = QFileDialog::getExistingDirectory(&dlg, title, path);
            if (dir.isEmpty()) return;
            path = dir;
            label->setText(QDir::toNativeSeparators(dir));
        });
        return row;
    };

    auto* sources = new QGroupBox(QObject::tr("Fichiers sources"));
    auto* sourcesLayout = new QVBoxLayout(sources);
    sourcesLayout->addLayout(folderRow(QStringLiteral("lensBatchInput"), st.input, QObject::tr("Choisir le dossier source")));
    auto* recursive = new QCheckBox(QObject::tr("Inclure tous les sous-dossiers"));
    recursive->setObjectName("lensBatchRecursive");
    recursive->setChecked(st.recursive);
    sourcesLayout->addWidget(recursive);
    root->addWidget(sources);

    auto* dest = new QGroupBox(QObject::tr("Dossier de destination"));
    auto* destLayout = new QVBoxLayout(dest);
    destLayout->addLayout(folderRow(QStringLiteral("lensBatchOutput"), st.output, QObject::tr("Choisir le dossier de destination")));
    auto* typeRow = new QHBoxLayout;
    typeRow->addWidget(new QLabel(QObject::tr("Type de fichier :")));
    auto* type = new QComboBox;
    type->setObjectName(QStringLiteral("lensBatchFormat"));
    for (const FileType& t : kTypes) type->addItem(QString::fromLatin1(t.label), QString::fromLatin1(t.id));
    // Sans choix retenu : PSD, comme PhotoCraft
    int current = type->findData(st.format);
    if (current < 0) current = 2;
    type->setCurrentIndex(current);
    typeRow->addWidget(type);
    typeRow->addStretch();
    destLayout->addLayout(typeRow);
    root->addWidget(dest);

    auto* profile = new QGroupBox(QObject::tr("Profil de correction de l'objectif"));
    auto* profileLayout = new QVBoxLayout(profile);
    auto* match = new QCheckBox(QObject::tr("Correspondance du meilleur profil"));
    match->setObjectName(QStringLiteral("lensBatchMatchBest"));
    match->setChecked(st.matchBest);
    auto* buttonsRow = new QHBoxLayout;
    auto* lcp = new QPushButton(QObject::tr("Choisir un profil d’objectif"));
    lcp->setObjectName("lensBatchProfile");
    auto* online = new QPushButton(QObject::tr("Rechercher en ligne"));
    online->setObjectName("lensBatchOnline");
    auto* selected = new QLabel;
    selected->setTextFormat(Qt::PlainText);
    selected->setObjectName("lensBatchSelection");
    selected->setWordWrap(true);
    const auto showProfile = [&] {
        QString label;
        if (!st.lensfunProfile.isEmpty()) {
            const auto profile = readLensProfile(st.lensfunProfile);
            label = profile ? QString::fromStdString(profile->name) : QObject::tr("Le profil Lensfun choisi est illisible.");
        } else label = QFileInfo(st.profilePath).fileName();
        selected->setText(label);
        selected->setVisible(!label.isEmpty() && !match->isChecked());
    };
    QObject::connect(match, &QCheckBox::toggled, &dlg, showProfile);
    showProfile();
    QObject::connect(lcp, &QPushButton::clicked, &dlg, [&] {
        const auto path = QFileDialog::getOpenFileName(&dlg, QObject::tr("Choisir un profil d’objectif"), st.profilePath, QObject::tr("Profils d’objectif (*.lcp *.LCP)"));
        if (path.isEmpty()) return;
        if (!loadLensProfile(path)) { QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Profil LCP non pris en charge ou illisible.")); return; }
        st.profilePath = path;
        st.lensfunProfile.clear();
        match->setChecked(false);
        showProfile();
    });
    QObject::connect(online, &QPushButton::clicked, &dlg, [&] {
        const auto xml = lensfun::choose(&dlg, {});
        if (xml.isEmpty()) return;
        if (!readLensProfile(xml)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Le profil Lensfun choisi est illisible."));
            return;
        }
        st.lensfunProfile = xml;
        st.profilePath.clear();
        match->setChecked(false);
        showProfile();
    });
    profileLayout->addWidget(match);
    buttonsRow->addWidget(lcp);
    buttonsRow->addWidget(online);
    profileLayout->addLayout(buttonsRow);
    profileLayout->addWidget(selected);
    root->addWidget(profile);

    auto* options = new QGroupBox(QObject::tr("Options de correction"));
    auto* optionsLayout = new QGridLayout(options);
    auto* distortion = new QCheckBox(QObject::tr("Déformation géométrique"));
    distortion->setObjectName(QStringLiteral("lensBatchDistortion"));
    auto* ca = new QCheckBox(QObject::tr("Aberration chromatique"));
    ca->setObjectName(QStringLiteral("lensBatchCa"));
    auto* vignette = new QCheckBox(QObject::tr("Vignetage"));
    vignette->setObjectName(QStringLiteral("lensBatchVignette"));
    auto* autoScale = new QCheckBox(QObject::tr("Mise à l'échelle auto de l'image"));
    autoScale->setObjectName(QStringLiteral("lensBatchAutoScale"));
    distortion->setChecked(st.distortion);
    ca->setChecked(st.ca);
    vignette->setChecked(st.vignette);
    autoScale->setChecked(st.autoScale);
    auto* edge = new QComboBox;
    edge->setObjectName(QStringLiteral("lensBatchEdge"));
    edge->addItems({QObject::tr("Extension du contour"), QObject::tr("Transparence"), QObject::tr("Couleur noire"), QObject::tr("Couleur blanche")});
    edge->setCurrentIndex(st.edge);
    optionsLayout->addWidget(distortion, 0, 0);
    optionsLayout->addWidget(ca, 0, 1);
    optionsLayout->addWidget(vignette, 0, 2);
    optionsLayout->addWidget(autoScale, 1, 0);
    optionsLayout->addWidget(new QLabel(QObject::tr("Contour :")), 1, 1, Qt::AlignRight);
    optionsLayout->addWidget(edge, 1, 2);
    root->addWidget(options);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (st.input.isEmpty() || st.output.isEmpty()) return; // les deux dossiers sont nécessaires
        dlg.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    st.format = type->currentData().toString();
    st.recursive = recursive->isChecked();
    st.matchBest = match->isChecked();
    st.distortion = distortion->isChecked();
    st.ca = ca->isChecked();
    st.vignette = vignette->isChecked();
    st.autoScale = autoScale->isChecked();
    st.edge = edge->currentIndex();
    st.save();
    return st;
}
