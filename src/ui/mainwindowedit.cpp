// Presse-papiers, tracés, sélections, duplication des calques et remplissages.
#include "mainwindow.h"
#include "mainwindow_p.h"

#include "actionrecorder.h"
#include "actionspanel.h"
#include "adjustdialogs.h"
#include "blendcombo.h"
#include "canvaswidget.h"
#include "clipsvg.h"
#include "colorpicker.h"
#include "colordialogs.h"
#include "core/artboard.h"
#include "core/blendnative.h"
#include "core/colormode.h"
#include "core/pixelsource.h"
#include "core/psd/atn.h"
#include "core/puppet.h"
#include "core/smartobject.h"
#include "i18n.h"
#include "imagedialogs.h"
#include "imageio.h"
#include "imagepick.h"
#include "infopanel.h"
#include "layerspanel.h"
#include "opacityfield.h"
#include "patternpicker.h"
#include "psdfiles.h"
#include "scriptedfilldialog.h"
#include "selectmaskdialog.h"
#include "session.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDataStream>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIODevice>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QImageReader>
#include <QMimeData>
#include <QObject>
#include <QPainter>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QRect>
#include <QRectF>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSize>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QValidator>
#include <QVariant>
#include <QWidget>
#include <QWidgetAction>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

namespace {
const char* kOriginMime = "application/x-imagine-origin"; // position d'une copie dans son document, pour « Coller en place »
} // namespace

// ---------------------------------------------------------------- presse-papiers et remplissages

void MainWindow::deleteLayers()
{
    Session* s = idleSession();
    if (!s) return;
    bool withContent = true;
    const bool one = s->activeIsGroup() && s->doc().selectedLayers().size() == 1;
    const bool atOnce = one && deleteByKey_ && !s->doc().activeLayer()->artboard; // Suppr n'interroge pas (PhotoCraft #30498)
    if (atOnce) actionsPanel_->recordSettings({img::atn::kGroupAndContents});
    else if (one) {
        const auto answer = askDeleteGroup(this);
        if (!answer) return;
        withContent = *answer;
        actionsPanel_->recordSettings({withContent ? img::atn::kGroupAndContents : img::atn::kGroupOnly});
    } else if (pickedInMenu() && !actionsPanel_->playing()) {
        const auto& d = s->doc();
        if (!d.hasActive()) return;
        if (!askMenuDelete(this, d.selectedLayers().size() > 1 ? QCoreApplication::translate("LayersPanel", "Supprimer les calques sélectionnés ?")
                                                               : QCoreApplication::translate("LayersPanel", "Supprimer le calque « %1 » ?").arg(QString::fromStdString(d.activeLayer()->name)))) return;
    }
    s->removeLayer(withContent, deleteToColors_, atOnce);
}

// PhotoCraft, delete_key_command : la touche Suppr sans sélection supprime les calques choisis, de toute sorte ; le masque
// ciblé d'un calque seul est supprimé à leur place. Une couche ciblée garde Effacer, sauf en mode Masque (#28363), où
// l'arrière-plan seul reste et où les couches de couleur deviennent actives
// La boîte s'ouvre sur « Contenu pris en compte », en Normal à 100 %, sans changer les réglages retenus d'Edition › Remplir ; le
// menu Edition › Effacer remplit toujours tout de suite (PhotoCraft #18438)
bool MainWindow::fillByDelete()
{
    Session* s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !l->background || !s->doc().hasSelection() || s->grayTarget() || s->inQuickMask() || s->alphaTarget() >= 0 || !s->allColorsTargeted() ||
        s->doc().selectedLayers().size() > 1 || (tools_.tool == Tool::Note && s->selectedNote() >= 0) || currentCanvas()->isTransforming())
        return false;
    fillDialog(fillwith::ContentAware, FillStart::Key);
    return true;
}

void MainWindow::triggerByKey(QAction* a)
{
    if (a != commands_.value(QStringLiteral("edit.clear")) || !fillByDelete()) a->trigger();
}

bool MainWindow::viewKeyUnderDialog(const QKeyEvent& e)
{
    if (!currentCanvas()) return false;
    QList<QKeySequence> keys{QKeySequence(e.keyCombination())};
    // « + » se tape avec Maj sur certains claviers
    if (const QString text = e.text(); text.size() == 1 && text[0].isPrint() && !text[0].isLetter())
        keys << QKeySequence(QKeyCombination(e.modifiers() & ~Qt::ShiftModifier, static_cast<Qt::Key>(text[0].unicode())));
    QList<QAction*> views{zoomVariants_[0], zoomVariants_[1]};
    for (const char* id : {"view.zoomIn", "view.zoomOut", "view.fitOnScreen", "view.actualPixels", "view.proofColors", "view.gamutWarning"})
        views << commands_.value(QLatin1String(id));
    for (QAction* a : std::as_const(views)) {
        if (!a || !a->isEnabled() || std::ranges::none_of(keys, [a](const QKeySequence& k) { return a->shortcuts().contains(k); })) continue;
        if (!e.isAutoRepeat() || a->autoRepeat()) a->trigger();
        return true;
    }
    return false;
}

void MainWindow::deleteKey()
{
    Session* s = idleSession();
    if (s && s->doc().hasSelection()) {
        if (QAction* clear = commands_.value(QStringLiteral("edit.clear")); clear && clear->isEnabled()) triggerByKey(clear);
        return;
    }
    if (!s || !s->doc().activeLayer()) return;
    const bool quick = s->quickMaskTargeted() && s->doc().color.format.mode != img::ColorMode::Multichannel;
    if (!quick && (s->alphaTarget() >= 0 || !s->allColorsTargeted())) return;
    const char* id = !quick && s->editingMask() && !s->editingFilterMask() && s->doc().selectedLayers().size() < 2 ? "layer.layerMask.delete" : "layer.delete";
    QAction* command = commands_.value(QLatin1String(id));
    if (!command || !command->isEnabled()) return;
    if (!quick && currentCanvas()->deleteDrawnPath()) return;
    if (!quick && id == std::string_view("layer.delete") && layersPanel_->deletePickedFilter()) return;
    const QScopedValueRollback toColors(deleteToColors_, quick), byKey(deleteByKey_, true);
    command->trigger();
}

// Contour du tracé : pas sur un calque masqué ni avec plusieurs calques choisis, dont un seul serait peint (PhotoCraft
// #29335). Un masque, une couche alpha et le mode Masque sont une seule surface.
QString MainWindow::strokePathRefusal(const Session* s) const
{
    if (s->grayTarget()) return {};
    if (s->severalToFill()) return tr("Impossible de tracer le contour : plusieurs calques sont sélectionnés. Sélectionnez un seul calque.");
    const img::Layer* l = s->doc().activeLayer();
    return l && !l->visible ? tr("Impossible de tracer le contour : le calque cible est masqué.") : QString();
}

void mainwindow::openHelpPage()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/Antidote1911/imagine/blob/HEAD/docs/") +
                                   (i18n::english() ? QStringLiteral("features.md") : QStringLiteral("features.fr.md"))));
}

// La question des outils de peinture sur un texte ou un objet dynamique. En savoir plus ouvre la documentation et laisse le
// document tel quel (PhotoCraft #28508)
bool MainWindow::askRasterize(const QString& question, bool help)
{
    QMessageBox box(QMessageBox::Question, tr("Imagine"), question, QMessageBox::Ok | QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("rasterizeBox"));
    box.setDefaultButton(QMessageBox::Ok);
    const QAbstractButton* more = help ? box.addButton(tr("En savoir plus"), QMessageBox::HelpRole) : nullptr;
    box.exec();
    if (more && box.clickedButton() == more) mainwindow::openHelpPage();
    return box.clickedButton() == box.button(QMessageBox::Ok);
}

// Un texte sans pixel, ou sans pixel assez opaque pour un maillage, reste un texte : le refus passe avant la question (PhotoCraft #29675)
bool MainWindow::rasterizeForPuppet(Session& s)
{
    const img::Layer& layer = *s.doc().activeLayer();
    const img::PuppetWarp fresh;
    if (img::contentBounds(layer).empty() || img::buildPuppetMesh(layer, fresh.density, fresh.expansion).tris.empty()) {
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible d'utiliser la déformation de la marionnette : ce calque de texte n'a aucun pixel opaque."));
        return false;
    }
    if (!askRasterize(tr("Ce calque de texte doit être pixellisé avant de poursuivre. Son texte ne sera plus modifiable. Pixelliser le texte ?"))) return false;
    return s.rasterizePart(Session::RasterizePart::Text) && s.canPuppetWarp();
}

bool MainWindow::canPaint(Session* s, bool edits, bool tool)
{
    if (s->alphaTarget() >= 0) return true; // une couche alpha ou le mode Masque : le calque actif n'est pas touché (PhotoCraft edits_channel)
    if (edits && s->hiddenForEdits()) { // dit avant de proposer de pixelliser
        statusBar()->showMessage(tr("Le calque actif est masqué : impossible de le modifier."), 5000);
        return false;
    }
    const img::Layer* layer = s->doc().activeLayer();
    if (layer && layer->text && !s->editingMask()) {
        // Comme dans Photoshop : le texte doit devenir des pixels avant d'être peint
        if (!askRasterize(tr("Ce calque de texte doit être pixellisé avant de poursuivre. Son texte ne sera plus modifiable. Pixelliser le texte ?"))) return false;
        s->rasterizePart(Session::RasterizePart::Text, true, tool ? tr("Pixelliser le calque") : QString()); // (PhotoCraft #12888)
        layer = s->doc().activeLayer();
    }
    if (layer && layer->smart && !s->editingMask()) {
        // Comme le texte : un objet dynamique doit devenir des pixels avant d'être peint (message de PhotoCraft)
        if (!askRasterize(tr("Cet objet dynamique doit être pixellisé avant de poursuivre. La commande Modifier le contenu ne sera plus disponible. "
                             "Pixelliser l'objet dynamique ?")))
            return false;
        s->rasterizePart(Session::RasterizePart::SmartObject);
        layer = s->doc().activeLayer();
    }
    if (tool && layer && layer->fill && !layer->group && !layer->adjustment && !layer->filterLayer && !s->editingMask()) { // (PhotoCraft #17562, #27756)
        const QString question =
            layer->shape ? tr("Ce calque de forme doit être pixellisé avant de poursuivre. Il ne sera plus modifiable en tant que forme. Pixelliser la forme ?")
                         : tr("Le fond de ce calque doit être pixellisé avant de poursuivre. Il ne sera plus modifiable en tant que fond. Pixelliser le fond ?");
        if (!askRasterize(question, false)) return false;
        s->rasterizePart(layer->shape ? Session::RasterizePart::Shape : Session::RasterizePart::Fill, true, tr("Pixelliser le calque"));
        layer = s->doc().activeLayer();
    }
    if (layer && (layer->group || layer->adjustment || layer->filterLayer || layer->fill) && !s->editingMask()) {
        QMessageBox::information(this, tr("Imagine"),
                                 (layer->group ? tr("Impossible : le calque cible « %1 » est un groupe.") : tr("Impossible : le calque cible « %1 » n'a pas de pixels."))
                                     .arg(QString::fromStdString(layer->name)));
        return false;
    }
    if (!layer || (!edits && !s->doc().shown(s->doc().active()))) {
        statusBar()->showMessage(tr("Le calque actif est masqué : impossible de le modifier."), 5000);
        return false;
    }
    if (s->editingDynamicMask() && !s->maskLocked()) {
        // Comme le texte : ses valeurs se calculent d'après l'image tant qu'il n'est pas converti
        if (QMessageBox::question(this, tr("Imagine"),
                                  tr("Ce masque est calculé d'après l'image. Pour le peindre, il doit être converti en masque peint, avec ses valeurs d'aujourd'hui ; il ne suivra "
                                     "plus l'image. Convertir le masque ?"),
                                  QMessageBox::Ok | QMessageBox::Cancel) != QMessageBox::Ok)
            return false;
        s->paintDynamicMask();
    }
    if (s->targetLocked() && s->editingMask()) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible : le calque « %1 » est verrouillé.").arg(QString::fromStdString(layer->name)));
        return false;
    }
    if (s->targetLocked()) {
        QMessageBox::information(this, tr("Imagine"), tr("Impossible : les pixels du calque « %1 » sont verrouillés.").arg(QString::fromStdString(layer->name)));
        return false;
    }
    return !s->filterMaskKept();
}

