#include "printdialog.h"

#include "core/document.h"
#include "colorpicker.h"
#include "fileinfodialog.h"
#include "session.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPageSetupDialog>
#include <QPainter>
#include <QPainterPath>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <cmath>

const char* const kPdfPrinter = QT_TRANSLATE_NOOP("PrintDialog", "Enregistrer au format PDF");

namespace {

constexpr double kCm = 72.0 / 2.54; // points par centimètre

// Formats de papier proposés
const QPageSize::PageSizeId kPapers[] = {QPageSize::A4, QPageSize::A3, QPageSize::A5, QPageSize::Letter, QPageSize::Legal, QPageSize::Tabloid};

QPageSize pageSize(const QString& key)
{
    for (QPageSize::PageSizeId id : kPapers)
        if (QPageSize::key(id) == key) return QPageSize(id);
    return QPageSize(QPageSize::A4);
}

// Taille de la feuille en points, orientation comprise
QSizeF paperPoints(const PrintOptions& o)
{
    const QSizeF s = pageSize(o.paper).size(QPageSize::Point);
    return o.orientation == QPageLayout::Landscape ? s.transposed() : s;
}

// Zone que l'imprimante peut couvrir, en points ; rien pour un fichier PDF ou si le pilote ne la donne pas
std::optional<img::PrintRect> printableArea(const PrintOptions& o)
{
    if (o.printer.isEmpty() || o.printer == QLatin1String(kPdfPrinter)) return std::nullopt;
    static QHash<QString, QMarginsF> known; // l'aperçu la relit à chaque réglage
    const QSizeF paper = paperPoints(o);
    const QString key = QStringList{o.printer, o.paper, QString::number(o.orientation)}.join(QLatin1Char('\n'));
    auto it = known.find(key);
    if (it == known.end()) {
        const QPrinterInfo info = QPrinterInfo::printerInfo(o.printer);
        if (info.isNull()) return std::nullopt;
        QPrinter printer(info, QPrinter::HighResolution);
        printer.setPageLayout(QPageLayout(pageSize(o.paper), o.orientation, QMarginsF(), QPageLayout::Point));
        it = known.insert(key, printer.pageLayout().minimumMargins());
    }
    const QMarginsF m = *it;
    const img::PrintRect r{m.left(), m.top(), paper.width() - m.left() - m.right(), paper.height() - m.top() - m.bottom()};
    if (!(r.w > 0 && r.h > 0) || m.isNull()) return std::nullopt;
    // Emulsion vers le bas : la feuille est retournée, sa zone imprimable aussi
    return o.emulsionDown ? img::PrintRect{paper.width() - r.x - r.w, r.y, r.w, r.h} : r;
}

// L'image imprimée : l'image fusionnée, ou le rectangle de la sélection
QImage printImage(Session* s, bool selectionOnly)
{
    QImage image = s->render();
    if (selectionOnly && s->doc().hasSelection()) {
        const img::Rect b = s->doc().selection().bounds();
        image = image.copy(b.x, b.y, b.w, b.h);
    }
    return image;
}

QString labelOf(Session* s) { return s->title(); }
QString descriptionOf(Session* s) { return QString::fromStdString(s->doc().info.description); }

} // namespace

