#include "lensbatch.h"
#include "lensprofile.h"
#include "lenssearch.h"
#include <QMessageBox>

#include "imageprocessor.h"
#include "session.h"
#include "psdfiles.h"
#include "rawopen.h"

#include "core/colormanage.h"
#include "core/colormode.h"
#include "core/exif.h"
#include "core/lens.h"
#include "imageio.h"

#include <QCheckBox>
#include <QColorSpace>
#include <QComboBox>
#include <QCoreApplication>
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

// Une source en niveaux de gris 8 bits s'écrit en RVB 8 bits, quel que soit le type de fichier (PhotoCraft #13990)
void inRgb(img::Document& doc)
{
    if (doc.color.format.mode == img::ColorMode::Grayscale && doc.color.format.sample == img::SampleType::U8)
        img::convertMode(doc, img::ColorMode::Rgb, false, {});
}

bool isNative(const QString& path) { return QFileInfo(path).suffix().toLower() == QLatin1String("imagine"); }

bool load(const QString& path, img::Document& doc, QString& error)
{
    if (!(isNative(path) ? Session::readNative(path, doc, error) : psdfiles::matches(path) ? psdfiles::read(path, doc, error) : imageio::read(path, {}, doc, error)))
        return false;
    if (error = lensModeRefusal(doc.color.format); !error.isEmpty()) return false;
    inRgb(doc);
    return true;
}

QImage flat(const img::Document& doc, bool tagged)
{
    QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
    doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
    if (tagged) imageio::tag(image, imageio::shownProfile(doc)); // le profil suit l'image jusqu'au fichier écrit
    return image;
}

// Une source RVB ou gris 16 bits garde son mode et sa profondeur (PhotoCraft #13990) : la correction passe sur ses valeurs
void correctNative(img::Document& doc, const img::LensCorrection& lc)
{
    const auto plain = [&] {
        const img::Layer& l = doc.layer(0);
        return l.hasPixels() && l.visible && l.opacity == 255 && l.fillOpacity == 255 && l.blend == img::BlendMode::Normal && !l.mask && !l.vmask && !l.stroke &&
               !l.text && !l.smart && !(l.style && l.style->active()) && l.advanced.isDefault();
    };
    if (doc.layerCount() != 1 || !plain()) img::flattenNative(doc, Session::tr("Arrière-plan").toStdString());
    if (lc.identity()) return;
    img::Layer& l = doc.layer(0);
    img::applyFilter(l, doc.bounds(), {}, false, [&lc](img::FloatImage& px, int w, int h, int, int) { img::lensCorrectStraight(px, w, h, lc); }, false,
                     img::FilterReach::Canvas, img::lensExact(lc));
    if (l.background && lc.edge == img::LensEdge::Transparency) { // un arrière-plan n'a pas de transparence
        l.background = false;
        l.name = Session::tr("Calque 0").toStdString();
    }
}

} // namespace

QString lensModeRefusal(const img::PixelFormat& f)
{
    switch (f.mode) {
    case img::ColorMode::Rgb: return f.sample == img::SampleType::F32 ? QObject::tr("la Correction de l'objectif ne prend pas les images en 32 bits par couche") : QString();
    case img::ColorMode::Cmyk: return QObject::tr("la Correction de l'objectif ne prend pas les images en couleurs CMJN");
    case img::ColorMode::Lab: return QObject::tr("la Correction de l'objectif ne prend pas les images en couleurs Lab");
    case img::ColorMode::Multichannel: return QObject::tr("la Correction de l'objectif ne prend pas les images Multicouche");
    default: return {};
    }
}

static LensBatchSettings& keptSettings()
{
    static LensBatchSettings kept;
    return kept;
}

void LensBatchSettings::load() { *this = keptSettings(); }

void LensBatchSettings::save() const
{
    LensBatchSettings& kept = keptSettings();
    kept = *this;
    kept.input.clear();
    kept.output.clear();
    kept.recursive = false;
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
        if (rawio::isRawFile(target)) { // rien ne remplace une photo RAW, quel que soit son suffixe
            errors << QCoreApplication::translate("MainWindow", "« %1 » est une photo RAW, qu'Imagine ne remplace pas. Enregistrez dans un autre fichier.").arg(stem + '.' + st.format);
            continue;
        }
        targets.insert(target);
        QString error;
        img::Document doc;
        const bool read = load(path, doc, error);
        const bool native = read && doc.color.format.sample != img::SampleType::U8;
        const QImage source = read && !native ? flat(doc, !isNative(path)) : QImage();
        if (!read || (!native && source.isNull())) {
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
        const int w = doc.width(), h = doc.height();
        if (st.autoScale && lc.edge != img::LensEdge::Extension && !lc.identity()) lc.scale = img::lensAutoScale(lc, {0, 0, w, h});
        const QString ext = st.format;
        imageio::WriteOptions w2;
        w2.quality = jpegQuality(12);
        const auto store = [&](const QByteArray& bytes) {
            QSaveFile file(target);
            if (bytes.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
                errors << QStringLiteral("%1 : %2").arg(info.fileName(), bytes.isEmpty() ? error : file.errorString());
            else written << target;
        };
        if (native) {
            correctNative(doc, lc);
            w2.embed = img::embeddedProfile(doc.color) != nullptr;
            if (ext != QLatin1String("psd")) store(imageio::write(doc, ext, w2, error)); // un JPEG n'a que 8 bits
            else if (psdfiles::write(target, doc, error)) written << target;
            else errors << QStringLiteral("%1 : %2").arg(info.fileName(), error);
            continue;
        }
        QImage out = source.copy();
        if (!lc.identity()) {
            // Lignes de QImage alignées sur 4 octets : en RGBA, la largeur suffit
            std::vector<uint8_t> in(static_cast<size_t>(w) * static_cast<size_t>(h) * 4), res(in.size());
            for (int y = 0; y < h; ++y) std::memcpy(in.data() + static_cast<size_t>(y) * w * 4, source.constScanLine(y), static_cast<size_t>(w) * 4);
            img::lensCorrect(in.data(), w, h, lc, res.data());
            for (int y = 0; y < h; ++y) std::memcpy(out.scanLine(y), res.data() + static_cast<size_t>(y) * w * 4, static_cast<size_t>(w) * 4);
        }
        // Le profil d'origine ; l'image corrigée est en 8 bits par couche
        const std::vector<uint8_t> profile = [&] {
            const QByteArray b = source.colorSpace().iccProfile();
            return std::vector<uint8_t>(b.begin(), b.end());
        }();
        if (ext == QLatin1String("psd")) {
            img::Document corrected = Session::documentFromImage(out);
            if (!profile.empty()) corrected.color.setProfile(img::IccProfile::parse(profile));
            if (psdfiles::write(target, corrected, error)) written << target;
            else errors << QStringLiteral("%1 : %2").arg(info.fileName(), error);
            continue;
        }
        w2.embed = !profile.empty(); // une image sans profil le reste
        store(imageio::writeImage(out, profile.empty() ? nullptr : img::IccProfile::parse(profile), ext, w2, error));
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
    return st;
}
