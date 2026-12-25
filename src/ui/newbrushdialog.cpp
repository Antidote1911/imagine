#include "newbrushdialog.h"

#include "brushespanel.h"
#include "toolstate.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>

#include <cmath>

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

// Le nom de la pointe elle-même (PhotoCraft, tip_display_name) : une pointe ronde se nomme d'après ses réglages. Une pointe
// échantillonnée sans nom, enregistrée avant que les pointes en aient un, prend celui de la première forme qui l'a.
QString tipName(const img::BrushSettings& b)
{
    if (!b.tip) {
        const bool hard = b.hardness >= 0.5f;
        if (b.roundness < 1) return hard ? NewBrushDialog::tr("Elliptique dur") : NewBrushDialog::tr("Elliptique flou");
        return hard ? NewBrushDialog::tr("Rond dur") : NewBrushDialog::tr("Rond flou");
    }
    const auto own = [](const img::BrushSettings& s) { return QString::fromStdString(s.tipName).trimmed(); };
    if (const QString name = own(b); !name.isEmpty()) return name;
    const BrushLibrary& lib = BrushLibrary::instance();
    for (int i = 0; i < lib.count(); ++i) {
        const img::BrushPreset& p = *lib.at(i);
        const auto& tip = p.brush.tip;
        if (!tip || (tip != b.tip && (tip->width != b.tip->width || tip->height != b.tip->height || tip->data != b.tip->data))) continue;
        const QString name = own(p.brush);
        return name.isEmpty() ? withoutNumbers(p.name, p.brush.size) : name;
    }
    return NewBrushDialog::tr("Forme échantillon");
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
    size_ = box("newBrushSize", tr("Capturer la taille de la forme dans le paramètre prédéfini"), false);
    options_ = box("newBrushOptions", tr("Inclure les réglages de l'outil"), true);
    color_ = box("newBrushColor", tr("Inclure la couleur"), false);
    // La couleur fait partie des réglages de l'outil : montrée avec eux, en gardant son état. Ces outils n'en ont pas (PhotoCraft #28229)
    switch (tools.tool) {
    case Tool::Eraser: case Tool::CloneStamp: case Tool::PatternStamp: case Tool::HistoryBrush: case Tool::ArtHistoryBrush: case Tool::Blur:
    case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge: case Tool::Burn: case Tool::Sponge: form->setRowVisible(color_, false); break;
    default: connect(options_, &QCheckBox::toggled, this, [this, form](bool on) { form->setRowVisible(color_, on); });
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(name_, &QLineEdit::textChanged, this, &NewBrushDialog::validate);
    connect(&BrushLibrary::instance(), &BrushLibrary::changed, this, &NewBrushDialog::validate);
    validate();
}

void NewBrushDialog::validate()
{
    const QString name = name_->text().trimmed();
    QString reason;
    if (name.isEmpty()) reason = tr("Saisissez un nom pour la forme prédéfinie.");
    else if (BrushLibrary::instance().indexOf(name.toStdString()) >= 0) reason = tr("Une forme prédéfinie porte déjà ce nom.");
    ok_->setToolTip(reason);
    ok_->setEnabled(reason.isEmpty());
}

img::BrushPreset NewBrushDialog::preset() const
{
    img::BrushPreset p;
    p.name = name_->text().trimmed().toStdString();
    p.brush = tools_.activeBrush();
    p.brush.locks = 0; // les cadenas sont ceux de l'outil
    p.capturesSize = size_->isChecked();
    p.capturesToolSettings = options_->isChecked();
    if (p.capturesToolSettings && color_->isChecked()) p.foreground = toRgba8(tools_.foreground);
    return p;
}

QString NewBrushDialog::suggestedName(const img::BrushSettings& brush)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    const QString tip = tipName(brush);
    for (int n = 1;; ++n) {
        const QString end = QStringLiteral(" %1 %2").arg(std::lround(brush.size)).arg(n);
        QString start = tip.left(kMaxName - end.size());
        if (start.size() < tip.size() && !start.isEmpty() && start.back().isHighSurrogate()) start.chop(1);
        if (const QString name = start + end; lib.indexOf(name.toStdString()) < 0) return name;
    }
}

bool NewBrushDialog::ask(ToolState& tools, QWidget* parent)
{
    NewBrushDialog dialog(tools, parent);
    if (dialog.exec() != QDialog::Accepted) return false;
    img::BrushPreset preset = dialog.preset();
    tools.brushPresets[tools.tool] = preset.name;
    tools.brushRanks.erase(tools.tool); // le nom est libre
    BrushLibrary::instance().add(std::move(preset));
    return true;
}