// Une transformation peut commencer : PhotoCraft la refuse avant d'ouvrir sa boîte. Elle ne peint pas, donc un texte reste
// un texte et le verrou des pixels ne compte que pour les pixels sélectionnés (#28136)
bool MainWindow::canTransform(Session* s, bool again, int mode)
{
    if (s->allInks()) {
        statusBar()->showMessage(tr("Ciblez une seule couche du document Multicouche pour la transformer."), 5000);
        return false;
    }
    if (s->alphaTarget() >= 0) return true;
    // Homothétie et Rotation ont leur propre alerte pour l'arrière-plan choisi parmi d'autres (PhotoCraft #28316) ; Inclinaison,
    // Torsion et Perspective, pour tout calque verrouillé parmi plusieurs (#25352). Ailleurs, celle de Transformation manuelle
    const auto locked = [&](bool named) {
        QMessageBox::critical(this, tr("Imagine"), named ? tr("Transformation impossible : le calque est verrouillé.")
                                                         : tr("Impossible d'exécuter la commande Transformation manuelle : le calque est verrouillé."));
        return false;
    };
    using Mode = CanvasWidget::TransformMode;
    const auto is = [&](std::initializer_list<Mode> modes) { return !again && std::ranges::any_of(modes, [&](Mode m) { return mode == int(m); }); };
    if (is({Mode::Scale, Mode::Rotate}) && s->backgroundAmong()) return locked(true);
    const auto refuse = [this](const QString& why, const img::Layer& l) {
        QMessageBox::information(this, tr("Imagine"), why.arg(QString::fromStdString(l.name)));
        return false;
    };
    if (const std::vector<int> many = s->transformMembers(); !many.empty()) {
        // Un seul verrouillé l'empêche
        if ((!again && s->backgroundAmong()) || std::ranges::any_of(many, [s](int k) { return s->transformLocked(k); }))
            return locked(is({Mode::Skew, Mode::Distort, Mode::Perspective}));
        return true;
    }
    const img::Layer* layer = s->doc().activeLayer();
    const bool mask = s->maskTransformTarget();
    // Un calque de forme se transforme par son tracé ; un groupe vide n'a rien à transformer
    if (layer && !mask && !layer->shape && !layer->hasPixels())
        return refuse(layer->group ? tr("Impossible : le calque cible « %1 » est un groupe.") : tr("Impossible : le calque cible « %1 » n'a pas de pixels."), *layer);
    if (!layer || (!layer->shape && !layer->smart && !s->doc().shown(s->doc().active()))) {
        statusBar()->showMessage(tr("Le calque actif est masqué : impossible de le modifier."), 5000);
        return false;
    }
    if (!(mask ? s->maskTransformLocked() : s->transformLocked(s->doc().active()))) return true;
    return locked(false);
}

// Composants de tracé dans le presse-papiers
static QByteArray writeComponents(const img::Path& path, const std::vector<int>& subs)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out << quint32(subs.size());
    for (size_t n = 0; n < subs.size(); ++n) {
        const img::Subpath& s = path.subpaths[static_cast<size_t>(subs[n])];
        // Le premier composant d'un tracé combine toujours, quelle que soit l'opération inscrite
        out << s.closed << quint8(subs[n] == 0 || (n == 0 && s.op == img::PathOp::Join) ? img::PathOp::Combine : s.op) << quint32(s.knots.size());
        for (const img::Knot& k : s.knots) out << k.smooth << k.anchor.x << k.anchor.y << k.in.x << k.in.y << k.out.x << k.out.y;
    }
    return bytes;
}

static std::vector<img::Subpath> readComponents(const QByteArray& bytes)
{
    std::vector<img::Subpath> subs;
    QDataStream in(bytes);
    quint32 count = 0;
    in >> count;
    for (quint32 n = 0; n < count && in.status() == QDataStream::Ok; ++n) {
        img::Subpath s;
        quint8 op = 0;
        quint32 knots = 0;
        in >> s.closed >> op >> knots;
        s.op = static_cast<img::PathOp>(std::min<quint8>(op, quint8(img::PathOp::Join)));
        for (quint32 i = 0; i < knots && in.status() == QDataStream::Ok; ++i) {
            img::Knot k;
            in >> k.smooth >> k.anchor.x >> k.anchor.y >> k.in.x >> k.in.y >> k.out.x >> k.out.y;
            s.knots.push_back(k);
        }
        if (in.status() == QDataStream::Ok && !s.knots.empty()) subs.push_back(std::move(s));
    }
    return subs;
}

static void copyComponents(Session* s, const std::vector<int>& subs)
{
    auto* data = new QMimeData;
    data->setData(QLatin1String(kPathMime), writeComponents(*s->pathAt(s->editedPath()), subs));
    QApplication::clipboard()->setMimeData(data);
}

// Les composants choisis, quand un outil de sélection de tracé les montre
std::vector<int> mainwindow::chosenComponents(const CanvasWidget* c, Tool tool)
{
    return c && (tool == Tool::PathSelection || tool == Tool::DirectSelection) ? c->selectedComponents() : std::vector<int>();
}

// Valeurs exactes et document source de la dernière copie, communs aux fenêtres d'Imagine.
struct ExactClip {
    img::PixelClip pixels;
    QPointer<Session> source;
    int id = 0;
    QSize canvas;          // celui du document copié ; vide pour une couche, un masque ou des plans de travail
    double resolution = 0; // en ppp
    std::shared_ptr<const img::Document> layers{}; // copiés entiers, sans sélection ; vide pour des pixels
    std::optional<std::pair<uint64_t, QPoint>> board{};
    std::optional<img::DocumentColor> color{}; // couleurs du document copié ; vide pour une couche ou un masque
    QImage unshared{}; // l'image, quand « Exporter le presse-papiers » est décoché et qu'elle ne sort pas d'Imagine
};
static ExactClip& exactClip()
{
    static ExactClip clip;
    return clip;
}
// Fichiers copiés dans le gestionnaire de fichiers, ceux au nom d'image ou de document lisible (PhotoCraft #338, #21741)
static QStringList copiedImageFiles(const QMimeData* data)
{
    QStringList files;
    if (!data || !data->hasUrls()) return files;
    const QStringList known = imageio::readableSuffixes();
    for (const QUrl& url : data->urls()) {
        const QString path = url.toLocalFile(), suffix = QFileInfo(path).suffix().toLower();
        if (!path.isEmpty() && (known.contains(suffix) || suffix == QLatin1String("psd") || suffix == QLatin1String("psb"))) files << path;
    }
    return files;
}
// Le premier qui se lit, aplati ; un fichier ordinaire seulement, d'un gibioctet au plus (PhotoCraft #25471). why : pourquoi le
// premier illisible l'est, quand aucun ne se lit
static QImage copiedFileImage(const QMimeData* data, QString* why)
{
    constexpr qint64 kMaxCopiedFile = 1LL << 30;
    for (const QString& path : copiedImageFiles(data)) {
        const QFileInfo info(path);
        if (info.isDir()) continue;
        QString error;
        if (!info.exists()) error = MainWindow::tr("le fichier n'existe pas");
        else if (!info.isFile()) error = MainWindow::tr("ce n'est pas un fichier ordinaire");
        else if (info.size() > kMaxCopiedFile) error = MainWindow::tr("il dépasse 1 Gio");
        else {
            img::Document doc;
            if (psdfiles::matches(path) ? psdfiles::read(path, doc, error) : imageio::read(path, {}, doc, error))
                if (QImage image = imageio::filePreview(doc, std::max(doc.width(), doc.height())); !image.isNull()) return image;
        }
        if (why && why->isEmpty()) *why = MainWindow::tr("Impossible de lire « %1 » : %2.").arg(info.fileName(), error);
    }
    return {};
}
static QByteArray clipTag() { return QByteArray::number(QCoreApplication::applicationPid()) + '-' + QByteArray::number(exactClip().id); }
// Le presse-papiers est la dernière copie d'Imagine, pas celle d'un autre logiciel
static bool ownClip(const QMimeData* data)
{
    const QList<QByteArray> origin = data ? data->data(QLatin1String(kOriginMime)).split(' ') : QList<QByteArray>();
    return origin.size() == 3 && origin[2] == clipTag();
}
static bool unsharedClip(const QMimeData* data) { return !exactClip().unshared.isNull() && ownClip(data); }
// L'image d'un autre logiciel. Qt prend la première qu'il sait lire, un PNG d'abord ; un SVG se lit à part (imageio::svgAside)
static QImage systemImage()
{
    const QPointer<const QMimeData> data = QApplication::clipboard()->mimeData(); // un autre logiciel peut le remplacer pendant l'attente d'un SVG
    if (!data || !data->hasImage()) return {};
    const auto drawn = [](const QString& type) { return type.startsWith(QLatin1String("image/svg")); };
    if (std::ranges::none_of(data->formats(), drawn)) return QApplication::clipboard()->image();
    QStringList types;
    for (const QByteArray& format : QImageReader::supportedImageFormats()) types << QStringLiteral("image/") + QString::fromLatin1(format);
    std::ranges::stable_partition(types, [](const QString& type) { return type == QLatin1String("image/png"); });
    for (const QString& type : types) {
        if (!data) break;
        const QByteArray bytes = data->hasFormat(type) ? data->data(type) : QByteArray();
        QString error;
        const QImage image = bytes.isEmpty() ? QImage() : !drawn(type) ? QImage::fromData(bytes) : imageio::svgTrap(bytes).isEmpty() ? imageio::svgImage(bytes, error) : QImage();
        if (!image.isNull()) return image;
    }
    return {};
}
QImage mainwindow::copiedImage()
{
    const QMimeData* data = QApplication::clipboard()->mimeData();
    return unsharedClip(data) ? exactClip().unshared : data && data->hasImage() ? systemImage() : QImage();
}
bool mainwindow::clipboardHasImage(const QMimeData* data)
{
    return data && (unsharedClip(data) || !copiedImageFiles(data).isEmpty() || data->hasImage() || clipsvg::offered(data));
}
static QImage clipboardImage(const QMimeData* data, QString* why = nullptr)
{
    if (!data) return {};
    const QPointer<const QMimeData> held = data; // comme dans systemImage
    if (unsharedClip(data)) return exactClip().unshared;
    if (const QImage file = copiedFileImage(data, why); !file.isNull()) return file; // avant l'icône que le gestionnaire y joint
    if (data->hasImage())
        if (const QImage image = systemImage(); !image.isNull() || !held) return image;
    return clipsvg::pixels(clipsvg::copied(data).svg);
}
bool mainwindow::clipboardIsLayer()
{
    return exactClip().layers && Session::copiedAsLayer(*exactClip().layers) && ownClip(QApplication::clipboard()->mimeData());
}

// Copier et Couper sur une sélection où le calque de pixels n'a que du vide : une alerte, et le presse-papiers reste. Une action
// le dit dans la barre d'état (PhotoCraft #29664)
bool MainWindow::emptyAreaRefused(const QString& why)
{
    const Session* s = currentSession();
    const img::Layer* l = s->doc().activeLayer();
    if (!l || s->grayTarget() || s->colorsTargeted() || !s->doc().hasSelection() || !l->hasPixels() || l->text || l->smart || l->shape || l->video ||
        s->doc().color.format.mode == img::ColorMode::Multichannel) return false;
    const QImage image = s->copyImage(false, nullptr);
    for (int y = 0; y < image.height(); ++y) {
        const uchar* line = image.constScanLine(y);
        for (int x = 0; x < image.width(); ++x)
            if (line[x * 4 + 3]) return false;
    }
    if (actionsPanel_ && actionsPanel_->playing()) statusBar()->showMessage(why, 5000);
    else {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Imagine"), why, QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    }
    return true;
}

bool MainWindow::copy(bool merged)
{
    Session* s = currentSession();
    if (!s) return false;
    if (const std::vector<int> subs = chosenComponents(currentCanvas(), tools_.tool); !merged && !subs.empty()) {
        copyComponents(s, subs); // des composants de tracé choisis : eux, pas les pixels (PhotoCraft)
        return true;
    }
    if (!merged && emptyAreaRefused(tr("Impossible de copier : la zone sélectionnée est vide."))) return false;
    QPoint origin;
    QImage image;
    img::PixelClip exact;
    std::shared_ptr<const img::Document> whole;
    const auto board = s->copiedBoard();
    if (!merged && s->canCopyLayers()) {
        whole = s->copyLayers(&image, &origin, &exact);
        if (!whole) statusBar()->showMessage(tr("Impossible de copier : la zone sélectionnée est vide."), 5000);
    } else if (!merged && s->colorsTargeted()) {
        exact = s->copyChannels(&image, &origin);
        if (image.isNull()) statusBar()->showMessage(tr("Impossible de copier : la zone sélectionnée est vide."), 5000);
    } else {
        image = s->copyImage(merged, &origin);
        if (!image.isNull()) exact = s->copyExact(merged, QRect(origin, image.size()));
    }
    if (image.isNull()) return false;
    // L'image (alpha droit, pour les autres logiciels) et sa position, que seul Imagine relit
    auto* data = new QMimeData;
    image = image.convertToFormat(QImage::Format_ARGB32);
    if (prefs_.exportClipboard) data->setImageData(image);
    // Le troisième nombre dit quelles valeurs exactes vont avec l'image, si le presse-papiers n'a pas changé depuis
    const bool boards = std::ranges::any_of(s->doc().layers(), [](const img::Layer& l) { return bool(l.artboard); });
    const bool layers = merged || !(s->grayTarget() || s->colorsTargeted());
    exactClip() = {std::move(exact), s, exactClip().id + 1, layers && !boards ? s->docRect().size() : QSize(), s->doc().resolution, whole, whole ? board : std::nullopt,
                   layers ? std::optional(s->doc().color) : std::nullopt, prefs_.exportClipboard ? QImage() : image};
    data->setData(QLatin1String(kOriginMime), QByteArray::number(origin.x()) + ' ' + QByteArray::number(origin.y()) + ' ' + clipTag());
    QApplication::clipboard()->setMimeData(data);
    return true;
}

// Ctrl+V sans document ouvert : une image du presse-papiers devient un document à un calque (PhotoCraft)
bool MainWindow::pasteAsDocument()
{
    const QMimeData* data = QApplication::clipboard()->mimeData();
    QString why;
    const QImage image = clipboardImage(data, &why);
    if (image.isNull()) {
        if (!why.isEmpty()) statusBar()->showMessage(why, 8000);
        return false;
    }
    img::Document doc = Session::documentFromImage(image);
    doc.light = newDocumentLight();
    doc.layer(0).background = false;
    doc.layer(0).name = tr("Calque 1").toStdString();
    // Copie faite dans Imagine : le mode, la profondeur et les valeurs exactes du document d'origine
    const QList<QByteArray> origin = data->data(QLatin1String(kOriginMime)).split(' ');
    const img::PixelClip& exact = exactClip().pixels;
    if (origin.size() == 3 && origin[2] == clipTag() && !exact.empty())
        if (const auto own = exact.plane.pixels.color(); own && !own->format.plainRgb8()) {
            using enum img::ColorMode;
            const auto mode = own->format.mode;
            if (mode == Rgb || mode == Grayscale || mode == Cmyk || mode == Lab) {
                doc.color = *own;
                img::pastePixels(doc.layer(0), doc.color, exact);
            }
        }
    if (ownClip(data) && exactClip().resolution > 0) doc.resolution = exactClip().resolution;
    auto* session = new Session(std::move(doc), tr("Nouveau"));
    session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_));
    session->setUnsaved(true);
    addCanvas(session);
    return true;
}

