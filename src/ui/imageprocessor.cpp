#include "imageprocessor.h"
#include "core/colormode.h"

#include "core/geometry.h"
#include "exportdialog.h"
#include "imageio.h"
#include "psdfiles.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

void ImageProcessorSettings::load()
{
    QSettings s;
    s.beginGroup(QStringLiteral("imageProcessor"));
    useOpen = s.value(QStringLiteral("useOpen"), useOpen).toBool();
    inputDir = s.value(QStringLiteral("inputDir")).toString();
    subfolders = s.value(QStringLiteral("subfolders"), subfolders).toBool();
    sameLocation = s.value(QStringLiteral("sameLocation"), sameLocation).toBool();
    outputDir = s.value(QStringLiteral("outputDir")).toString();
    keepStructure = s.value(QStringLiteral("keepStructure"), keepStructure).toBool();
    jpeg = s.value(QStringLiteral("jpeg"), jpeg).toBool();
    quality = std::clamp(s.value(QStringLiteral("quality"), quality).toInt(), 0, 12);
    jpegResize = s.value(QStringLiteral("jpegResize"), jpegResize).toBool();
    jpegWidth = s.value(QStringLiteral("jpegWidth"), jpegWidth).toInt();
    jpegHeight = s.value(QStringLiteral("jpegHeight"), jpegHeight).toInt();
    psd = s.value(QStringLiteral("psd"), psd).toBool();
    psdMaximize = s.value(QStringLiteral("psdMaximize"), psdMaximize).toBool();
    psdResize = s.value(QStringLiteral("psdResize"), psdResize).toBool();
    psdWidth = s.value(QStringLiteral("psdWidth"), psdWidth).toInt();
    psdHeight = s.value(QStringLiteral("psdHeight"), psdHeight).toInt();
    srgb = s.value(QStringLiteral("srgb"), srgb).toBool();
    tiff = s.value(QStringLiteral("tiff"), tiff).toBool();
    tiffLzw = s.value(QStringLiteral("tiffLzw"), tiffLzw).toBool();
    tiffResize = s.value(QStringLiteral("tiffResize"), tiffResize).toBool();
    tiffWidth = s.value(QStringLiteral("tiffWidth"), tiffWidth).toInt();
    tiffHeight = s.value(QStringLiteral("tiffHeight"), tiffHeight).toInt();
    copyright = s.value(QStringLiteral("copyright")).toString();
    icc = s.value(QStringLiteral("icc"), icc).toBool();
    runAction = s.value(QStringLiteral("runAction"), runAction).toBool();
    actionSet = s.value(QStringLiteral("actionSet"), 0).toInt();
    action = s.value(QStringLiteral("action"), 0).toInt();
}

void ImageProcessorSettings::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("imageProcessor"));
    s.setValue(QStringLiteral("useOpen"), useOpen);
    s.setValue(QStringLiteral("inputDir"), inputDir);
    s.setValue(QStringLiteral("subfolders"), subfolders);
    s.setValue(QStringLiteral("sameLocation"), sameLocation);
    s.setValue(QStringLiteral("outputDir"), outputDir);
    s.setValue(QStringLiteral("keepStructure"), keepStructure);
    s.setValue(QStringLiteral("jpeg"), jpeg);
    s.setValue(QStringLiteral("quality"), quality);
    s.setValue(QStringLiteral("jpegResize"), jpegResize);
    s.setValue(QStringLiteral("jpegWidth"), jpegWidth);
    s.setValue(QStringLiteral("jpegHeight"), jpegHeight);
    s.setValue(QStringLiteral("psd"), psd);
    s.setValue(QStringLiteral("psdMaximize"), psdMaximize);
    s.setValue(QStringLiteral("psdResize"), psdResize);
    s.setValue(QStringLiteral("psdWidth"), psdWidth);
    s.setValue(QStringLiteral("psdHeight"), psdHeight);
    s.setValue(QStringLiteral("srgb"), srgb);
    s.setValue(QStringLiteral("tiff"), tiff);
    s.setValue(QStringLiteral("tiffLzw"), tiffLzw);
    s.setValue(QStringLiteral("tiffResize"), tiffResize);
    s.setValue(QStringLiteral("tiffWidth"), tiffWidth);
    s.setValue(QStringLiteral("tiffHeight"), tiffHeight);
    s.setValue(QStringLiteral("copyright"), copyright);
    s.setValue(QStringLiteral("icc"), icc);
    s.setValue(QStringLiteral("runAction"), runAction);
    s.setValue(QStringLiteral("actionSet"), actionSet);
    s.setValue(QStringLiteral("action"), action);
}

