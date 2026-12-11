#include "lensbatch.h"

#include "imageprocessor.h"
#include "session.h"

#include "core/exif.h"
#include "core/lens.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>
#include <cstring>

namespace {

// Types de fichier de PhotoCraft, dans son ordre ; PSD n'a pas encore d'écriture dans Imagine, et TIFF dépend du
// module d'images de Qt installé
struct FileType {
    const char* id;
    const char* label;
    const char* writer; // nom du format pour QImageWriter (vide : pas d'écriture)
};
constexpr FileType kTypes[] = {{"jpg", "JPEG", "jpeg"}, {"png", "PNG", "png"}, {"psd", "PSD", ""}, {"tif", "TIFF", "tiff"}};

bool writable(const FileType& t) { return *t.writer && QImageWriter::supportedImageFormats().contains(QByteArray(t.writer)); }

QImage loadFlat(const QString& path, QString& error)
{
    if (QFileInfo(path).suffix().toLower() == QLatin1String("imagine")) {
        img::Document doc;
        if (!Session::readNative(path, doc, error)) return {};
        QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
        doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
        return image;
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) error = reader.errorString();
    return image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
}

} // namespace

void LensBatchSettings::load()
{
    const QSettings s;
    input = s.value(QStringLiteral("lensBatch/input")).toString();
    output = s.value(QStringLiteral("lensBatch/output")).toString();
    format = s.value(QStringLiteral("lensBatch/format"), format).toString();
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
    s.setValue(QStringLiteral("lensBatch/matchBest"), matchBest);
    s.setValue(QStringLiteral("lensBatch/distortion"), distortion);
    s.setValue(QStringLiteral("lensBatch/ca"), ca);
    s.setValue(QStringLiteral("lensBatch/vignette"), vignette);
    s.setValue(QStringLiteral("lensBatch/autoScale"), autoScale);
    s.setValue(QStringLiteral("lensBatch/edge"), edge);
}

void runLensBatch(const LensBatchSettings& st, QStringList& written, QStringList& errors)
{
    if (!QDir().mkpath(st.output)) {
        errors << QObject::tr("le dossier « %1 » n'a pas pu être créé").arg(st.output);
        return;
    }
    for (const QString& path : processorFolderFiles(st.input, false)) {
        const QFileInfo info(path);
        const QString stem = info.completeBaseName();
        QString error;
        const QImage source = loadFlat(path, error);
        if (source.isNull()) {
            errors << QStringLiteral("%1 : %2").arg(info.fileName(), error.isEmpty() ? QObject::tr("lecture impossible") : error);
            continue;
        }
        // Le profil d'après la focale du fichier (sans focale : aucun profil)
        img::LensCorrection lc;
        if (st.matchBest) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = f.read(256 * 1024); // l'EXIF est en tête du fichier
                const img::CameraInfo cam = img::readCameraInfo(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
                if (cam.bestFocal() > 0) lc.profile = img::genericLensProfile(cam.bestFocal());
            }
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
        QImage toWrite = out.convertToFormat(QImage::Format_RGBA8888);
        int quality = -1;
        if (ext == QLatin1String("jpg")) {
            // Sans transparence : fond blanc
            QImage opaque(out.size(), QImage::Format_RGB32);
            opaque.fill(Qt::white);
            QPainter(&opaque).drawImage(0, 0, out);
            toWrite = opaque;
            quality = jpegQuality(12);
        }
        const QString target = QDir(st.output).filePath(stem + QLatin1Char('.') + ext);
        QByteArray format = ext.toLatin1();
        for (const FileType& t : kTypes)
            if (ext == QLatin1String(t.id)) format = t.writer;
        QImageWriter writer(target, format);
        if (quality > 0) writer.setQuality(quality);
        if (!writer.write(toWrite)) {
            errors << QStringLiteral("%1 : %2").arg(info.fileName(), writer.errorString());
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
    root->addWidget(sources);

    auto* dest = new QGroupBox(QObject::tr("Dossier de destination"));
    auto* destLayout = new QVBoxLayout(dest);
    destLayout->addLayout(folderRow(QStringLiteral("lensBatchOutput"), st.output, QObject::tr("Choisir le dossier de destination")));
    auto* typeRow = new QHBoxLayout;
    typeRow->addWidget(new QLabel(QObject::tr("Type de fichier :")));
    auto* type = new QComboBox;
    type->setObjectName(QStringLiteral("lensBatchFormat"));
    for (const FileType& t : kTypes) type->addItem(QString::fromLatin1(t.label), QString::fromLatin1(t.id));
    if (auto* model = qobject_cast<QStandardItemModel*>(type->model()))
        for (int i = 0; i < type->count(); ++i) model->item(i)->setEnabled(writable(kTypes[i]));
    // Sans le choix retenu : TIFF (le plus proche du PSD de PhotoCraft), sinon PNG
    int current = type->findData(st.format);
    if (current < 0 || !writable(kTypes[current])) current = writable(kTypes[3]) ? 3 : 1;
    type->setCurrentIndex(current);
    typeRow->addWidget(type);
    typeRow->addStretch();
    destLayout->addLayout(typeRow);
    root->addWidget(dest);

    auto* profile = new QGroupBox(QObject::tr("Profil de correction de l'objectif"));
    auto* profileLayout = new QHBoxLayout(profile);
    auto* match = new QCheckBox(QObject::tr("Correspondance du meilleur profil"));
    match->setObjectName(QStringLiteral("lensBatchMatchBest"));
    match->setChecked(st.matchBest);
    auto* lcp = new QPushButton(QObject::tr("Choisir..."));
    lcp->setEnabled(false); // profils LCP : pas encore lus
    profileLayout->addWidget(match);
    profileLayout->addWidget(lcp);
    profileLayout->addStretch();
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
    st.matchBest = match->isChecked();
    st.distortion = distortion->isChecked();
    st.ca = ca->isChecked();
    st.vignette = vignette->isChecked();
    st.autoScale = autoScale->isChecked();
    st.edge = edge->currentIndex();
    st.save();
    return st;
}