void PrintOptions::load()
{
    QSettings st;
    st.beginGroup(QStringLiteral("print"));
    printer = st.value(QStringLiteral("printer"), printer).toString();
    copies = st.value(QStringLiteral("copies"), copies).toInt();
    orientation = st.value(QStringLiteral("landscape"), false).toBool() ? QPageLayout::Landscape : QPageLayout::Portrait;
    paper = st.value(QStringLiteral("paper"), paper).toString();
    settings.center = st.value(QStringLiteral("center"), true).toBool();
    settings.top = st.value(QStringLiteral("top"), 0.0).toDouble();
    settings.left = st.value(QStringLiteral("left"), 0.0).toDouble();
    settings.scale = st.value(QStringLiteral("scale"), 100.0).toDouble();
    settings.scaleToFit = st.value(QStringLiteral("scaleToFit"), false).toBool();
    settings.marks.cornerCrop = st.value(QStringLiteral("cornerCrop"), false).toBool();
    settings.marks.centerCrop = st.value(QStringLiteral("centerCrop"), false).toBool();
    settings.marks.registration = st.value(QStringLiteral("registration"), false).toBool();
    settings.marks.bleed = st.value(QStringLiteral("bleed"), 0.0).toDouble();
    settings.border = std::clamp(st.value(QStringLiteral("border"), 0.0).toDouble(), 0.0, img::kMaxPrintBorder);
    background = QColor(st.value(QStringLiteral("background"), QStringLiteral("#ffffff")).toString());
    if (!background.isValid()) background = Qt::white;
    labels = st.value(QStringLiteral("labels"), false).toBool();
    description = st.value(QStringLiteral("description"), false).toBool();
    emulsionDown = st.value(QStringLiteral("emulsionDown"), false).toBool();
    negative = st.value(QStringLiteral("negative"), false).toBool();
}

void PrintOptions::save() const
{
    QSettings st;
    st.beginGroup(QStringLiteral("print"));
    st.setValue(QStringLiteral("printer"), printer);
    st.setValue(QStringLiteral("copies"), copies);
    st.setValue(QStringLiteral("landscape"), orientation == QPageLayout::Landscape);
    st.setValue(QStringLiteral("paper"), paper);
    st.setValue(QStringLiteral("center"), settings.center);
    st.setValue(QStringLiteral("top"), settings.top);
    st.setValue(QStringLiteral("left"), settings.left);
    st.setValue(QStringLiteral("scale"), settings.scale);
    st.setValue(QStringLiteral("scaleToFit"), settings.scaleToFit);
    st.setValue(QStringLiteral("cornerCrop"), settings.marks.cornerCrop);
    st.setValue(QStringLiteral("centerCrop"), settings.marks.centerCrop);
    st.setValue(QStringLiteral("registration"), settings.marks.registration);
    st.setValue(QStringLiteral("bleed"), settings.marks.bleed);
    st.setValue(QStringLiteral("border"), settings.border);
    st.setValue(QStringLiteral("background"), background.name());
    st.setValue(QStringLiteral("labels"), labels);
    st.setValue(QStringLiteral("description"), description);
    st.setValue(QStringLiteral("emulsionDown"), emulsionDown);
    st.setValue(QStringLiteral("negative"), negative);
}

void paintPrintPage(QPainter& p, const QSizeF& paper, const QImage& source, const img::PrintLayout& layout, const PrintOptions& o,
                    const QString& label, const QString& description)
{
    p.save();
    p.fillRect(QRectF(QPointF(0, 0), paper), o.background);
    if (o.emulsionDown) { // Emulsion vers le bas : la feuille en miroir, de gauche à droite
        p.translate(paper.width(), 0);
        p.scale(-1, 1);
    }
    QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (o.negative) image.invertPixels(QImage::InvertRgb); // Négatif
    const img::PrintRect& r = layout.image;
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(r.x, r.y, r.w, r.h), image);
    if (o.settings.border > 0) { // Contour noir centré sur le bord de l'image, sous les repères (PhotoCraft #14147)
        QPen frame(Qt::black, o.settings.border);
        frame.setJoinStyle(Qt::MiterJoin);
        p.setPen(frame);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(r.x, r.y, r.w, r.h));
    }
    QPen pen(Qt::black);
    pen.setWidthF(0.3);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    for (const img::PrintSegment& s : img::printMarkSegments(o.settings.marks, r)) p.drawLine(QPointF(s.x0, s.y0), QPointF(s.x1, s.y1));
    for (const auto& c : img::registrationCenters(o.settings.marks, r)) p.drawEllipse(QPointF(c[0], c[1]), 5.0, 5.0);
    if (const auto stars = img::registrationStars(o.settings.marks, r); !stars.empty()) {
        QPainterPath path;
        for (const auto& w : stars) path.addPolygon(QPolygonF{{w[0][0], w[0][1]}, {w[1][0], w[1][1]}, {w[2][0], w[2][1]}, {w[3][0], w[3][1]}, {w[0][0], w[0][1]}});
        p.fillPath(path, Qt::black);
    }
    QFont font(QStringLiteral("Helvetica"));
    font.setPixelSize(8);
    p.setFont(font);
    const double pad = o.settings.marks.any() ? 30 : 6;
    if (o.labels && !label.isEmpty()) p.drawText(QPointF(r.x, r.y - pad), label); // Etiquettes : au-dessus de l'image
    if (o.description && !description.isEmpty()) // Description (Fichier › Informations) : sous l'image
        p.drawText(QRectF(r.x, r.y + r.h + pad, std::max(r.w, 200.0), 200), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, description);
    p.restore();
}