int jpegQuality(int q)
{
    return int(std::lround(std::clamp(q, 0, 12) / 12.0 * 99.0 + 1.0));
}

QStringList processorFolderFiles(const QString& dir, bool subfolders)
{
    QStringList patterns{QStringLiteral("*.imagine")};
    patterns << psdfiles::patterns();
    for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
    QStringList out;
    QDirIterator it(dir, patterns, QDir::Files, subfolders ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) out << it.next();
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return out;
}

void processImages(const ImageProcessorSettings& st, const std::vector<ProcessorSource>& sources, QStringList& written, QStringList& errors,
                   const std::function<bool(img::Document&, QString& error)>& runAction)
{
    if (!st.jpeg && !st.psd && !st.tiff) return;
    for (const ProcessorSource& src : sources) {
        QString base = st.sameLocation ? src.dir : st.outputDir;
        if (base.isEmpty()) {
            errors << QObject::tr("%1 : le document n'a jamais été enregistré, choisissez un dossier de destination").arg(src.stem);
            continue;
        }
        if (!st.sameLocation && st.keepStructure && !src.relDir.isEmpty()) base = QDir(base).filePath(src.relDir);
        img::Document doc;
        QString error;
        if (!src.load(doc, error)) {
            errors << QStringLiteral("%1 : %2").arg(src.stem, error);
            continue;
        }
        if (st.runAction && runAction && !runAction(doc, error)) {
            errors << QStringLiteral("%1 : %2").arg(src.stem, error);
            continue;
        }
        if (!st.copyright.isEmpty()) {
            doc.info.copyright = st.copyright.toStdString();
            doc.info.copyrightStatus = 1;
        }
        // Un fichier qui existe déjà n'est pas écrasé : « nom_1.jpg », « nom_2.jpg »…
        const auto freePath = [&](const QString& kind, const QString& suffix) -> QString {
            const QString folder = QDir(base).filePath(kind);
            if (!QDir().mkpath(folder)) {
                errors << QObject::tr("%1 : le dossier « %2 » n'a pas pu être créé").arg(src.stem, folder);
                return {};
            }
            QString path = QDir(folder).filePath(src.stem + QLatin1Char('.') + suffix);
            for (int n = 1; QFileInfo::exists(path); ++n) path = QDir(folder).filePath(QStringLiteral("%1_%2.%3").arg(src.stem).arg(n).arg(suffix));
            return path;
        };
        const auto writeTo = [&](const QString& kind, const QString& suffix, const QByteArray& bytes, const QString& why) {
            const QString path = freePath(kind, suffix);
            if (path.isEmpty()) return;
            QFile out(path);
            if (bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size()) {
                errors << QStringLiteral("%1 : %2").arg(src.stem, bytes.isEmpty() ? (why.isEmpty() ? QObject::tr("encodage impossible") : why) : out.errorString());
                return;
            }
            written << path;
        };
        const auto fitted = [](img::Document d, bool on, int width, int height) {
            if (on && width > 0 && height > 0)
                if (const auto [w, h] = img::fitSize(d.width(), d.height(), width, height, false); w != d.width() || h != d.height()) img::resizeDocument(d, w, h, img::Resample::Bicubic);
            return d;
        };
        if (st.psd) { // le document avec ses calques
            const QString path = freePath(QStringLiteral("PSD"), QStringLiteral("psd"));
            QString why;
            if (!path.isEmpty()) {
                if (psdfiles::write(path, fitted(doc, st.psdResize, st.psdWidth, st.psdHeight), why, nullptr, st.psdMaximize, st.icc)) written << path;
                else errors << QStringLiteral("%1 : %2").arg(src.stem, why);
            }
        }
        if (st.tiff) {
            imageio::WriteOptions o;
            o.tiff = st.tiffLzw ? img::TiffCompression::Lzw : img::TiffCompression::None;
            o.embed = st.icc;
            QString why;
            // L'image fusionnée sur du blanc, sans couche alpha (PhotoCraft #13898)
            img::Document flat = fitted(doc, st.tiffResize, st.tiffWidth, st.tiffHeight);
            img::flattenNative(flat, QObject::tr("Arrière-plan").toStdString());
            writeTo(QStringLiteral("TIFF"), QStringLiteral("tif"), imageio::write(flat, QStringLiteral("tif"), o, why), why);
        }
        if (!st.jpeg) continue;
        doc = fitted(std::move(doc), st.jpegResize, st.jpegWidth, st.jpegHeight);
        QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
        doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
        ExportEncoding e;
        e.format = QStringLiteral("jpg");
        e.quality = jpegQuality(st.quality);
        e.transparency = false;
        e.embed = st.icc;
        e.srgb = st.srgb;
        e.profile = imageio::shownProfile(doc);
        e.metadata = doc.info;
        writeTo(QStringLiteral("JPEG"), QStringLiteral("jpg"), encodeExport(image, e), {});
    }
}

