#include "pdfoptions.h"

#include "colordialogs.h"

#include "core/artboard.h"
#include "core/colormanage.h"
#include "core/document.h"
#include "core/paperimage.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

namespace pdfoptions {

namespace {

QString tr(const char* text) { return QCoreApplication::translate("PdfOptions", text); }

struct Condition {
    QString label, spec;
    img::IccProfilePtr profile;
};

// Le profil CMJN du document, l'espace de travail, puis ceux du système ; chacun une fois, par ses octets
std::vector<Condition> conditions(const img::Document& doc)
{
    std::vector<Condition> list;
    const auto push = [&](QString label, const QString& spec, const img::IccProfilePtr& p) {
        if (!img::pdfXTakesOutput(p) || std::ranges::any_of(list, [&](const Condition& c) { return c.profile->bytes() == p->bytes(); })) return;
        if (std::ranges::any_of(list, [&](const Condition& c) { return c.label == label; })) label += QStringLiteral(" (%1)").arg(QFileInfo(spec).fileName());
        list.push_back({label, spec, p});
    };
    const auto name = [](const img::IccProfilePtr& p) { return p ? QString::fromStdString(p->description()) : QString(); };
    if (doc.color.format.mode == img::ColorMode::Cmyk) {
        const img::IccProfilePtr own = img::documentProfile(doc.color);
        push(tr("Document : %1").arg(name(own)), QStringLiteral("document"), own);
    }
    const img::IccProfilePtr working = img::workingProfile(img::ColorMode::Cmyk);
    push(tr("Espace de travail CMJN : %1").arg(name(working)), QStringLiteral("working-cmyk"), working);
    for (const colorui::InstalledProfile& p : colorui::installedProfiles())
        if (p.output && p.space == img::IccSpace::Cmyk) push(p.description, p.path, img::resolveProfile(p.path.toStdString()));
    return list;
}

double millimetres(double pixels, const img::Document& doc) { return pixels * 25.4 / std::max(1.0, doc.resolution); }

QString sizeText(double w, double h)
{
    const QLocale l;
    return tr("%1 × %2 mm").arg(l.toString(w, 'f', 1), l.toString(h, 'f', 1));
}

QLabel* value(QFormLayout* form, const QString& title, const char* name)
{
    auto* l = new QLabel;
    l->setObjectName(QLatin1String(name));
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->setWordWrap(true);
    form->addRow(title, l);
    return l;
}

QLabel* note(QFormLayout* form, const QString& text = {})
{
    auto* l = new QLabel(text);
    l->setWordWrap(true);
    form->addRow(l);
    return l;
}

} // namespace

QString problem(const img::Document& doc, const img::PdfXOptions& o)
{
    const QString standard = QString::fromLatin1(img::pdfXName(o.standard));
    const auto source = [&] {
        const img::IccProfilePtr p = img::paperSource(doc.color);
        return p ? QString::fromStdString(p->description()) : QString();
    };
    const QLocale l;
    switch (img::pdfXProblem(doc, o)) {
    case img::PdfXProblem::None: return {};
    case img::PdfXProblem::Mode: return tr("Un %1 ne peut pas tenir le mode de couleur de ce document. Convertissez-le par Image › Mode, puis enregistrez à nouveau.").arg(standard);
    case img::PdfXProblem::NoTrim:
        return tr("Un fond perdu de %1 mm ne laisse rien à rogner sur cette page de %2.").arg(l.toString(o.bleedMm, 'f', 2), sizeText(millimetres(doc.width(), doc), millimetres(doc.height(), doc)));
    case img::PdfXProblem::NoOutput: return tr("Aucun profil CMJN n'est installé. Installez celui de l'imprimeur sur cet ordinateur, puis enregistrez à nouveau.");
    case img::PdfXProblem::OutputKind: return tr("La destination doit être le profil CMJN d'une imprimante, avec ses tables de couleurs.");
    case img::PdfXProblem::OutputVersion:
        return o.standard == img::PdfXStandard::X4 ? tr("%1 demande un profil ICC de version 2 ou 4. Choisissez celui de l'imprimeur comme destination.").arg(standard)
                                                   : tr("%1 demande un profil ICC de version 2. Choisissez celui de l'imprimeur comme destination, ou enregistrez en PDF/X-4.").arg(standard);
    case img::PdfXProblem::Source: return tr("Le profil du document (%1) ne peut pas décrire ses couleurs. Choisissez-en un autre par Edition › Attribuer un profil, puis enregistrez à nouveau.").arg(source());
    case img::PdfXProblem::SourceVersion:
        return tr("Le profil du document (%1) est un profil ICC que %2 ne peut pas contenir. Convertissez les couleurs, ou enregistrez en PDF/X-4.").arg(source(), standard);
    case img::PdfXProblem::Convert: break;
    }
    return tr("Les couleurs n'ont pas pu être converties vers le profil de destination.");
}

QString toText(const img::PdfXOptions& o)
{
    return QString::fromLatin1(img::pdfXId(o.standard)) + (o.convert ? QStringLiteral("|1|") : QStringLiteral("|0|")) + QString::number(o.bleedMm, 'g', 12) +
           QLatin1Char('|') + QString::fromStdString(o.output);
}

std::optional<img::PdfXOptions> fromText(const QString& text)
{
    const auto standard = img::pdfXFromId(text.section(QLatin1Char('|'), 0, 0).toStdString());
    const QString convert = text.section(QLatin1Char('|'), 1, 1), output = text.section(QLatin1Char('|'), 3);
    bool number = false;
    const double bleed = text.section(QLatin1Char('|'), 2, 2).toDouble(&number);
    if (!standard || (convert != QLatin1String("0") && convert != QLatin1String("1")) || !number || !(bleed >= 0 && bleed <= img::kPdfXMaxBleed)) return std::nullopt;
    const auto& installed = colorui::installedProfiles();
    if (output != QLatin1String("document") && output != QLatin1String("working-cmyk") && !img::IccProfile::builtin(output.toStdString()) &&
        std::ranges::none_of(installed, [&](const colorui::InstalledProfile& p) { return p.path == output; }))
        return std::nullopt;
    img::PdfXOptions o;
    o.standard = *standard;
    o.convert = convert == QLatin1String("1");
    o.bleedMm = bleed;
    o.output = output.toStdString();
    return o;
}

bool ask(QWidget* parent, const img::Document& doc, std::optional<img::PdfXOptions>& answer)
{
    const std::vector<Condition> list = conditions(doc);
    const double pageW = millimetres(doc.width(), doc), pageH = millimetres(doc.height(), doc);
    QStringList inks;
    for (const img::AlphaChannel& c : doc.channels)
        if (c.spot && !c.quickMask) inks << QString::fromStdString(c.name);

    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("pdfOptions"));
    dlg.setWindowTitle(tr("Enregistrer au format PDF"));
    auto* column = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* standard = new QComboBox;
    standard->setObjectName(QStringLiteral("pdfStandard"));
    standard->addItem(tr("Aucune"), QStringLiteral("none"));
    for (img::PdfXStandard s : img::kPdfXStandards) standard->addItem(QString::fromLatin1(img::pdfXName(s)), QString::fromLatin1(img::pdfXId(s)));
    top->addRow(tr("Norme :"), standard);
    auto* compatibility = value(top, tr("Compatibilité :"), "pdfCompatibility");
    column->addLayout(top);

