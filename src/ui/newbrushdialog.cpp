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

// Le nom de la pointe dans celui d'une forme : sans les « taille numéro » que cette boîte ajoute
QString tipName(const QString& preset)
{
    static const QRegularExpression pair(QStringLiteral("^(.*\\S) +[0-9]+ [0-9]+$"));
    QString name = preset.trimmed();
    for (auto m = pair.match(name); m.hasMatch(); m = pair.match(name)) name = m.captured(1);
    return name;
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
    name_ = new QLineEdit(suggestedName(tools.brushPreset(), brush.size));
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
    connect(options_, &QCheckBox::toggled, color_, &QWidget::setEnabled); // la couleur fait partie des réglages de l'outil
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

QString NewBrushDialog::suggestedName(const std::string& current, float size)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    const auto free = [&lib](const QString& name) { return lib.indexOf(name.toStdString()) < 0; };
    const QString tip = lib.indexOf(current) >= 0 ? tipName(QString::fromStdString(current)) : QString();
    for (int n = 1;; ++n) {
        const QString end = QStringLiteral(" %1 %2").arg(std::lround(size)).arg(n);
        QString start = tip.left(kMaxName - end.size());
        if (start.size() < tip.size() && !start.isEmpty() && start.back().isHighSurrogate()) start.chop(1);
        const QString name = tip.isEmpty() ? tr("Forme %1").arg(n) : start + end;
        if (free(name)) return name;
    }
}

bool NewBrushDialog::ask(ToolState& tools, QWidget* parent)
{
    NewBrushDialog dialog(tools, parent);
    if (dialog.exec() != QDialog::Accepted) return false;
    img::BrushPreset preset = dialog.preset();
    tools.brushPresets[tools.tool] = preset.name;
    BrushLibrary::instance().add(std::move(preset));
    return true;
}