namespace {

QGroupBox* step(int n, const QString& title, QLayout* content)
{
    auto* box = new QGroupBox;
    auto* row = new QHBoxLayout(box);
    auto* number = new QLabel(QString::number(n));
    QFont f = number->font();
    f.setPointSizeF(f.pointSizeF() * 1.8);
    f.setBold(true);
    number->setFont(f);
    number->setAlignment(Qt::AlignTop);
    row->addWidget(number);
    auto* col = new QVBoxLayout;
    auto* head = new QLabel(QStringLiteral("<b>%1</b>").arg(title));
    col->addWidget(head);
    col->addLayout(content);
    row->addLayout(col, 1);
    return box;
}

QSpinBox* pixels(const QString& name)
{
    auto* s = new QSpinBox;
    s->setObjectName(name);
    s->setRange(0, 300000);
    s->setSuffix(QStringLiteral(" px"));
    s->setSpecialValueText(QStringLiteral(" "));
    return s;
}

} // namespace

ImageProcessorDialog::ImageProcessorDialog(QWidget* parent, bool hasOpenImages, const std::vector<img::ActionSet>& sets)
    : QDialog(parent), hasOpen_(hasOpenImages)
{
    setWindowTitle(tr("Processeur d'images"));
    ImageProcessorSettings st;
    st.load();
    inputPath_ = st.inputDir;
    outputPath_ = st.outputDir;
    auto* main = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    main->addLayout(left, 1);

    // 1 : les images à traiter
    auto* g1 = new QGridLayout;
    useOpen_ = new QRadioButton(tr("Utiliser les images ouvertes"));
    useOpen_->setObjectName(QStringLiteral("ipUseOpen"));
    subfolders_ = new QCheckBox(tr("Inclure tous les sous-dossiers"));
    subfolders_->setObjectName(QStringLiteral("ipSubfolders"));
    subfolders_->setChecked(st.subfolders);
    useFolder_ = new QRadioButton;
    auto* chooseIn = new QPushButton(tr("Sélectionner un dossier…"));
    chooseIn->setObjectName(QStringLiteral("ipChooseInput"));
    inputDir_ = new QLabel;
    inputDir_->setObjectName(QStringLiteral("ipInputDir"));
    auto* openFirst = new QCheckBox(tr("Ouvrir la première image pour appliquer les paramètres"));
    openFirst->setEnabled(false);
    g1->addWidget(useOpen_, 0, 0, 1, 2);
    g1->addWidget(subfolders_, 0, 2);
    auto* inRow = new QHBoxLayout;
    inRow->addWidget(useFolder_);
    inRow->addWidget(chooseIn);
    inRow->addWidget(inputDir_, 1);
    g1->addLayout(inRow, 1, 0, 1, 3);
    g1->addWidget(openFirst, 2, 0, 1, 3);
    left->addWidget(step(1, tr("Sélectionner les images à traiter"), g1));
    (st.useOpen && hasOpen_ ? useOpen_ : useFolder_)->setChecked(true);
    useOpen_->setEnabled(hasOpen_);

    // 2 : l'emplacement d'enregistrement
    auto* g2 = new QGridLayout;
    sameLocation_ = new QRadioButton(tr("Enregistrer au même emplacement"));
    sameLocation_->setObjectName(QStringLiteral("ipSameLocation"));
    keepStructure_ = new QCheckBox(tr("Conserver la structure de dossiers"));
    keepStructure_->setObjectName(QStringLiteral("ipKeepStructure"));
    keepStructure_->setChecked(st.keepStructure);
    otherFolder_ = new QRadioButton;
    otherFolder_->setObjectName(QStringLiteral("ipOtherFolder"));
    auto* chooseOut = new QPushButton(tr("Sélectionner un dossier…"));
    chooseOut->setObjectName(QStringLiteral("ipChooseOutput"));
    outputDir_ = new QLabel;
    outputDir_->setObjectName(QStringLiteral("ipOutputDir"));
    g2->addWidget(sameLocation_, 0, 0, 1, 2);
    g2->addWidget(keepStructure_, 0, 2);
    auto* outRow = new QHBoxLayout;
    outRow->addWidget(otherFolder_);
    outRow->addWidget(chooseOut);
    outRow->addWidget(outputDir_, 1);
    g2->addLayout(outRow, 1, 0, 1, 3);
    left->addWidget(step(2, tr("Sélectionner l'emplacement d'enregistrement des images traitées"), g2));
    (st.sameLocation ? sameLocation_ : otherFolder_)->setChecked(true);

    // 3 : le type de fichier
    auto* g3 = new QGridLayout;
    jpeg_ = new QCheckBox(tr("Enregistrer au format JPEG"));
    jpeg_->setObjectName(QStringLiteral("ipJpeg"));
    jpeg_->setChecked(st.jpeg);
    jpegResize_ = new QCheckBox(tr("Redimensionner"));
    jpegResize_->setObjectName(QStringLiteral("ipJpegResize"));
    jpegResize_->setChecked(st.jpegResize);
    quality_ = new QSpinBox;
    quality_->setObjectName(QStringLiteral("ipQuality"));
    quality_->setRange(0, 12);
    quality_->setValue(st.quality);
    jpegWidth_ = pixels(QStringLiteral("ipJpegWidth"));
    jpegWidth_->setValue(st.jpegWidth);
    jpegHeight_ = pixels(QStringLiteral("ipJpegHeight"));
    jpegHeight_->setValue(st.jpegHeight);
    srgb_ = new QCheckBox(tr("Convertir le profil en sRVB"));
    srgb_->setObjectName(QStringLiteral("ipSrgb"));
    srgb_->setChecked(st.srgb);
    int r = 0;
    g3->addWidget(jpeg_, r, 0, 1, 2);
    g3->addWidget(jpegResize_, r++, 2, 1, 2);
    g3->addWidget(new QLabel(tr("Qualité :")), r, 0);
    g3->addWidget(quality_, r, 1);
    g3->addWidget(new QLabel(tr("L :")), r, 2);
    g3->addWidget(jpegWidth_, r++, 3);
    g3->addWidget(srgb_, r, 0, 1, 2);
    g3->addWidget(new QLabel(tr("H :")), r, 2);
    g3->addWidget(jpegHeight_, r++, 3);
    // PSD : le document avec ses calques
    psd_ = new QCheckBox(tr("Enregistrer au format PSD"));
    psd_->setObjectName(QStringLiteral("ipPsd"));
    psd_->setChecked(st.psd);
    psdResize_ = new QCheckBox(tr("Redimensionner"));
    psdResize_->setObjectName(QStringLiteral("ipPsdResize"));
    psdResize_->setChecked(st.psdResize);
    psdMaximize_ = new QCheckBox(tr("Maximiser la compatibilité"));
    psdMaximize_->setObjectName(QStringLiteral("ipPsdMaximize"));
    psdMaximize_->setChecked(st.psdMaximize);
    psdWidth_ = pixels(QStringLiteral("ipPsdWidth"));
    psdWidth_->setValue(st.psdWidth);
    psdHeight_ = pixels(QStringLiteral("ipPsdHeight"));
    psdHeight_->setValue(st.psdHeight);
    g3->addWidget(psd_, r, 0, 1, 2);
    g3->addWidget(psdResize_, r++, 2, 1, 2);
    g3->addWidget(psdMaximize_, r, 0, 1, 2);
    g3->addWidget(new QLabel(tr("L :")), r, 2);
    g3->addWidget(psdWidth_, r++, 3);
    g3->addWidget(new QLabel(tr("H :")), r, 2);
    g3->addWidget(psdHeight_, r++, 3);
    tiff_ = new QCheckBox(tr("Enregistrer au format TIFF"));
    tiff_->setObjectName(QStringLiteral("ipTiff"));
    tiff_->setChecked(st.tiff);
    tiffResize_ = new QCheckBox(tr("Redimensionner"));
    tiffResize_->setChecked(st.tiffResize);
    tiffLzw_ = new QCheckBox(tr("Compression LZW"));
    tiffLzw_->setObjectName(QStringLiteral("ipTiffLzw"));
    tiffLzw_->setChecked(st.tiffLzw);
    tiffWidth_ = pixels(QStringLiteral("ipTiffWidth"));
    tiffWidth_->setValue(st.tiffWidth);
    tiffHeight_ = pixels(QStringLiteral("ipTiffHeight"));
    tiffHeight_->setValue(st.tiffHeight);
    g3->addWidget(tiff_, r, 0, 1, 2);
    g3->addWidget(tiffResize_, r++, 2, 1, 2);
    g3->addWidget(tiffLzw_, r, 0, 1, 2);
    g3->addWidget(new QLabel(tr("L :")), r, 2);
    g3->addWidget(tiffWidth_, r++, 3);
    g3->addWidget(new QLabel(tr("H :")), r, 2);
    g3->addWidget(tiffHeight_, r++, 3);
    left->addWidget(step(3, tr("Type de fichier"), g3));

    // 4 : les préférences
    auto* g4 = new QGridLayout;
    // Exécuter l'action : une action du panneau Actions, sur chaque image avant son enregistrement
    runAction_ = new QCheckBox(tr("Exécuter l'action :"));
    runAction_->setObjectName(QStringLiteral("ipRunAction"));
    actionSet_ = new QComboBox;
    actionSet_->setObjectName(QStringLiteral("ipActionSet"));
    for (const img::ActionSet& a : sets) actionSet_->addItem(QString::fromStdString(a.name));
    action_ = new QComboBox;
    action_->setObjectName(QStringLiteral("ipAction"));
    std::vector<QStringList> names; // copie : la liste vit plus longtemps que l'argument
    for (const img::ActionSet& a : sets) {
        names.emplace_back();
        for (const img::Action& x : a.actions) names.back() << QString::fromStdString(x.name);
    }
    const auto fillActions = [this, names] {
        action_->clear();
        const int k = actionSet_->currentIndex();
        if (k >= 0 && k < static_cast<int>(names.size())) action_->addItems(names[static_cast<size_t>(k)]);
    };
    actionSet_->setCurrentIndex(std::clamp(st.actionSet, 0, std::max(0, actionSet_->count() - 1)));
    fillActions();
    action_->setCurrentIndex(std::clamp(st.action, 0, std::max(0, action_->count() - 1)));
    connect(actionSet_, &QComboBox::currentIndexChanged, this, [fillActions, this] {
        fillActions();
        updateState();
    });
    runAction_->setChecked(st.runAction);
    connect(runAction_, &QCheckBox::toggled, this, [this] { updateState(); });
    g4->addWidget(runAction_, 0, 0);
    g4->addWidget(actionSet_, 0, 1);
    g4->addWidget(action_, 0, 2);
    g4->addWidget(new QLabel(tr("Informations de copyright :")), 1, 0);
    copyright_ = new QLineEdit(st.copyright);
    copyright_->setObjectName(QStringLiteral("ipCopyright"));
    g4->addWidget(copyright_, 1, 1, 1, 2);
    icc_ = new QCheckBox(tr("Inclure le profil ICC"));
    icc_->setObjectName(QStringLiteral("ipIcc"));
    icc_->setChecked(st.icc);
    g4->addWidget(icc_, 2, 0, 1, 3);
    left->addWidget(step(4, tr("Préférences"), g4));

    // Boutons, à droite comme dans Photoshop
    auto* right = new QVBoxLayout;
    auto* run = new QPushButton(tr("Exécuter"));
    run->setObjectName(QStringLiteral("ipRun"));
    run->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* loadB = new QPushButton(tr("Charger…"));
    auto* saveB = new QPushButton(tr("Enregistrer…"));
    loadB->setEnabled(false);
    saveB->setEnabled(false);
    for (QPushButton* b : {run, cancel}) right->addWidget(b);
    right->addSpacing(12);
    for (QPushButton* b : {loadB, saveB}) right->addWidget(b);
    right->addStretch();
    main->addLayout(right);

    connect(chooseIn, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Sélectionner un dossier"), inputPath_);
        if (d.isEmpty()) return;
        inputPath_ = d;
        useFolder_->setChecked(true);
        updateState();
    });
    connect(chooseOut, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Sélectionner un dossier"), outputPath_);
        if (d.isEmpty()) return;
        outputPath_ = d;
        otherFolder_->setChecked(true);
        updateState();
    });
    for (QAbstractButton* b : std::initializer_list<QAbstractButton*>{useOpen_, useFolder_, sameLocation_, otherFolder_, jpeg_, jpegResize_, psd_, psdResize_, tiff_, tiffResize_, subfolders_})
        connect(b, &QAbstractButton::toggled, this, &ImageProcessorDialog::updateState);
    connect(run, &QPushButton::clicked, this, &ImageProcessorDialog::validate);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    updateState();
}