    auto* middle = new QHBoxLayout;
    auto* sections = new QListWidget;
    sections->setObjectName(QStringLiteral("pdfSections"));
    auto* pages = new QStackedWidget;
    pages->setObjectName(QStringLiteral("pdfPages"));
    middle->addWidget(sections);
    middle->addWidget(pages, 1);
    column->addLayout(middle, 1);
    const auto page = [&](const QString& title) {
        auto* w = new QWidget;
        auto* form = new QFormLayout(w);
        sections->addItem(title);
        pages->addWidget(w);
        return form;
    };

    QFormLayout* general = page(tr("Général"));
    QLabel* about = note(general);
    QFormLayout* compression = page(tr("Compression"));
    value(compression, tr("Rééchantillonnage :"), "pdfSampling")->setText(tr("Aucun : la résolution du document"));
    value(compression, tr("Compression :"), "pdfCompression")->setText(tr("ZIP, sans perte"));
    value(compression, tr("Profondeur :"), "pdfDepth")->setText(tr("8 bits par couche"));

    QFormLayout* output = page(tr("Sortie"));
    auto* conversion = new QComboBox;
    conversion->setObjectName(QStringLiteral("pdfConversion"));
    conversion->addItem(tr("Convertir vers la destination"), true);
    conversion->addItem(tr("Garder les couleurs du document"), false);
    output->addRow(tr("Conversion des couleurs :"), conversion);
    auto* destination = new QComboBox;
    destination->setObjectName(QStringLiteral("pdfDestination"));
    destination->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    destination->setMinimumContentsLength(30);
    for (const Condition& c : list) destination->addItem(c.label, c.spec);
    output->addRow(tr("Destination :"), destination);
    QLabel* colors = note(output);
    auto* bleed = new QDoubleSpinBox;
    bleed->setObjectName(QStringLiteral("pdfBleed"));
    bleed->setRange(0, img::kPdfXMaxBleed);
    bleed->setDecimals(2);
    bleed->setSuffix(tr(" mm"));
    output->addRow(tr("Fond perdu :"), bleed);
    note(output, tr("Le fond perdu que le document contient déjà, de chaque côté. La rogne est la page sans lui."));