void MainWindow::cut()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking()) return;
    // Des points ou des composants de tracé choisis : eux, pas les pixels du calque (PhotoCraft #33233)
    if (const std::vector<int> subs = chosenComponents(currentCanvas(), tools_.tool); !subs.empty()) {
        if (!currentCanvas()->isTransforming()) currentCanvas()->cutPathParts([&] { copyComponents(s, subs); });
        return;
    }
    if (!canPaint(s, true)) return;
    if (emptyAreaRefused(tr("Impossible de couper : la zone sélectionnée est vide."))) return;
    if (!copy(false) && s->colorsTargeted()) return;
    s->clearSelected(tr("Couper"), s->docColor(toToolColor(tools_.background)), true);
}

// Pixels copiés dans les couleurs from, passés dans celles de to : convertis, ou leurs valeurs gardées sous l'autre profil
static bool recolorClip(QImage& image, img::PixelClip& exact, const img::DocumentColor& from, const img::DocumentColor& to, bool convert)
{
    const img::Rect area{0, 0, image.width(), image.height()};
    img::Document work(area.w, area.h);
    work.color = from;
    work.addLayer("");
    if (from.format.plainRgb8() || exact.empty()) {
        const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        work.layer(0).pixels.writeRect(area, rgba.constBits(), rgba.bytesPerLine());
    } else img::pastePixels(work.layer(0), work.color, exact);
    if (!convert) img::assignProfile(work, to.profile);
    std::vector<img::Layer> layers = work.layers();
    if (!img::convertLayers(layers, {area.w, area.h}, work.color, to)) return false;
    img::Document out(area.w, area.h);
    out.color = to;
    out.restore(std::move(layers), 0);
    const img::Layer& layer = out.layer(0);
    image = QImage(area.w, area.h, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return false;
    layer.pixels.readRect(area.translated(-layer.x, -layer.y), image.bits(), image.bytesPerLine());
    exact = to.format.plainRgb8() ? img::PixelClip{} : img::copyPixels(layer, area, img::Mask::rect(area.w, area.h, area));
    return true;
}

// Le dessin SVG du presse-papiers, posé au centre de la sélection, sinon de ce que montre la vue, en un seul état. L'objet dynamique
// contient ses pixels, à la taille du dessin, comme Importer et incorporer (PhotoCraft #11158)
bool MainWindow::pasteVector(int form, QString* error)
{
    using Op = img::atn::Op;
    CanvasWidget* c = currentCanvas();
    Session* s = currentSession();
    const QMimeData* data = QApplication::clipboard()->mimeData();
    if (!c || !s) return false;
    if (!s->canPasteLayers()) {
        *error = tr("La couche, le masque ou le mode du document ne reçoit que des pixels.");
        return false;
    }
    const clipsvg::Drawing drawing = ownClip(data) ? clipsvg::Drawing() : clipsvg::copied(data);
    if (drawing.svg.isEmpty()) {
        *error = tr("Le presse-papiers ne contient plus de dessin vectoriel.");
        return false;
    }
    const QRectF view = QRectF(c->toDoc({}), c->toDoc(QPointF(c->width(), c->height()))).normalized().intersected(QRectF(s->docRect()));
    const QPointF centre = s->doc().hasSelection() ? QRectF(toQRect(s->doc().selection().bounds())).center() : view.isEmpty() ? QRectF(s->docRect()).center() : view.center();
    const auto corner = [&](QSize size) { return QPoint(qRound(centre.x() - size.width() / 2.0), qRound(centre.y() - size.height() / 2.0)); };
    const auto land = [&](const img::Document& from) {
        return s->receiveLayers(from, {}, std::nullopt, error, Session::LayerLanding{.kind = Session::LayerLanding::Kind::Offset, .at = corner({from.width(), from.height()}), .step = tr("Coller")});
    };

    if (form == Op::PastePath) {
        QSize size;
        std::optional<img::Path> path = clipsvg::path(drawing.svg, error, &size);
        if (!path) return false;
        const QPoint at = corner(size);
        img::translatePath(*path, at.x(), at.y());
        s->addSavedPath(std::move(*path), s->nextPastedPathName(), tr("Coller le tracé"));
    } else if (form == Op::PasteShape) {
        std::optional<img::Document> shape = clipsvg::shape(drawing.svg, error);
        if (!shape) return false;
        shape->layer(0).name = tr("Forme collée").toStdString();
        if (!land(*shape)) return false;
    } else {
        // L'image de l'autre application, quand Qt peut mal rendre le dessin
        QImage image = clipsvg::masked(drawing.svg) && data->hasImage() ? systemImage() : QImage();
        QString why;
        if (image.isNull()) image = clipsvg::pixels(drawing.svg, &why);
        if (image.isNull()) {
            *error = !why.isEmpty() ? why : tr("Ce dessin ne peut pas être lu, ou il est trop grand.");
            return false;
        }
        img::Document contents = Session::documentFromImage(image);
        contents.resolution = s->doc().resolution;
        contents.layer(0).background = false;
        contents.layer(0).name = tr("Calque 1").toStdString();
        if (form == Op::PastePixels) {
            contents.layer(0).name = s->nextLayerName().toStdString();
            if (!land(contents)) return false;
        } else {
            const QString name = tr("Objet dynamique vectoriel");
            img::Document from(contents.width(), contents.height());
            from.color = s->doc().color;
            if (!from.insertLayers({img::smartLayerFromDocument(std::move(contents), name.toStdString(), (name + QStringLiteral(".imagine")).toStdString(), {}, {}, {}, &s->doc().color)}) || !land(from)) return false;
        }
    }
    if (drawing.lost) statusBar()->showMessage(tr("Des images que ce dessin désigne hors de lui n'ont pas été chargées."), 8000);
    return true;
}

bool MainWindow::askVectorPaste()
{
    using Op = img::atn::Op;
    Session* s = currentSession();
    const QMimeData* data = QApplication::clipboard()->mimeData();
    if (!data || ownClip(data) || !copiedImageFiles(data).isEmpty() || (actionsPanel_ && actionsPanel_->playing()) || !s->canPasteLayers()) return false;
    if (const img::Layer* l = s->doc().activeLayer(); l && (l->groupLocks & img::LockAll)) return false;
    const QByteArray svg = clipsvg::copied(data).svg;
    if (svg.isEmpty()) return false;

    const QString key = QStringLiteral("pasteVector/form");
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("pasteVectorDialog"));
    dlg.setWindowTitle(tr("Coller"));
    auto* column = new QVBoxLayout(&dlg);
    column->addWidget(new QLabel(tr("Coller comme :")));
    static constexpr std::pair<const char*, const char*> choices[] = {
        {"pasteAsSmart", QT_TR_NOOP("Objet dynamique")}, {"pasteAsPixels", QT_TR_NOOP("Pixels")}, {"pasteAsPath", QT_TR_NOOP("Tracé")}, {"pasteAsShape", QT_TR_NOOP("Calque de forme")}};
    const int last = std::clamp(QSettings().value(key, int(Op::PasteSmart)).toInt(), 0, 3);
    QRadioButton* radios[4] = {};
    for (int i = 0; i < 4; ++i) {
        radios[i] = new QRadioButton(tr(choices[i].second));
        radios[i]->setObjectName(QLatin1String(choices[i].first));
        radios[i]->setChecked(i == last);
        column->addWidget(radios[i]);
    }
    auto* refusal = new QLabel;
    refusal->setObjectName(QStringLiteral("pasteVectorRefusal"));
    refusal->setWordWrap(true);
    refusal->hide();
    column->addWidget(refusal);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(box);
    int form = last;
    for (QRadioButton* r : radios) connect(r, &QRadioButton::toggled, refusal, &QWidget::hide);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(box, &QDialogButtonBox::accepted, &dlg, [&] {
        form = static_cast<int>(std::ranges::find_if(radios, &QRadioButton::isChecked) - std::begin(radios));
        const QMimeData* now = QApplication::clipboard()->mimeData();
        QString error;
        if (ownClip(now) || clipsvg::copied(now).svg != svg) error = tr("Le presse-papiers a changé : annulez, puis collez à nouveau.");
        else if (pasteVector(form, &error)) return dlg.accept();
        refusal->setText(error);
        refusal->show();
    });
    if (dlg.exec() != QDialog::Accepted) {
        actionsPanel_->dropCommand();
        return true;
    }
    QSettings().setValue(key, form);
    // En pixels, l'étape reste un simple Coller, qui en fait autant pendant une action
    if (form != Op::PastePixels && actionsPanel_->recordingStep()) recorder::instead({{.kind = recorder::Kind::PasteAs, .v = {double(form)}}});
    return true;
}

