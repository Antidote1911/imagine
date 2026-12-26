#include "newbrushdialog.h"

#include "brushespanel.h"
#include "toolstate.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSettings>

#include <cmath>
#include <limits>

namespace {
constexpr int kMaxName = 240; // unités UTF-16, limite de PhotoCraft

// Le nom de la pointe dans celui d'une forme de cette taille : sans les « taille numéro » que cette boîte ajoute, ni le numéro
// donné à une pointe importée ou définie sans nom
QString withoutNumbers(const std::string& preset, float size)
{
    const QRegularExpression pair(QStringLiteral("^(.*\\S) +%1 [0-9]+$").arg(std::lround(size)));
    QString name = QString::fromStdString(preset).trimmed();
    for (auto m = pair.match(name); m.hasMatch(); m = pair.match(name)) name = m.captured(1);
    const QString unnamed = NewBrushDialog::tr("Forme échantillon");
    for (const QString& start : {QStringLiteral("Sampled Brush"), unnamed})
        if (QRegularExpression(QStringLiteral("^%1 [0-9]+$").arg(QRegularExpression::escape(start))).match(name).hasMatch()) return unnamed;
    return name;
}

// Le nom que la bibliothèque donne à la pointe échantillonnée de b ; vide : elle ne l'a pas
QString libraryTipName(const img::BrushSettings& b)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    for (int i = 0; i < lib.count(); ++i) {
        const img::BrushPreset& p = *lib.at(i);
        const auto& tip = p.brush.tip;
        if (!tip || (tip != b.tip && (tip->width != b.tip->width || tip->height != b.tip->height || tip->data != b.tip->data))) continue;
        const QString name = QString::fromStdString(p.brush.tipName).trimmed();
        return name.isEmpty() ? withoutNumbers(p.name, p.brush.size) : name;
    }
    return {};
}

// Le nom de la pointe elle-même (PhotoCraft, tip_display_name) : une pointe ronde se nomme d'après ses réglages. Une pointe
// échantillonnée sans nom, enregistrée avant que les pointes en aient un, prend celui de la première forme qui l'a.
QString tipName(const img::BrushSettings& b)
{
    if (!b.tip) {
        const bool hard = b.hardness >= 0.5f;
        if (b.roundness < 1) return hard ? NewBrushDialog::tr("Elliptique dur") : NewBrushDialog::tr("Elliptique flou");
        return hard ? NewBrushDialog::tr("Rond dur") : NewBrushDialog::tr("Rond flou");
    }
    if (const QString name = QString::fromStdString(b.tipName).trimmed(); !name.isEmpty()) return name;
    const QString name = libraryTipName(b);
    return name.isEmpty() ? NewBrushDialog::tr("Forme échantillon") : name;
}
} // namespace

