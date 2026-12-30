#include "developlayer.h"

#include "adjustdialogs.h"
#include "camerarawdialog.h"
#include "core/camerasettings.h"
#include "core/pixelsource.h"
#include "session.h"
#include "windowplace.h"

#include <QLabel>
#include <QPushButton>

img::Document belowAdjustment(img::Document doc, int index)
{
    const std::string name = doc.layer(index).name;
    doc.hideLayersAbove(index);
    doc.layer(index).visible = false;
    doc.clearSelection();
    img::Document out(doc.width(), doc.height());
    out.color = doc.color;
    out.resolution = doc.resolution;
    out.addLayer(name);
    const img::Plane image = img::mergedPlane(doc);
    out.layer(0).x = image.x;
    out.layer(0).y = image.y;
    out.layer(0).pixels = image.pixels;
    return out;
}

std::optional<img::CameraRaw> askDevelopLayer(QWidget* parent, img::Document below, const img::Adjustment& current)
{
    const QString name = QString::fromStdString(below.layer(0).name);
    Session image(std::move(below), name);
    CameraRawDialog dlg(parent, &image);
    dlg.setWindowTitle(QObject::tr("Développement RAW (%1)").arg(name));
    dlg.setSettings(current.develop ? *current.develop : img::CameraRaw(), false);
    keepWindowPlace(dlg, QStringLiteral("cameraRaw/geometry"));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    img::CameraRaw p = dlg.settings();
    p.encodingGamma = 0; // le calque suit la courbe de son document
    return p;
}

// Les réglages qui changent l'image d'origine, chaque courbe par points comptant pour un
static int developCount(const img::CameraRaw& p)
{
    img::CameraRaw now = p, neutral;
    const auto a = img::crFields(now), b = img::crFields(neutral);
    int n = now.vignetteStyle != neutral.vignetteStyle;
    for (size_t i = 0; i < a.size(); ++i) n += *a[i].value != *b[i].value;
    for (const img::CrCurve& c : img::crCurves(now)) n += !c.points->empty();
    return n;
}

void runDevelopLayer(QWidget* host, Session* session, const QString& refusal, std::function<void()> open)
{
    const QString title = QObject::tr("Développement RAW");
    AdjustDialog& dlg = AdjustDialog::create(host, session, title);
    const AdjustDialog::Owner owner(dlg);
    const img::Adjustment held = dlg.start(img::Adjustment::Kind::CameraRaw);
    const int count = held.develop ? developCount(*held.develop) : 0;
    auto* told = new QLabel(count ? QObject::tr("Réglages modifiés : %1").arg(count) : QObject::tr("Aucun réglage : l'image reste la même."));
    told->setObjectName(QStringLiteral("developSummary"));
    told->setWordWrap(true);
    dlg.addRow(told);
    auto* edit = new QPushButton(QObject::tr("Modifier les réglages…"));
    edit->setObjectName(QStringLiteral("developEdit"));
    edit->setAutoDefault(false);
    edit->setEnabled(refusal.isEmpty());
    edit->setToolTip(refusal.isEmpty() ? QObject::tr("Ouvrir ces réglages dans la fenêtre de développement RAW") : refusal);
    // Après le clic : la fenêtre validée refait ce panneau, et le bouton avec lui
    QObject::connect(edit, &QPushButton::clicked, session, [open = std::move(open)] { open(); }, Qt::QueuedConnection);
    dlg.addRow(edit);
    dlg.setAdjustment([held] { return held; });
    dlg.run(title);
}