void MainWindow::paste(bool inPlace, int into)
{
    CanvasWidget* c = currentCanvas();
    if (!c || c->isStroking()) return;
    if (c->isEditingText()) return c->pasteStyledText();
    Session* s = c->session();
    if (const QMimeData* m = QApplication::clipboard()->mimeData(); m && into == 0 && m->hasFormat(QLatin1String(kPathMime))) {
        const std::vector<img::Subpath> subs = readComponents(m->data(QLatin1String(kPathMime)));
        if (const int first = s->pasteComponents(subs); first >= 0) c->selectComponents(first, static_cast<int>(subs.size()));
        else if (!subs.empty()) statusBar()->showMessage(tr("Le tracé du calque actif est verrouillé ou masqué."), 4000);
        return;
    }
    if (into == 0 && !inPlace && askVectorPaste()) return;
    const QMimeData* data = QApplication::clipboard()->mimeData();
    QString why;
    QImage image = clipboardImage(data, &why);
    if (image.isNull()) {
        if (!why.isEmpty()) statusBar()->showMessage(why, 8000);
        return;
    }
    const QList<QByteArray> origin = data ? data->data(QLatin1String(kOriginMime)).split(' ') : QList<QByteArray>();
    const bool own = ownClip(data);
    const bool layers = own && exactClip().layers && s->canPasteLayers(into == 0);
    if (into != 0 && layers && clipboardIsLayer()) {
        statusBar()->showMessage(tr("Le presse-papiers contient un calque entier : copiez avec une sélection."), 5000);
        return;
    }
    if (into != 0 && !s->canPasteInto()) return;
    if (!layers && (s->colorsTargeted() || (s->editingMask() && !s->editingDynamicMask() && !s->pastesAboveAdjustment())) && !canPaint(s)) return; // le collage écrit dans le calque actif
    Session::PastePlacement placement;
    placement.view = QRectF(c->toDoc({}), c->toDoc(QPointF(c->width(), c->height())));
    if (own || (inPlace && origin.size() >= 2)) placement.origin = QPoint(origin[0].toInt(), origin[1].toInt());
    placement.sameDocument = own && exactClip().source == s;
    placement.inPlace = inPlace;
    if (own && std::abs(exactClip().resolution - s->doc().resolution) < 0.05) placement.canvas = exactClip().canvas; // 72,009 ppp d'un PNG : 72
    // Des profils différents : convertir ou garder les valeurs. Une couche ou un masque n'ont pas de profil, et une action ne
    // s'arrête pas
    auto colors = colorui::PasteColors::Usual;
    if (own && exactClip().color && !s->colorsTargeted() && (!s->grayTarget() || s->pastesAboveAdjustment() || layers) && !(actionsPanel_ && actionsPanel_->playing())) {
        const auto answer = colorui::askPasteProfile(this, *exactClip().color, s->doc().color);
        if (!answer) return;
        colors = *answer;
    }
    if (layers && into == 0) {
        placement.board = exactClip().board;
        QString error;
        std::shared_ptr<const img::Document> copied = exactClip().layers;
        if (colors == colorui::PasteColors::Keep) {
            auto kept = std::make_shared<img::Document>(*copied);
            img::assignProfile(*kept, s->doc().color.profile);
            copied = std::move(kept);
        }
        if (!s->pasteLayers(*copied, placement, image.size(), &error) && !error.isEmpty()) statusBar()->showMessage(error, 5000);
        return;
    }
    img::PixelClip exact = own ? exactClip().pixels : img::PixelClip{};
    if (colors != colorui::PasteColors::Usual && !recolorClip(image, exact, *exactClip().color, s->doc().color, colors == colorui::PasteColors::Convert)) return;
    s->pasteImage(image, placement, into, own ? &exact : nullptr);
}

// Calque › Cache › Décontamination des couleurs… (PhotoCraft) : Quantité et Rayon, avec aperçu ; la sélection n'y
// change rien, l'alpha du calque mène la décontamination
void MainWindow::colorDecontaminate()
{
    Session* s = idleSession();
    if (!s || !s->canDecontaminate()) return;
    static int lastAmount = 100, lastRadius = 4;
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("colorDecontaminateDialog"));
    dlg.setWindowTitle(tr("Décontamination des couleurs"));
    auto* form = new QFormLayout(&dlg);
    auto* amount = new QSpinBox;
    amount->setObjectName(QStringLiteral("decontaminateAmount"));
    amount->setRange(0, 100);
    amount->setSuffix(tr(" %"));
    amount->setValue(lastAmount);
    auto* radius = new QSpinBox;
    radius->setObjectName(QStringLiteral("decontaminateRadius"));
    radius->setRange(1, 100);
    radius->setSuffix(tr(" px"));
    radius->setValue(lastRadius);
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(tr("Quantité :"), amount);
    form->addRow(tr("Rayon :"), radius);
    form->addRow(preview);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(box);
    const auto filter = [&]() -> Session::Filter {
        const float a = static_cast<float>(amount->value()), r = static_cast<float>(radius->value());
        return [a, r, mask = s->doc().activeLayer()->mask](img::Plane& plane, const img::Rect& canvas, const img::Mask&) {
            return img::colorDecontaminate(plane, r, a, mask ? &*mask : nullptr, canvas);
        };
    };
    const auto update = [&] {
        if (preview->isChecked()) s->previewFilter(filter());
        else s->hidePreview();
    };
    connect(amount, &QSpinBox::valueChanged, &dlg, update);
    connect(radius, &QSpinBox::valueChanged, &dlg, update);
    connect(preview, &QCheckBox::toggled, &dlg, update);
    update();
    const bool ok = dlg.exec() == QDialog::Accepted;
    if (ok) {
        lastAmount = amount->value();
        lastRadius = radius->value();
        s->previewFilter(filter());
    }
    s->endPreview(ok, tr("Décontamination des couleurs"));
}

void MainWindow::selectAndMask(bool needsSelection, std::optional<bool> targetMask)
{
    Session* s = idleSession();
    // Il faut un calque actif ; le menu demande aussi une sélection ou un masque de fusion
    if (!s || !s->doc().activeLayer()) return;
    if (!s->selectAndMaskMode()) return void(statusBar()->showMessage(tr("Sélectionner et masquer n'est pas disponible en mode Bitmap ou Couleurs indexées."), 5000));
    if (needsSelection && !s->canSelectAndMask()) return;
    Session::RefineEdgeOptions o;
    // La sélection est ce qui est amélioré ; un masque de fusion ciblé, sans elle seulement (PhotoCraft #31862)
    if (!runSelectMask(this, s, targetMask.value_or(s->editingMask() && !s->doc().hasSelection()), &o)
        || !refineSelection([&](std::optional<img::Document>* doc) { return s->selectAndMask(o, doc); })) {
        actionsPanel_->dropCommand();
        return;
    }
    // Même étape depuis le menu, la barre d'options ou le menu du masque. Les réglages de vue restent dans la boîte.
    if (!actionsPanel_->recordingStep()) return;
    recorder::instead({img::atn::selectAndMaskOp({.params = o.params, .decontaminate = o.decontaminate, .allLayers = o.sampleAllLayers,
                                                .amount = o.amount, .output = o.output ? int(*o.output) : -1, .targetMask = o.targetMask,
                                                .strokes = std::move(o.strokes), .edits = std::move(o.edits)})});
}

// Le résultat de la boîte, ou d'une étape d'action ; faux : rien à améliorer
bool MainWindow::refineSelection(const std::function<bool(std::optional<img::Document>*)>& refine)
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    std::optional<img::Document> doc;
    const bool done = refine(&doc);
    QApplication::restoreOverrideCursor();
    if (doc) {
        auto* session = new Session(std::move(*doc), tr("Sélectionner et masquer"));
        session->setUntitledName(tr("Sans titre %1").arg(++untitledCounter_)); // PhotoCraft #31891
        session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
        addCanvas(session);
    }
    return done;
}

void MainWindow::layerVia(bool cut)
{
    Session* s = idleSession();
    if (!s) return;
    if (!s->layerVia(cut, s->docColor(toRgba8(tools_.background))) && (s->doc().hasSelection() || cut))
        QMessageBox::warning(this, QStringLiteral("Imagine"), s->viaLocked(cut) ? tr("Impossible : le calque « %1 » est verrouillé.").arg(QString::fromStdString(s->doc().activeLayer()->name))
                                                                                : tr("Impossible d'exécuter la commande : la zone sélectionnée est vide."));
}

void MainWindow::fillWith(bool background, bool preserve)
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking()) return;
    // Sur un calque de texte ou de forme, la couleur devient celle du texte ou du fond, sans rien pixelliser (PhotoCraft #249, #4580)
    if (const img::Layer* l = s->doc().activeLayer(); l && (l->text || l->shape) && !s->grayTarget() && !s->allInks() && !s->hiddenForEdits()) {
        const std::vector<int> layer{s->doc().active()};
        if (l->pixelsLocked()) return statusBar()->showMessage(tr("Impossible : le calque est verrouillé."), 5000);
        s->recolorLayers(l->text ? layer : std::vector<int>(), l->text ? std::vector<int>() : layer, toToolColor(background ? tools_.background : tools_.foreground));
        syncTextOptions();
        return;
    }
    if (!canPaint(s, true)) return;
    const img::ToolColor color = toToolColor(background ? tools_.background : tools_.foreground);
    img::FillOptions options;
    options.exact = tools_.pickedValues(background, s->doc().color.format.mode);
    options.preserveTransparency = preserve;
    s->fill(s->allInks() ? color : s->docColor(color), options, tr("Remplir"));
}