void ImageProcessorDialog::updateState()
{
    const QFontMetrics fm(inputDir_->font());
    inputDir_->setText(fm.elidedText(inputPath_, Qt::ElideMiddle, 260));
    inputDir_->setToolTip(inputPath_);
    outputDir_->setText(fm.elidedText(outputPath_, Qt::ElideMiddle, 260));
    outputDir_->setToolTip(outputPath_);
    subfolders_->setEnabled(useFolder_->isChecked());
    keepStructure_->setEnabled(useFolder_->isChecked() && subfolders_->isChecked() && otherFolder_->isChecked());
    for (QWidget* w : std::initializer_list<QWidget*>{quality_, jpegResize_, srgb_}) w->setEnabled(jpeg_->isChecked());
    jpegWidth_->setEnabled(jpeg_->isChecked() && jpegResize_->isChecked());
    jpegHeight_->setEnabled(jpeg_->isChecked() && jpegResize_->isChecked());
    psdResize_->setEnabled(psd_->isChecked());
    psdMaximize_->setEnabled(psd_->isChecked());
    for (QWidget* w : {psdWidth_, psdHeight_}) w->setEnabled(psd_->isChecked() && psdResize_->isChecked());
    for (QWidget* w : std::initializer_list<QWidget*>{tiffLzw_, tiffResize_}) w->setEnabled(tiff_->isChecked());
    for (QSpinBox* b : {tiffWidth_, tiffHeight_}) b->setEnabled(tiff_->isChecked() && tiffResize_->isChecked());
    // Exécuter l'action : il faut une action dans le panneau Actions
    runAction_->setEnabled(actionSet_->count() > 0);
    actionSet_->setEnabled(runAction_->isEnabled() && runAction_->isChecked());
    action_->setEnabled(runAction_->isEnabled() && runAction_->isChecked() && action_->count() > 0);
}