bool printDocument(QWidget* parent, Session* session, const PrintOptions& o, QString pdfPath, QString* error)
{
    const QImage image = printImage(session, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(image.width(), image.height(), session->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
    const auto fail = [&](const QString& why) {
        if (error) *error = why;
        return false;
    };
    if (!layout) return fail(QObject::tr("Le fond perdu ne laisse aucune image dans la zone de coupe."));
    QPrinter printer(QPrinter::HighResolution);
    if (o.printer == QLatin1String(kPdfPrinter)) {
        if (pdfPath.isEmpty()) {
            const QString dir = session->path().isEmpty() ? QDir::homePath() : QFileInfo(session->path()).path();
            pdfPath = QFileDialog::getSaveFileName(parent, QObject::tr("Enregistrer au format PDF"),
                                                   dir + QLatin1Char('/') + session->title() + QStringLiteral(".pdf"), QStringLiteral("PDF (*.pdf)"));
            if (pdfPath.isEmpty()) return false;
        }
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(pdfPath);
    } else if (!o.printer.isEmpty()) {
        printer.setPrinterName(o.printer);
    }
    printer.setDocName(session->title());
    printer.setCopyCount(o.copies);
    printer.setFullPage(true);
    printer.setPageLayout(QPageLayout(pageSize(o.paper), o.orientation, QMarginsF()));
    QPainter p;
    if (!p.begin(&printer)) return fail(QObject::tr("L'imprimante « %1 » n'est pas disponible.").arg(o.printer));
    // Coordonnées en points : la feuille entière, origine en haut à gauche
    const QRectF full = printer.paperRect(QPrinter::DevicePixel);
    p.scale(full.width() / paper.width(), full.height() / paper.height());
    paintPrintPage(p, paper, image, *layout, o, labelOf(session), descriptionOf(session));
    p.end();
    return true;
}

PrintDialog::PrintDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    setWindowTitle(tr("Paramètres d'impression Photoshop"));
    PrintOptions o;
    o.load();
    auto* main = new QHBoxLayout(this);

    // Aperçu de la feuille
    auto* left = new QVBoxLayout;
    preview_ = new QLabel;
    preview_->setObjectName(QStringLiteral("printPreview"));
    preview_->setMinimumSize(320, 400);
    preview_->setAlignment(Qt::AlignCenter);
    left->addWidget(preview_, 1);
    warning_ = new QLabel;
    warning_->setObjectName(QStringLiteral("printWarning"));
    warning_->setWordWrap(true);
    left->addWidget(warning_);
    for (const QString& t : {tr("Correspondance des couleurs"), tr("Couleurs non imprimables"), tr("Afficher le blanc du papier")}) {
        auto* c = new QCheckBox(t);
        c->setEnabled(false);
        left->addWidget(c);
    }
    main->addLayout(left, 1);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(400);
    auto* panel = new QWidget;
    auto* right = new QVBoxLayout(panel);
    scroll->setWidget(panel);

    auto* setup = new QGroupBox(tr("Configuration d'imprimante"));
    auto* setupForm = new QFormLayout(setup);
    printer_ = new QComboBox;
    printer_->setObjectName(QStringLiteral("printPrinter"));
    const QString defaultPrinter = QPrinterInfo::defaultPrinterName();
    for (const QString& name : QPrinterInfo::availablePrinterNames()) printer_->addItem(name, name);
    printer_->addItem(tr(kPdfPrinter), QString::fromLatin1(kPdfPrinter));
    const QString wanted = o.printer.isEmpty() ? defaultPrinter : o.printer;
    printer_->setCurrentIndex(std::max(0, printer_->findData(wanted)));
    setupForm->addRow(tr("Imprimante :"), printer_);
    copies_ = new QSpinBox;
    copies_->setObjectName(QStringLiteral("printCopies"));
    copies_->setRange(1, 999);
    copies_->setValue(o.copies);
    auto* settingsButton = new QPushButton(tr("Paramètres d'impression…"));
    auto* copiesRow = new QHBoxLayout;
    copiesRow->addWidget(copies_);
    copiesRow->addWidget(settingsButton);
    setupForm->addRow(tr("Copies :"), copiesRow);
    paper_ = new QComboBox;
    paper_->setObjectName(QStringLiteral("printPaper"));
    for (QPageSize::PageSizeId id : kPapers) paper_->addItem(QPageSize::name(id), QPageSize::key(id));
    paper_->setCurrentIndex(std::max(0, paper_->findData(o.paper)));
    setupForm->addRow(tr("Format du papier :"), paper_);
    portrait_ = new QRadioButton(tr("Portrait"));
    landscape_ = new QRadioButton(tr("Paysage"));
    landscape_->setObjectName(QStringLiteral("printLandscape"));
    (o.orientation == QPageLayout::Landscape ? landscape_ : portrait_)->setChecked(true);
    auto* orient = new QHBoxLayout;
    orient->addWidget(portrait_);
    orient->addWidget(landscape_);
    setupForm->addRow(tr("Mise en page :"), orient);
    right->addWidget(setup);

    auto* color = new QGroupBox(tr("Gestion des couleurs"));
    auto* colorForm = new QFormLayout(color);
    handling_ = new QComboBox;
    handling_->addItems({tr("L'imprimante gère les couleurs"), tr("Photoshop gère les couleurs"), tr("Séparations"), tr("Pas de gestion des couleurs")});
    if (auto* model = qobject_cast<QStandardItemModel*>(handling_->model()))
        for (int i : {1, 2}) model->item(i)->setEnabled(false);
    colorForm->addRow(tr("Gestion des couleurs :"), handling_);
    auto* profile = new QComboBox;
    profile->addItem(tr("Profil de travail : sRVB IEC61966-2.1"));
    profile->setEnabled(false);
    colorForm->addRow(tr("Profil de l'imprimante :"), profile);
    auto* intent = new QComboBox;
    intent->addItems({tr("Perception"), tr("Saturation"), tr("Colorimétrie relative"), tr("Colorimétrie absolue")});
    intent->setCurrentIndex(2);
    intent->setEnabled(false);
    colorForm->addRow(tr("Mode de rendu :"), intent);
    auto* bpc = new QCheckBox(tr("Compensation du point noir"));
    bpc->setChecked(true);
    bpc->setEnabled(false);
    colorForm->addRow(bpc);
    right->addWidget(color);

    auto* pos = new QGroupBox(tr("Position et taille"));
    auto* posLayout = new QVBoxLayout(pos);
    auto* posRow = new QHBoxLayout;
    center_ = new QCheckBox(tr("Centrer"));
    center_->setObjectName(QStringLiteral("printCenter"));
    center_->setChecked(o.settings.center);
    const auto cmSpin = [](const QString& name, double lo, double hi) {
        auto* s = new QDoubleSpinBox;
        s->setObjectName(name);
        s->setRange(lo, hi);
        s->setDecimals(2);
        s->setSuffix(QStringLiteral(" cm"));
        s->setKeyboardTracking(false);
        return s;
    };
    top_ = cmSpin(QStringLiteral("printTop"), -1000, 1000);
    left_ = cmSpin(QStringLiteral("printLeft"), -1000, 1000);
    top_->setValue(o.settings.top * 2.54);
    left_->setValue(o.settings.left * 2.54);
    posRow->addWidget(center_);
    posRow->addWidget(new QLabel(tr("Haut :")));
    posRow->addWidget(top_);
    posRow->addWidget(new QLabel(tr("Gauche :")));
    posRow->addWidget(left_);
    posLayout->addWidget(new QLabel(tr("Position")));
    posLayout->addLayout(posRow);
    posLayout->addWidget(new QLabel(tr("Taille d'impression mise à l'échelle")));
    fit_ = new QCheckBox(tr("Mise à l'échelle du support"));
    fit_->setObjectName(QStringLiteral("printFit"));
    fit_->setChecked(o.settings.scaleToFit);
    posLayout->addWidget(fit_);
    auto* sizeForm = new QFormLayout;
    scale_ = new QDoubleSpinBox;
    scale_->setObjectName(QStringLiteral("printScale"));
    scale_->setRange(1, 10000);
    scale_->setDecimals(2);
    scale_->setSuffix(QStringLiteral(" %"));
    scale_->setKeyboardTracking(false);
    scale_->setValue(o.settings.scale);
    height_ = cmSpin(QStringLiteral("printHeight"), 0.01, 100000);
    width_ = cmSpin(QStringLiteral("printWidth"), 0.01, 100000);
    sizeForm->addRow(tr("Echelle :"), scale_);
    sizeForm->addRow(tr("Hauteur :"), height_);
    sizeForm->addRow(tr("Largeur :"), width_);
    resolution_ = new QLabel;
    resolution_->setObjectName(QStringLiteral("printResolution"));
    sizeForm->addRow(tr("Résolution d'impression :"), resolution_);
    posLayout->addLayout(sizeForm);
    selection_ = new QCheckBox(tr("Imprimer la zone sélectionnée"));
    selection_->setObjectName(QStringLiteral("printSelection"));
    selection_->setEnabled(session->doc().hasSelection());
    posLayout->addWidget(selection_);
    right->addWidget(pos);

    auto* marks = new QGroupBox(tr("Repères d'impression"));
    auto* marksLayout = new QGridLayout(marks);
    const auto check = [](const QString& text, const QString& name, bool on) {
        auto* c = new QCheckBox(text);
        c->setObjectName(name);
        c->setChecked(on);
        return c;
    };
    cornerCrop_ = check(tr("Repères de coupe aux angles"), QStringLiteral("printCornerCrop"), o.settings.marks.cornerCrop);
    centerCrop_ = check(tr("Repères de coupe au centre"), QStringLiteral("printCenterCrop"), o.settings.marks.centerCrop);
    registration_ = check(tr("Repères de montage"), QStringLiteral("printRegistration"), o.settings.marks.registration);
    // Description : le texte de Fichier › Informations ; Modifier… ouvre cette boîte
    description_ = check(tr("Description"), QStringLiteral("printDescription"), o.description);
    description_->setEnabled(!session->doc().info.description.empty());
    auto* editDescription = new QPushButton(tr("Modifier…"));
    editDescription->setObjectName(QStringLiteral("printEditDescription"));
    connect(editDescription, &QPushButton::clicked, this, [this] {
        runFileInfo(this, session_);
        description_->setEnabled(!session_->doc().info.description.empty());
        updatePreview();
    });
    labels_ = check(tr("Etiquettes"), QStringLiteral("printLabels"), o.labels);
    marksLayout->addWidget(cornerCrop_, 0, 0);
    marksLayout->addWidget(description_, 0, 1);
    marksLayout->addWidget(editDescription, 0, 2);
    marksLayout->addWidget(centerCrop_, 1, 0);
    marksLayout->addWidget(labels_, 1, 1);
    marksLayout->addWidget(registration_, 2, 0);
    right->addWidget(marks);

    auto* functions = new QGroupBox(tr("Fonctions"));
    auto* fnLayout = new QGridLayout(functions);
    emulsion_ = check(tr("Emulsion vers le bas"), QStringLiteral("printEmulsion"), o.emulsionDown);
    negative_ = check(tr("Négatif"), QStringLiteral("printNegative"), o.negative);
    fnLayout->addWidget(emulsion_, 0, 0);
    fnLayout->addWidget(negative_, 0, 1);
    auto* background = new QPushButton(tr("Fond…"));
    background->setObjectName(QStringLiteral("printBackground"));
    background_ = o.background;
    auto* border = new QPushButton(tr("Contour…"));
    border->setObjectName(QStringLiteral("printBorder"));
    border_ = o.settings.border;
    auto* bleed = new QPushButton(tr("Fond perdu…"));
    bleed->setObjectName(QStringLiteral("printBleed"));
    bleed_ = o.settings.marks.bleed;
    fnLayout->addWidget(background, 1, 0);
    fnLayout->addWidget(border, 1, 1);
    fnLayout->addWidget(bleed, 1, 2);
    right->addWidget(functions);

    auto* postscript = new QGroupBox(tr("Options PostScript"));
    auto* psLayout = new QVBoxLayout(postscript);
    for (const QString& t : {tr("Mire d'étalonnage"), tr("Interpolation"), tr("Inclure les données vectorielles")}) {
        auto* c = new QCheckBox(t);
        c->setEnabled(false);
        psLayout->addWidget(c);
    }
    right->addWidget(postscript);
    right->addStretch();
    auto* side = new QVBoxLayout;
    side->addWidget(scroll, 1);
    // Boutons dans l'ordre de Photoshop : Annuler, Terminé, Imprimer
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* doneButton = new QPushButton(tr("Terminé"));
    doneButton->setObjectName(QStringLiteral("printDone"));
    auto* print = new QPushButton(tr("Imprimer"));
    print->setDefault(true);
    for (QPushButton* b : {cancel, doneButton, print}) buttons->addWidget(b);
    side->addLayout(buttons);
    main->addLayout(side);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(panel->sizeHint().width() + 24);
    resize(1000, 720);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(print, &QPushButton::clicked, this, &QDialog::accept);
    connect(doneButton, &QPushButton::clicked, this, [this] { // Terminé : garde les réglages sans imprimer
        options().save();
        done(2);
    });
    connect(settingsButton, &QPushButton::clicked, this, [this] {
        // La boîte de mise en page du système : format et orientation
        QPrinter printer;
        if (printer_->currentData().toString() != QLatin1String(kPdfPrinter)) printer.setPrinterName(printer_->currentData().toString());
        printer.setPageLayout(QPageLayout(pageSize(paper_->currentData().toString()),
                                          landscape_->isChecked() ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF()));
        QPageSetupDialog dlg(&printer, this);
        if (dlg.exec() != QDialog::Accepted) return;
        const QPageLayout l = printer.pageLayout();
        const int i = paper_->findData(l.pageSize().key());
        if (i >= 0) paper_->setCurrentIndex(i);
        (l.orientation() == QPageLayout::Landscape ? landscape_ : portrait_)->setChecked(true);
    });
    connect(background, &QPushButton::clicked, this, [this] {
        const QColor c = ColorPickerDialog::getColor(background_, this, tr("Couleur d'arrière-plan"));
        if (!c.isValid()) return;
        background_ = QColor(c.red(), c.green(), c.blue());
        updatePreview();
    });
    connect(border, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const double mm = QInputDialog::getDouble(this, tr("Contour"), tr("Largeur (mm) :"), border_ / kCm * 10, 0, 3.5, 2, &ok); // 0,15 pouce au plus
        if (!ok) return;
        border_ = std::min(mm / 10 * kCm, img::kMaxPrintBorder);
        updatePreview();
    });
    connect(bleed, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const double mm = QInputDialog::getDouble(this, tr("Fond perdu"), tr("Largeur (mm) :"), bleed_ / kCm * 10, 0, 76.2, 2, &ok); // 3 pouces au plus
        if (!ok) return;
        const double before = bleed_;
        const auto fits = [this](double widthMm) {
            bleed_ = widthMm / 10 * kCm;
            const PrintOptions o = options();
            const QImage image = printImage(session_, o.selectionOnly);
            const QSizeF paper = paperPoints(o);
            return img::printLayout(image.width(), image.height(), session_->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
        };
        if (!fits(mm)) {
            // Refusé : l'alerte nomme la plus grande largeur acceptée, à deux décimales (PhotoCraft) ; le fond perdu reste
            QString message = tr("Ce fond perdu ne convient pas à la mise en page.");
            if (const auto none = fits(0)) {
                double hundredths = std::max(0.0, std::ceil(std::min(none->image.w, none->image.h) / 2 / kCm * 10 * 100) - 1);
                while (hundredths > 0 && !fits(hundredths / 100)) hundredths -= 1;
                message = hundredths <= 0 ? tr("Tout fond perdu ne laisse aucune image dans la zone de coupe à cette taille d'impression. Saisissez 0 mm pour n'en avoir aucun.")
                                          : tr("Un fond perdu aussi large ne laisse aucune image dans la zone de coupe. Choisissez une largeur de %1 mm au plus.")
                                                .arg(QLocale().toString(hundredths / 100, 'f', 2));
            }
            bleed_ = before;
            QMessageBox box(QMessageBox::Warning, tr("Fond perdu"), message, QMessageBox::Ok, this);
            box.setObjectName(QStringLiteral("bleedRefused"));
            box.exec();
            return;
        }
        updatePreview();
    });
    for (QCheckBox* c : {fit_, selection_, cornerCrop_, centerCrop_, registration_, labels_, description_, emulsion_, negative_})
        connect(c, &QCheckBox::toggled, this, &PrintDialog::updatePreview);
    connect(center_, &QCheckBox::toggled, this, &PrintDialog::positionChanged);
    for (QDoubleSpinBox* s : {top_, left_}) connect(s, &QDoubleSpinBox::valueChanged, this, &PrintDialog::updatePreview);
    connect(scale_, &QDoubleSpinBox::valueChanged, this, [this] { scaleEdited(0); });
    connect(height_, &QDoubleSpinBox::valueChanged, this, [this] { scaleEdited(1); });
    connect(width_, &QDoubleSpinBox::valueChanged, this, [this] { scaleEdited(2); });
    connect(paper_, &QComboBox::currentIndexChanged, this, &PrintDialog::updatePreview);
    connect(printer_, &QComboBox::currentIndexChanged, this, &PrintDialog::updatePreview);
    connect(portrait_, &QRadioButton::toggled, this, &PrintDialog::updatePreview);
    positionChanged();
}