// Edition › Remplir : contenu, mode, opacité, « Conserver les zones transparentes », comme dans Photoshop.
// Commandes du panneau Tracés (boutons, menu du panneau, double-clic)
void MainWindow::pathAction(PathsPanel::Action action, bool dialog, const std::vector<int>& subs, int operation)
{
    using A = PathsPanel::Action;
    Session* s = idleSession();
    if (!s) return;
    // Le menu de l'outil et la barre d'options visent aussi le tracé de travail montré, qui reste non choisi
    const bool shown = action == A::Selection || action == A::Symmetry || action == A::Fill || action == A::Stroke || action == A::Delete;
    const int index = shown ? s->targetPath() : s->chosenPath();
    const auto* named = index >= 0 ? &s->paths()[static_cast<size_t>(index)] : nullptr;
    using Op = img::atn::Op;
    // Une partie du tracé seulement (menu de l'outil) n'a pas d'étape
    // Rejouée, l'étape porte sur le tracé choisi : celui de travail l'est le temps de l'étape
    std::vector<Op> choices;
    if (index != s->chosenPath()) choices = {recorder::pathChoice(s->doc(), index), recorder::pathChoice(s->doc(), s->chosenPath())};
    const auto record = [&](const Op& op) {
        if (!subs.empty()) return;
        if (!choices.empty()) recorder::add(choices[0]);
        recorder::add(op);
        if (!choices.empty()) recorder::add(choices[1]);
    };
    switch (action) {
    case A::New: {
        QString name = s->nextPathName();
        if (dialog) {
            const auto chosen = askPathName(this, tr("Nouveau tracé"), name);
            if (!chosen) return;
            name = *chosen;
        }
        s->newPath(name);
        record({.kind = Op::Kind::NewPath, .text = name.toStdString()});
        break;
    }
    case A::Rename: {
        if (!named) return;
        if (named->work) {
            // Double-clic sur le tracé de travail : « Enregistrer le tracé »
            if (const auto name = askPathName(this, tr("Enregistrer le tracé"), s->nextPathName())) {
                s->savePath(index, *name);
                record({.kind = Op::Kind::SavePath, .text = name->toStdString()});
            }
        } else if (const auto name = askPathName(this, tr("Nom du tracé"), QString::fromStdString(named->name))) {
            s->renamePath(index, *name);
            record({.kind = Op::Kind::RenamePath, .text = name->toStdString()});
        }
        break;
    }
    case A::Duplicate:
        if (!dialog) { // une ligne glissée sur « Créer un tracé » : la copie, sans question
            if (!s->pathAt(index)) return;
            const std::string copy = s->pathCopyName(named ? QString::fromStdString(named->name) : s->layerPathName()).toStdString();
            s->duplicatePath(index);
            record({.kind = Op::Kind::DuplicatePath, .text = copy});
            break;
        }
        if (!named) return;
        if (const auto name = askPathName(this, tr("Dupliquer le tracé"), s->pathCopyName(QString::fromStdString(named->name)))) {
            s->duplicatePath(index, *name);
            record({.kind = Op::Kind::DuplicatePath, .text = name->toStdString()});
        }
        break;
    case A::Delete:
        if (!s->pathAt(index)) return;
        if (const img::Layer* l = s->doc().activeLayer(); index == Session::kLayerPath && l && l->shape) {
            // La ligne d'un calque de forme : le calque s'en va (PhotoCraft #6552)
            if (l->allLocks()) return;
            const std::string name = l->name;
            s->withLayerAlone(s->doc().active(), [s] { s->removeLayer(); });
            recorder::add({.kind = Op::Kind::DeleteLayer, .text = name});
            break;
        }
        s->deletePath(index);
        record({.kind = Op::Kind::DeletePath});
        break;
    case A::Clipping: {
        // Les tracés enregistrés ; le tracé de détourage, sinon le tracé choisi, est montré d'abord
        QStringList names;
        std::vector<int> indices;
        int chosen = -1;
        double flatness = 0;
        for (int i = 0; i < static_cast<int>(s->paths().size()); ++i) {
            const img::NamedPath& p = s->paths()[static_cast<size_t>(i)];
            if (p.work) continue;
            if (p.clipping) chosen = static_cast<int>(names.size()), flatness = p.flatness;
            names << QString::fromStdString(p.name);
            indices.push_back(i);
        }
        if (names.isEmpty()) return;
        if (chosen < 0)
            if (const auto it = std::find(indices.begin(), indices.end(), index); it != indices.end()) chosen = static_cast<int>(it - indices.begin());
        // La valeur gardée si le champ la montre exactement, sinon 0 (PhotoCraft #29185)
        if (const double shown = std::round(flatness * 10) / 10; std::abs(shown - flatness) <= 1.0 / 65536 && shown >= 0.2 && shown <= 100) flatness = shown;
        else flatness = 0;
        const auto c = askClippingPath(this, names, chosen, flatness);
        if (!c) return;
        const int to = c->index >= 0 ? indices[static_cast<size_t>(c->index)] : -1;
        if (s->setClippingPath(to, c->flatness)) record({.kind = Op::Kind::ClippingPath, .v = {c->flatness}, .text = to >= 0 ? s->paths()[static_cast<size_t>(to)].name : std::string()});
        break;
    }
    case A::Symmetry: {
        // « Créer un tracé de symétrie » : le tracé devient la symétrie de peinture, ses points reflétés par rapport à
        // son segment le plus proche (PhotoCraft paint.symmetryFromPath)
        // ou le tracé du calque de forme ou du masque vectoriel actif
        QString why;
        if (s->makeSymmetryPath(index, &why)) record({.kind = Op::Kind::Symmetry, .v = {Op::SymmetryOfPath}});
        else if (!why.isEmpty()) QMessageBox::information(this, tr("Imagine"), why);
        break;
    }
    case A::SymmetryOff: chooseSymmetry(-1); break;
    case A::Selection: {
        if (!s->pathAt(index)) return;
        PathSelectionChoice c{0, true, img::Mask::Op::Replace};
        // La boîte et le bouton du panneau reprennent le contour progressif et le lissage de la dernière fois, d'une session à
        // l'autre ; les autres façons de charger le tracé ni ne les lisent ni ne les changent (PhotoCraft #29272)
        const QString featherKey = QStringLiteral("pathSelection/feather"), antialiasKey = QStringLiteral("pathSelection/antialias");
        if (dialog || operation < 0) {
            const QSettings kept;
            const double feather = kept.value(featherKey, 0).toDouble();
            c.feather = std::isfinite(feather) && feather >= 0 && feather <= 250 ? feather : 0;
            c.antialias = kept.value(antialiasKey, true).toBool();
        }
        if (dialog) {
            if (operation >= 0) c.op = static_cast<img::Mask::Op>(operation);
            const auto chosen = askPathSelection(this, c, s->doc().hasSelection());
            if (!chosen) return;
            c = *chosen;
            QSettings kept;
            kept.setValue(featherKey, c.feather);
            kept.setValue(antialiasKey, c.antialias);
        }
        // La boîte donne « Modification de la sélection » pour ses quatre opérations (PhotoCraft #29288)
        if (!s->selectionFromPath(index, c.feather, c.antialias, c.op, subs, dialog ? Session::tr("Modification de la sélection") : QString())) return;
        record({.kind = Op::Kind::PathSelection, .v = {double(c.op), double(c.feather), double(c.antialias)}});
        if (dialog && index != Session::kLayerPath && subs.empty()) s->forgetPath(); // comme Ctrl + Entrée (PhotoCraft #6079)
        break;
    }
    case A::Fill: {
        if (!s->pathAt(index)) return;
        if (s->severalToFill()) { // un seul calque recevrait la couleur (PhotoCraft #29258)
            QMessageBox::information(this, tr("Imagine"), tr("Impossible de remplir le tracé : plusieurs calques sont sélectionnés. Sélectionnez un seul calque."));
            return;
        }
        if (!canPaint(s)) return;
        PathFillChoice c;
        const img::ColorMode kind = s->doc().color.format.mode;
        const bool hard = !s->grayTarget() && (kind == img::ColorMode::Indexed || kind == img::ColorMode::Bitmap);
        if (dialog) {
            const img::Layer* layer = s->doc().activeLayer();
            const bool single = s->grayTarget() || (!s->allColorsTargeted() && std::popcount(s->colorTarget()) == 1);
            const auto chosen = askPathFill(this, pathFill_, {.transparency = !single && !hard && s->targetHasTransparency(), .history = s->fillHistoryUsable() && !s->allInks(), .hardEdges = hard, .gray = s->doc().color.format.mode != img::ColorMode::Bitmap,
                                                              .forced = !s->grayTarget() && layer && layer->transparencyLocked(), .single = single, .format = s->doc().color.format,
                                                              .foreground = tools_.foreground, .subpath = subs.size() == 1});
            if (!chosen) return;
            c = *chosen;
        }
        if (const QString why = s->fillPathRefusal(index, c.feather, subs); !why.isEmpty()) {
            QMessageBox::information(this, tr("Imagine"), why);
            return;
        }
        QColor color = tools_.foreground;
        const img::Pattern* pattern = nullptr;
        switch (c.contents) {
        case PathFillChoice::Background: color = tools_.background; break;
        case PathFillChoice::Custom: color = c.custom; break;
        case PathFillChoice::Pattern: pattern = &tools_.pattern; break;
        case PathFillChoice::Black: color = Qt::black; break;
        case PathFillChoice::Gray: color = QColor(128, 128, 128); break;
        case PathFillChoice::White: color = Qt::white; break;
        default: break;
        }
        img::FillOptions o;
        o.mode = c.mode;
        o.opacity = c.opacity / 100.0f;
        o.preserveTransparency = c.preserve;
        o.halfGray = c.contents == PathFillChoice::Gray;
        // Une couleur choisie en Lab ou en CMJN garde ses valeurs mêmes, comme avec Édition › Remplir (PhotoCraft #29204)
        const bool own = c.contents == PathFillChoice::Foreground || c.contents == PathFillChoice::Background;
        if (own) o.exact = tools_.pickedValues(c.contents == PathFillChoice::Background, kind);
        else if (c.contents == PathFillChoice::Custom && c.pick && c.pick->shown == c.custom && c.pick->mode == kind) o.exact = c.pick->v;
        const bool smooth = c.antialias && !hard;
        if (c.contents == PathFillChoice::History) {
            if (const QString why = s->fillPathHistory(index, o, c.feather, smooth, subs); !why.isEmpty()) {
                QMessageBox::warning(this, tr("Fond du tracé"), why);
                return;
            }
            pathFill_ = dialog ? c : PathFillChoice{};
            return; // une action n'a pas de code pour ce contenu
        }
        const QScopedValueRollback tool(s->toolColors, own);
        if (!s->fillPath(index, toToolColor(color), o, c.feather, smooth, pattern, subs)) return;
        // La boîte rouvre sur le dernier remplissage fait ; le bouton du panneau l'oublie (PhotoCraft #29250)
        pathFill_ = dialog ? c : PathFillChoice{};
        char content = 'f';
        std::string text;
        switch (c.contents) {
        case PathFillChoice::Background: content = 'b'; break;
        case PathFillChoice::Custom:
            content = 'c';
            text = img::atn::colorText({color.redF(), color.greenF(), color.blueF()});
            break;
        case PathFillChoice::Pattern:
            content = 'p';
            text = pattern->name;
            break;
        case PathFillChoice::Black: content = 'k'; break;
        case PathFillChoice::Gray: content = 'g'; break;
        case PathFillChoice::White: content = 'w'; break;
        default: break;
        }
        record({.kind = Op::Kind::FillPath, .v = {double(content), double(c.opacity), double(c.mode), double(c.preserve), double(c.feather), double(c.antialias)}, .text = text});
        break;
    }
    case A::Stroke: {
        if (!s->pathAt(index)) return;
        if (const QString why = strokePathRefusal(s); !why.isEmpty()) {
            QMessageBox::information(this, tr("Imagine"), why);
            return;
        }
        if (!canPaint(s)) return;
        PathStrokeChoice c; // le bouton du panneau utilise toujours le Pinceau, Alt + clic ouvre le choix de l’outil
        if (dialog) {
            // Un seul composant, choisi avec Sélection de tracé, est nommé ; Sélection directe garde « tracé » (PhotoCraft #29331)
            const auto chosen = askPathStroke(this, pathStroke_, tools_.tool == Tool::PathSelection && subs.size() == 1);
            if (!chosen) return;
            c = pathStroke_ = *chosen;
        }
        if (const QString why = s->grayTarget() ? QString() : CanvasWidget::strokePathRefusal(c.tool, s->doc().color.format); !why.isEmpty()) {
            QMessageBox::information(this, tr("Imagine"), why);
            return;
        }
        // Sans point source, la raison et le geste qui le pose, au lieu de rien (PhotoCraft #29338)
        const bool cloning = c.tool == Tool::CloneStamp || (c.tool == Tool::Healing && !tools_.heal.usePattern);
        if (cloning && !tools_.clone.slot().source) {
            QMessageBox::information(this, tr("Imagine"),
                                     tr("Aucun point source n'est défini. Cliquez dans l'image en appuyant sur Alt, avec le Tampon de duplication ou le Correcteur, pour en définir un."));
            return;
        }
        if (auto* canvas = currentCanvas(); canvas && canvas->strokePath(s->pathForPainting(index, subs), c.tool, c.simulatePressure))
            record({.kind = Op::Kind::StrokePath, .v = {double(c.tool), double(c.simulatePressure)}});
        break;
    }
    case A::WorkPath: {
        if (!s->doc().hasSelection()) return;
        double tolerance = workPathTolerance_;
        if (dialog) {
            const auto chosen = askWorkPathTolerance(this, workPathTolerance_);
            if (!chosen) return;
            tolerance = workPathTolerance_ = *chosen;
        }
        if (s->workPathFromSelection(tolerance)) record({.kind = Op::Kind::WorkPath, .v = {tolerance}});
        break;
    }
    case A::Mask:
        if (QAction* a = command(QStringLiteral("layer.vectorMask.currentPath")); a && a->isEnabled()) a->trigger();
        break;
    }
}

// Les documents sans calques (Couleurs indexées, Bitmap, Multicouche, Bichromie) ne sont pas proposés, le document
// d'origine toujours (PhotoCraft #14612)
std::vector<Session*> MainWindow::layerTargets(Session* from) const
{
    std::vector<Session*> out;
    for (int k = 0; k < tabs_->count(); ++k) {
        auto* c = canvasAt(k);
        if (!c || !c->session()) continue;
        const img::ColorMode mode = c->session()->doc().color.format.mode;
        if (c->session() == from || mode == img::ColorMode::Rgb || mode == img::ColorMode::Grayscale || mode == img::ColorMode::Cmyk || mode == img::ColorMode::Lab)
            out.push_back(c->session());
    }
    return out;
}

// Un document qui ne garde que les calques choisis de s ; name : le nom d'une copie seule, documentName : vide, un nom proposé
void MainWindow::duplicateToNewDocument(Session* s, const QString& name, const QString& documentName)
{
    img::Document doc = s->doc();
    doc.clearSelection();
    const std::vector<int> blocks = doc.selectedBlocks();
    std::vector<img::Layer> kept;
    for (const int i : blocks)
        for (int k = doc.subtreeStart(i); k <= i; ++k) {
            kept.push_back(doc.layer(k));
            img::Layer& c = kept.back();
            c.depth -= doc.depth(i);
            c.selected = false;
        }
    if (doc.selectedLayers().size() == 1 && !kept.back().background && !name.isEmpty()) kept.back().name = name.toStdString();
    const int top = static_cast<int>(kept.size()) - 1;
    doc.comps = {};
    doc.textStyles = img::usedTextStyles(doc.textStyles, kept); // (PhotoCraft #10500)
    doc.restore(std::move(kept), top);
    auto* session = new Session(std::move(doc), tr("Dupliquer le calque"));
    session->setUntitledName(documentName.isEmpty() ? tr("Sans titre %1").arg(++untitledCounter_) : documentName); // (PhotoCraft #14608)
    // Le document neuf n'a jamais été enregistré : le fermer demande de l'enregistrer (PhotoCraft #27844)
    session->setUnsaved(true);
    addCanvas(session);
}