void ImageProcessorDialog::validate()
{
    const ImageProcessorSettings st = settings();
    // Les messages de Photoshop
    if (!st.jpeg && !st.psd && !st.tiff) {
        QMessageBox::warning(this, windowTitle(), tr("Vous devez enregistrer au moins un type de fichier."));
        return;
    }
    if (!st.useOpen && (st.inputDir.isEmpty() || !QFileInfo(st.inputDir).isDir())) {
        QMessageBox::warning(this, windowTitle(), tr("Sélectionnez un dossier source."));
        return;
    }
    if (!st.sameLocation && (st.outputDir.isEmpty() || !QFileInfo(st.outputDir).isDir())) {
        QMessageBox::warning(this, windowTitle(), tr("Sélectionnez un dossier de destination."));
        return;
    }
    if ((st.jpeg && st.jpegResize && (st.jpegWidth <= 0 || st.jpegHeight <= 0)) || (st.psd && st.psdResize && (st.psdWidth <= 0 || st.psdHeight <= 0)) ||
        (st.tiff && st.tiffResize && (st.tiffWidth <= 0 || st.tiffHeight <= 0))) {
        QMessageBox::warning(this, windowTitle(), tr("Indiquez une largeur et une hauteur pour le redimensionnement."));
        return;
    }
    st.save();
    accept();
}

