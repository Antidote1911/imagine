#include "propertylinkdialog.h"
#include "session.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
struct Property {
    uint16_t part;
    const char* key;
    const char* name;
    const char* hint;
};
constexpr Property kProperties[] = {
    {img::SharePixels, "pixels", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Pixels"),
     QT_TRANSLATE_NOOP("PropertyLinkDialog", "Calques de pixels seulement. Chaque calque garde sa place.")},
    {img::ShareTransform, "transform", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Transformation"),
     QT_TRANSLATE_NOOP("PropertyLinkDialog", "Les calques se déplacent, tournent et changent d'échelle ensemble.")},
    {img::ShareOpacity, "opacity", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Opacité et fond"), nullptr},
    {img::ShareBlend, "blend", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Mode de fusion"), nullptr},
    {img::ShareSettings, "settings", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Réglages"),
     QT_TRANSLATE_NOOP("PropertyLinkDialog", "Calques de réglage ou de filtre de même sorte, ou calques de remplissage.")},
    {img::ShareFilters, "filters", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Filtres dynamiques"),
     QT_TRANSLATE_NOOP("PropertyLinkDialog", "Objets dynamiques seulement. Un filtre réglé à une place, comme Fluidité, garde sa place sur chaque objet : ils doivent avoir la même échelle et la même rotation.")},
    {img::ShareFilterMask, "filterMask", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Masque filtrant"),
     QT_TRANSLATE_NOOP("PropertyLinkDialog", "Objets dynamiques seulement. Le masque garde sa place sur chaque objet.")},
    {img::ShareStyle, "style", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Style de calque"), nullptr},
    {img::ShareMasks, "masks", QT_TRANSLATE_NOOP("PropertyLinkDialog", "Masques"), nullptr},
};
} // namespace

PropertyLinkDialog::PropertyLinkDialog(const Session& session, QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("propertyLinkDialog"));
    setWindowTitle(tr("Lier par propriété"));
    const img::Document& doc = session.doc();
    const std::vector<int> layers = session.propertyLinkLayers();
    const uint16_t possible = img::commonParts(doc, layers);
    const img::Layer& active = *doc.activeLayer();
    const bool linked = bool(active.shared);

    auto* root = new QVBoxLayout(this);
    auto* text = new QLabel(tr("Une propriété cochée change sur tous les calques liés dès qu'elle change sur l'un d'eux. En validant, le calque actif, « %1 », donne ses valeurs aux autres.")
                                .arg(QString::fromStdString(active.name).toHtmlEscaped()));
    text->setWordWrap(true);
    root->addWidget(text);
    QStringList names;
    for (const int i : layers)
        if (i != doc.active()) names.prepend(QString::fromStdString(doc.layer(i).name));
    constexpr qsizetype kShown = 8;
    if (names.size() > kShown) names = names.mid(0, kShown) << QStringLiteral("…");
    auto* others = new QLabel(tr("Autres calques : %1").arg(names.join(QStringLiteral(", ")).toHtmlEscaped()));
    others->setWordWrap(true);
    root->addWidget(others);

    // Partager les pixels, les filtres ou les masques remplace ceux des autres calques : à demander
    const uint16_t start = linked ? active.shared.parts : possible & ~(img::SharePixels | img::ShareFilters | img::ShareFilterMask | img::ShareMasks);
    for (const Property& p : kProperties) {
        auto* box = new QCheckBox(tr(p.name));
        box->setObjectName(QStringLiteral("propertyLink.") + QLatin1String(p.key));
        box->setEnabled(possible & p.part);
        box->setChecked(possible & start & p.part);
        QString hint = p.hint ? tr(p.hint) : QString();
        if (!box->isEnabled()) hint = (hint.isEmpty() ? hint : hint + QLatin1Char('\n')) + tr("Ces calques ne peuvent pas partager cette propriété.");
        box->setToolTip(hint);
        rows_.push_back({box, p.part});
        root->addWidget(box);
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (linked) {
        auto* leave = buttons->addButton(tr("Délier la sélection"), QDialogButtonBox::ActionRole);
        leave->setObjectName(QStringLiteral("propertyLinkLeave"));
        leave->setAutoDefault(false);
        leave->setToolTip(tr("Les calques sélectionnés quittent le lien ; les autres le gardent."));
        connect(leave, &QPushButton::clicked, this, [this] { done(LeaveLink); });
        auto* all = buttons->addButton(tr("Tout délier"), QDialogButtonBox::ActionRole);
        all->setObjectName(QStringLiteral("propertyLinkNone"));
        all->setAutoDefault(false);
        connect(all, &QPushButton::clicked, this, [this] { done(UnlinkAll); });
    }
    root->addWidget(buttons);
    const auto update = [this] { ok_->setEnabled(parts() != 0); };
    for (const Row& r : rows_) connect(r.box, &QCheckBox::toggled, this, update);
    update();
}

uint16_t PropertyLinkDialog::parts() const
{
    uint16_t out = 0;
    for (const Row& r : rows_)
        if (r.box->isChecked()) out |= r.part;
    return out;
}

QString PropertyLinkDialog::names(uint16_t parts)
{
    QStringList out;
    for (const Property& p : kProperties)
        if (parts & p.part) out.push_back(tr(p.name));
    return out.join(QStringLiteral(", "));
}