void MainWindow::duplicateLayerDialog()
{
    Session* s = idleSession();
    if (!s) return;
    // Le dépôt sur le bouton Nouveau calque et le menu du panneau arrivent ici sans l'état grisé du menu : la raison
    // est dite au lieu d'ouvrir la boîte (PhotoCraft #27888)
    if (const QString why = s->duplicateRefusal(); !why.isEmpty()) {
        if (s->doc().activeLayer()) statusBar()->showMessage(why, 8000);
        return;
    }
    const std::vector<int> blocks = s->doc().selectedBlocks();
    if (blocks.empty()) return;
    const img::Layer& l = s->doc().layer(blocks.back());
    const bool several = s->doc().selectedLayers().size() > 1;
    const QString own = QString::fromStdString(l.name), copy = QString::fromStdString(s->doc().copyName(l.name, Session::copySuffix()));
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("duplicateLayerDialog"));
    dlg.setWindowTitle(several ? tr("Dupliquer les calques") : l.artboard ? tr("Dupliquer le plan de travail") : l.group ? tr("Dupliquer le groupe") : tr("Dupliquer le calque"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Dupliquer :"), new QLabel(several ? QString() : own));
    auto* name = new QLineEdit(several ? QString() : copy);
    name->setObjectName(QStringLiteral("duplicateLayerName"));
    name->setEnabled(!several); // plusieurs calques gardent leurs noms
    name->selectAll();
    form->addRow(tr("En tant que :"), name);
    auto* box = new QGroupBox(tr("Destination"));
    auto* to = new QFormLayout(box);
    auto* document = new QComboBox;
    document->setObjectName(QStringLiteral("duplicateLayerDocument"));
    std::vector<QPointer<Session>> targets;
    for (Session* one : layerTargets(s)) {
        targets.emplace_back(one);
        document->addItem(one->title());
        if (one == s) document->setCurrentIndex(document->count() - 1);
    }
    document->addItem(tr("Nouveau"));
    auto* documentName = new QLineEdit;
    documentName->setObjectName(QStringLiteral("duplicateLayerDocumentName"));
    documentName->setEnabled(false);
    // Destination › Plan de travail (PhotoCraft #14613) : Zone de travail, puis les plans de travail du document choisi,
    // du bas vers le haut, celui de son calque actif proposé. Chaque entrée porte l'identifiant du plan : plusieurs
    // peuvent avoir le même nom (#27852). Grisé sur Zone de travail quand le document choisi n'en a pas ; Nouveau n'en
    // propose pas, ni le document d'origine pour plusieurs calques, un groupe ou un plan de travail (#27140)
    auto* artboard = new QComboBox;
    artboard->setObjectName(QStringLiteral("duplicateLayerArtboard"));
    const auto fillArtboards = [&, artboard](int k) {
        artboard->clear();
        artboard->addItem(tr("Zone de travail"), QVariant::fromValue<qulonglong>(0));
        const Session* to = k >= 0 && k < static_cast<int>(targets.size()) ? targets[static_cast<size_t>(k)].data() : nullptr;
        if (to && (to != s || (!several && !l.group))) {
            const img::Document& d = to->doc();
            const int on = d.hasActive() ? img::artboardOf(d, d.active()) : -1;
            for (int i = 0; i < d.layerCount(); ++i)
                if (d.layer(i).artboard && d.parentOf(i) < 0) {
                    artboard->addItem(QString::fromStdString(d.layer(i).name), QVariant::fromValue<qulonglong>(d.layer(i).uid));
                    if (i == on) artboard->setCurrentIndex(artboard->count() - 1);
                }
        }
        artboard->setEnabled(artboard->count() > 1);
    };
    fillArtboards(document->currentIndex());
    to->addRow(tr("Document :"), document);
    to->addRow(tr("Plan de travail :"), artboard);
    to->addRow(tr("Nom :"), documentName);
    form->addRow(box);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Vers un autre document, le calque ou le groupe garde son nom ; un nom tapé reste, même s'il redevient celui d'une
    // proposition d'avant (PhotoCraft #27856)
    std::optional<QString> proposed = copy;
    // L'Arrière-plan reste celui d'un document neuf et y garde son nom : « En tant que » y est grisé sur ce nom, et
    // retrouve ailleurs ce qu'il montrait (PhotoCraft #28113)
    const bool keepsName = !several && l.background;
    std::optional<QString> beforeNew;
    connect(document, &QComboBox::currentIndexChanged, &dlg, [&](int k) {
        const bool fresh = k == static_cast<int>(targets.size());
        fillArtboards(k);
        documentName->setEnabled(fresh);
        if (fresh) documentName->setFocus();
        if (several) return;
        if (keepsName && fresh) {
            beforeNew = name->text();
            name->setText(own);
            name->setEnabled(false);
            return;
        }
        if (beforeNew) {
            name->setText(*beforeNew);
            name->setEnabled(true);
            beforeNew.reset();
        }
        if (!name->text().isEmpty() && name->text() != proposed) {
            proposed.reset();
            return;
        }
        proposed = !fresh && targets[static_cast<size_t>(k)] == s ? copy : own;
        name->setText(*proposed);
    });
    if (dlg.exec() != QDialog::Accepted) return;
    const QString typed = several ? QString() : name->text();
    if (document->currentIndex() == static_cast<int>(targets.size())) {
        const QString called = documentName->text().trimmed();
        duplicateToNewDocument(s, typed, called);
        recorder::instead({{.kind = recorder::Kind::DuplicateLayer, .v = {3}, .text = img::atn::joined(typed.toStdString(), called.toStdString())}});
        return;
    }
    const QPointer<Session> target = targets[static_cast<size_t>(document->currentIndex())];
    if (!target) return;
    if (target == s) {
        // Zone de travail, ou le plan où est déjà le calque : une simple copie à côté de l'original (PhotoCraft #27140)
        const int source = blocks.back(), own = img::artboardOf(s->doc(), source);
        const uint64_t chosen = artboard->currentData().toULongLong();
        const uint64_t board = own >= 0 && s->doc().layer(own).uid == chosen ? 0 : chosen;
        const std::string as = typed.toStdString();
        const auto action = board ? recorder::boardCopyOp(s->doc(), board, as) : std::nullopt;
        QString why;
        if (!s->duplicateLayer(typed, board, &why)) {
            if (!why.isEmpty()) QMessageBox::warning(this, tr("Dupliquer le calque"), why);
            return;
        }
        // Enregistré par le nom de la copie et du plan, jamais par le rang d'une liste
        if (action) recorder::instead({*action});
        else recorder::insteadCommand("layer.duplicate", as.empty() ? std::vector<std::string>{} : std::vector<std::string>{"l:" + as});
        return;
    }
    // Le document d'origine reste actif (PhotoCraft #14605)
    // Enregistré par le titre du document, et le nom du plan : leur rang dans les listes change d'une fois à l'autre (PhotoCraft #32900)
    const uint64_t board = artboard->currentData().toULongLong();
    recorder::Op action = recorder::boardCopyOp(target->doc(), board, typed.toStdString())
                              .value_or(recorder::Op{.kind = recorder::Kind::DuplicateLayer, .v = {2, -1}, .text = img::atn::joined(typed.toStdString(), {})});
    action.v[0] = 2;
    action.text = img::atn::joined(action.text, target->title().toStdString());
    QString why;
    if (target->receiveLayers(s->doc(), typed, board, &why)) recorder::instead({action});
    else if (!why.isEmpty()) QMessageBox::warning(this, tr("Dupliquer le calque"), why);
}

void MainWindow::newHistoryDocument(int index, bool snapshot)
{
    Session* s = idleSession();
    if (!s) return;
    const auto& h = s->history();
    auto copy = h.copyDocument(s->doc(), index, snapshot);
    if (!copy) {
        s->reportUnreadable();
        return;
    }
    const QString label = QString::fromStdString(snapshot ? h.snapshotName(index) : h.label(index));
    auto* session = new Session(std::move(*copy), tr("Dupliquer l'état")); // PhotoCraft #30371
    session->setUntitledName(label.trimmed().isEmpty() ? tr("%1 copie").arg(s->title()) : label);
    session->setUnsaved(true);
    addCanvas(session);
}

void MainWindow::duplicateImage()
{
    Session* s = idleSession();
    if (!s) return;
    // La boîte « Dupliquer l'image » de Photoshop : Dupliquer, En, « Dupliquer les calques fusionnés uniquement »
    const QString source = QFileInfo(s->title()).completeBaseName().isEmpty() ? s->title() : QFileInfo(s->title()).completeBaseName();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Dupliquer l'image"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Dupliquer :"), new QLabel(s->title()));
    auto* name = new QLineEdit(tr("%1 copie").arg(source));
    name->setObjectName(QStringLiteral("duplicateName"));
    name->selectAll();
    form->addRow(tr("En :"), name);
    auto* merged = new QCheckBox(tr("Dupliquer les calques fusionnés uniquement"));
    merged->setObjectName(QStringLiteral("duplicateMerged"));
    merged->setEnabled(s->doc().layerCount() > 1);
    form->addRow(QString(), merged);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Alt en choisissant la commande : une copie aussitôt, avec les réglages proposés (PhotoCraft #14588)
    const bool atOnce = QApplication::keyboardModifiers() == Qt::AltModifier && !actionsPanel_->playing();
    if (!atOnce && dlg.exec() != QDialog::Accepted) return;
    img::Document copy = s->doc();
    copy.clearSelection(); // la sélection ne suit pas, comme dans Photoshop
    if (merged->isChecked() && merged->isEnabled()) {
        // Sans arrière-plan, l'image fusionnée garde sa transparence ; les compositions et les variables n'ont plus leurs calques
        const bool solid = copy.layer(0).background;
        copy.flatten((solid ? tr("Arrière-plan") : tr("Calque 1")).toStdString(), !solid);
        copy.comps = {};
        copy.variables = {};
        std::erase_if(copy.slices, [](const img::Slice& one) { return one.origin == img::Slice::Origin::Layer; }); // elles partent avec leurs calques
    }
    auto* session = new Session(std::move(copy), tr("Dupliquer l'image"));
    session->setUnsaved(true); // jamais enregistré : le fermer demande de l'enregistrer (PhotoCraft #29212)
    session->setSlicesLocked(s->slicesLocked()); // PhotoCraft #30832
    // Un nom vidé : celui d'un nouveau document (PhotoCraft)
    session->setUntitledName(name->text().trimmed().isEmpty() ? tr("Sans titre %1").arg(++untitledCounter_) : name->text().trimmed());
    addCanvas(session);
}

void MainWindow::strokeDialog()
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking() || !canPaint(s, true) || !s->canStroke() || s->refusedBeforeClip()) return;
    // La boîte de Photoshop : Contour (Épaisseur, Couleur), Position, Fusion
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Contour"));
    auto* root = new QVBoxLayout(&dlg);
    auto* strokeBox = new QGroupBox(tr("Contour"));
    auto* strokeForm = new QFormLayout(strokeBox);
    auto* width = new QSpinBox;
    width->setObjectName(QStringLiteral("strokeWidth"));
    width->setRange(1, 250);
    width->setSuffix(QStringLiteral(" px"));
    width->setValue(strokeWidth_);
    QColor color = tools_.foreground; // à chaque ouverture (PhotoCraft #26645)
    auto* swatch = new QPushButton;
    swatch->setObjectName(QStringLiteral("strokeColor"));
    swatch->setFixedSize(60, 22);
    const auto paintSwatch = [&] { swatch->setStyleSheet(QStringLiteral("background: %1; border: 1px solid #888;").arg(color.name())); };
    paintSwatch();
    // Un clic sur l'image prend la couleur de premier plan et celle du contour, sans changer la pastille ; une
    // couleur choisie ensuite dans le sélecteur l'emporte (PhotoCraft #26650)
    std::optional<QColor> sampled;
    connect(swatch, &QPushButton::clicked, &dlg, [&] {
        const auto show = [&](const QColor& c) { // PhotoCraft #9886
            const QScopedValueRollback shown(color, c);
            paintSwatch();
        };
        const QColor picked = ColorPickerDialog::getColor(color, &dlg, tr("Sélecteur de couleurs (couleur du contour)"), show, ColorPickerDialog::Light::Free);
        if (picked.isValid()) {
            color = picked;
            sampled.reset();
            paintSwatch();
        }
    });
    strokeForm->addRow(tr("Épaisseur :"), width);
    strokeForm->addRow(tr("Couleur :"), swatch);
    auto* positionBox = new QGroupBox(tr("Position"));
    auto* positionRow = new QHBoxLayout(positionBox);
    QRadioButton* positions[3] = {new QRadioButton(tr("Intérieur")), new QRadioButton(tr("Centre")), new QRadioButton(tr("Extérieur"))};
    for (int k = 0; k < 3; ++k) {
        positions[k]->setObjectName(QStringLiteral("strokePosition%1").arg(k));
        positionRow->addWidget(positions[k]);
    }
    positions[std::clamp(strokeLocation_, 0, 2)]->setChecked(true);
    auto* blendBox = new QGroupBox(tr("Fusion"));
    auto* blendForm = new QFormLayout(blendBox);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("strokeMode"));
    fillBlendModes(mode, true, true);
    setPaintModesEnabled(mode, s->targetHasTransparency(), true);
    selectBlendMode(mode, strokeMode_);
    greyBlendModes(mode, img::greyedModes(s->doc().color.format));
    auto* opacity = new OpacityField(strokeOpacity_);
    auto* preserve = new QCheckBox(tr("Conserver les zones transparentes"));
    preserve->setObjectName(QStringLiteral("strokePreserve"));
    // L'arrière-plan impose « non », le verrou des pixels transparents « oui » ; Derrière et Effacer s'en passent
    const img::Layer* layer = s->doc().activeLayer();
    const bool forced = !s->grayTarget() && layer && layer->transparencyLocked();
    preserve->setChecked(forced ? !layer->background : strokePreserve_);
    const auto usesPreserve = [=] {
        const auto m = blendModeOf(mode);
        return !forced && m != img::BlendMode::Behind && m != img::BlendMode::Clear;
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, [=] { preserve->setEnabled(usesPreserve()); });
    preserve->setEnabled(usesPreserve());
    blendForm->addRow(tr("Mode :"), mode);
    blendForm->addRow(tr("Opacité :"), opacity);
    blendForm->addRow(QString(), preserve);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    root->addWidget(strokeBox);
    root->addWidget(positionBox);
    root->addWidget(blendBox);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    // Alt + Annuler rend les réglages de départ, mais garde la pastille affichée (PhotoCraft #26646)
    bindResetButton(&dlg, buttons->button(QDialogButtonBox::Cancel), [=] {
        width->setValue(1);
        positions[1]->setChecked(true);
        selectBlendMode(mode, img::BlendMode::Normal);
        opacity->setValue(100);
        if (!forced) preserve->setChecked(false);
    });
    imagepick::attachPick(&dlg, [this, s, &sampled](QPoint p, Qt::KeyboardModifiers mods) {
        if (mods & Qt::AltModifier) return;
        auto c = s->pickMask(p, imagepick::sampleSize()); // le masque visé, comme la Pipette (PhotoCraft #32942)
        if (!c) c = s->pickColor(p, {imagepick::sampleSize(), shownZoom()});
        if (c) {
            sampled = tools_.foreground = *c;
            colorsChanged();
        }
    });
    infoPanel_->showColorHint(infoHints_);
    const int answer = dlg.exec();
    infoPanel_->showColorHint(false);
    if (answer != QDialog::Accepted) return;
    if (sampled) color = *sampled;
    strokeWidth_ = width->value();
    for (int k = 0; k < 3; ++k)
        if (positions[k]->isChecked()) strokeLocation_ = k;
    strokeMode_ = blendModeOf(mode);
    strokeOpacity_ = opacity->value();
    if (preserve->isEnabled()) strokePreserve_ = preserve->isChecked();
    img::FillOptions options;
    options.opacity = static_cast<float>(strokeOpacity_) / 100.0f;
    options.mode = usableMode(strokeMode_, s->targetHasTransparency(), true);
    options.preserveTransparency = (forced || preserve->isEnabled()) && preserve->isChecked();
    if (s->nothingToStroke()) {
        QMessageBox::information(this, tr("Imagine"), tr("Il n'y a rien à entourer sur ce calque."));
        return;
    }
    s->stroke(strokeWidth_, strokeLocation_, toToolColor(color), options);
    // La couleur choisie dans la boîte devient celle de premier plan (PhotoCraft #26645)
    if (color != tools_.foreground) {
        tools_.foreground = color;
        colorsChanged();
    }
}