    QFormLayout* summary = page(tr("Résumé"));
    QLabel* sumStandard = value(summary, tr("Norme :"), "pdfSumStandard");
    QLabel* sumConversion = value(summary, tr("Conversion des couleurs :"), "pdfSumConversion");
    QLabel* sumDestination = value(summary, tr("Destination :"), "pdfSumDestination");
    QLabel* sumPage = value(summary, tr("Page :"), "pdfSumPage");
    QLabel* sumTrim = value(summary, tr("Rogne :"), "pdfSumTrim");

    auto* notice = new QLabel;
    notice->setObjectName(QStringLiteral("pdfNotice"));
    notice->setWordWrap(true);
    column->addWidget(notice);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(tr("Enregistrer le PDF"));
    column->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(sections, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    const auto chosen = [&]() -> std::optional<img::PdfXOptions> {
        const auto s = img::pdfXFromId(standard->currentData().toString().toStdString());
        if (!s) return std::nullopt;
        img::PdfXOptions o;
        o.standard = *s;
        o.convert = !img::pdfXKeepsIccColor(*s) || conversion->currentData().toBool();
        o.bleedMm = bleed->value();
        const int at = destination->currentIndex();
        // Sans condition à offrir, « document » hors du CMJN n'en trouve aucune : problem() le dit
        o.output = at < 0 ? "document" : list[static_cast<size_t>(at)].spec.toStdString();
        if (at >= 0) o.profile = list[static_cast<size_t>(at)].profile;
        return o;
    };
    const auto refresh = [&] {
        const auto o = chosen();
        compatibility->setText(!o ? tr("PDF 1.4") : o->standard == img::PdfXStandard::X4 ? tr("PDF 1.6") : tr("PDF 1.3"));
        about->setText(!o ? tr("Un PDF ordinaire, pour l'écran ou une imprimante de bureau. Il garde le profil du document et ses tons directs.")
                          : tr("Un fichier pour l'imprimeur : une seule page aplatie, avec le profil de sortie, la rogne et le fond perdu."));
        for (QWidget* w : std::initializer_list<QWidget*>{destination, bleed}) w->setEnabled(o.has_value());
        conversion->setEnabled(o && img::pdfXKeepsIccColor(o->standard));
        for (int k = 0; o && k < destination->count(); ++k) {
            const Condition& c = list[static_cast<size_t>(k)];
            const int major = img::iccMajor(*c.profile);
            destination->setItemText(k, img::pdfXTakesIcc(o->standard, major) ? c.label : tr("%1 (ICC v%2)").arg(c.label).arg(major));
        }
        const QString why = o ? problem(doc, *o) : QString();
        const bool keeps = o && img::pdfXKeepsNumbers(doc, *o);
        colors->setText(!o || !why.isEmpty() ? QString()
                        : keeps              ? tr("Les valeurs d'encre du document sont gardées.")
                        : o->convert         ? tr("Les couleurs sont converties vers ce profil dans le PDF. Le document ne change pas.")
                                             : tr("Les couleurs gardent le profil du document, joint au PDF. L'imprimeur les convertit."));
        sumStandard->setText(o ? QString::fromLatin1(img::pdfXName(o->standard)) : tr("Aucune"));
        sumConversion->setText(!o ? tr("Aucune") : o->convert ? tr("Convertir vers la destination") : tr("Garder les couleurs du document"));
        sumDestination->setText(o ? destination->currentText() : tr("Aucune"));
        QStringList sizes;
        if (!o)
            for (int k : doc.childrenOf(-1))
                if (const auto& board = doc.layer(k).artboard; board && !board->rect.empty()) {
                    const QString one = sizeText(millimetres(board->rect.w, doc), millimetres(board->rect.h, doc));
                    if (sizes.isEmpty() || sizes.last() != one) sizes << one;
                }
        sumPage->setText(sizes.isEmpty() ? sizeText(pageW, pageH) : sizes.join(QStringLiteral(", ")));
        sumTrim->setText(o ? sizeText(std::max(0.0, pageW - 2 * o->bleedMm), std::max(0.0, pageH - 2 * o->bleedMm)) : tr("Aucune"));
        notice->setText(!why.isEmpty()          ? why
                        : o && !inks.isEmpty() ? tr("Le PDF/X laisse de côté les tons directs (%1). Un PDF ordinaire les garde.").arg(inks.join(QStringLiteral(", ")))
                                               : QString());
        ok->setEnabled(why.isEmpty());
    };

    // La dernière réponse, gardée d'une session à l'autre ; sinon la première condition que toute norme accepte
    QSettings settings;
    const auto fit = std::ranges::find_if(list, [](const Condition& c) { return img::pdfXTakesIcc(img::PdfXStandard::X1a2001, img::iccMajor(*c.profile)); });
    if (fit != list.end()) destination->setCurrentIndex(static_cast<int>(fit - list.begin()));
    standard->setCurrentIndex(std::max(0, standard->findData(settings.value(QStringLiteral("saveOptions/pdfStandard")).toString())));
    if (const int k = destination->findData(settings.value(QStringLiteral("saveOptions/pdfDestination")).toString()); k >= 0) destination->setCurrentIndex(k);
    bleed->setValue(settings.value(QStringLiteral("saveOptions/pdfBleed"), 0).toDouble());
    conversion->setCurrentIndex(settings.value(QStringLiteral("saveOptions/pdfConvert"), true).toBool() ? 0 : 1);
    for (QComboBox* b : {standard, conversion, destination}) QObject::connect(b, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(bleed, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    sections->setCurrentRow(0);
    sections->setFixedWidth(sections->sizeHintForColumn(0) + 32);
    refresh();
    dlg.resize(600, 420);
    if (dlg.exec() != QDialog::Accepted) return false;
    answer = chosen();
    settings.setValue(QStringLiteral("saveOptions/pdfStandard"), standard->currentData().toString());
    settings.setValue(QStringLiteral("saveOptions/pdfConvert"), conversion->currentData().toBool());
    settings.setValue(QStringLiteral("saveOptions/pdfBleed"), bleed->value());
    if (destination->currentIndex() >= 0) settings.setValue(QStringLiteral("saveOptions/pdfDestination"), destination->currentData().toString());
    return true;
}

} // namespace pdfoptions