PrintOptions PrintDialog::options() const
{
    PrintOptions o;
    o.printer = printer_->currentData().toString();
    o.copies = copies_->value();
    o.orientation = landscape_->isChecked() ? QPageLayout::Landscape : QPageLayout::Portrait;
    o.paper = paper_->currentData().toString();
    o.settings.center = center_->isChecked();
    o.settings.top = top_->value() / 2.54;
    o.settings.left = left_->value() / 2.54;
    o.settings.scale = scale_->value();
    o.settings.scaleToFit = fit_->isChecked();
    o.settings.marks = {cornerCrop_->isChecked(), centerCrop_->isChecked(), registration_->isChecked(), bleed_};
    o.settings.border = border_;
    o.background = background_;
    o.labels = labels_->isChecked();
    o.description = description_->isChecked() && description_->isEnabled();
    o.emulsionDown = emulsion_->isChecked();
    o.negative = negative_->isChecked();
    o.selectionOnly = selection_->isChecked() && session_->doc().hasSelection();
    return o;
}

void PrintDialog::positionChanged()
{
    top_->setEnabled(!center_->isChecked());
    left_->setEnabled(!center_->isChecked());
    updatePreview();
}

// Echelle, hauteur et largeur restent liées par la taille de l'image et sa résolution
void PrintDialog::scaleEdited(int which)
{
    if (syncing_) return;
    const QImage image = printImage(session_, selection_->isChecked());
    const double res = std::max(session_->doc().resolution, 1.0);
    const double wcm = image.width() / res * 2.54, hcm = image.height() / res * 2.54;
    syncing_ = true;
    if (which == 1) scale_->setValue(height_->value() / hcm * 100);
    else if (which == 2) scale_->setValue(width_->value() / wcm * 100);
    syncing_ = false;
    updatePreview();
}