// Une couleur gardée dans une étape, « r;v;b » de 0 à 1
std::optional<QColor> mainwindow::opColor(const std::string& text)
{
    const QStringList p = QString::fromStdString(text).split(QLatin1Char(';'));
    if (p.size() != 3) return std::nullopt;
    const auto part = [&](int k) { return static_cast<float>(std::clamp(p[k].toDouble(), 0.0, 1.0)); };
    return QColor::fromRgbF(part(0), part(1), part(2));
}

// contents : le remplissage choisi dans la barre des tâches d'une sélection, en Normal à 100 % quels que soient les réglages
// gardés ; un remplissage immédiat ne les change pas (PhotoCraft #29038)
void MainWindow::fillDialog(int wanted, FillStart start)
{
    Session* s = currentSession();
    if (!s || currentCanvas()->isStroking()) return;
    if (s->severalToFill()) {
        statusBar()->showMessage(tr("Plusieurs calques sont sélectionnés : sélectionnez-en un seul pour le remplir."), 5000);
        return;
    }
    if (!canPaint(s, true) || s->refusedBeforeClip()) return;
    using enum fillwith::FillContents;
    const auto restore = qScopeGuard([this, start, kept = std::tuple(fillContents_, fillMode_, fillOpacity_, fillPreserve_, fillAdapt_, fillTurned_)] {
        if (start == FillStart::AtOnce || start == FillStart::Key) std::tie(fillContents_, fillMode_, fillOpacity_, fillPreserve_, fillAdapt_, fillTurned_) = kept;
    });

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Remplir"));
    auto* form = new QFormLayout(&dlg);
    auto* contents = new QComboBox;
    contents->addItem(tr("Couleur de premier plan"), Foreground);
    contents->addItem(tr("Couleur d'arrière-plan"), Background);
    contents->addItem(tr("Couleur…"), Custom);
    contents->insertSeparator(contents->count());
    contents->addItem(tr("Contenu pris en compte"), ContentAware);
    contents->addItem(tr("Motif"), Pattern);
    contents->addItem(tr("Historique"), History);
    contents->insertSeparator(contents->count());
    contents->addItem(tr("Noir"), Black);
    contents->addItem(tr("50 % gris"), Gray);
    contents->addItem(tr("Blanc"), White);
    // Historique : grisé sans source de la taille, du mode et de la profondeur du document (PhotoCraft #17464)
    auto* model = qobject_cast<QStandardItemModel*>(contents->model());
    if (model) model->item(contents->findData(History))->setEnabled(s->fillHistoryUsable());
    // Sans sélection, « Contenu pris en compte » n'a rien à remplir
    if (model && !s->doc().hasSelection()) model->item(contents->findData(ContentAware))->setEnabled(false);
    // Toutes les encres d'un document Multicouche : ni l'un ni l'autre, qui lisent un calque (PhotoCraft #17479)
    if (s->allInks()) {
        if (model)
            for (const int k : {ContentAware, History}) model->item(contents->findData(k))->setEnabled(false);
    }
    // Couleurs indexées et Bitmap : contenu pris en compte grisé, 50 % gris aussi en Bitmap, et la première ligne des modes se lit
    // « Seuil » (PhotoCraft #17476)
    const img::ColorMode kind = s->doc().color.format.mode;
    const bool threshold = kind == img::ColorMode::Indexed || kind == img::ColorMode::Bitmap;
    for (const int k : {ContentAware, Gray}) {
        if (!threshold || (k == Gray && kind != img::ColorMode::Bitmap)) continue;
        if (model) model->item(contents->findData(k))->setEnabled(false);
    }
    // Un choix grisé laisse la place à Couleur de premier plan pour cette fois ; il revient quand il peut servir (PhotoCraft #17461)
    const auto usable = [contents, model](int k) {
        const int at = contents->findData(k);
        return model && !model->item(at)->isEnabled() ? contents->findData(Foreground) : at;
    };
    contents->setCurrentIndex(usable(fillContents_));
    QColor custom = fillCustom_;
    std::optional<ToolState::PickedValues> customPick = fillCustomPick_; // ses valeurs Lab ou CMJN exactes
    // Les réglages d'une étape d'action dont la boîte s'ouvre
    static constexpr std::pair<char, fillwith::FillContents> kinds[] = {{'f', Foreground}, {'b', Background}, {'c', Custom}, {'p', Pattern}, {'k', Black}, {'g', Gray}, {'w', White}, {'a', ContentAware}};
    auto given = img::atn::op(actionsPanel_->takeSettings());
    const auto givenScript = given ? img::atn::scriptFill(*given) : std::nullopt;
    if (givenScript) given->text = img::atn::parted(given->text).first, given->v = {'p', given->v[1], given->v[2], given->v[3]};
    else if (given && given->kind != img::atn::Op::Kind::Fill) given.reset();
    if (given) {
        for (const auto& [code, what] : kinds)
            if (given->v[0] == code && (what != ContentAware || !model || model->item(contents->findData(what))->isEnabled())) contents->setCurrentIndex(contents->findData(what));
        if (given->v[0] == 'c') custom = opColor(given->text).value_or(custom);
    }
    const auto pickCustom = [&] {
        ColorPickerDialog chooser(custom, &dlg, tr("Sélecteur de couleurs (couleur de remplissage)"));
        chooser.useLight();
        if (customPick && customPick->shown == custom) customPick->showIn(chooser);
        if (chooser.exec() != QDialog::Accepted) return;
        custom = chooser.color();
        customPick = ToolState::PickedValues::of(chooser);
    };
    connect(contents, &QComboBox::activated, &dlg, [&](int index) {
        if (contents->itemData(index).toInt() == Custom) pickCustom();
    });
    auto* mode = new QComboBox;
    fillBlendModes(mode, true, true); // avec « Derrière » et « Effacer », comme dans Photoshop
    mode->setObjectName(QStringLiteral("fillMode"));
    // Un masque ou une seule couche n'a ni transparence ni couleur (PhotoCraft #17488, #27910)
    const bool single = s->grayTarget() || (!s->allColorsTargeted() && std::popcount(s->colorTarget()) == 1);
    const bool transparency = !single && !threshold && s->targetHasTransparency();
    setPaintModesEnabled(mode, transparency, !single);
    selectBlendMode(mode, usableMode(given ? static_cast<img::BlendMode>(static_cast<int>(given->v[2])) : fillMode_, transparency, !single));
    greyBlendModes(mode, img::greyedModes(s->doc().color.format));
    if (threshold) mode->setItemText(mode->findData(static_cast<int>(img::BlendMode::Normal)), tr("Seuil"));
    auto* opacity = new OpacityField(given ? qRound(given->v[1]) : fillOpacity_);
    // Options du contenu pris en compte (visibles avec ce contenu, comme dans Photoshop)
    auto* adapt = new QCheckBox(tr("Adaptation de la couleur"));
    adapt->setObjectName(QStringLiteral("fillColorAdaptation"));
    // Rotation, échelle et miroir des pièces copiées, éteints au départ (PhotoCraft #2266)
    const auto turnedBox = [](const QString& text, const char* name) {
        auto* box = new QCheckBox(text);
        box->setObjectName(QLatin1String(name));
        return box;
    };
    QCheckBox* rotate = turnedBox(tr("Adaptation de la rotation"), "fillRotationAdaptation");
    QCheckBox* scale = turnedBox(tr("Mise à l'échelle"), "fillScaleAdaptation");
    QCheckBox* mirror = turnedBox(tr("Miroir"), "fillMirror");
    const auto showSources = [=](int bits) {
        adapt->setChecked(bits & img::atn::Op::FillColor);
        rotate->setChecked(bits & img::atn::Op::FillRotation);
        scale->setChecked(bits & img::atn::Op::FillScale);
        mirror->setChecked(bits & img::atn::Op::FillMirror);
    };
    showSources(given && given->v[0] == 'a' ? static_cast<int>(given->v[4]) : img::atn::fillSources(fillAdapt_, fillTurned_));
    // Options du motif : « Motif personnalisé » (sélecteur) et « Script », dont OK ouvre la boîte (PhotoCraft #17428)
    img::Pattern pattern = tools_.pattern;
    if (given && given->v[0] == 'p')
        if (const img::Pattern* named = PatternLibrary::instance().find(given->text)) pattern = *named;
    auto* patternButton = new QToolButton;
    patternButton->setObjectName(QStringLiteral("fillPattern"));
    patternButton->setIconSize(QSize(32, 32));
    patternButton->setPopupMode(QToolButton::InstantPopup);
    patternButton->setIcon(patternIcon(pattern, patternButton->iconSize(), pattern.width != pattern.height));
    patternButton->setToolTip(QString::fromStdString(pattern.name));
    auto* patternMenu = new QMenu(patternButton);
    auto* picker = new PatternPicker;
    picker->setMinimumSize(240, 300);
    auto* pickerAction = new QWidgetAction(patternMenu);
    pickerAction->setDefaultWidget(picker);
    patternMenu->addAction(pickerAction);
    patternButton->setMenu(patternMenu);
    connect(picker, &PatternPicker::chosen, &dlg, [&](const img::Pattern& p) {
        pattern = p;
        patternButton->setIcon(patternIcon(p, patternButton->iconSize(), p.width != p.height));
        patternButton->setToolTip(QString::fromStdString(p.name));
        patternMenu->close();
    });
    auto* script = new QCheckBox(tr("Script"));
    script->setObjectName(QStringLiteral("fillScripted"));
    script->setChecked(given ? givenScript.has_value() : fillScripted_);
    auto* scripts = new QComboBox;
    scripts->setObjectName(QStringLiteral("fillScript"));
    for (int i = 0; i < img::kPatternScripts; ++i) scripts->addItem(ScriptedFillDialog::scriptName(static_cast<img::PatternScript>(i)));
    scripts->setCurrentIndex(givenScript ? static_cast<int>(givenScript->script) : fillScript_);
    scripts->setEnabled(script->isChecked());
    connect(script, &QCheckBox::toggled, scripts, &QWidget::setEnabled);
    auto* patternLabel = new QLabel(tr("Motif personnalisé :"));
    const auto showOptions = [&] {
        const int what = contents->currentData().toInt();
        for (QWidget* widget : std::initializer_list<QWidget*>{adapt, rotate, scale, mirror}) widget->setVisible(what == ContentAware);
        for (QWidget* widget : std::initializer_list<QWidget*>{patternLabel, patternButton, script, scripts}) widget->setVisible(what == Pattern);
    };
    connect(contents, &QComboBox::currentIndexChanged, &dlg, showOptions);
    auto* preserve = new QCheckBox(tr("Conserver les zones transparentes"));
    preserve->setObjectName(QStringLiteral("fillPreserve"));
    // L’arrière-plan impose « non », le verrou des pixels transparents impose « oui ».
    const img::Layer* layer = s->doc().activeLayer();
    const bool forced = !single && layer && layer->transparencyLocked();
    preserve->setChecked(single ? false : forced ? !layer->background : given ? given->v[3] != 0 : fillPreserve_);
    const auto updatePreserve = [=] {
        const auto m = blendModeOf(mode);
        preserve->setEnabled(!single && !forced && m != img::BlendMode::Behind && m != img::BlendMode::Clear);
    };
    connect(mode, &QComboBox::currentIndexChanged, &dlg, updatePreserve);
    updatePreserve();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(tr("Contenu :"), contents);
    for (QCheckBox* box : {adapt, rotate, scale, mirror}) form->addRow(QString(), box);
    form->addRow(patternLabel, patternButton);
    form->addRow(script, scripts);
    showOptions();
    form->addRow(new QLabel(tr("Fusion")));
    form->addRow(tr("Mode :"), mode);
    form->addRow(tr("Opacité :"), opacity);
    form->addRow(QString(), preserve);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    // Alt + Annuler rend les réglages de la première ouverture (PhotoCraft #14642)
    bindResetButton(&dlg, buttons->button(QDialogButtonBox::Cancel), [=] {
        contents->setCurrentIndex(usable(ContentAware));
        showSources(img::atn::Op::FillColor);
        selectBlendMode(mode, img::BlendMode::Normal);
        opacity->setValue(100);
        if (preserve->isEnabled()) preserve->setChecked(false);
    });
    imagepick::attachPick(&dlg, [this, s](QPoint p, Qt::KeyboardModifiers) {
        auto color = s->pickMask(p, imagepick::sampleSize()); // le masque visé, comme la Pipette (PhotoCraft #32942)
        if (!color) color = s->pickColor(p, {imagepick::sampleSize(), shownZoom()});
        if (color) {
            tools_.foreground = *color;
            colorsChanged();
        }
    });
    if (wanted >= 0) {
        contents->setCurrentIndex(contents->findData(wanted));
        showSources(img::atn::Op::FillColor);
        script->setChecked(false);
        selectBlendMode(mode, img::BlendMode::Normal);
        opacity->setValue(100);
        if (!forced) preserve->setChecked(false);
        if (wanted == Custom) QTimer::singleShot(0, &dlg, pickCustom); // comme le choix de Couleur… ; son Annuler garde la boîte
    }
    if (start != FillStart::AtOnce) {
        infoPanel_->showColorHint(infoHints_);
        lendTool(Tool::Eyedropper); // la boîte prélève dans l'image (PhotoCraft #14654)
        const int answer = dlg.exec();
        lendTool({});
        infoPanel_->showColorHint(false);
        if (answer != QDialog::Accepted) return;
    }

    fillContents_ = contents->currentData().toInt();
    const img::BlendMode chosen = blendModeOf(mode);
    if (!single || usableMode(fillMode_, false, false) == fillMode_) fillMode_ = chosen; // le mode que la couche grisait sert encore ailleurs
    fillOpacity_ = opacity->value();
    if (preserve->isEnabled()) fillPreserve_ = preserve->isChecked();
    fillAdapt_ = adapt->isChecked();
    fillTurned_ = {rotate->isChecked(), scale->isChecked(), mirror->isChecked()};
    fillCustom_ = custom;
    fillCustomPick_ = customPick;
    if (fillContents_ == Pattern) {
        tools_.pattern = pattern;
        fillScripted_ = script->isChecked();
        fillScript_ = scripts->currentIndex();
    }
    const bool scripted = fillContents_ == Pattern && fillScripted_;
    img::FillOptions options;
    options.opacity = static_cast<float>(fillOpacity_) / 100.0f;
    options.mode = usableMode(chosen, transparency, !single);
    options.preserveTransparency = (forced || preserve->isEnabled()) && preserve->isChecked();
    // L'étape enregistrée garde les réglages mêmes, sauf ceux que Photoshop n'a pas et un motif qui n'est pas dans la bibliothèque ;
    // ceux d'un script viennent de sa boîte, plus bas
    for (const auto& [code, what] : kinds) {
        if (what != fillContents_ || (what == Pattern && (scripted || !PatternLibrary::instance().find(pattern.name)))) continue;
        std::string text = what == Pattern ? pattern.name : std::string();
        if (what == Custom) text = img::atn::colorText({custom.red() / 255.0f, custom.green() / 255.0f, custom.blue() / 255.0f});
        actionsPanel_->recordSettings({img::atn::value(img::atn::Op{.kind = img::atn::Op::Kind::Fill, .v = {double(code), double(fillOpacity_), double(chosen), double(options.preserveTransparency), what == ContentAware ? double(img::atn::fillSources(fillAdapt_, fillTurned_)) : 0}, .text = std::move(text)})});
    }
    QColor color;
    switch (fillContents_) {
    case Background: color = tools_.background; break;
    case Custom: color = custom; break;
    case Black: color = Qt::black; break;
    case Gray: color = QColor(128, 128, 128); break;
    case White: color = Qt::white; break;
    default: color = tools_.foreground; break;
    }
    if (fillContents_ == ContentAware) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        s->contentAwareFill(options.mode, options.opacity, options.preserveTransparency, tr("Remplir"), fillAdapt_, fillTurned_);
        QApplication::restoreOverrideCursor();
        return;
    }
    if (fillContents_ == History) {
        if (const QString why = s->fillHistory(options, tr("Remplir")); !why.isEmpty()) QMessageBox::warning(this, tr("Remplir"), why);
        return;
    }
    if (fillContents_ == Pattern && !s->patternFillsHere(pattern)) {
        QMessageBox::information(this, tr("Imagine"), s->patternRefusal());
        return;
    }
    if (scripted) {
        img::ScriptedPattern fill{.script = static_cast<img::PatternScript>(fillScript_), .values = {}, .seed = 1, .path = {}};
        QString why;
        const auto refuse = [&] { QMessageBox::warning(this, tr("Remplir"), why); };
        // Sans tracé à suivre, le refus vient avant la boîte du script
        if (fill.script == img::PatternScript::PlaceAlongPath && !s->hasSelectedPath()) {
            s->fillScripted(pattern, fill, options, tr("Remplir"), &why);
            if (!why.isEmpty()) refuse();
            return;
        }
        ScriptedFillDialog settings(this, fill.script, pattern, fill.usesPath() && s->hasSelectedPath(), givenScript && givenScript->script == fill.script ? &givenScript->values : nullptr);
        if (settings.exec() != QDialog::Accepted) {
            actionsPanel_->dropCommand();
            return;
        }
        fill.values = settings.values();
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool filled = s->fillScripted(pattern, fill, options, tr("Remplir"), &why);
        QApplication::restoreOverrideCursor();
        if (filled) {
            settings.remember();
            if (PatternLibrary::instance().find(pattern.name))
                actionsPanel_->recordSettings({img::atn::value(img::atn::scriptFillOp(fill, pattern.name, fillOpacity_, double(chosen), options.preserveTransparency))});
        } else if (!why.isEmpty()) refuse();
        return;
    }
    img::ToolColor ink = toToolColor(color);
    if (const int k = s->alphaTarget(); fillContents_ == Gray && k >= 0 && s->doc().channels[static_cast<size_t>(k)].quickMask)
        ink.light = std::array{img::srgbToLinear(0.5f), img::srgbToLinear(0.5f), img::srgbToLinear(0.5f)}; // la moitié juste en 16 et 32 bits (PhotoCraft #28267)
    options.halfGray = fillContents_ == Gray;
    if (fillContents_ == Foreground || fillContents_ == Background) options.exact = tools_.pickedValues(fillContents_ == Background, s->doc().color.format.mode);
    else if (fillContents_ == Custom && customPick && customPick->shown == custom && customPick->mode == s->doc().color.format.mode) options.exact = customPick->v;
    const QScopedValueRollback tool(s->toolColors, fillContents_ == Foreground || fillContents_ == Background);
    s->fill(ink, options, tr("Remplir"), fillContents_ == Pattern ? &pattern : nullptr);
}