NewBrushDialog::NewBrushDialog(ToolState& tools, QWidget* parent) : QDialog(parent), tools_(tools)
{
    setObjectName(QStringLiteral("newBrushDialog"));
    setWindowTitle(tr("Nouvelle forme prédéfinie"));
    const img::BrushSettings& brush = tools.activeBrush();
    auto* form = new QFormLayout(this);
    auto* preview = new QLabel;
    preview->setPixmap(brushPresetThumbnail(brush, 240, 64));
    form->addRow(preview);
    form->addRow(tr("Taille :"), new QLabel(tr("%1 px").arg(std::lround(brush.size))));
    name_ = new QLineEdit(suggestedName(brush));
    name_->setObjectName(QStringLiteral("newBrushName"));
    name_->setMaxLength(kMaxName);
    name_->selectAll();
    form->addRow(tr("Nom :"), name_);
    const auto box = [&](const char* id, const QString& label, bool on) {
        auto* c = new QCheckBox(label);
        c->setObjectName(QLatin1String(id));
        c->setChecked(on);
        form->addRow(c);
        return c;
    };
    // Cases au départ comme dans Photoshop, d'après PhotoCraft (#19843)
    // ensuite, celles du dernier OK, avec n'importe quel outil (#28234)
    const QSettings kept;
    size_ = box("newBrushSize", tr("Capturer la taille de la forme dans le paramètre prédéfini"), kept.value(QStringLiteral("newBrush/size"), false).toBool());
    options_ = box("newBrushOptions", tr("Inclure les réglages de l'outil"), kept.value(QStringLiteral("newBrush/options"), true).toBool());
    color_ = box("newBrushColor", tr("Inclure la couleur"), kept.value(QStringLiteral("newBrush/color"), false).toBool());
    // Le Tampon de motif garde son motif à la place (#28230)
    pattern_ = box("newBrushPattern", tr("Inclure le motif"), false);
    form->setRowVisible(pattern_, tools.tool == Tool::PatternStamp && options_->isChecked());
    if (tools.tool == Tool::PatternStamp) connect(options_, &QCheckBox::toggled, this, [this, form](bool on) { form->setRowVisible(pattern_, on); });
    // La couleur fait partie des réglages de l'outil : montrée avec eux, en gardant son état. Ces outils n'en ont pas (PhotoCraft #28229)
    switch (tools.tool) {
    case Tool::Eraser: case Tool::CloneStamp: case Tool::PatternStamp: case Tool::HistoryBrush: case Tool::ArtHistoryBrush: case Tool::Blur:
    case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge: case Tool::Burn: case Tool::Sponge: form->setRowVisible(color_, false); break;
    default:
        form->setRowVisible(color_, options_->isChecked());
        connect(options_, &QCheckBox::toggled, this, [this, form](bool on) { form->setRowVisible(color_, on); });
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

// Un nom déjà pris ajoute une deuxième forme (PhotoCraft #28233) ; sans nom, une alerte et la boîte reste (#28231)
void NewBrushDialog::accept()
{
    if (name_->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("Saisissez un nom pour la forme prédéfinie."));
        name_->setFocus();
        return;
    }
    QSettings kept;
    kept.setValue(QStringLiteral("newBrush/size"), size_->isChecked());
    kept.setValue(QStringLiteral("newBrush/options"), options_->isChecked());
    if (!color_->isHidden()) kept.setValue(QStringLiteral("newBrush/color"), color_->isChecked());
    QDialog::accept();
}

img::BrushPreset NewBrushDialog::preset() const
{
    img::BrushPreset p;
    p.name = name_->text().toStdString(); // ses espaces compris (PhotoCraft #28232)
    p.brush = tools_.activeBrush();
    // Le nom de la pointe suit la forme, même si celle d'où elle vient disparaît
    if (p.brush.tip && QString::fromStdString(p.brush.tipName).trimmed().isEmpty())
        if (const QString name = libraryTipName(p.brush); !name.isEmpty()) p.brush.tipName = name.toStdString();
    p.brush.locks = 0; // les cadenas sont ceux de l'outil
    p.capturesSize = size_->isChecked();
    p.capturesToolSettings = options_->isChecked();
    if (p.capturesToolSettings && color_->isChecked() && tools_.tool != Tool::PatternStamp) p.foreground = toRgba8(tools_.foreground);
    if (p.capturesToolSettings && pattern_->isChecked() && tools_.tool == Tool::PatternStamp) {
        const img::Pattern& pattern = tools_.stampPattern();
        p.pattern = pattern.id.empty() ? pattern.name : pattern.id;
    }
    if (p.capturesToolSettings && tools_.tool == Tool::Eraser && tools_.eraserMode != EraserMode::Block) p.eraserPencil = tools_.eraserMode == EraserMode::Pencil;
    return p;
}

QString NewBrushDialog::suggestedName(const img::BrushSettings& brush)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    const QString tip = tipName(brush), size = brush.tip ? QString() : QStringLiteral(" %1").arg(std::lround(brush.size));
    const auto numbered = [&](quint64 n) {
        const QString end = size + QStringLiteral(" %1").arg(n);
        QString start = tip.left(kMaxName - end.size());
        if (start.size() < tip.size() && !start.isEmpty() && start.back().isHighSurrogate()) start.chop(1);
        return start + end;
    };
    // Une forme compte quand elle porte exactement le nom de son numéro, même raccourci
    quint64 highest = 0;
    for (int i = 0; i < lib.count(); ++i) {
        const QString name = QString::fromStdString(lib.at(i)->name);
        bool ok = false;
        const quint64 n = name.section(QLatin1Char(' '), -1).toULongLong(&ok);
        if (ok && n > highest && n < std::numeric_limits<quint64>::max() && name.compare(numbered(n), Qt::CaseInsensitive) == 0) highest = n;
    }
    return numbered(highest + 1);
}

bool NewBrushDialog::ask(ToolState& tools, QWidget* parent)
{
    NewBrushDialog dialog(tools, parent);
    if (dialog.exec() != QDialog::Accepted) return false;
    img::BrushPreset preset = dialog.preset();
    BrushLibrary& lib = BrushLibrary::instance();
    img::BrushSettings& own = tools.activeBrush();
    if (own.tip) own.tipName = preset.brush.tipName; // « Mettre à jour la forme » ne l'effacera pas
    const std::string name = preset.name;
    int rank = 0;
    while (lib.indexOf(name, rank) >= 0) ++rank; // la dernière de ce nom
    // Choisie avant d'être ajoutée : les listes, qui se refont alors, défilent jusqu'à elle (PhotoCraft #28239)
    tools.brushPresets[tools.tool] = name;
    tools.brushRanks[tools.tool] = rank;
    lib.add(std::move(preset));
    return true;
}