QImage PrintDialog::pagePreview() const
{
    const PrintOptions o = options();
    const QImage image = printImage(session_, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(image.width(), image.height(), session_->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
    const double k = std::min(300 / paper.width(), 380 / paper.height());
    QImage page(QSize(int(paper.width() * k), int(paper.height() * k)), QImage::Format_ARGB32_Premultiplied);
    page.fill(Qt::white);
    if (layout) {
        QPainter p(&page);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(k, k);
        paintPrintPage(p, paper, image, *layout, o, labelOf(session_), descriptionOf(session_));
    }
    return page;
}

void PrintDialog::updatePreview()
{
    const PrintOptions o = options();
    const QImage image = printImage(session_, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(image.width(), image.height(), session_->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
    scale_->setEnabled(!fit_->isChecked());
    height_->setEnabled(!fit_->isChecked());
    width_->setEnabled(!fit_->isChecked());
    if (layout) {
        syncing_ = true;
        if (fit_->isChecked()) scale_->setValue(layout->scale * 100);
        height_->setValue(layout->image.h / kCm);
        width_->setValue(layout->image.w / kCm);
        if (center_->isChecked()) {
            top_->setValue(layout->image.y / kCm);
            left_->setValue(layout->image.x / kCm);
        }
        syncing_ = false;
        resolution_->setText(tr("%1 ppp").arg(std::lround(session_->doc().resolution / layout->scale)));
    }
    // Comme Photoshop : avertir quand l'image sort de la zone imprimable
    const bool outside = layout && (layout->image.x < 0 || layout->image.y < 0 || layout->image.x + layout->image.w > paper.width() + 0.01 ||
                                    layout->image.y + layout->image.h > paper.height() + 0.01);
    warning_->setText(!layout ? tr("Le fond perdu ne laisse aucune image dans la zone de coupe.")
                      : outside ? tr("L'image dépasse de la zone imprimable du papier.")
                                : QString());
    QPixmap shown = QPixmap::fromImage(pagePreview());
    {
        QPainter p(&shown);
        p.setPen(QColor(120, 120, 120));
        p.drawRect(shown.rect().adjusted(0, 0, -1, -1));
    }
    preview_->setPixmap(shown);
}

bool runPrint(QWidget* parent, Session* session)
{
    PrintDialog dlg(parent, session);
    const int r = dlg.exec();
    if (r != QDialog::Accepted) return false;
    const PrintOptions o = dlg.options();
    o.save();
    QString error;
    if (!printDocument(parent, session, o, QString(), &error)) {
        if (!error.isEmpty()) QMessageBox::warning(parent, QObject::tr("Impression impossible"), error);
        return false;
    }
    return true;
}

QString oneCopyPrinter(const QString& kept, const QStringList& available, const QString& defaultPrinter)
{
    if (kept == QLatin1String(kPdfPrinter)) return kept;
    if (!kept.isEmpty() && (available.isEmpty() || available.contains(kept))) return kept;
    return defaultPrinter.isEmpty() ? QString::fromLatin1(kPdfPrinter) : defaultPrinter;
}

// Imprimer une copie : les derniers réglages, une copie, sans boîte de dialogue
bool printOneCopy(QWidget* parent, Session* session)
{
    PrintOptions o;
    o.load();
    o.copies = 1;
    o.printer = oneCopyPrinter(o.printer, QPrinterInfo::availablePrinterNames(), QPrinterInfo::defaultPrinterName());
    QString error;
    if (!printDocument(parent, session, o, QString(), &error)) {
        if (!error.isEmpty()) QMessageBox::warning(parent, QObject::tr("Impression impossible"), error);
        return false;
    }
    return true;
}