ImageProcessorSettings ImageProcessorDialog::settings() const
{
    ImageProcessorSettings st;
    st.useOpen = useOpen_->isChecked();
    st.inputDir = inputPath_;
    st.subfolders = subfolders_->isChecked();
    st.sameLocation = sameLocation_->isChecked();
    st.outputDir = outputPath_;
    st.keepStructure = keepStructure_->isEnabled() && keepStructure_->isChecked();
    st.jpeg = jpeg_->isChecked();
    st.quality = quality_->value();
    st.jpegResize = jpegResize_->isChecked();
    st.jpegWidth = jpegWidth_->value();
    st.jpegHeight = jpegHeight_->value();
    st.psd = psd_->isChecked();
    st.psdMaximize = psdMaximize_->isChecked();
    st.psdResize = psdResize_->isChecked();
    st.psdWidth = psdWidth_->value();
    st.psdHeight = psdHeight_->value();
    st.srgb = srgb_->isChecked();
    st.tiff = tiff_->isChecked();
    st.tiffLzw = tiffLzw_->isChecked();
    st.tiffResize = tiffResize_->isChecked();
    st.tiffWidth = tiffWidth_->value();
    st.tiffHeight = tiffHeight_->value();
    st.copyright = copyright_->text();
    st.icc = icc_->isChecked();
    st.runAction = runAction_->isChecked() && action_->count() > 0;
    st.actionSet = actionSet_->currentIndex();
    st.action = action_->currentIndex();
    return st;
}