// Calque › Renommer avec plusieurs calques choisis : un nom pour tous, numérotés à la demande (PhotoCraft rename_layers_ui)
void MainWindow::renameLayersDialog(Session& s)
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Renommer les calques"));
    auto* form = new QFormLayout(&dlg);
    const img::Layer* active = s.doc().activeLayer();
    auto* name = new QLineEdit(active ? QString::fromStdString(active->name) : QString());
    name->selectAll();
    auto* number = new QCheckBox(tr("Numéroter les calques"));
    auto* start = new QSpinBox;
    start->setRange(0, 999999999);
    start->setValue(1);
    auto* digits = new QSpinBox;
    digits->setRange(1, 9);
    digits->setValue(3);
    for (QSpinBox* b : {start, digits}) {
        b->setEnabled(false);
        connect(number, &QCheckBox::toggled, b, &QWidget::setEnabled);
    }
    form->addRow(tr("Nom :"), name);
    form->addRow(number);
    form->addRow(tr("Commencer à :"), start);
    form->addRow(tr("Chiffres :"), digits);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(name, &QLineEdit::textChanged, buttons, [buttons](const QString& t) { buttons->button(QDialogButtonBox::Ok)->setEnabled(!t.trimmed().isEmpty()); });
    form->addRow(buttons);
    if (dlg.exec() == QDialog::Accepted) s.renameSelectedLayers(name->text(), number->isChecked(), start->value(), digits->value());
}

bool MainWindow::canPurgeClipboard() const
{
    const QMimeData* m = QApplication::clipboard()->mimeData();
    return styleClipboard_.has_value() || (m && m->hasImage()) || unsharedClip(m);
}

// Panneau Historique › Purger l'historique du fichier : seul un nouvel enregistrement l'ôte vraiment du fichier
void MainWindow::purgeFileHistory()
{
    CanvasWidget* canvas = currentCanvas();
    Session* s = idleSession();
    if (!s || !canvas || canvas->session() != s || s->isTransforming()) return;
    const bool file = QFileInfo(s->path()).suffix().compare(QLatin1String(kNativeSuffix), Qt::CaseInsensitive) == 0;
    QMessageBox box(QMessageBox::Warning, tr("Purger l'historique du fichier"),
                    tr("Tous les états, les branches et les instantanés de « %1 » seront effacés. Seul le document tel qu'il est reste.").arg(s->title()) + QStringLiteral("\n\n") +
                        (file ? tr("Le document est enregistré aussitôt, avec ses modifications en cours, pour que son fichier ne les contienne plus. Les copies déjà faites de ce fichier ne changent pas.")
                              : tr("Ce document n'a pas encore de fichier .imagine.")) +
                        QStringLiteral("\n\n") + tr("Cette opération ne peut pas être annulée."),
                    QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("purgeFileHistory"));
    auto* go = box.addButton(file ? tr("Purger et enregistrer") : tr("Purger"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    const QPointer<Session> kept(s);
    box.exec();
    if (box.clickedButton() != go || !kept || idleSession() != s) return;
    s->purgeStoredHistory();
    if (file) save(canvas);
    updateActions();
}

void MainWindow::purge(int what)
{
    Session* s = idleSession();
    if (what == 4 || (what == 0 && !s)) return; // cache vidéo : rien à libérer
    // « Ne plus afficher » vaut pour toutes les purges, une fois la question acceptée (PhotoCraft #29699)
    const QString skip = QStringLiteral("purge/skipQuestion");
    if (!QSettings().value(skip).toBool()) {
        QMessageBox box(QMessageBox::Warning, tr("Imagine"), tr("Cette opération ne peut pas être annulée.\nVoulez-vous continuer ?"),
                        QMessageBox::Ok | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("purgeQuestion"));
        box.setDefaultButton(QMessageBox::Ok);
        box.setCheckBox(new QCheckBox(tr("Ne plus afficher")));
        if (box.exec() != QMessageBox::Ok) return;
        if (box.checkBox()->isChecked()) QSettings().setValue(skip, true);
        if (s != idleSession()) return;
    }
    if (what == 0) s->purgeUndo();
    if (what == 1 || what == 3) {
        styleClipboard_.reset();
        if (const QMimeData* m = QApplication::clipboard()->mimeData(); m && (m->hasImage() || unsharedClip(m))) QApplication::clipboard()->clear();
        exactClip().unshared = {};
        exactClip().pixels = {};
        exactClip().source.clear();
        exactClip().layers.reset();
        exactClip().color.reset();
    }
    if (what == 3) img::forgetSmartStages();
    if (what == 2 || what == 3)
        for (int i = 0; i < tabs_->count(); ++i)
            if (auto* c = canvasAt(i); c && !c->isTransforming()) c->session()->purgeHistory();
    updateActions();
}
