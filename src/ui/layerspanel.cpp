#include "preferences.h"
#include "layerspanel.h"

#include "actionrecorder.h"
#include "core/colormode.h"
#include "core/smartobject.h"
#include "core/psd/psddata.h"
#include "core/frame.h"
#include "core/artboard.h"
#include "core/geometry.h"
#include "core/blendnative.h"
#include "core/layermask.h"
#include "adjusticon.h"

#include "blendcombo.h"
#include "colordialogs.h"
#include "escapewatch.h"
#include "icons.h"
#include "paintcursors.h"
#include "imagedialogs.h"
#include "layercolors.h"
#include "optionsbar.h"
#include "propertylinkdialog.h"
#include "session.h"
#include "smartlink.h"
#include "textrender.h"

#include "core/effects.h"

#include <QApplication>
#include <QBoxLayout>
#include <QDrag>
#include <QKeyEvent>
#include "valuescrub.h"

#include <QCheckBox>
#include <QMessageBox>
#include <QPushButton>
#include <QComboBox>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QMimeData>
#include <QStandardItemModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QStackedWidget>
#include <QCursor>
#include <QMouseEvent>
#include <QMenu>
#include <QSettings>
#include <QPainter>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>

#include <algorithm>
#include <ranges>
#include <cmath>
#include <functional>
#include <optional>

namespace {
// Les effets du filtre des calques, dans l'ordre de Photoshop ; ColorOverlay y tient lieu des trois incrustations
constexpr std::array kFilteredEffects = {img::FxKind::BevelEmboss, img::FxKind::Stroke, img::FxKind::InnerShadow, img::FxKind::InnerGlow,
                                         img::FxKind::Satin, img::FxKind::ColorOverlay, img::FxKind::OuterGlow, img::FxKind::DropShadow};

constexpr auto kMaskMime = "application/x-imagine-layer-mask";
constexpr auto kVectorMaskMime = "application/x-imagine-vector-mask";
constexpr auto kFxMime = "application/x-imagine-layer-effects"; // « uid code » : effets ou filtres dynamiques glissés

std::optional<std::pair<uint64_t, int>> fxDragged(const QMimeData* data)
{
    const QList<QByteArray> parts = data->data(QLatin1String(kFxMime)).split(' ');
    if (parts.size() != 2) return std::nullopt;
    return std::pair{uint64_t(parts[0].toULongLong()), parts[1].toInt()};
}
constexpr int kLayerUidRole = Qt::UserRole;
constexpr int kVisibleRole = Qt::UserRole + 1;
constexpr int kMaskRole = Qt::UserRole + 2;      // vignette du masque (QPixmap), absente sans masque
constexpr int kMaskStateRole = Qt::UserRole + 3; // bits : 1 activé, 2 lié, 4 cible ; 8 et 16 : masque vectoriel activé, lié
                                                 // 32 : un autre masque composé que le premier est la cible
constexpr int kMaskInvertedRole = Qt::UserRole + 72; // le premier masque est inversé
constexpr int kMaskDynamicRole = Qt::UserRole + 73;  // icône d'un masque dynamique, calculé d'après l'image ; vide : peint
constexpr int kLinkWidth = 12;
constexpr uint8_t kLockBits[] = {img::LockTransparency, img::LockPixels, img::LockPosition, img::LockAutoNest, img::LockAll};
constexpr int kLockRole = Qt::UserRole + 4; // bits de img::Lock
constexpr int kLockWidth = 22;
constexpr int kSharedWidth = 17; // signe des calques liés par propriété
constexpr int kDepthRole = Qt::UserRole + 5;    // profondeur dans les groupes
constexpr int kGroupRole = Qt::UserRole + 6;    // 0 : calque ; 1 : groupe fermé ; 2 : groupe ouvert ; 3 : cadre
constexpr int kSelectedRole = Qt::UserRole + 7; // sélectionné avec le calque actif
constexpr int kShownRole = Qt::UserRole + 8;    // faux : un groupe parent est masqué (œil estompé)
constexpr int kBackgroundRole = Qt::UserRole + 9; // calque Arrière-plan
constexpr int kIndexRole = Qt::UserRole + 75; // calque d'index transparent (Couleurs indexées)
constexpr int kAdjustmentRole = Qt::UserRole + 10; // calque de réglage
constexpr int kMissingFontRole = Qt::UserRole + 40; // triangle d'alerte : police manquante, ou réglage gardé sans être rendu
constexpr int kQuickMaskRole = Qt::UserRole + 80;  // mode Masque : le voile posé sur la ligne du calque actif
constexpr int kRolloverRole = Qt::UserRole + 41;    // calque survolé dans la vue avec l'outil Déplacement
constexpr int kClipRole = Qt::UserRole + 11;       // 1 : calque écrêté ; 2 : base d'un masque d'écrêtage
constexpr int kVMaskRole = Qt::UserRole + 12;      // vignette du masque vectoriel (QPixmap), absente sans lui
constexpr int kVMaskTargetRole = Qt::UserRole + 62; // le masque vectoriel est la cible
constexpr int kEffectRole = Qt::UserRole + 13;    // −1 : calque ; −2 : « Effets » ; −3 : « Filtres dynamiques » ; −10 − k : filtre k ; sinon effet
// Les masques composés après le premier ont chacun une ligne : kMaskRowBase + rang du masque. Elle porte sa vignette
// (kFilterMaskRole), son état (kMaskStateRole : 1 activé, 2 lié, 4 cible, 8 inversé) et son opération
constexpr int kMaskRowBase = 1000;
constexpr int kMaskOpRole = Qt::UserRole + 70;
constexpr int kMaskCountRole = Qt::UserRole + 71; // ligne du calque : nombre de ses masques, 0 s'il n'en a qu'un
constexpr int kFilterMaskRole = Qt::UserRole + 20; // « Filtres dynamiques » : vignette du masque filtrant (QPixmap)
constexpr int kFilterStateRole = Qt::UserRole + 21; // bits : 1 masque activé, 2 cible des outils
constexpr int kColorRole = Qt::UserRole + 15;     // couleur du calque (0 : aucune)
constexpr int kSharedRole = Qt::UserRole + 74;    // lié par propriété : ce que dit l'infobulle du signe en bout de ligne ; vide : non lié
constexpr int kLinkedRole = Qt::UserRole + 16;    // lié à un calque sélectionné : chaînon en bout de ligne
constexpr int kFxRole = Qt::UserRole + 14;        // liste d'effets ou de filtres : 1 fermée, 2 ouverte ; 3 et 4 sans effets (filtres dynamiques seuls)
constexpr int kTextRole = Qt::UserRole + 17;      // calque de texte
constexpr int kArtboardRole = Qt::UserRole + 18;  // plan de travail
constexpr int kFrameContentRole = Qt::UserRole + 20;
constexpr int kFrameTargetRole = Qt::UserRole + 21;
constexpr int kSmartRole = Qt::UserRole + 19;     // 0 ou 1 + LinkState
constexpr int kVideoRole = Qt::UserRole + 61;     // calque vidéo
constexpr int kShapeRole = Qt::UserRole + 77;     // calque de forme

// Le PSD peut ne fournir que le rendu d'un objet externe. Son descripteur permet le filtrage
// sans jamais ouvrir le chemin ou l'adresse de bibliothèque qu'il contient.
std::optional<LinkState> smartState(const img::Layer& l, const Session* session)
{
    if (l.smart) return linkState(*l.smart, session);
    using Source = img::psd::SmartSource;
    switch (img::psd::cachedSmartSource(l)) {
    case Source::Embedded: return LinkState::Embedded;
    case Source::Linked: return LinkState::Missing;
    case Source::Library: return LinkState::Library;
    case Source::None: return std::nullopt;
    }
    return std::nullopt;
}
constexpr int kFxWidth = 34;
constexpr int kBlendRole = Qt::UserRole + 76; // signe de la famille du mode de fusion ; vide : Normal ou Transfert
constexpr int kBlendWidth = 16;
constexpr int kThumbSideRole = Qt::UserRole + 22;
constexpr int kThumbHeightRole = Qt::UserRole + 23;
constexpr int kThumbClipRole = Qt::UserRole + 24;
constexpr int kMaskBadgeRole = Qt::UserRole + 25;
constexpr int kIndent = 16, kArrowWidth = 16, kFolderW = 24;
constexpr int kEyeWidth = 30;

QSize thumbFit(int docW, int docH, int side)
{
    const double scale = double(side) / std::max({1, docW, docH});
    return {std::max(1, qRound(docW * scale)), std::max(1, qRound(docH * scale))};
}

// Vignette d'un calque sur damier, échantillonnée dans les tuiles (peu coûteux même sur une grande image).
// Couverture d'un tracé réduit à la taille d'une vignette (w × h pour un document de docW de large)
std::vector<float> pathThumb(const img::Path& path, double scale, int w, int h, int ox = 0, int oy = 0)
{
    img::Path small = path;
    img::mapPath(small, [=](double x, double y) { return std::pair{(x - ox) * scale, (y - oy) * scale}; });
    return img::pathCoverage(small, {0, 0, w, h});
}

// Réduction d'un document docW × docH à w × h : chaque point est la moyenne (prémultipliée) de 4 × 4 pixels au plus,
// répartis sur sa part du document, pour que les détails fins restent lisibles (PhotoCraft #12055)
template <class Read, class Write> void reduce(int docW, int docH, int w, int h, Read read, Write write)
{
    const int n = std::clamp(std::max((docW + w - 1) / w, (docH + h - 1) / h), 1, 4);
    const auto at = [n](int s, int len, int count) { return std::min(static_cast<int>((2LL * s + 1) * len / (2LL * count * n)), len - 1); };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::array<int, 4> sum{};
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const img::Rgba8 c = read(at(x * n + i, docW, w), at(y * n + j, docH, h));
                    sum[0] += c.r, sum[1] += c.g, sum[2] += c.b, sum[3] += c.a;
                }
            for (int& v : sum) v = (v + n * n / 2) / (n * n);
            write(x, y, sum);
        }
}

// En Niveaux de gris 8 ou 32 bits et en RVB 32 bits, les pixels passent par le profil de l'écran, comme l'image (PhotoCraft #20355)
const img::DocumentColor* screenColor(const img::Document& doc)
{
    const img::PixelFormat f = doc.color.format;
    const bool follows = f.mode == img::ColorMode::Grayscale ? f.sample != img::SampleType::U16 : f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::F32;
    return follows ? &doc.color : nullptr;
}

// stretch : la largeur d'un pixel à l'écran, que prend l'image d'un calque de pixels (PhotoCraft #27931)
// screen : les couleurs du document, si la vignette les suit comme l'image
QPixmap thumbnail(const img::Layer& layer, img::Rect area, int side, double stretch = 1, const img::DocumentColor* screen = nullptr)
{
    const int docW = area.w, docH = area.h;
    const bool raster = !layer.text && !layer.shape && !layer.fill && !layer.adjustment && !layer.filterLayer && !layer.smart;
    const auto [w, h] = raster && stretch != 1 ? thumbFit(std::max(1, qRound(docW * stretch)), docH, side) : thumbFit(docW, docH, side);
    if (layer.text) {
        // Calque de texte : un « T » sur fond clair, comme dans Photoshop
        QPixmap pm(side, side);
        pm.fill(QColor(0xe8, 0xe8, 0xe8));
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        // L'icône (claire, pour le thème sombre) redessinée en gris foncé
        QImage im = icons::get(QStringLiteral("type")).pixmap(48, 48).toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) im.setPixel(x, y, qRgba(40, 40, 40, qAlpha(im.pixel(x, y))));
        p.drawImage(QRect(5, 5, side - 10, side - 10), im);
        return pm;
    }
    if (layer.shape && layer.fill && layer.vmask) {
        // Calque de forme : sa forme dans sa couleur, son dégradé ou son motif, sur damier
        const double scale = double(side) / std::max(docW, docH);
        const std::vector<float> cov = layer.vmask->path.empty() ? std::vector<float>(size_t(w) * size_t(h), 1.f) : pathThumb(layer.vmask->path, scale, w, h, area.x, area.y);
        const auto& c = layer.fill->color;
        const QColor color = QColor::fromRgbF(c[0], c[1], c[2]);
        QImage paint;
        if (layer.fill->kind != img::FillContent::Kind::Solid) {
            paint = QImage(w, h, QImage::Format_RGBA8888_Premultiplied);
            img::FillContent f = *layer.fill;
            f.dither = false;
            const img::Rect full = img::fillFrame(layer, area);
            const auto small = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
            const img::Rect frame{small(full.x - area.x), small(full.y - area.y), std::max(1, small(full.w)), std::max(1, small(full.h))};
            for (int y = 0; y < h; ++y) img::renderFillRow(f, frame, 0, y, w, paint.scanLine(y));
        }
        QPixmap pm(w, h);
        QPainter p(&pm);
        Checkerboard::current.paint(p, pm.rect());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float v = cov[size_t(y) * size_t(w) + size_t(x)];
                if (layer.vmask->inverted) v = 1 - v;
                if (v <= 0) continue;
                QColor k = paint.isNull() ? color : paint.pixelColor(x, y);
                k.setAlphaF(paint.isNull() ? v : v * k.alphaF());
                p.fillRect(x, y, 1, 1, k);
            }
        return pm;
    }
    if (layer.fill) {
        // Calque de remplissage : sa couleur ou son dégradé, sur toute la vignette, comme dans Photoshop
        QImage im(side, side, QImage::Format_RGBA8888_Premultiplied);
        img::FillContent f = *layer.fill;
        f.dither = false;
        for (int y = 0; y < side; ++y) img::renderFillRow(f, {0, 0, side, side}, 0, y, side, im.scanLine(y));
        QPixmap pm(side, side);
        QPainter p(&pm);
        Checkerboard::current.paint(p, pm.rect());
        p.drawImage(0, 0, im);
        return pm;
    }
    if (layer.adjustment || layer.filterLayer) {
        // Calque de réglage : l'icône du réglage à la place des pixels, comme dans Photoshop
        QPixmap pm(side, side);
        pm.fill(QColor(70, 70, 70));
        QPainter p(&pm);
        icons::get(layer.filterLayer ? QStringLiteral("sliders-horizontal") : adjustmentIcon(layer.adjustment->kind)).paint(&p, QRect(4, 4, side - 8, side - 8));
        return pm;
    }
    QImage im(w, h, QImage::Format_RGBA8888_Premultiplied);
    reduce(docW, docH, w, h, [&](int x, int y) { return layer.pixelAt(area.x + x, area.y + y); }, [&](int x, int y, std::array<int, 4> c) {
        uchar* px = im.scanLine(y) + x * 4;
        for (int k = 0; k < 4; ++k) px[k] = static_cast<uchar>(c[static_cast<size_t>(k)]);
    });
    if (screen) colorui::toScreen(*screen, im);
    QPixmap pm(w, h);
    QPainter p(&pm);
    Checkerboard::current.paint(p, pm.rect());
    p.drawImage(0, 0, im);
    return pm;
}

// Vignette d'un masque de fusion : ses gris.
QPixmap maskThumbnail(const img::LayerMask& mask, int docW, int docH, int side = 24)
{
    const auto [w, h] = thumbFit(docW, docH, side);
    QImage im(w, h, QImage::Format_Grayscale8);
    reduce(docW, docH, w, h, [&](int x, int y) {
        const uint8_t v = mask.value(x, y);
        return img::Rgba8{v, v, v, 255};
    }, [&](int x, int y, std::array<int, 4> c) { im.scanLine(y)[x] = static_cast<uchar>(c[0]); });
    return QPixmap::fromImage(im);
}

// Vignette d'un masque vectoriel : la forme en blanc sur gris, comme dans Photoshop
QPixmap vectorMaskThumbnail(const img::VectorMask& m, int docW, int docH, int side)
{
    const double scale = double(side) / std::max(docW, docH);
    const auto [w, h] = thumbFit(docW, docH, side);
    const std::vector<float> cov = m.path.empty() ? std::vector<float>(size_t(w) * size_t(h), 0.f) : pathThumb(m.path, scale, w, h);
    QImage im(w, h, QImage::Format_Grayscale8);
    for (int y = 0; y < h; ++y) {
        uchar* line = im.scanLine(y);
        for (int x = 0; x < w; ++x) {
            float v = m.path.empty() ? 1.f : cov[size_t(y) * size_t(w) + size_t(x)];
            if (m.inverted) v = 1 - v;
            line[x] = static_cast<uchar>(std::lround(128 + v * 127));
        }
    }
    return QPixmap::fromImage(im);
}

// Un cadre garde une seule ligne. Sa forme et son contenu ont chacun une vignette,
// avant l'éventuel masque de fusion du cadre.
void frameThumbnails(QListWidgetItem* item, const img::Document& doc, int frame, int side)
{
    const img::Layer& layer = doc.layer(frame);
    const int child = img::frameContent(doc, frame);
    // Sa case : gris moyen, un rectangle blanc à la place du cadre dès qu'il a un contenu (PhotoCraft #20356)
    img::Rect place = doc.bounds();
    if (const auto b = layer.vmask ? layer.vmask->path.controlBounds() : std::nullopt) {
        const int x = static_cast<int>(std::floor((*b)[0])), y = static_cast<int>(std::floor((*b)[1]));
        const img::Rect box{x, y, static_cast<int>(std::ceil((*b)[2])) - x, static_cast<int>(std::ceil((*b)[3])) - y};
        if (!box.empty()) place = box;
    }
    const double scale = double(side) / std::max(doc.width(), doc.height());
    const auto [w, h] = thumbFit(doc.width(), doc.height(), side);
    QPixmap shape(w, h);
    shape.fill(QColor(128, 128, 128));
    if (child >= 0) QPainter(&shape).fillRect(QRectF(place.x * scale, place.y * scale, place.w * scale, place.h * scale).toRect(), Qt::white);
    item->setData(Qt::DecorationRole, shape);
    QPixmap contents;
    if (child >= 0 && !doc.layer(child).group) {
        // Le contenu paraît à la place du cadre, dont la vignette prend la forme (PhotoCraft #20794)
        contents = thumbnail(doc.layer(child), place, side, 1, screenColor(doc));
    }
    else {
        contents = QPixmap(shape.size());
        contents.fill(Qt::white);
        if (child >= 0) {
            QPainter p(&contents);
            const int size = std::min({18, contents.width(), contents.height()});
            p.drawPixmap((contents.width() - size) / 2, (contents.height() - size) / 2, icons::pixmap(QStringLiteral("folder"), size, Qt::darkGray));
        }
    }
    item->setData(kFrameContentRole, contents);
}

// En mode compact les symboles restent cliquables, y compris les cibles de masque et de cadre.
void rowThumbnails(QListWidgetItem* item, const img::Document& doc, int index, int side, bool clip, double stretch)
{
    const auto& layer = doc.layer(index);
    // En mode Masque, la ligne du calque actif prend la couleur du masque à son opacité ; pas avec plusieurs calques (PhotoCraft #17796)
    QVariant veil;
    if (const auto quick = std::ranges::find_if(doc.channels, &img::AlphaChannel::quickMask);
        quick != doc.channels.end() && index == doc.activeOrNone() && doc.selectedLayers().size() == 1)
        veil = QColor::fromRgbF(quick->color[0], quick->color[1], quick->color[2], quick->opacity);
    if (item->data(kQuickMaskRole) != veil) item->setData(kQuickMaskRole, veil);
    item->setData(kThumbSideRole, side);
    item->setData(kThumbClipRole, clip);
    if (!side) {
        const auto glyph = [](const QString& name) { return icons::pixmap(name, 16, QColor(210, 210, 214)); };
        if (layer.frame) {
            item->setData(Qt::DecorationRole, glyph(QStringLiteral("frame")));
            item->setData(kFrameContentRole, glyph(QStringLiteral("image")));
        } else if (!layer.group) {
            const char* kind = layer.text ? "type" : layer.shape ? "shapes" : layer.fill ? "paint-bucket" :
                               layer.filterLayer ? "sliders-horizontal" : layer.smart ? "file" : img::isVideo(layer) ? "film" : "brush";
            // Un réglage garde l'icône de sa sorte (PhotoCraft #9038)
            item->setData(Qt::DecorationRole, glyph(layer.adjustment ? adjustmentIcon(layer.adjustment->kind) : QString::fromLatin1(kind)));
        }
        if (layer.mask) item->setData(kMaskRole, glyph(QStringLiteral("circle-dot")));
        if (layer.vmask && !layer.shape && !layer.frame) item->setData(kVMaskRole, glyph(QStringLiteral("pen")));
        item->setData(kThumbHeightRole, 26);
        return;
    }
    if (layer.frame) frameThumbnails(item, doc, index, side);
    else {
        if (!layer.group) {
            img::Rect area = doc.bounds();
            const int board = img::artboardOf(doc, index);
            if (board >= 0 && !doc.layer(board).artboard->rect.empty()) area = doc.layer(board).artboard->rect;
            if (clip && layer.hasPixels()) {
                const auto bounds = img::contentBounds(layer).intersected(area);
                if (!bounds.empty()) area = bounds;
            }
            item->setData(Qt::DecorationRole, thumbnail(layer, area, side, clip ? 1 : stretch, screenColor(doc)));
        }
        if (layer.vmask && !layer.shape) item->setData(kVMaskRole, vectorMaskThumbnail(*layer.vmask, doc.width(), doc.height(), side));
    }
    if (layer.mask) item->setData(kMaskRole, maskThumbnail(*layer.mask, doc.width(), doc.height(), side));
    int high = clip ? side : 0;
    for (const int role : {int(Qt::DecorationRole), kMaskRole, kVMaskRole, kFrameContentRole})
        high = std::max(high, item->data(role).value<QPixmap>().height());
    item->setData(kThumbHeightRole, std::max(26, high + 11));
}

class LayerDelegate : public QStyledItemDelegate {
public:
    using Clicked = std::function<void(int row, LayersPanel::Click, Qt::KeyboardModifiers)>;
    LayerDelegate(QObject* parent, Clicked clicked) : QStyledItemDelegate(parent), clicked_(std::move(clicked)) {}
    // Champ du nom : Maj + Entrée, Ctrl + Entrée et les flèches verticales n'y font rien (PhotoCraft #28443, #28445)
    bool eventFilter(QObject* editor, QEvent* event) override
    {
        if (event->type() == QEvent::KeyPress) {
            const auto* key = static_cast<QKeyEvent*>(event);
            const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
            if ((enter && key->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) || key->key() == Qt::Key_Down || key->key() == Qt::Key_Up) {
                event->accept();
                return true;
            }
        }
        return QStyledItemDelegate::eventFilter(editor, event);
    }

    QRect hoveredLink; // la place du chaînon sous le pointeur
    static bool hasMask(const QModelIndex& index) { return !index.data(kMaskRole).isNull(); }

    // Le cadenas de l'arrière-plan est partiel : son info-bulle le dit (PhotoCraft #6740)
    static QString backgroundLockHint(const QModelIndex& index)
    {
        const int locks = index.data(kLockRole).toInt();
        return locks & (img::LockAll | img::LockPixels)
                   ? LayersPanel::tr("Déverrouiller l'arrière-plan : la position, la transparence et les pixels sont verrouillés. Le déverrouiller en fait un calque normal.")
                   : LayersPanel::tr("Déverrouiller l'arrière-plan : la position et la transparence sont verrouillées ; on peut toujours peindre sur ses pixels. Le déverrouiller en fait un calque normal.");
    }
    bool helpEvent(QHelpEvent* e, QAbstractItemView* view, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        if (e->type() == QEvent::ToolTip && index.data(kBackgroundRole).toBool() && e->pos().x() >= option.rect.right() - kLockWidth) {
            QToolTip::showText(e->globalPos(), backgroundLockHint(index), view);
            return true;
        }
        if (const QString shared = index.data(kSharedRole).toString(); e->type() == QEvent::ToolTip && !shared.isEmpty() && sharedBox(option.rect, index).contains(e->pos())) {
            QToolTip::showText(e->globalPos(), shared, view);
            return true;
        }
        return QStyledItemDelegate::helpEvent(e, view, option, index);
    }
    static bool isGroup(const QModelIndex& index) { return index.data(kGroupRole).toInt() != 0; }
    static bool isFrame(const QModelIndex& index) { return index.data(kGroupRole).toInt() == 3; }
    static int clipIndent(const QModelIndex& index)
    {
        return std::max(10, (index.data(kThumbSideRole).toInt() + 2) / 2);
    }
    static int cellWidth(const QModelIndex& index, int role)
    {
        const int side = index.data(kThumbSideRole).toInt();
        // La petite vignette garde sa zone de clic habituelle, même pour un document en portrait.
        if (side == 30 && !index.data(kThumbClipRole).toBool()) return 44;
        return std::max(18, index.data(role).value<QPixmap>().width() + 2);
    }
    static int left(const QRect& row, const QModelIndex& index)
    {
        return row.left() + kEyeWidth + 6 + index.data(kDepthRole).toInt() * kIndent + (index.data(kClipRole).toInt() == 1 ? clipIndent(index) : 0);
    }
    // Triangle d'un groupe, devant son dossier
    static QRect arrowBox(const QRect& row, const QModelIndex& index) { return {left(row, index) - 2, row.top(), kArrowWidth, row.height()}; }
    static QRect frameBox(const QRect& row, const QModelIndex& index, bool image)
    {
        const int x = left(row, index) + (image ? cellWidth(index, Qt::DecorationRole) + 7 : 0);
        return {x, row.top() + 3, cellWidth(index, image ? kFrameContentRole : int(Qt::DecorationRole)), row.height() - 6};
    }
    static QRect layerBox(const QRect& row, const QModelIndex& index)
    {
        if (isFrame(index)) return frameBox(row, index, false).united(frameBox(row, index, true));
        if (isGroup(index)) return {left(row, index) + kArrowWidth, row.center().y() - 11, kFolderW, 22};
        return {left(row, index), row.top() + 3, cellWidth(index, Qt::DecorationRole), row.height() - 6};
    }
    static QRect maskBox(const QRect& row, const QModelIndex& index)
    {
        const QRect b = layerBox(row, index);
        return {b.right() + 1 + kLinkWidth, row.top() + 3, cellWidth(index, kMaskRole), row.height() - 6};
    }
    static bool hasVectorMask(const QModelIndex& index) { return !index.data(kVMaskRole).isNull(); }
    static QRect vectorMaskBox(const QRect& row, const QModelIndex& index)
    {
        const QRect b = hasMask(index) ? maskBox(row, index) : layerBox(row, index);
        return {b.right() + 1 + kLinkWidth, row.top() + 3, cellWidth(index, kVMaskRole), row.height() - 6};
    }
    // Le chaînon devant la vignette d'un masque ; délié, il n'est montré qu'au survol (PhotoCraft #16788)
    static QRect linkBox(const QRect& row, const QModelIndex& index, bool vector)
    {
        const QRect b = vector ? vectorMaskBox(row, index) : maskBox(row, index);
        return {b.left() - kLinkWidth, row.top(), kLinkWidth, row.height()};
    }
    static QRect lockBox(const QRect& row) { return {row.right() - kLockWidth, row.top(), kLockWidth, row.height()}; }
    // « fx » et son triangle, devant le cadenas
    // À gauche du chaînon de Lier les calques
    static QRect sharedBox(const QRect& row, const QModelIndex& index)
    {
        const int end = row.right() - kLockWidth - (index.data(kFxRole).toInt() ? kFxWidth : 0) - (index.data(kLinkedRole).toBool() ? 16 : 0);
        return {end - kSharedWidth, row.top(), kSharedWidth, row.height()};
    }
    static QRect fxBox(const QRect& row) { return {row.right() - kLockWidth - kFxWidth, row.top(), kFxWidth, row.height()}; }
    static bool isEffect(const QModelIndex& index) { return index.data(kEffectRole).toInt() != -1; }
public:
    // « Filtres dynamiques » : la vignette du masque filtrant ; ligne d'un filtre : l'icône de ses options de fusion
    static QRect filterMaskBox(const QRect& row, const QModelIndex& index) { return {left(row, index) + 22, row.top() + 2, 26, row.height() - 4}; }
    static QRect filterOptionsBox(const QRect& row) { return {row.right() - 24, row.top(), 22, row.height()}; }
private:
public:
    static bool hasStyle(const QModelIndex& index) { const int fx = index.data(kFxRole).toInt(); return fx == 1 || fx == 2; }
    static bool isMaskRow(const QModelIndex& index) { return index.data(kEffectRole).toInt() >= kMaskRowBase; }
    // L'œil d'un effet ou d'un filtre est en retrait sous la vignette de son calque, un cran de plus sous « Effets » (PhotoCraft
    // #4627) ; à sa gauche, la ligne le bascule aussi
    static int eyeLeft(const QRect& row, const QModelIndex& index)
    {
        if (!isEffect(index) || isMaskRow(index)) return row.left() + (kEyeWidth - 14) / 2;
        return left(row, index) + (index.data(kEffectRole).toInt() <= -10 || index.data(kEffectRole).toInt() >= 0 ? 21 : 3);
    }
    static int eyeEnd(const QRect& row, const QModelIndex& index)
    {
        return isEffect(index) && !isMaskRow(index) ? eyeLeft(row, index) + 16 : row.left() + kEyeWidth;
    }
    // Partie de la ligne sous pos, pour le menu du clic droit
    static LayersPanel::MenuPart menuPartAt(const QRect& r, const QModelIndex& index, QPoint pos)
    {
        using P = LayersPanel::MenuPart;
        if (isMaskRow(index)) return P::Mask;
        if (isEffect(index) || (hasStyle(index) && fxBox(r).contains(pos))) return P::Effects;
        if (layerBox(r, index).contains(pos)) return P::Thumbnail;
        if (hasMask(index) && maskBox(r, index).contains(pos)) return P::Mask;
        if (hasVectorMask(index) && vectorMaskBox(r, index).contains(pos)) return P::VectorMask;
        return P::Layer;
    }
    static QRect nameRect(const QRect& row, const QModelIndex& index)
    {
        if (isEffect(index)) {
            const int code = index.data(kEffectRole).toInt();
            if (isMaskRow(index)) {
                const int x = filterMaskBox(row, index).right() + 8;
                return {x, row.top(), filterOptionsBox(row).left() - ((index.data(kMaskStateRole).toInt() & 8) ? 20 : 2) - x, row.height()};
            }
            if (code == -3) {
                const int x = filterMaskBox(row, index).right() + 8;
                return {x, row.top(), row.right() - 4 - x, row.height()};
            }
            const int x = left(row, index) + (code == -2 ? 22 : 40);
            return {x, row.top(), row.right() - (code <= -10 ? 26 : 4) - x, row.height()};
        }
        const int x = (hasVectorMask(index) ? vectorMaskBox(row, index) : hasMask(index) ? maskBox(row, index) : layerBox(row, index)).right() + 9;
        const int fx = index.data(kFxRole).toInt() ? kFxWidth : 0;
        const int shared = index.data(kSharedRole).toString().isEmpty() ? 0 : kSharedWidth;
        const int blend = index.data(kBlendRole).toString().isEmpty() ? 0 : kBlendWidth;
        return {x + blend, row.top(), row.right() - kLockWidth - fx - shared - 4 - x - blend, row.height()};
    }

    // Vignette centrée dans sa case, avec un cadre ; blanc et fin autour de la cible des outils (PhotoCraft #20347)
    static void drawThumb(QPainter* p, const QRect& box, const QPixmap& thumb, bool target, bool selected)
    {
        const QRect r(box.center().x() - thumb.width() / 2, box.center().y() - thumb.height() / 2, thumb.width(), thumb.height());
        p->drawPixmap(r.topLeft(), thumb);
        p->setPen(target && selected ? Qt::white : QColor(30, 30, 30));
        p->drawRect(r.adjusted(-1, -1, 0, 0));
    }

    // Plein pour « Tout verrouiller », en contour pour un verrou partiel et l'Arrière-plan (PhotoCraft #20351)
    static void drawLock(QPainter* p, QPoint at, bool full, bool bright)
    {
        const QColor c = bright ? QColor(0xd2, 0xd2, 0xd6) : QColor(0x8a, 0x8a, 0x90);
        p->drawPixmap(at, icons::pixmap(QStringLiteral("lock"), 14, c));
        if (full) p->fillRect(QRect(at + QPoint(2, 7), QSize(10, 5)), c);
    }

    void drawLink(QPainter* p, const QRect& row, const QModelIndex& index, bool vector, bool linked) const
    {
        const QRect at = linkBox(row, index, vector);
        if (linked || at == hoveredLink) p->drawPixmap(at.left() + 1, row.center().y() - 5, icons::pixmap(QStringLiteral("link"), 10, QColor(0xd2, 0xd2, 0xd6)));
    }

    static void crossOut(QPainter* p, const QRect& box) // masque désactivé : croix rouge
    {
        p->setPen(QPen(QColor(0xe0, 0x30, 0x30), 2));
        p->drawLine(box.topLeft() + QPoint(4, 4), box.bottomRight() - QPoint(4, 4));
        p->drawLine(box.topRight() + QPoint(-4, 4), box.bottomLeft() + QPoint(4, -4));
    }

    // Masque dynamique : l'icône de sa sorte, en haut à droite de la vignette
    static void dynamicBadge(QPainter* p, const QRect& box, QSize thumb, const QModelIndex& index)
    {
        const QString icon = index.data(kMaskDynamicRole).toString();
        if (icon.isEmpty()) return;
        const QRect badge(box.center().x() + (thumb.width() + 1) / 2 - 12, box.center().y() - thumb.height() / 2, 12, 12);
        p->fillRect(badge, QColor(36, 36, 36));
        p->drawPixmap(badge.topLeft() + QPoint(1, 1), icons::pixmap(icon, 10, Qt::white));
    }
    static void maskBadge(QPainter* p, const QRect& box, const QModelIndex& index, bool vector)
    {
        if (!index.data(kMaskBadgeRole).toBool()) return;
        const QSize size = index.data(vector ? kVMaskRole : kMaskRole).value<QPixmap>().size();
        const int side = std::clamp(std::min(size.width(), size.height()) / 3, 8, 15);
        const QRect badge(box.center().x() + (size.width() + 1) / 2 - side, box.center().y() + (size.height() + 1) / 2 - side, side, side);
        p->save();
        p->fillRect(badge, QColor(36, 36, 36));
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(Qt::white, side / 7.0));
        p->setBrush(Qt::NoBrush);
        const int inset = side / 4;
        const QRect icon = badge.adjusted(inset, inset, -inset, -inset);
        if (vector) p->drawLine(icon.bottomLeft(), icon.topRight());
        else p->drawEllipse(icon);
        p->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        return {120, !isEffect(index) ? std::max(26, index.data(kThumbHeightRole).toInt()) : index.data(kEffectRole).toInt() == -3 || isMaskRow(index) ? 30 : 22};
    }

    // Ligne d'effet sous un calque (« Effets », puis un effet par ligne), comme dans Photoshop
    void paintEffect(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const
    {
        const QRect r = opt.rect;
        const bool selected = index.data(kSelectedRole).toBool();
        p->fillRect(r, selected ? QColor(82, 82, 82) : QColor(50, 50, 50));
        p->setPen(QColor(30, 30, 30));
        p->drawLine(r.left() + kEyeWidth, r.top(), r.left() + kEyeWidth, r.bottom());
        if (index.data(kVisibleRole).toBool())
            p->drawPixmap(eyeLeft(r, index), r.center().y() - 7,
                          icons::pixmap(QStringLiteral("eye"), 14, index.data(kShownRole).toBool() ? QColor(0xd2, 0xd2, 0xd6) : QColor(0x6a, 0x6a, 0x70)));
        const QRect name = nameRect(r, index);
        const int code = index.data(kEffectRole).toInt();
        if (isMaskRow(index)) { // opération, vignette, puis inversion et chaînon au bout de la ligne
            const int state = index.data(kMaskStateRole).toInt();
            const QColor light(0xd2, 0xd2, 0xd6);
            p->drawPixmap(left(r, index) + 2, r.center().y() - 7, icons::pixmap(QLatin1String(Session::maskOpIcon(img::MaskOp(index.data(kMaskOpRole).toInt()))), 14, light));
            const QRect box = filterMaskBox(r, index);
            const QPixmap thumb = index.data(kFilterMaskRole).value<QPixmap>().scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            drawThumb(p, box, thumb, state & 4, true);
            dynamicBadge(p, box, thumb.size(), index);
            if (!(state & 1)) crossOut(p, box);
            const QRect link = filterOptionsBox(r);
            p->drawPixmap(link.center().x() - 5, r.center().y() - 5, icons::pixmap((state & 2) ? QStringLiteral("link") : QStringLiteral("unlink"), 10, (state & 2) ? light : QColor(0x8a, 0x8a, 0x90)));
            if (state & 8) p->drawPixmap(link.left() - 16, r.center().y() - 7, icons::pixmap(QStringLiteral("contrast"), 14, light));
        }
        if (code == -3) { // vignette du masque filtrant (blanche sans masque), cadre blanc quand elle est la cible
            const QRect box = filterMaskBox(r, index);
            const QPixmap thumb = index.data(kFilterMaskRole).value<QPixmap>();
            const int state = index.data(kFilterStateRole).toInt();
            if (!thumb.isNull()) {
                const QPixmap scaled = thumb.scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                const QRect t(box.center().x() - scaled.width() / 2, box.center().y() - scaled.height() / 2, scaled.width(), scaled.height());
                p->drawPixmap(t.topLeft(), scaled);
                p->setPen((state & 2) ? Qt::white : QColor(30, 30, 30));
                p->drawRect(t.adjusted(-1, -1, 0, 0));
                if (!(state & 1)) { // désactivé : croix rouge, comme un masque de fusion
                    p->setPen(QPen(QColor(220, 40, 40), 2));
                    p->drawLine(t.topLeft(), t.bottomRight());
                    p->drawLine(t.topRight(), t.bottomLeft());
                }
            }
        }
        if (code <= -10) // options de fusion du filtre
            p->drawPixmap(filterOptionsBox(r).center().x() - 7, r.center().y() - 7,
                          icons::pixmap(QStringLiteral("sliders-horizontal"), 14, QColor(0xd2, 0xd2, 0xd6)));
        QFont font = opt.font;
        font.setPointSizeF(font.pointSizeF() * 0.92);
        p->setFont(font);
        p->setPen(QColor(0xdc, 0xdc, 0xde));
        p->drawText(name, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideMiddle, name.width())); // la fin reste lisible (PhotoCraft #19638)
    }

    // Ce qu'est le calque, au coin de sa vignette ; pour un cadre, au coin de celle de son contenu (PhotoCraft #20356)
    static void thumbBadges(QPainter* p, const QRect& f, const QModelIndex& index)
    {
        if (index.data(kVideoRole).toBool()) {
            // Calque vidéo : une bande de film au coin de la vignette
            const QRect badge(f.right() - 13, f.bottom() - 13, 14, 14);
            p->fillRect(badge, Qt::white);
            p->drawPixmap(badge.topLeft() + QPoint(1, 1), icons::pixmap(QStringLiteral("film"), 12, QColor(40, 40, 40)));
        }
        if (index.data(kShapeRole).toBool()) {
            // Calque de forme : un tracé et ses quatre points au coin de la vignette (PhotoCraft #4619)
            const QRect badge(f.right() - 11, f.bottom() - 11, 12, 12);
            p->fillRect(badge, Qt::white);
            p->setPen(QColor(40, 40, 40));
            p->drawRect(badge.adjusted(3, 3, -4, -4));
            for (const QPoint c : {QPoint(3, 3), QPoint(8, 3), QPoint(3, 8), QPoint(8, 8)})
                p->fillRect(QRect(badge.topLeft() + c - QPoint(1, 1), QSize(3, 3)), QColor(40, 40, 40));
        }
        if (const int smart = index.data(kSmartRole).toInt()) {
            // Objet dynamique : une page cornée au coin de la vignette, avec un chaînon s'il est lié (Photoshop)
            const QPointF o(f.right() - 11, f.bottom() - 13);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(QColor(40, 40, 40), 1));
            p->setBrush(Qt::white);
            p->drawPolygon(QPolygonF{o, o + QPointF(6, 0), o + QPointF(10, 4), o + QPointF(10, 12), o + QPointF(0, 12)});
            p->drawPolyline(QPolygonF{o + QPointF(6, 0), o + QPointF(6, 4), o + QPointF(10, 4)});
            p->setPen(QPen(QColor(40, 40, 40), 1.2));
            if (smart >= 2) {
                p->drawEllipse(o + QPointF(3.5, 8), 1.8, 1.8);
                p->drawEllipse(o + QPointF(6.5, 8), 1.8, 1.8);
            } else {
                p->drawLine(o + QPointF(2.5, 7), o + QPointF(7.5, 7));
                p->drawLine(o + QPointF(2.5, 9.5), o + QPointF(7.5, 9.5));
            }
            if (smart == 1 + int(LinkState::Library)) {
                const QRect badge(f.left(), f.bottom() - 13, 14, 14);
                p->fillRect(badge, Qt::white);
                p->drawPixmap(badge.topLeft() + QPoint(1, 1), icons::pixmap(QStringLiteral("library"), 12, QColor(40, 40, 40)));
            } else if (smart >= 3) {
                // Fichier lié modifié (triangle jaune) ou introuvable (point d'interrogation rouge), comme dans Photoshop
                const QPointF a(f.left() + 1, f.bottom() - 12);
                p->setPen(QPen(QColor(40, 40, 40), 1));
                if (smart == 3) {
                    p->setBrush(QColor(0xf5, 0xc5, 0x18));
                    p->drawPolygon(QPolygonF{a + QPointF(6, 0), a + QPointF(12, 11), a + QPointF(0, 11)});
                    p->setPen(QPen(QColor(20, 20, 20), 1.6));
                    p->drawLine(a + QPointF(6, 3.5), a + QPointF(6, 7));
                    p->drawPoint(a + QPointF(6, 9));
                } else {
                    p->setBrush(QColor(0xd9, 0x30, 0x25));
                    p->drawEllipse(QRectF(a, QSizeF(11, 11)));
                    QFont font = p->font();
                    font.setPixelSize(9);
                    font.setBold(true);
                    p->setFont(font);
                    p->setPen(Qt::white);
                    p->drawText(QRectF(a, QSizeF(11, 11)), Qt::AlignCenter, QStringLiteral("?"));
                }
            }
            p->restore();
        }
        if (index.data(kMissingFontRole).toBool()) {
            // Police manquante : triangle d'alerte jaune au coin de la vignette, comme dans Photoshop
            const QPointF o(f.right() - 11, f.bottom() - 11);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(QColor(40, 40, 40), 1));
            p->setBrush(QColor(0xf5, 0xc5, 0x18));
            p->drawPolygon(QPolygonF{o + QPointF(6, 0), o + QPointF(12, 11), o + QPointF(0, 11)});
            p->setPen(QPen(QColor(20, 20, 20), 1.6));
            p->drawLine(o + QPointF(6, 3.5), o + QPointF(6, 7));
            p->drawPoint(o + QPointF(6, 9));
            p->restore();
        }
    }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override
    {
        if (isEffect(index)) {
            paintEffect(p, opt, index);
            return;
        }
        const QRect r = opt.rect;
        const bool selected = (opt.state & QStyle::State_Selected) || index.data(kSelectedRole).toBool();
        p->fillRect(r, selected ? QColor(82, 82, 82) : QColor(50, 50, 50));
        if (const QVariant veil = index.data(kQuickMaskRole); veil.isValid()) p->fillRect(r, veil.value<QColor>());
        // Ligne survolée, dans le panneau ou dans la vue : couleur du panneau des préférences à 40 % (PhotoCraft #18994)
        if ((opt.state & QStyle::State_MouseOver) || index.data(kRolloverRole).toBool()) {
            QColor tint = LayersPanel::rolloverColor;
            tint.setAlpha(102);
            p->fillRect(r, tint);
        }
        if (const int color = index.data(kColorRole).toInt(); color > 0) // couleur du calque : fond de l'œil
            p->fillRect(QRect(r.left(), r.top(), kEyeWidth, r.height()), layerColors()[static_cast<size_t>(color)].eye);
        p->setPen(QColor(30, 30, 30));
        p->drawLine(r.bottomLeft(), r.bottomRight());
        p->drawLine(r.left() + kEyeWidth, r.top(), r.left() + kEyeWidth, r.bottom());

        if (!index.data(kVisibleRole).toBool()) { // masqué : une case carrée vide (PhotoCraft #20350)
            p->setPen(QColor(0x7a, 0x7a, 0x80));
            p->drawRect(r.left() + (kEyeWidth - 12) / 2, r.center().y() - 6, 11, 11);
        } else // œil estompé quand un groupe parent est masqué
            p->drawPixmap(r.left() + (kEyeWidth - 16) / 2, r.center().y() - 8,
                          icons::pixmap(QStringLiteral("eye"), 16, index.data(kShownRole).toBool() ? QColor(0xd2, 0xd2, 0xd6) : QColor(0x6a, 0x6a, 0x70)));

        const bool mask = hasMask(index);
        const int state = index.data(kMaskStateRole).toInt();
        if (isFrame(index)) {
            const auto target = Session::FrameTarget(index.data(kFrameTargetRole).toInt());
            drawThumb(p, frameBox(r, index, false), index.data(Qt::DecorationRole).value<QPixmap>(),
                      target != Session::FrameTarget::Content && !(state & 36), selected);
            drawThumb(p, frameBox(r, index, true), index.data(kFrameContentRole).value<QPixmap>(),
                      target != Session::FrameTarget::Frame && !(state & 36), selected);
            thumbBadges(p, frameBox(r, index, true), index);
        } else if (isGroup(index)) { // triangle et dossier
            const QRect a = arrowBox(r, index);
            const QString arrow = index.data(kGroupRole).toInt() == 2 ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right");
            p->drawPixmap(a.center().x() - 6, a.center().y() - 6, icons::pixmap(arrow, 12, QColor(0xd2, 0xd2, 0xd6)));
            const QRect f = layerBox(r, index);
            p->drawPixmap(f.center().x() - 9, f.center().y() - 9, icons::pixmap(index.data(kArtboardRole).toBool() ? QStringLiteral("frame") : QStringLiteral("folder"), 18, QColor(0xd2, 0xd2, 0xd6)));
            if (mask && selected && !(state & 36)) { // le groupe est la cible (et non son masque)
                p->setPen(Qt::white);
                p->drawRect(f.adjusted(-1, 3, 0, -4));
            }
        } else {
            drawThumb(p, layerBox(r, index), index.data(Qt::DecorationRole).value<QPixmap>(), !(state & 36) && !index.data(kVMaskTargetRole).toBool(), selected);
            thumbBadges(p, layerBox(r, index), index);
        }
        if (index.data(kClipRole).toInt() == 1) {
            // Calque écrêté : flèche coudée vers la base, comme dans Photoshop
            const int x = layerBox(r, index).left() - clipIndent(index) / 2 - 1, y = r.center().y();
            p->setPen(QPen(QColor(0xd2, 0xd2, 0xd6), 1.5));
            p->drawLine(x - 4, y - 5, x, y - 5);
            p->drawLine(x, y - 5, x, y + 5);
            p->drawLine(x - 3, y + 2, x, y + 5);
            p->drawLine(x + 3, y + 2, x, y + 5);
        }
        if (mask) {
            const QRect box = maskBox(r, index);
            drawThumb(p, box, index.data(kMaskRole).value<QPixmap>(), state & 4, selected);
            drawLink(p, r, index, false, state & 2); // chaînon entre les deux vignettes : masque lié
            if (!(state & 1)) crossOut(p, box);
            maskBadge(p, box, index, false);
            dynamicBadge(p, box, index.data(kMaskRole).value<QPixmap>().size(), index);
            if (index.data(kMaskInvertedRole).toBool()) { // les pixels montrés sont ceux du masque, noir et blanc échangés à l'écran
                const QSize thumb = index.data(kMaskRole).value<QPixmap>().size();
                const QRect badge(box.center().x() - thumb.width() / 2, box.center().y() + (thumb.height() + 1) / 2 - 12, 12, 12);
                p->fillRect(badge, QColor(36, 36, 36));
                p->drawPixmap(badge.topLeft() + QPoint(1, 1), icons::pixmap(QStringLiteral("contrast"), 10, Qt::white));
            }
            if (const int count = index.data(kMaskCountRole).toInt()) { // masques composés : leur nombre, au coin de la vignette
                const QSize thumb = index.data(kMaskRole).value<QPixmap>().size();
                const QString text = QString::number(count);
                QFont small = opt.font;
                small.setPixelSize(9);
                small.setBold(true);
                const int w = QFontMetrics(small).horizontalAdvance(text) + 4;
                const QRect badge(box.center().x() - thumb.width() / 2, box.center().y() - thumb.height() / 2, std::max(w, 10), 11);
                p->fillRect(badge, QColor(36, 36, 36));
                p->setFont(small);
                p->setPen(Qt::white);
                p->drawText(badge, Qt::AlignCenter, text);
            }
        }

        if (hasVectorMask(index)) {
            const QRect box = vectorMaskBox(r, index);
            drawThumb(p, box, index.data(kVMaskRole).value<QPixmap>(), index.data(kVMaskTargetRole).toBool(), selected);
            if (!(state & 8)) crossOut(p, box);
            maskBadge(p, box, index, true);
            drawLink(p, r, index, true, state & 16);
        }

        // Chaînon des calques liés, à gauche du cadenas (montré quand un calque de leur lien est sélectionné)
        if (index.data(kLinkedRole).toBool())
            p->drawPixmap(r.right() - kLockWidth - (index.data(kFxRole).toInt() ? kFxWidth : 0) - 16, r.center().y() - 7,
                          icons::pixmap(QStringLiteral("link"), 14, QColor(0xd2, 0xd2, 0xd6)));
        if (!index.data(kSharedRole).toString().isEmpty())
            p->drawPixmap(sharedBox(r, index).x() + 1, r.center().y() - 7, icons::pixmap(QStringLiteral("property-link"), 14, QColor(0xa8, 0xa8, 0xb0)));
        // Cadenas au bout de la ligne, estompé pour un verrou partiel
        const bool background = index.data(kBackgroundRole).toBool();
        if (const int locks = index.data(kLockRole).toInt(); locks || background)
            drawLock(p, {r.right() - kLockWidth + 2, r.center().y() - 7}, locks & img::LockAll, (locks & img::LockAll) || background);
        if (const int fx = index.data(kFxRole).toInt()) { // « fx » et le triangle de la liste des effets
            const QRect b = fxBox(r);
            QFont f = opt.font;
            f.setItalic(true);
            f.setBold(true);
            p->setFont(f);
            p->setPen(QColor(0xd2, 0xd2, 0xd6));
            if (hasStyle(index)) p->drawText(b.adjusted(2, 0, -14, 0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("fx"));
            p->drawPixmap(b.right() - 13, r.center().y() - 6,
                          icons::pixmap(fx % 2 == 0 ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right"), 12, QColor(0xd2, 0xd2, 0xd6)));
        }
        p->setPen(QColor(0xdc, 0xdc, 0xde));
        const QRect name = nameRect(r, index);
        if (const QString glyph = index.data(kBlendRole).toString(); !glyph.isEmpty())
            p->drawPixmap(name.left() - kBlendWidth, r.center().y() - 6, icons::pixmap(glyph, 12, QColor(0xb8, 0xb8, 0xbe)));
        // Comme dans Photoshop, le nom de l'arrière-plan est en italique
        QFont font = opt.font;
        font.setItalic(background || index.data(kIndexRole).toBool());
        font.setUnderline(index.data(kClipRole).toInt() == 2); // base d'un masque d'écrêtage
        p->setFont(font);
        p->drawText(name, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideMiddle, name.width())); // la fin reste lisible (PhotoCraft #19638)
    }

    // Clic dans la colonne de l'œil : affiche ou masque le calque.
    bool editorEvent(QEvent* e, QAbstractItemModel* model, const QStyleOptionViewItem& opt, const QModelIndex& index) override
    {
        if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) {
            auto* me = static_cast<QMouseEvent*>(e);
            if (me->button() == Qt::RightButton && me->position().x() < opt.rect.left() + kEyeWidth && !isEffect(index)) {
                if (e->type() == QEvent::MouseButtonPress) clicked_(index.row(), LayersPanel::Click::ColorMenu, me->modifiers());
                return true;
            }
            if (me->button() == Qt::RightButton) return true; // le menu du clic droit choisit lui-même le calque
            if (me->button() == Qt::LeftButton && me->position().x() < eyeEnd(opt.rect, index)) {
                if (e->type() != QEvent::MouseButtonPress) return true;
                if ((me->modifiers() & Qt::AltModifier) && !isEffect(index)) clicked_(index.row(), LayersPanel::Click::ShowOnly, me->modifiers());
                else model->setData(index, !index.data(kVisibleRole).toBool(), kVisibleRole);
                return true;
            }
            // Vignettes : la ligne est d'abord choisie par la liste, l'action suit
            const QPoint pos = me->position().toPoint();
            const bool ctrl = me->modifiers() & Qt::ControlModifier, shift = me->modifiers() & Qt::ShiftModifier;
            const QRect r = opt.rect;
            std::optional<LayersPanel::Click> what;
            const bool background = index.data(kBackgroundRole).toBool();
            const bool alt = me->modifiers() & Qt::AltModifier;
            const bool dbl = e->type() == QEvent::MouseButtonDblClick;
            if (me->button() != Qt::LeftButton) {
            } else if (dbl && index.data(kIndexRole).toBool()) {
                return true; // ni nom, ni style de calque
            } else if (const int code = index.data(kEffectRole).toInt(); code == -3 || code <= -10) {
                // Filtres dynamiques : vignette du masque filtrant, filtre (sa boîte), icône (options de fusion)
                if (code == -3 && filterMaskBox(r, index).contains(pos) && e->type() == QEvent::MouseButtonPress)
                    what = shift ? LayersPanel::Click::FilterMaskToggle : LayersPanel::Click::FilterMask;
                else if (code <= -10 && dbl)
                    what = filterOptionsBox(r).contains(pos) ? LayersPanel::Click::SmartFilterOptions : LayersPanel::Click::SmartFilterEdit;
                else if (e->type() == QEvent::MouseButtonPress)
                    what = LayersPanel::Click::Row;
            } else if (isMaskRow(index)) {
                using C = LayersPanel::Click;
                if (e->type() == QEvent::MouseButtonPress)
                    what = filterOptionsBox(r).contains(pos) ? C::MaskRowLink
                           : ctrl                            ? C::SelectMaskRow
                           : alt                             ? (shift ? C::MaskRowOverlay : C::MaskRowAlone)
                           : shift                           ? C::MaskRowToggle
                                                             : C::MaskRow;
            } else if (isEffect(index)) {
                if (dbl) what = LayersPanel::Click::Style;
                else if (ctrl || shift) what = ctrl ? LayersPanel::Click::Toggle : LayersPanel::Click::Range;
            } else if (index.data(kFxRole).toInt() && fxBox(r).contains(pos)) {
                what = dbl && hasStyle(index) ? LayersPanel::Click::Style : LayersPanel::Click::FxExpand;
            } else if (dbl && !background && !nameRect(r, index).contains(pos) && !layerBox(r, index).contains(pos) && !(hasMask(index) && maskBox(r, index).contains(pos))
                       && !(hasVectorMask(index) && vectorMaskBox(r, index).contains(pos)) && !(isGroup(index) && arrowBox(r, index).contains(pos))) {
                what = LayersPanel::Click::Style; // double-clic sur la ligne hors du nom : Style de calque (Photoshop)
            } else if ((background || index.data(kLockRole).toInt()) && lockBox(r).contains(pos)) {
                what = LayersPanel::Click::Unlock;
            } else if (background && e->type() == QEvent::MouseButtonDblClick && !layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::FromBackground; // au lieu de renommer
            } else if (isGroup(index) && !isFrame(index) && arrowBox(r, index).contains(pos)) {
                what = alt ? LayersPanel::Click::ExpandAll : LayersPanel::Click::Expand;
            } else if (index.data(kTextRole).toBool() && dbl && layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::EditText; // comme dans Photoshop : tout le texte sélectionné, en saisie
            } else if (index.data(kSmartRole).toInt() && !isFrame(index) && dbl && layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::EditContents; // comme dans Photoshop : le contenu s'ouvre
            } else if (index.data(kAdjustmentRole).toBool() && e->type() == QEvent::MouseButtonDblClick && layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::EditAdjustment;
            } else if (!isGroup(index) && layerBox(r, index).contains(pos)) {
                what = ctrl ? LayersPanel::Click::SelectPixels : shift ? LayersPanel::Click::Range : LayersPanel::Click::LayerThumb;
            } else if (ctrl && isFrame(index) && frameBox(r, index, false).contains(pos)) {
                what = LayersPanel::Click::SelectVectorMask; // la forme du cadre
            } else if (hasMask(index) && maskBox(r, index).contains(pos)) {
                if (alt && !ctrl) what = shift ? LayersPanel::Click::MaskOverlay : LayersPanel::Click::MaskAlone;
                else what = ctrl ? LayersPanel::Click::SelectMask : shift ? LayersPanel::Click::MaskToggle : LayersPanel::Click::MaskThumb;
            } else if (hasVectorMask(index) && vectorMaskBox(r, index).contains(pos)) {
                // Alt n'a pas de vue pour ce masque : c'est un simple clic (PhotoCraft #19600). Double-clic : le panneau Propriétés
                what = ctrl            ? LayersPanel::Click::SelectVectorMask
                       : shift && !alt ? LayersPanel::Click::VectorMaskToggle
                       : dbl           ? LayersPanel::Click::VectorMaskProperties
                                       : LayersPanel::Click::VectorMaskThumb;
            } else if (hasMask(index) && linkBox(r, index, false).contains(pos)) {
                what = LayersPanel::Click::Link;
            } else if (hasVectorMask(index) && linkBox(r, index, true).contains(pos)) {
                what = LayersPanel::Click::VectorMaskLink;
            } else if (ctrl && isGroup(index) && !isFrame(index) && layerBox(r, index).contains(pos)) {
                // Le dossier n'a pas de pixels à récupérer ; un plan de travail entre dans les calques choisis ou en sort
                // (PhotoCraft #16785, #20363)
                if (!index.data(kArtboardRole).toBool() || shift || alt) return true;
                what = LayersPanel::Click::Toggle;
            } else if (ctrl || shift) { // reste de la ligne : sélection de plusieurs calques
                what = ctrl ? LayersPanel::Click::Toggle : LayersPanel::Click::Range;
            } else if (isGroup(index) && layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::LayerThumb;
            }
            if (what) {
                using C = LayersPanel::Click;
                if (e->type() == QEvent::MouseButtonPress || *what == C::FromBackground || *what == C::EditAdjustment || *what == C::Style || *what == C::EditText || *what == C::EditContents || *what == C::VectorMaskProperties)
                    clicked_(index.row(), *what, me->modifiers());
                // La liste ne change pas sa ligne courante quand le clic sélectionne plusieurs calques ou ouvre un groupe
                return e->type() == QEvent::MouseButtonDblClick || (*what != C::LayerThumb);
            }
        }
        return QStyledItemDelegate::editorEvent(e, model, opt, index);
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt, const QModelIndex& index) const override
    {
        const QRect r = nameRect(opt.rect, index);
        editor->setGeometry(r.left(), r.center().y() - 12, r.width(), 24);
    }

private:
    Clicked clicked_;
};

QToolButton* smallButton(const char* icon, const QString& tip, bool enabled)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({16, 16});
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setEnabled(enabled);
    return b;
}

} // namespace

// La colonne descend à 208 pixels (PhotoCraft #28299). Une ligne de l'en-tête dont les commandes ne tiennent plus entières
// côte à côte passe sur deux lignes, et revient sur une dès qu'elle a la place.
void LayersPanel::stackHeader()
{
    constexpr int kLeastKind = 90;
    const auto needs = [](std::initializer_list<const QWidget*> widgets, int gap) {
        int width = -gap;
        for (const QWidget* w : widgets) width += gap + (w->minimumWidth() > 0 ? w->minimumWidth() : w->sizeHint().width());
        return width;
    };
    const QMargins m = header_->layout()->contentsMargins();
    const int room = width() - m.left() - m.right();
    int kinds = 0, locks = 0;
    for (const QToolButton* b : kindButtons_) kinds += b->sizeHint().width();
    for (const QToolButton* b : locks_) locks += b->sizeHint().width();

    const auto move = [](QHBoxLayout* from, QHBoxLayout* to, std::initializer_list<QWidget*> widgets) {
        for (QWidget* w : widgets) {
            from->removeWidget(w);
            to->addWidget(w);
        }
    };
    // La liste du type se rétrécit avant que la ligne ne se coupe en deux
    const int kindRoom = room - kinds - filterSwitch_->sizeHint().width() - 2 * filterLine_->spacing();
    filterKind_->setMinimumWidth(std::clamp(kindRoom, kLeastKind, std::max(kLeastKind, filterKind_->sizeHint().width())));
    if (const bool stack = kindRoom < kLeastKind; stack == (filterMore_->count() == 0)) {
        if (stack) {
            move(filterLine_, filterMore_, {filterPages_});
            filterLine_->setStretchFactor(filterKind_, 1);
        } else {
            filterMore_->removeWidget(filterPages_);
            filterLine_->insertWidget(1, filterPages_, 1);
            filterLine_->setStretchFactor(filterKind_, 0);
        }
    }
    // Le champ reste à droite, sous celui de la ligne d'avant
    const auto field = [&move](bool stack, QHBoxLayout* line, QHBoxLayout* more, QWidget* label, QWidget* box) {
        if (stack != (more->count() == 0)) return;
        if (stack) {
            more->addStretch();
            move(line, more, {label, box});
        } else {
            move(more, line, {label, box});
            delete more->takeAt(0);
        }
    };
    field(needs({blend_, opacityLabel_, opacity_}, blendLine_->spacing()) > room, blendLine_, blendMore_, opacityLabel_, opacity_);
    field(needs({lockLabel_, fillLabel_, fill_}, lockLine_->spacing()) + locks + lockLine_->spacing() > room, lockLine_, fillMore_, fillLabel_, fill_);

    int buttons = 0, count = 0;
    for (int i = 0; i < footLine_->count(); ++i)
        if (const QWidget* w = footLine_->itemAt(i)->widget()) buttons += w->sizeHint().width(), ++count;
    const QMargins f = footLine_->contentsMargins();
    if (count > 1) footLine_->setSpacing(std::clamp((width() - f.left() - f.right() - buttons) / (count - 1), 0, footGap_));
}

void LayersPanel::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (event->size().width() != event->oldSize().width()) stackHeader();
}

LayersPanel::LayersPanel(QWidget* parent) : QWidget(parent)
{
    const QSettings settings;
    thumbnailSize_ = static_cast<ThumbnailSize>(std::clamp(settings.value(QStringLiteral("layers/thumbnailSize"), 1).toInt(), 0, 3));
    clipThumbnails_ = settings.value(QStringLiteral("layers/clipThumbnails"), false).toBool();
    previewReorder_ = settings.value(QStringLiteral("layers/previewReorder"), true).toBool();
    maskBadges_ = settings.value(QStringLiteral("layers/showMaskBadges"), false).toBool();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 4, 0, 0);
    root->setSpacing(4);

    header_ = new QWidget;
    auto* head = new QVBoxLayout(header_);
    head->setContentsMargins(6, 0, 6, 0);
    head->setSpacing(4);

    // Ligne 1 : filtre des calques. La liste de gauche choisit le filtre, le milieu change avec lui, l'interrupteur à
    // droite active ou désactive le filtrage.
    filterRow_ = new QWidget;
    filterRow_->setObjectName(QStringLiteral("layerFilterRow"));
    auto* filterLines = new QVBoxLayout(filterRow_);
    filterLines->setContentsMargins(0, 0, 0, 0);
    filterLines->setSpacing(4);
    auto* filter = filterLine_ = new QHBoxLayout;
    filter->setSpacing(2);
    filterLines->addLayout(filter);
    filterLines->addLayout(filterMore_ = new QHBoxLayout); // vide tant que tout tient sur une ligne
    filterKind_ = new QComboBox;
    filterKind_->setObjectName(QStringLiteral("layerFilterKind"));
    for (const QString& k : {tr("Type"), tr("Nom"), tr("Effet"), tr("Mode"), tr("Attribut"), tr("Couleur"), tr("Objet dynamique"), tr("Sélectionné"),
                             tr("Plan de travail"), tr("Groupe")})
        filterKind_->addItem(k);
    filterKind_->setItemIcon(0, icons::get(QStringLiteral("search")));
    filterKind_->view()->setMinimumWidth(filterKind_->sizeHint().width()); // le menu garde ses intitulés entiers
    filter->addWidget(filterKind_);
    filterPages_ = new QStackedWidget;
    filterPages_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    {
        auto* kinds = new QWidget;
        auto* kl = new QHBoxLayout(kinds);
        kl->setContentsMargins(0, 0, 0, 0);
        kl->setSpacing(0);
        const char* icon[5] = {"image", "contrast", "type", "shapes", "layers"};
        const QString tip[5] = {tr("Filtre pour les calques de pixels"), tr("Filtre pour les calques de réglage"), tr("Filtre pour les calques de texte"),
                                tr("Filtre pour les calques de forme"), tr("Filtre pour les objets dynamiques")};
        for (int k = 0; k < 5; ++k) {
            kindButtons_[k] = smallButton(icon[k], tip[k], true);
            kindButtons_[k]->setCheckable(true);
            connect(kindButtons_[k], &QToolButton::toggled, this, [this] { rebuild(); });
            connect(kindButtons_[k], &QToolButton::clicked, this, [this] { deselectHidden(); });
            kl->addWidget(kindButtons_[k]);
        }
        kl->addStretch();
        filterPages_->addWidget(kinds);
    }
    nameFilter_ = new QLineEdit;
    nameFilter_->setObjectName(QStringLiteral("layerNameFilter"));
    nameFilter_->setClearButtonEnabled(true);
    connect(nameFilter_, &QLineEdit::textChanged, this, [this] { rebuild(); });
    connect(nameFilter_, &QLineEdit::textEdited, this, [this] { deselectHidden(); });
    filterPages_->addWidget(nameFilter_);
    const auto valueCombo = [this](const QStringList& items) {
        auto* c = new QComboBox;
        c->addItems(items);
        connect(c, &QComboBox::currentIndexChanged, this, [this] { rebuild(); });
        connect(c, &QComboBox::activated, this, [this] { deselectHidden(); });
        filterPages_->addWidget(c);
        return c;
    };
    QStringList effects;
    for (const img::FxKind k : kFilteredEffects)
        effects << (k == img::FxKind::ColorOverlay ? tr("Incrustation") : QString::fromStdString(img::effectName(k)));
    effectFilter_ = valueCombo(effects);
    modeFilter_ = new QComboBox;
    fillBlendModes(modeFilter_);
    connect(modeFilter_, &QComboBox::currentIndexChanged, this, [this] { rebuild(); });
    connect(modeFilter_, &QComboBox::activated, this, [this] { deselectHidden(); });
    filterPages_->addWidget(modeFilter_);
    // Les neuf attributs puis, dans le même ordre, leurs contraires (PhotoCraft #10881).
    attributeFilter_ = valueCombo({tr("Visible"), tr("Verrouillé"), tr("Vide"), tr("Lié"), tr("Écrêté"), tr("Masque de fusion"),
                                   tr("Masque vectoriel"), tr("Effets de calque"), tr("Options de fusion avancées"),
                                   tr("Invisible"), tr("Déverrouillé"), tr("Non vide"), tr("Non lié"), tr("Non écrêté"), tr("Sans masque de fusion"),
                                   tr("Sans masque vectoriel"), tr("Sans effets de calque"), tr("Sans options de fusion avancées")});
    // L'intitulé le plus long doit tenir dans le menu, sans élargir toute la colonne des panneaux.
    attributeFilter_->view()->setMinimumWidth(attributeFilter_->sizeHint().width());
    attributeFilter_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(attributeFilter_, &QComboBox::currentTextChanged, attributeFilter_, &QWidget::setToolTip);
    QStringList colors;
    for (int i = 0; i < static_cast<int>(layerColors().size()); ++i) colors << layerColorName(i);
    colorFilter_ = valueCombo(colors);
    for (int i = 0; i < colors.size(); ++i) colorFilter_->setItemIcon(i, layerColorIcon(i));
    {
        // Les cinq sources du filtre Objet dynamique de PhotoCraft.
        auto* smart = new QWidget;
        auto* sl = new QHBoxLayout(smart);
        sl->setContentsMargins(0, 0, 0, 0);
        sl->setSpacing(0);
        const char* icon[5] = {"link", "refresh-cw", "unlink", "file", "library"};
        const QString tip[5] = {tr("Filtre pour les objets dynamiques liés localement"), tr("Filtre pour les objets dynamiques liés modifiés"),
                                tr("Filtre pour les objets dynamiques liés manquants"), tr("Filtre pour les objets dynamiques incorporés"),
                                tr("Filtre pour les objets dynamiques liés à une bibliothèque")};
        for (int k = 0; k < 5; ++k) {
            smartButtons_[k] = smallButton(icon[k], tip[k], true);
            smartButtons_[k]->setObjectName(QStringLiteral("layerSmartFilter%1").arg(k));
            smartButtons_[k]->setCheckable(true);
            connect(smartButtons_[k], &QToolButton::toggled, this, [this] { rebuild(); });
            connect(smartButtons_[k], &QToolButton::clicked, this, [this] { deselectHidden(); });
            sl->insertWidget(k == 4 ? 0 : k, smartButtons_[k]); // celui des bibliothèques en premier (PhotoCraft #18181)
        }
        sl->addStretch();
        filterPages_->addWidget(smart);
    }
    filterPages_->addWidget(new QWidget); // Sélectionné : rien à régler
    filter->addWidget(filterPages_, 1);
    connect(filterKind_, &QComboBox::currentIndexChanged, this, [this](int k) {
        // Les filtres Sélectionné, Plan de travail et Groupe partagent la page vide.
        filterPages_->setCurrentIndex(std::min(k, int(Filter::Selected)));
        captureIsolation();
        rebuild();
    });
    connect(filterKind_, &QComboBox::activated, this, [this] {
        // Choisir de nouveau « Sélectionné » reprend la sélection du moment.
        if (isolating()) {
            captureIsolation();
            rebuild();
        }
        deselectHidden();
    });
    filterSwitch_ = smallButton("toggle-right", tr("Activer/désactiver le filtrage des calques"), true);
    filterSwitch_->setObjectName(QStringLiteral("layerFilterSwitch"));
    filterSwitch_->setCheckable(true);
    filterSwitch_->setChecked(true);
    connect(filterSwitch_, &QToolButton::toggled, this, [this](bool on) { setFilterOn(on); });
    connect(filterSwitch_, &QToolButton::clicked, this, [this] { deselectHidden(); });
    filter->addWidget(filterSwitch_);
    head->addWidget(filterRow_);
    filterRow_->setVisible(QSettings().value(QStringLiteral("layers/showFilters"), true).toBool());

    // Ligne 2 : mode de fusion et opacité. Ordre et groupes du menu de Photoshop.
    auto* blendRow = blendLine_ = new QHBoxLayout;
    blend_ = new QComboBox;
    blend_->setObjectName(QStringLiteral("layerBlendMode"));
    blend_->setToolTip(tr("Définir le mode de fusion du calque"));
    fillBlendModes(blend_);
    blend_->setMinimumWidth(96);
    opacity_ = new QSpinBox;
    opacity_->setObjectName(QStringLiteral("panelOpacity"));
    opacity_->setRange(0, 100);
    opacity_->setSuffix(QStringLiteral(" %"));
    opacity_->setFixedWidth(64);
    blendRow->addWidget(blend_, 1);
    blendRow->addWidget(opacityLabel_ = new QLabel(tr("Opacité :")));
    blendRow->addWidget(opacity_);
    head->addLayout(blendRow);
    head->addLayout(blendMore_ = new QHBoxLayout);

    // Ligne 3 : verrous et fond
    auto* lockRow = lockLine_ = new QHBoxLayout;
    lockRow->addWidget(lockLabel_ = new QLabel(tr("Verrou :")));
    auto* lockButtons = new QHBoxLayout; // boutons accolés, comme dans PhotoCraft
    lockButtons->setSpacing(0);
    locks_[0] = smallButton("grid-2x2", tr("Verrouiller les pixels transparents"), true);
    locks_[1] = smallButton("brush", tr("Verrouiller les pixels de l'image"), true);
    locks_[2] = smallButton("move", tr("Verrouiller la position"), true);
    locks_[3] = smallButton("frame", tr("Empêcher l'imbrication automatique dans les plans de travail"), true);
    locks_[3]->setObjectName(QStringLiteral("lockAutoNest"));
    locks_[4] = smallButton("lock", tr("Tout verrouiller"), true);
    for (QToolButton* b : locks_) {
        b->setCheckable(true);
        lockButtons->addWidget(b);
    }
    lockRow->addLayout(lockButtons);
    lockRow->addStretch();
    lockRow->addWidget(fillLabel_ = new QLabel(tr("Fond :")));
    fill_ = new QSpinBox;
    fill_->setRange(0, 100);
    fill_->setValue(100);
    fill_->setSuffix(QStringLiteral(" %"));
    fill_->setFixedWidth(64);
    fill_->setObjectName(QStringLiteral("fill"));
    lockRow->addWidget(fill_);
    head->addLayout(lockRow);
    head->addLayout(fillMore_ = new QHBoxLayout);
    root->addWidget(header_);

    // Qt ne déplace aucune ligne quand seul le retrait change. La session traite donc tous les
    // dépôts de calques, y compris la sortie du dernier enfant d’un dossier.
    class LayerList : public QListWidget {
    public:
        // Le document change pendant un glisser sur les yeux : le glisser finit dans le sien
        void stopEyes()
        {
            if (eyeRow_ < 0) return;
            endEyes();
            eyesDropped_ = true;
        }
        QString emptyMessage;
        LayersPanel* panel = nullptr;
        QPersistentModelIndex pressedSelection;
        int layerThumb = -1;
    protected:
        // Tab et Maj+Tab valident le nom ; le calque voisin est alors choisi, son champ ouvert (PhotoCraft #28444)
        void closeEditor(QWidget* editor, QAbstractItemDelegate::EndEditHint hint) override
        {
            const bool next = hint == QAbstractItemDelegate::EditNextItem, previous = hint == QAbstractItemDelegate::EditPreviousItem;
            QListWidget::closeEditor(editor, next || previous ? QAbstractItemDelegate::NoHint : hint);
            if (next || previous) panel->nameNeighbour(next);
        }
        QPersistentModelIndex maskPress_, vectorPress_;
        uint64_t pressed_ = 0; // calque de la ligne pressée
        int maskFrom_ = -1; // calque du masque pendant son glisser
        QPoint maskOrigin_;
        bool maskAlone_ = false;
        bool tabbed_ = false; // clavier arrivé par Tab : la liste garde ses touches
        void focusInEvent(QFocusEvent* event) override
        {
            tabbed_ = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
            QListWidget::focusInEvent(event);
        }
        void keyPressEvent(QKeyEvent* event) override
        {
            // Après un clic dans la liste, Échap est au canevas ; pas en Mode Masque (PhotoCraft #28386)
            if (event->key() == Qt::Key_Escape && !event->modifiers() && !tabbed_ && panel->session_ && !panel->session_->inQuickMask()) {
                event->accept();
                emit panel->escapePressed();
                return;
            }
            if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && !event->modifiers() &&
                panel->session_ && panel->session_->editingMask() && !panel->session_->doc().hasSelection()) {
                panel->deleteTarget();
                event->accept();
                return;
            }
            // Suppr et Retour arrière après un clic dans la liste : comme dans l'image, qui n'a pas le clavier (PhotoCraft #1534)
            if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && !(event->modifiers() & ~Qt::KeypadModifier) && !event->isAutoRepeat() && panel->session_) {
                event->accept();
                emit panel->deletePressed();
                return;
            }
            QListWidget::keyPressEvent(event);
        }
        // Alt + clic sur la ligne entre deux calques : le calque du dessus est écrêté sur celui du dessous, ou libéré
        bool clipsAt(const QMouseEvent* event)
        {
            const int row = event->button() == Qt::LeftButton && event->modifiers() == Qt::AltModifier ? panel->clipLineRow(event->position().toPoint()) : -1;
            if (row < 0) return false;
            const uint64_t uid = item(row)->data(kLayerUidRole).toULongLong();
            const QPointer<Session> session = panel->session_;
            const int count = session->doc().layerCount();
            emit session->aboutToPickLayer(uid); // un texte resté vide s'en va d'abord
            if (session && session->doc().layerCount() == count) panel->clicked(row, Click::ToggleClip);
            return true;
        }
        void mouseDoubleClickEvent(QMouseEvent* event) override
        {
            if (!clipsAt(event)) QListWidget::mouseDoubleClickEvent(event);
        }
        void mousePressEvent(QMouseEvent* event) override
        {
            tabbed_ = false;
            maskPress_ = vectorPress_ = QModelIndex();
            fxPress_ = {};
            if (clipsAt(event)) {
                pressed_ = 0;
                panel->updateLoadCursor(event->position().toPoint(), event->modifiers());
                return;
            }
            pressed_ = indexAt(event->position().toPoint()).data(kLayerUidRole).toULongLong(); // la liste peut se refaire avant le relâchement
            if (const QModelIndex row = indexAt(event->position().toPoint()); row.isValid() && event->button() == Qt::LeftButton && panel->session_ &&
                event->position().x() >= LayerDelegate::eyeEnd(visualRect(row), row)) {
                const uint64_t uid = row.data(kLayerUidRole).toULongLong();
                const QPointer<Session> session = panel->session_;
                const int count = session->doc().layerCount();
                emit session->aboutToPickLayer(uid);
                // Un texte resté vide est parti, sa ligne pas encore : le clic garde le calque qu'il visait
                if (session && session->doc().layerCount() != count) {
                    if (const int i = session->doc().indexOfUid(uid); i >= 0) session->setActiveLayer(i);
                    return;
                }
            }
            eyeRow_ = -1;
            eyesDropped_ = false;
            if (const QModelIndex row = indexAt(event->position().toPoint()); row.isValid() && event->button() == Qt::LeftButton && panel->session_ &&
                event->position().x() < LayerDelegate::eyeEnd(visualRect(row), row) && (!(event->modifiers() & Qt::AltModifier) || LayerDelegate::isEffect(row))) {
                eyeRow_ = row.row();
                eyeOn_ = !row.data(kVisibleRole).toBool();
                eyesPassed_ = {{eyeRow_, !eyeOn_}};
                panel->session_->beginEyeSweep();
                // Échap rend à chaque œil passé son état d'avant (PhotoCraft LayerToggle, Cancel), sans rien laisser dans l'historique
                eyeEscape_ = std::make_unique<EscapeWatch>([this] {
                    eyesDropped_ = true;
                    for (const auto& [passed, was] : eyesPassed_ | std::views::reverse)
                        if (QListWidgetItem* eye = item(passed); eye && eye->data(kVisibleRole).toBool() != was) eye->setData(kVisibleRole, was);
                    endEyes(true);
                });
            }
            if (const QModelIndex row = indexAt(event->position().toPoint()); event->button() == Qt::LeftButton && row.row() != panel->pickedFilterRow()) panel->pickFilter({});
            // Sur un autre membre de la sélection, seul un clic terminé doit écarter ses voisins.
            // Le glisser peut partir de n’importe lequel des calques sélectionnés.
            const QModelIndex at = indexAt(event->position().toPoint());
            const bool plain = event->button() == Qt::LeftButton && !(event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier));
            maskPress_ = QModelIndex();
            if (plain && at.isValid() && LayerDelegate::menuPartAt(visualRect(at), at, event->position().toPoint()) == MenuPart::Mask &&
                (!LayerDelegate::isMaskRow(at) || LayerDelegate::filterMaskBox(visualRect(at), at).contains(event->position().toPoint()))) {
                // Le masque a son propre glisser. Il ne doit jamais emporter la ligne de son propriétaire.
                pressedSelection = QModelIndex();
                maskPress_ = at;
                maskOrigin_ = event->position().toPoint();
                maskAlone_ = event->modifiers() & Qt::AltModifier;
                if (!maskAlone_) panel->clicked(at.row(), Click::MaskThumb);
                return;
            }
            // Le masque vectoriel : le clic reste celui de la vignette, seul le glisser est à lui
            vectorPress_ = QModelIndex();
            if (plain && at.isValid() && LayerDelegate::menuPartAt(visualRect(at), at, event->position().toPoint()) == MenuPart::VectorMask) {
                vectorPress_ = at;
                maskOrigin_ = event->position().toPoint();
            }
            const bool arrow = LayerDelegate::isGroup(at) && !LayerDelegate::isFrame(at) &&
                               LayerDelegate::arrowBox(visualRect(at), at).contains(event->position().toPoint());
            pressedSelection = plain && !arrow && at.data(kSelectedRole).toBool() && at.data(kEffectRole).toInt() == -1 ? at : QModelIndex();
            // Le nom cible les deux. La vignette choisie doit gagner sur currentRowChanged
            // qui, en changeant de ligne, active d'abord le cadre.
            std::optional<Session::FrameTarget> frame;
            if (plain && !pressedSelection.isValid() && LayerDelegate::isFrame(at)) {
                const QRect row = visualRect(at);
                const auto point = event->position().toPoint();
                if (LayerDelegate::frameBox(row, at, false).contains(point)) frame = Session::FrameTarget::Frame;
                else if (LayerDelegate::frameBox(row, at, true).contains(point)) frame = Session::FrameTarget::Content;
                else if (LayerDelegate::nameRect(row, at).contains(point)) frame = Session::FrameTarget::Both;
            }
            layerThumb = -1;
            // Le nom du calque déjà courant : currentRowChanged ne dira rien
            if (plain && at.isValid() && at == currentIndex() && at.data(kEffectRole).toInt() == -1 &&
                LayerDelegate::nameRect(visualRect(at), at).contains(event->position().toPoint()))
                panel->targetComposite(true);
            // Une ligne d'effet ou de filtre et l'icône fx ont leur propre glisser, vers un autre calque (PhotoCraft #1719, #4271)
            fxPress_ = {};
            if (const int code = at.data(kEffectRole).toInt(); plain && at.isValid() && !LayerDelegate::isMaskRow(at) &&
                event->position().x() >= LayerDelegate::eyeEnd(visualRect(at), at)) {
                const int fx = at.data(kFxRole).toInt();
                const bool badge = code == -1 && fx && LayerDelegate::fxBox(visualRect(at)).contains(event->position().toPoint());
                if (code != -1 || badge) fxPress_ = {at.data(kLayerUidRole).toULongLong(), badge ? (fx > 2 ? -3 : -2) : code, badge};
                maskOrigin_ = event->position().toPoint();
            }
            QListWidget::mousePressEvent(event);
            if (frame && panel->session_) {
                panel->session_->selectFrame(panel->layerIndexOfRow(at.row()), *frame);
                return;
            }
            // La sélection vient de changer. Terminer le clic avant un éventuel appui sur le masque.
            if (layerThumb >= 0) panel->clicked(layerThumb, Click::LayerThumb);
            else if (plain && !(event->modifiers() & Qt::AltModifier) && at.isValid() && at == currentIndex() &&
                     LayerDelegate::menuPartAt(visualRect(at), at, event->position().toPoint()) == MenuPart::Layer &&
                     LayerDelegate::nameRect(visualRect(at), at).contains(event->position().toPoint()))
                panel->fillNameClicked(panel->layerIndexOfRow(at.row()));
        }
        // Glisser le long des yeux : chaque ligne passée prend l'état donné à la première (PhotoCraft LayerColumn::Visibility)
        void sweepEyes(QPoint pos)
        {
            const QModelIndex at = indexAt({viewport()->rect().center().x(), std::clamp(pos.y(), 0, viewport()->height() - 1)});
            const int to = at.isValid() ? at.row() : pos.y() < 0 ? 0 : count() - 1;
            while (eyeRow_ != to && eyeRow_ < count() && panel->session_) {
                eyeRow_ += to > eyeRow_ ? 1 : -1;
                if (QListWidgetItem* row = item(eyeRow_); row && row->data(kVisibleRole).toBool() != eyeOn_) {
                    eyesPassed_.emplace_back(eyeRow_, !eyeOn_);
                    row->setData(kVisibleRole, eyeOn_);
                }
            }
        }
        void endEyes(bool dropped = false)
        {
            eyeEscape_.reset();
            if (std::exchange(eyeRow_, -1) < 0 || !panel->session_) return;
            // L'œil d'un filtre dynamique attend la fin de l'événement : il compte encore
            QTimer::singleShot(0, panel->session_, [s = panel->session_.data(), dropped] { dropped ? s->dropEyeSweep() : s->endEyeSweep(); });
        }
        void mouseMoveEvent(QMouseEvent* event) override
        {
            if (eyeRow_ >= 0) {
                if (event->buttons() & Qt::LeftButton) return sweepEyes(event->position().toPoint());
                endEyes();
            }
            if (eyesDropped_ && event->buttons() & Qt::LeftButton) return; // jusqu'au relâchement, plus rien
            if (fxPress_.uid && event->buttons() & Qt::LeftButton) {
                if ((event->position().toPoint() - maskOrigin_).manhattanLength() < QApplication::startDragDistance()) return;
                const FxPress fx = std::exchange(fxPress_, {});
                if (fx.badge) panel->toggleFxList(fx.uid); // l'appui avait ouvert ou fermé la liste
                setState(NoState);
                auto* drag = new QDrag(this);
                auto* data = new QMimeData;
                data->setData(QLatin1String(kFxMime), QByteArray::number(qulonglong(fx.uid)) + ' ' + QByteArray::number(fx.code));
                drag->setMimeData(data);
                drag->exec(Qt::CopyAction);
                mark_ = {};
                viewport()->update();
                return;
            }
            const bool vector = vectorPress_.isValid();
            if ((!maskPress_.isValid() && !vector) || !(event->buttons() & Qt::LeftButton)) return QListWidget::mouseMoveEvent(event);
            if ((event->position().toPoint() - maskOrigin_).manhattanLength() < QApplication::startDragDistance()) return;
            const QModelIndex source = vector ? vectorPress_ : maskPress_;
            maskPress_ = vectorPress_ = QModelIndex();
            if (!vector && maskAlone_) panel->clicked(source.row(), Click::MaskThumb);
            auto* drag = new QDrag(this);
            auto* data = new QMimeData;
            data->setData(QLatin1String(vector ? kVectorMaskMime : kMaskMime), QByteArray::number(source.data(kLayerUidRole).toULongLong()));
            drag->setMimeData(data);
            drag->setPixmap(source.data(vector ? kVMaskRole : LayerDelegate::isMaskRow(source) ? kFilterMaskRole : kMaskRole).value<QPixmap>());
            drag->setHotSpot(drag->pixmap().rect().center());
            maskFrom_ = LayerDelegate::isMaskRow(source) ? -1 : panel->layerIndexOfRow(source.row()); // le masque filtrant ne va que sur la corbeille
            const uint64_t uid = source.data(kLayerUidRole).toULongLong();
            const auto done = drag->exec(Qt::CopyAction);
            maskFrom_ = -1;
            // Lâché sur une ligne qui ne le prend pas ; Échap garde le bouton enfoncé
            if (done == Qt::IgnoreAction && !(QGuiApplication::mouseButtons() & Qt::LeftButton) && indexAt(viewport()->mapFromGlobal(QCursor::pos())).isValid())
                panel->maskReleased(uid);
        }
        // Le calque sous un masque glissé, s'il le prend ; -1 sinon
        int maskTarget(const QDropEvent* event) const
        {
            const bool vector = event->mimeData()->hasFormat(QLatin1String(kVectorMaskMime));
            if (event->source() != this || maskFrom_ < 0 || !panel->session_ || (!vector && !event->mimeData()->hasFormat(QLatin1String(kMaskMime)))) return -1;
            const QModelIndex at = indexAt(event->position().toPoint());
            const int to = at.isValid() ? panel->layerIndexOfRow(at.row()) : -1;
            return panel->session_->maskDrop(vector, maskFrom_, to, event->modifiers() & Qt::AltModifier) == Session::MaskDrop::Refused ? -1 : to;
        }
        void mouseReleaseEvent(QMouseEvent* event) override
        {
            vectorPress_ = QModelIndex();
            fxPress_ = {};
            if (event->button() == Qt::LeftButton) endEyes();
            if (maskPress_.isValid() && event->button() == Qt::LeftButton) {
                if (maskAlone_ && maskPress_ == indexAt(event->position().toPoint())) panel->clicked(maskPress_.row(), Click::MaskAlone);
                maskPress_ = QModelIndex();
                return;
            }
            QListWidget::mouseReleaseEvent(event);
            pressedSelection = QModelIndex();
            const QPoint pos = event->position().toPoint();
            const QModelIndex at = indexAt(pos);
            const uint64_t uid = std::exchange(pressed_, 0);
            if (!panel->session_ || !uid || event->button() != Qt::LeftButton || (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) || !at.isValid() ||
                at.data(kLayerUidRole).toULongLong() != uid || at.data(kEffectRole).toInt() != -1 ||
                !(LayerDelegate::nameRect(visualRect(at), at).contains(pos) || LayerDelegate::layerBox(visualRect(at), at).contains(pos))) return;
            // Un clic sur un calque choisi parmi d'autres le garde seul, même s'il est déjà l'actif
            auto& doc = panel->session_->doc();
            if (const int i = panel->layerIndexOfRow(at.row()); i >= 0 && doc.selectedLayers().size() > 1 && doc.active() == i) {
                const auto before = recorder::picked(doc);
                panel->session_->setLayerSelection({}, i);
                recorder::selection(panel->session_->doc(), before);
            }
            // Le plan de travail choisi seul (PhotoCraft #19671)
            if (!event->modifiers() && at.data(kArtboardRole).toBool() && panel->session_->doc().selectedLayers().size() == 1) emit panel->artboardRowClicked();
        }
        void startDrag(Qt::DropActions actions) override
        {
            pressedSelection = QModelIndex();
            pressed_ = 0;
            QListWidget::startDrag(actions);
            panel->clearDropPreview();
            mark_ = {};
            viewport()->update();
        }
        void paintEvent(QPaintEvent* event) override
        {
            QListWidget::paintEvent(event);
            if (!isEnabled()) return;
            if (!mark_.isEmpty()) {
                QPainter p(viewport());
                p.setPen(QPen(palette().highlight(), 2));
                if (mark_.height() > 1) p.drawRect(mark_.adjusted(1, 1, -1, -1));
                else {
                    p.drawLine(mark_.topLeft(), mark_.topRight());
                    p.drawLine(mark_.topLeft() - QPoint(0, 3), mark_.topLeft() + QPoint(0, 3));
                }
            } else if (!count()) {
                QPainter p(viewport());
                p.setPen(QColor(190, 190, 190));
                p.drawText(viewport()->rect().adjusted(6, 8, -6, -8), Qt::AlignHCenter | Qt::TextWordWrap, emptyMessage);
            }
        }
        void dragMoveEvent(QDragMoveEvent* event) override
        {
            QListWidget::dragMoveEvent(event); // notamment le défilement automatique
            const bool layers = event->source() == this && event->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime));
            mark_ = layers ? panel->previewDrop(currentRow(), event->position().toPoint(), event->modifiers() & Qt::AltModifier) : QRect();
            if (maskTarget(event) >= 0) {
                mark_ = visualRect(indexAt(event->position().toPoint()));
                event->setDropAction(Qt::CopyAction);
            }
            if (const auto fx = fxOf(event)) {
                mark_ = panel->fxDropMark(fx->first, fx->second, event->position().toPoint());
                event->setDropAction(Qt::CopyAction);
            }
            if (!mark_.isEmpty()) event->accept();
            viewport()->update();
        }
        void dragLeaveEvent(QDragLeaveEvent* event) override
        {
            mark_ = {};
            panel->clearDropPreview();
            QListWidget::dragLeaveEvent(event);
            viewport()->update();
        }
        void dropEvent(QDropEvent* event) override
        {
            mark_ = {};
            viewport()->update();
            if (const int to = maskTarget(event); to >= 0) {
                event->setDropAction(Qt::CopyAction);
                event->accept();
                // La question vient une fois le glisser terminé
                const auto uid = [this](int i) { return panel->session_->doc().layer(i).uid; };
                QTimer::singleShot(0, panel, [panel = panel, owner = panel->session_, a = uid(maskFrom_), b = uid(to), vector = event->mimeData()->hasFormat(QLatin1String(kVectorMaskMime)),
                                              copy = bool(event->modifiers() & Qt::AltModifier)] {
                    if (owner && owner == panel->session_) panel->dropMask(owner->doc().indexOfUid(a), owner->doc().indexOfUid(b), vector, copy);
                });
                return;
            }
            if (const auto fx = fxOf(event)) {
                event->setDropAction(Qt::CopyAction);
                event->accept();
                QTimer::singleShot(0, panel, [panel = panel, owner = panel->session_, fx = *fx, pos = event->position().toPoint(), copy = bool(event->modifiers() & Qt::AltModifier)] {
                    if (owner && owner == panel->session_) panel->dropFx(fx.first, fx.second, pos, copy);
                });
                return;
            }
            if (event->source() == this && event->mimeData()->hasFormat(QLatin1String(LayersPanel::kLayersMime))) {
                panel->dropLayers(currentRow(), event->position().toPoint(), event->modifiers() & Qt::AltModifier);
                QDragLeaveEvent leave;
                QListWidget::dragLeaveEvent(&leave);
                // En mode InternalMove, Qt remplace CopyAction par MoveAction, retire la ligne source
                // et active sa voisine. La session a déjà tout déplacé, il ne reste rien à faire à la vue.
                event->setDropAction(Qt::IgnoreAction);
                event->accept();
                return;
            }
            QListWidget::dropEvent(event);
        }
        int eyeRow_ = -1; // dernière ligne passée par un glisser sur les yeux
        bool eyeOn_ = false, eyesDropped_ = false;
        std::vector<std::pair<int, bool>> eyesPassed_; // les lignes changées et leur état d'avant
        std::unique_ptr<EscapeWatch> eyeEscape_;
        struct FxPress {
            uint64_t uid = 0;
            int code = 0;
            bool badge = false;
        } fxPress_;
        std::optional<std::pair<uint64_t, int>> fxOf(const QDropEvent* event) const
        {
            return event->source() == this && panel->session_ ? fxDragged(event->mimeData()) : std::nullopt;
        }
        QRect mark_;
        // Un autre document reçoit le glisser grâce au type kLayersMime.
        QMimeData* mimeData(const QList<QListWidgetItem*>& items) const override
        {
            QMimeData* m = QListWidget::mimeData(items);
            if (m) m->setData(QLatin1String(LayersPanel::kLayersMime), {});
            return m;
        }
    };
    auto* layers = new LayerList;
    layers->panel = this;
    layers->emptyMessage = tr("Aucun calque ne correspond au filtre.");
    list_ = layers;
    stopEyes_ = [layers] { layers->stopEyes(); };
    // Les actions des vignettes passent après le changement de calque actif que le clic provoque, dans le document cliqué
    list_->setItemDelegate(new LayerDelegate(list_, [this, layers](int row, Click what, Qt::KeyboardModifiers mods) {
        if (what == Click::LayerThumb) layers->layerThumb = row;
        else QTimer::singleShot(0, this, [this, owner = session_, row, what, mods] {
                if (owner == session_) clicked(row, what, mods);
            });
    }));
    list_->setEditTriggers(QAbstractItemView::DoubleClicked);
    list_->setDragDropMode(QAbstractItemView::InternalMove);
    list_->setDropIndicatorShown(false);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setStyleSheet(QStringLiteral("QListWidget { background: #323232; border: none; }"));
    root->addWidget(list_, 1);
    cropRows_ = new QListWidget;
    cropRows_->setObjectName(QStringLiteral("cropPreviewRows"));
    cropRows_->setFocusPolicy(Qt::NoFocus);
    cropRows_->setSelectionMode(QAbstractItemView::NoSelection);
    cropRows_->setItemDelegate(new LayerDelegate(cropRows_, [](int, Click, Qt::KeyboardModifiers) {}));
    cropRows_->hide();
    root->addWidget(cropRows_, 1);
    list_->setMouseTracking(true);
    list_->viewport()->installEventFilter(this);
    connect(list_, &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
        const int row = list_->row(item);
        emit layerHovered(row >= 0 && row < static_cast<int>(rows_.size()) ? rows_[static_cast<size_t>(row)] : -1);
    });
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        if (!session_) return;
        const QPoint global = list_->viewport()->mapToGlobal(pos);
        const QModelIndex index = list_->indexAt(pos);
        if (!index.isValid()) {
            emit contextMenuRequested(-1, MenuPart::Empty, global);
            return;
        }
        const QRect r = list_->visualRect(index);
        if (pos.x() < r.left() + kEyeWidth && index.data(kEffectRole).toInt() == -1) return; // l'œil : menu des couleurs
        const int i = layerIndexOfRow(index.row());
        if (const int code = index.data(kEffectRole).toInt(); code == -3 || code <= -10) {
            session_->setActiveLayer(i);
            smartFilterMenu(i, code, global);
            return;
        }
        // Comme dans Photoshop : un calque hors de la sélection devient le calque actif, une sélection de plusieurs
        // calques qui le contient reste
        if (!session_->doc().isSelected(i)) session_->setActiveLayer(i);
        // Masques composés : le menu agit sur le masque visé
        if (i == session_->doc().activeOrNone() && session_->hasMask() && session_->doc().layer(i).mask->count() > 1 &&
            LayerDelegate::menuPartAt(r, index, pos) == MenuPart::Mask)
            session_->chooseMask(LayerDelegate::isMaskRow(index) ? index.data(kEffectRole).toInt() - kMaskRowBase : 0);
        if (index.data(kEffectRole).toInt() == -1 && LayerDelegate::isGroup(index) && !LayerDelegate::isFrame(index) &&
            LayerDelegate::arrowBox(r, index).contains(pos) && !listsClosedContents()) {
            const auto& doc = session_->doc();
            const auto uid = doc.layer(i).uid;
            const bool open = doc.layer(i).expanded;
            const bool otherClosed = std::any_of(doc.layers().begin(), doc.layers().end(), [uid](const img::Layer& l) {
                return l.group && !l.frame && l.uid != uid && !l.expanded;
            });
            QMenu menu(this);
            auto* one = menu.addAction(open ? tr("Fermer ce groupe") : tr("Ouvrir ce groupe"));
            auto* others = menu.addAction(otherClosed ? tr("Ouvrir les autres groupes") : tr("Fermer tous les autres groupes"));
            auto* choice = menu.exec(global);
            if (!session_ || i >= session_->doc().layerCount() || session_->doc().layer(i).uid != uid) return;
            if (choice == one) session_->setGroupExpanded(i, !open);
            else if (choice == others) session_->setGroupExpanded(i, otherClosed, Session::GroupScope::Others);
            return;
        }
        // Un calque masqué, verrouillé ou écrêté qui n'est pas de pixels, un cadre et un plan de travail ouvrent le menu du calque
        // sur leur vignette aussi. Sans vignettes, le signe est le seul chemin vers leurs tailles (PhotoCraft #16777, #23461)
        MenuPart part = LayerDelegate::menuPartAt(r, index, pos);
        if (part == MenuPart::Thumbnail) {
            const img::Layer& l = session_->doc().layer(i);
            const bool pixels = l.hasPixels() && !l.group && !l.text && !l.shape && !l.fill && !l.smart && !l.isAdjustment();
            const uint32_t own = l.background ? img::LockTransparency | img::LockPosition : 0; // les verrous de l'arrière-plan sont les siens
            const bool plain = l.visible && !l.clipped && !(l.locks & ~own);
            if (l.frame || l.artboard || (!plain && (!pixels || l.background) && thumbnailSize_ != ThumbnailSize::None)) part = MenuPart::Layer;
        }
        emit contextMenuRequested(i, part, global);
    });

    // Boutons du bas, dans l'ordre de Photoshop
    footer_ = new QWidget;
    auto* foot = footLine_ = new QHBoxLayout(footer_);
    foot->setContentsMargins(6, 2, 6, 4);
    foot->addStretch();
    link_ = smallButton("link", tr("Lier les calques"), true);
    link_->setObjectName(QStringLiteral("linkLayers"));
    foot->addWidget(link_);
    auto* fx = fx_ = new QToolButton;
    fx->setText(QStringLiteral("fx"));
    fx->setToolTip(tr("Ajouter un style de calque"));
    fx->setObjectName(QStringLiteral("addStyle"));
    fx->setAutoRaise(true);
    fx->setPopupMode(QToolButton::InstantPopup);
    foot->addWidget(fx);
    QToolButton* addMask = addMask_ = smallButton("circle-dot", tr("Ajouter un masque de fusion"), true);
    foot->addWidget(addMask);
    addAdjustment_ = smallButton("contrast", tr("Créer un calque de remplissage ou de réglage"), true);
    addAdjustment_->setPopupMode(QToolButton::InstantPopup);
    foot->addWidget(addAdjustment_);
    for (QToolButton* b : {fx_, addAdjustment_}) { // le clic droit ouvre aussi leur menu (PhotoCraft #1680)
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(b, &QWidget::customContextMenuRequested, b, &QToolButton::showMenu);
    }
    QToolButton* addGroup = smallButton("folder", tr("Créer un groupe"), true);
    foot->addWidget(addGroup);
    QToolButton* add = smallButton("square-plus", tr("Créer un calque"), true);
    QToolButton* remove = smallButton("trash-2", tr("Supprimer le calque"), true);
    foot->addWidget(add);
    foot->addWidget(remove);
    root->addWidget(footer_);
    footGap_ = foot->spacing();
    int locks = lockLabel_->sizeHint().width() + lockRow->spacing();
    for (const QToolButton* b : locks_) locks += b->sizeHint().width();
    setMinimumWidth(std::max(kLeastWidth, locks + 12));

    opacityCommit_ = new QTimer(this);
    opacityCommit_->setSingleShot(true);
    opacityCommit_->setInterval(400);

    // Ajouter un masque : il fait apparaître la sélection s'il y en a une, sinon tout ; Alt : il masque
    connect(addMask, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        const bool alt = QGuiApplication::keyboardModifiers() & Qt::AltModifier, selected = session_->doc().hasSelection();
        // Déjà masqué : un masque vectoriel, du tracé choisi s'il y en a un (PhotoCraft #2075, #4728)
        if (session_->hasMask()) {
            const bool path = session_->chosenPath() >= 0;
            if (!session_->addVectorMask(path ? (alt ? 3 : 2) : (alt ? 1 : 0))) return;
            if (path) recorder::command("layer.vectorMask.currentPath", alt ? std::vector<std::string>{"s:hide"} : std::vector<std::string>{});
            else recorder::command(alt ? "layer.vectorMask.hideAll" : "layer.vectorMask.revealAll");
            return;
        }
        using K = Session::MaskKind;
        session_->addMask(selected ? (alt ? K::HideSelection : K::RevealSelection) : (alt ? K::HideAll : K::RevealAll));
        recorder::command(selected ? (alt ? "layer.layerMask.hideSelection" : "layer.layerMask.revealSelection") : (alt ? "layer.layerMask.hideAll" : "layer.layerMask.revealAll"));
    });
    // Chaque bouton de verrou change un bit de tous les calques sélectionnés, comme Photoshop
    for (size_t k = 0; k < std::size(locks_); ++k)
        connect(locks_[k], &QToolButton::clicked, this, [this, k](bool on) {
            if (!session_ || !session_->doc().activeLayer()) return;
            const bool board = session_->doc().activeLayer()->artboard.has_value();
            session_->setSelectedLock(kLockBits[k], on);
            {
                const QSignalBlocker same(locks_[k]); // refusé (la transparence sous les pixels verrouillés) : le bouton ne reste pas enfoncé
                locks_[k]->setChecked(session_->doc().activeLayer()->locks & (kLockBits[k] | img::LockAll));
            }
            recorder::add({.kind = recorder::Kind::Lock, .v = {double(kLockBits[k]), on ? double(kLockBits[k]) : 0}});
            if (board) emit artboardLockClicked(); // #18158, seulement depuis les boutons du panneau
        });
    connect(link_, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        const bool on = !session_->selectedLayersLinked();
        if (session_->linkLayers(on)) recorder::add({.kind = recorder::Kind::LinkState, .v = {double(on)}});
    });
    // Un calque déposé sur un bouton : le dupliquer (Alt : par sa boîte), le mettre dans un groupe, le supprimer
    for (QToolButton* b : {add, addGroup, remove}) b->setAcceptDrops(true);
    for (auto* b : footer_->findChildren<QAbstractButton*>()) b->installEventFilter(this);
    add->setObjectName(QStringLiteral("newLayerButton"));
    addGroup->setObjectName(QStringLiteral("newGroupButton"));
    remove->setObjectName(QStringLiteral("deleteLayerButton"));
    connect(add, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        // Alt + clic : la boîte Nouveau calque, comme dans Photoshop ; dans un mode sans calques, elle dit pourquoi elle refuse
        if ((QGuiApplication::keyboardModifiers() & Qt::AltModifier) || !session_->layerModeRefusal().isEmpty()) emit newLayerDialog();
        else {
            // Ctrl + clic : sous le calque actif, au-dessus de l'arrière-plan (PhotoCraft #4475)
            const bool below = QGuiApplication::keyboardModifiers() & Qt::ControlModifier;
            session_->addLayer(below);
            if (below) recorder::command("layer.new.layer", {img::atn::kGroupBelow}, true);
            else recorder::command("layer.new.layer", {img::atn::value({.kind = recorder::Kind::NewLayer, .v = {double(img::BlendMode::Normal), 100}})}, true);
        }
    });
    connect(addGroup, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        // PhotoCraft (layers_events.rs) : plusieurs calques choisis, ou Maj, les associe ; sinon un groupe vide au-dessus du
        // calque, au-dessous avec Ctrl. Alt ouvre la boîte : d'après des calques, aussi pour un seul (#14717), sauf
        // l'arrière-plan et un plan de travail, qui n'entrent pas dans un groupe
        const Qt::KeyboardModifiers mods = QGuiApplication::keyboardModifiers();
        const img::Document& doc = session_->doc();
        const img::Layer* active = doc.activeLayer();
        const bool groups = active && ((mods & Qt::ShiftModifier) || doc.selectedLayers().size() > 1);
        if (mods & Qt::AltModifier) emit newGroupDialog(groups || (active && !active->background && !active->artboard));
        else if (groups && !(mods & Qt::ControlModifier)) {
            if (session_->groupSelected(session_->nextGroupName(), img::BlendMode::PassThrough, 100, false, true)) recorder::command("layer.groupLayers");
        } else {
            const bool below = mods & Qt::ControlModifier;
            session_->newGroup(session_->nextGroupName(), img::BlendMode::PassThrough, 100, below);
            recorder::command("layer.new.group", below ? std::vector<std::string>{img::atn::kGroupBelow} : std::vector<std::string>{}, true);
        }
    });
    connect(remove, &QToolButton::clicked, this, &LayersPanel::deleteTarget);
    connect(list_, &QListWidget::currentRowChanged, this, [this, layers](int row) {
        if (!session_ || row < 0) return;
        const int i = layerIndexOfRow(row);
        if (i < 0 || i >= session_->doc().layerCount()) return;
        const auto before = recorder::picked(session_->doc());
        const bool kept = layers->pressedSelection.row() == row && session_->doc().isSelected(i);
        targetComposite(kept || session_->doc().selectedLayers() == std::vector<int>{i});
        if (kept) session_->setLayerSelection(session_->doc().selectedLayers(), i);
        else session_->setActiveLayer(i);
        recorder::selection(session_->doc(), before);
    });
    connect(list_, &QListWidget::clicked, this, [this, layers](const QModelIndex& index) {
        if (!session_ || index != layers->pressedSelection || index != list_->currentIndex()) return;
        const auto before = recorder::picked(session_->doc());
        session_->setLayerSelection({}, layerIndexOfRow(index.row()));
        recorder::selection(session_->doc(), before);
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!session_) return;
        const int row = list_->row(item);
        const int i = layerIndexOfRow(row);
        if (const int effect = effects_[static_cast<size_t>(row)]; effect == -3 || effect <= -10) { // œil d'un filtre dynamique, ou de tous
            const bool on = item->data(kVisibleRole).toBool();
            const int k = effect == -3 ? -1 : -10 - effect;
            QTimer::singleShot(0, this, [this, owner = session_, i, k, on] { // pas pendant la mise à jour de la ligne
                if (!session_ || owner != session_ || i >= session_->doc().layerCount() || !session_->doc().layer(i).smart) return;
                const img::Document& doc = session_->doc();
                const Session::Later later(session_);
                bool done = false;
                if (k < 0) {
                    if (doc.layer(i).smart->filtersEnabled != on)
                        done = session_->editSmartFilters(i, Session::filtersEyeLabel(on),
                                                          [on](img::SmartObject& sm) { sm.filtersEnabled = on; });
                } else if (k < static_cast<int>(doc.layer(i).smart->filters.size())) {
                    done = session_->editSmartFilters(i, Session::filterEyeLabel(doc.layer(i).smart->filters[static_cast<size_t>(k)], on),
                                                      [k, on](img::SmartObject& sm) { sm.filters[static_cast<size_t>(k)].visible = on; });
                }
                if (done) recordFilterEye(doc, i, k, on);
            });
            return;
        }
        if (const int effect = effects_[static_cast<size_t>(row)]; effect >= kMaskRowBase) { // œil d'un masque composé
            const bool on = item->data(kVisibleRole).toBool();
            QTimer::singleShot(0, this, [this, owner = session_, i, k = effect - kMaskRowBase, on] {
                if (owner != session_) return;
                if (session_ && i < session_->doc().layerCount()) session_->setMaskEnabled(on, i, k);
                if (session_ && i == session_->doc().activeOrNone()) recorder::maskEdit(recorder::Op::MaskEnabled, on, k);
            });
            return;
        }
        if (const int effect = effects_[static_cast<size_t>(row)]; effect != -1) { // œil d'un effet, ou de tous (« Effets »)
            const bool shown = item->data(kVisibleRole).toBool();
            if (!session_->setEffectVisible(i, effect == -2 ? -1 : effect, shown)) return;
            // L'effet par son genre et son rang parmi ceux de ce genre
            const img::Document& doc = session_->doc();
            int kind = -1, rank = 0;
            if (effect >= 0) {
                const auto& items = doc.layer(i).style->items;
                kind = static_cast<int>(items[static_cast<size_t>(effect)].kind);
                for (int k = 0; k < effect; ++k) rank += static_cast<int>(items[static_cast<size_t>(k)].kind) == kind;
            }
            recorder::add({.kind = recorder::Kind::EffectVisible, .v = {double(kind), double(rank), double(shown), double(recorder::ordinal(doc, i))}, .text = i == doc.activeOrNone() ? std::string() : doc.layer(i).name});
            return;
        }
        const bool visible = item->data(kVisibleRole).toBool();
        const QString name = item->text();
        const img::Document& doc = session_->doc();
        const bool toggled = doc.layer(i).visible != visible;
        const recorder::Op shown{.kind = recorder::Kind::ShowLayer, .v = {double(visible), double(recorder::ordinal(doc, i))}, .text = doc.layer(i).name};
        session_->setLayerVisible(i, visible);
        if (toggled) recorder::add(shown);
        const std::string old = doc.layer(i).name;
        const auto target = recorder::layer(doc, i);
        session_->renameLayer(i, name);
        if (doc.layer(i).name == old) return;
        if (i != doc.activeOrNone()) recorder::add(target);
        recorder::add({.kind = recorder::Kind::SetLayer, .v = {-1, -1}, .text = doc.layer(i).name});
    });
    // Les déplacements demandés directement au modèle n’ont pas de position de pointeur.
    connect(list_->model(), &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex&, int start, int, const QModelIndex&, int dest) {
        if (session_) dropped(start, dest > start ? dest - 1 : dest);
    });
    // Le mode survolé, ou atteint au clavier, se montre tant que la liste est ouverte (PhotoCraft #22767)
    blendPopup_ = blend_->view()->window();
    blendPopup_->installEventFilter(this);
    connect(blend_, &QComboBox::highlighted, this, [this](int index) {
        if (session_ && blend_->view()->isVisible()) session_->previewBlend(static_cast<img::BlendMode>(blend_->itemData(index).toInt()));
    });
    connect(blend_, &QComboBox::activated, this, [this](int index) {
        if (!session_) return;
        const int mode = blend_->itemData(index).toInt();
        session_->setSelectedBlend(static_cast<img::BlendMode>(mode));
        recorder::add({.kind = recorder::Kind::SetLayer, .v = {-1, double(mode)}});
    });
    connect(opacity_, &QSpinBox::valueChanged, this, [this](int v) {
        if (!session_) return;
        session_->setSelectedOpacity(v);
        opacityCommit_->start();
        levelTyped_ = opacity_->hasFocus() && !ValueScrub::current();
        recorder::add({.kind = recorder::Kind::SetLayer, .v = {double(v), -1}}, recorder::Merge::Replace);
    });
    connect(opacityCommit_, &QTimer::timeout, this, [this] {
        if (session_) session_->commitLayerOpacity(levelTyped_);
    });
    fillCommit_ = new QTimer(this);
    fillCommit_->setSingleShot(true);
    fillCommit_->setInterval(400);
    connect(fill_, &QSpinBox::valueChanged, this, [this](int v) {
        if (!session_) return;
        session_->setSelectedFillOpacity(v);
        fillCommit_->start();
        levelTyped_ = fill_->hasFocus() && !ValueScrub::current();
        recorder::add({.kind = recorder::Kind::LayerFill, .v = {double(v)}}, recorder::Merge::Replace);
    });
    connect(fillCommit_, &QTimer::timeout, this, [this] {
        if (session_) session_->commitLayerFillOpacity(levelTyped_);
    });
    for (QSpinBox* field : {opacity_, fill_}) {
        field->setKeyboardTracking(false); // une valeur tapée compte entière, à Entrée, à Tab ou en quittant le champ (PhotoCraft #19890)
        field->installEventFilter(this);
    }
    rebuild();
    widenFields(this);
}

// Une valeur tapée, ou dont l'état d'historique est encore attendu, va au document où elle a été donnée
void LayersPanel::keepTyped()
{
    if (!session_) return;
    for (QSpinBox* field : {opacity_, fill_}) {
        if (field->hasFocus()) field->interpretText();
        QTimer* late = field == opacity_ ? opacityCommit_ : fillCommit_;
        if (!late->isActive()) continue;
        late->stop();
        field == opacity_ ? session_->commitLayerOpacity() : session_->commitLayerFillOpacity();
    }
}

void LayersPanel::typeOpacity(int percent, bool fill)
{
    QSpinBox* field = fill ? fill_ : opacity_;
    if (field->value() != percent) return field->setValue(percent);
    emit field->valueChanged(percent); // plusieurs calques choisis : les autres peuvent différer
}

// L'œil d'un filtre dynamique, ou de tous (−1), dans une action
void LayersPanel::recordFilterEye(const img::Document& doc, int layer, int filter, bool on)
{
    recorder::add({.kind = recorder::Kind::FilterVisible, .v = {double(filter), 0, double(on), double(recorder::ordinal(doc, layer))}, .text = layer == doc.activeOrNone() ? std::string() : doc.layer(layer).name});
}

int LayersPanel::layerIndexOfRow(int row) const
{
    return row >= 0 && row < static_cast<int>(rows_.size()) ? rows_[static_cast<size_t>(row)] : -1;
}

// ---------------------------------------------------------------- filtre

void LayersPanel::setFilter(Filter f)
{
    filterKind_->setCurrentIndex(int(f));
}

LayersPanel::Filter LayersPanel::filter() const
{
    return static_cast<Filter>(filterKind_->currentIndex());
}

void LayersPanel::setFilterOn(bool on)
{
    if (filterOn_ == on) return;
    filterOn_ = on;
    captureIsolation();
    const QSignalBlocker b(filterSwitch_);
    filterSwitch_->setChecked(on);
    filterSwitch_->setIcon(icons::get(on ? QStringLiteral("toggle-right") : QStringLiteral("toggle-left")));
    filterPages_->setEnabled(on);
    rebuild();
}

QComboBox* LayersPanel::filterValue(Filter f) const
{
    switch (f) {
    case Filter::Effect: return effectFilter_;
    case Filter::Mode: return modeFilter_;
    case Filter::Attribute: return attributeFilter_;
    case Filter::Color: return colorFilter_;
    default: return nullptr;
    }
}

bool LayersPanel::filtering() const
{
    if (!filterOn_) return false;
    switch (filter()) {
    case Filter::Kind: return std::any_of(std::begin(kindButtons_), std::end(kindButtons_), [](QToolButton* b) { return b && b->isChecked(); });
    case Filter::Name: return !nameFilter_->text().trimmed().isEmpty();
    case Filter::SmartObject: return std::any_of(std::begin(smartButtons_), std::end(smartButtons_), [](QToolButton* b) { return b && b->isChecked(); });
    default: return true;
    }
}

bool LayersPanel::listsClosedContents() const
{
    return filtering() && filter() != Filter::Artboard && filter() != Filter::Group;
}

std::vector<bool> LayersPanel::filterMatches() const
{
    const img::Document& doc = shownDoc();
    std::vector<bool> matches(static_cast<size_t>(doc.layerCount()));
    const bool boards = filter() == Filter::Artboard;
    if (!boards && filter() != Filter::Group) {
        for (int i = 0; i < doc.layerCount(); ++i) matches[static_cast<size_t>(i)] = passes(i);
        return matches;
    }

    // Chaque sous-arbre occupe un intervalle contigu. En le traitant d'un bloc, on retient
    // son groupe ou plan le plus extérieur, sans remonter les parents pour chaque ligne.
    bool found = false;
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const auto& l = doc.layer(i);
        const bool holder = boards ? l.artboard.has_value() : l.group && !l.artboard && !l.frame;
        if (!holder) {
            if (boards && doc.isSelected(i)) { // un calque sélectionné hors de tout plan montre toute la pile
                found = false;
                break;
            }
            continue;
        }
        const int first = doc.subtreeStart(i);
        bool show = !boards;
        for (int k = first; !show && k <= i; ++k) show = doc.isSelected(k);
        if (show) {
            found = true;
            std::fill(matches.begin() + first, matches.begin() + i + 1, true);
        }
        i = first;
    }
    if (boards && !found) std::fill(matches.begin(), matches.end(), true);
    return matches;
}

bool LayersPanel::passes(int i) const
{
    const img::Document& doc = shownDoc();
    const img::Layer& l = doc.layer(i);
    switch (filter()) {
    case Filter::Kind: {
        // Un calque passe s'il est d'un des types cochés ; un groupe ne passe jamais. Un fond non plus, sauf la couleur unie qu'un
        // masque vectoriel découpe : une forme (PhotoCraft #10878)
        const bool smart = l.smart || img::psd::cachedSmartSource(l) != img::psd::SmartSource::None;
        const bool kind[5] = {l.hasPixels() && !l.text && !l.shape && !smart, l.adjustment != nullptr || l.filterLayer != nullptr,
                              l.text != nullptr, l.shape || (l.fill && l.fill->kind == img::FillContent::Kind::Solid && l.vmask), smart};
        for (int k = 0; k < 5; ++k)
            if (kindButtons_[k]->isChecked() && kind[k] && !l.group) return true;
        return false;
    }
    case Filter::Name: return QString::fromStdString(l.name).contains(nameFilter_->text(), Qt::CaseInsensitive); // les espaces comptent (PhotoCraft #27829)
    case Filter::Effect: {
        if (!l.style) return false;
        // Seulement un effet activé ; Incrustation prend couleur, dégradé et motif (PhotoCraft #10880)
        const img::FxKind kind = kFilteredEffects[static_cast<size_t>(std::max(0, effectFilter_->currentIndex()))];
        return std::ranges::any_of(l.style->items, [&](const img::Effect& e) {
            const bool overlay = e.kind == img::FxKind::GradientOverlay || e.kind == img::FxKind::PatternOverlay;
            return e.enabled && (overlay ? img::FxKind::ColorOverlay : e.kind) == kind;
        });
    }
    case Filter::Mode: return int(l.blend) == modeFilter_->currentData().toInt();
    case Filter::Attribute: {
        const int choice = attributeFilter_->currentIndex();
        const auto has = [&] {
            switch (choice % 9) {
            // Un calque compte aussi comme son groupe : masqué ou verrouillé avec lui (PhotoCraft #27784, #27807)
            case 0: return doc.shown(i);
            case 1: return l.allLocks() != 0 || l.background;
            case 2:
                if (l.text) // un texte vide ou fait de blancs seuls (PhotoCraft #27847)
                    return QString::fromStdString(l.text->text).trimmed().isEmpty();
                return l.hasPixels() && !l.shape && !l.smart && img::psd::cachedSmartSource(l) == img::psd::SmartSource::None
                       && img::contentBounds(l).empty();
            case 3: return l.link != 0;
            case 4: return l.clipped;
            case 5: return l.mask.has_value();
            case 6: return l.shape || (l.vmask && !l.frame);
            case 7: return l.style && !l.style->items.empty();
            case 8: return !l.advanced.isDefault();
            default: return false;
            }
        };
        return has() == (choice < 9);
    }
    case Filter::Color: return l.color == colorFilter_->currentIndex();
    case Filter::Selected: // un groupe ou un plan de travail choisi vient avec son contenu (PhotoCraft #27796)
        for (int k = i; k >= 0; k = doc.parentOf(k))
            if (isolation_.listed.contains(doc.layer(k).uid)) return true;
        return false;
    case Filter::SmartObject: {
        const auto state = smartState(l, session_);
        static constexpr int button[] = {3, 0, 1, 2, 4}; // incorporé, local, modifié, manquant, bibliothèque
        return state && smartButtons_[button[int(*state)]]->isChecked();
    }
    default: return true;
    }
}

// Un filtre que l'utilisateur vient de changer dans la barre désélectionne les calques qu'il cache ; si aucun calque
// sélectionné ne reste dans la liste, plus aucun n'est sélectionné (PhotoCraft). Rechercher les calques aussi, quand il change
// le filtre (#13157)
void LayersPanel::deselectHidden()
{
    if (!session_) return;
    const img::Document& doc = session_->doc();
    const std::vector<int> selected = doc.selectedLayers(), hidden = hiddenSelected();
    if (selected.empty() || hidden.empty()) return;
    std::vector<int> listed;
    std::ranges::copy_if(selected, std::back_inserter(listed), [&](int i) { return !std::ranges::count(hidden, i); });
    const int active = doc.activeOrNone();
    const bool activeListed = active < 0 || std::find(listed.begin(), listed.end(), active) != listed.end();
    if (listed.size() == selected.size() && activeListed) return;
    if (listed.empty()) session_->deselectLayers();
    else session_->setLayerSelection(listed, activeListed ? active : listed.back());
}

bool LayersPanel::filterDeselects() const
{
    return session_ && filtering() && filter() != Filter::Selected && filter() != Filter::Artboard; // tout plan de la sélection est déjà retenu
}

std::vector<int> LayersPanel::hiddenSelected() const
{
    if (!session_ || !filtering() || filter() == Filter::Artboard) return {};
    const img::Document& doc = session_->doc();
    const auto matches = filter() == Filter::Group ? filterMatches() : std::vector<bool>{};
    std::vector<int> hidden;
    for (const int i : doc.selectedLayers()) {
        const int frame = img::frameOf(doc, i);
        const int row = frame >= 0 ? frame : i;
        if (!(matches.empty() ? passes(row) : matches[static_cast<size_t>(row)])) hidden.push_back(i);
    }
    return hidden;
}

// PhotoCraft #27780 : un calque que le filtre masque ne reste pas sélectionné après une commande qui l'a rendu actif
// (Nouveau calque, Groupe, Supprimer, annuler) ou retiré de la liste (son œil, un nouveau nom)
void LayersPanel::settleHidden()
{
    if (!filterDeselects()) {
        settledHidden_.clear();
        settledFilter_.clear();
        return;
    }
    const QVariantList criteria = filterState();
    const std::vector<int> hidden = hiddenSelected();
    const img::Document& doc = session_->doc();
    if (criteria == settledFilter_) {
        const bool fresh = std::ranges::any_of(hidden, [&](int i) { return !settledHidden_.contains(doc.layer(i).uid); });
        if (fresh) {
            // Un geste, une saisie ou une boîte travaille encore sur le calque : une fois finis
            const bool held = QGuiApplication::mouseButtons() || QApplication::activeModalWidget() || session_->previewing() || session_->isTransforming() ||
                              session_->hasPendingPlaces();
            if (held) {
                QTimer::singleShot(100, this, [this, owner = session_] {
                    if (owner && owner == session_) settleHidden();
                });
                return;
            }
            std::vector<int> keep;
            for (const int i : doc.selectedLayers())
                if (!std::ranges::count(hidden, i) || settledHidden_.contains(doc.layer(i).uid)) keep.push_back(i);
            const int active = doc.activeOrNone();
            if (keep.empty()) session_->deselectLayers();
            else session_->setLayerSelection(keep, std::ranges::count(keep, active) ? active : keep.back());
        }
    }
    settledFilter_ = criteria;
    settledHidden_.clear();
    for (const int i : hiddenSelected()) settledHidden_.insert(doc.layer(i).uid);
}

bool LayersPanel::refuseHiddenPick()
{
    if (!filterDeselects() || hiddenSelected().empty()) return false;
    deselectHidden();
    emit session_->refused(tr("Le filtre du panneau Calques masque ce calque : il n'est pas sélectionné."));
    return session_->doc().selectedLayers().empty();
}

void LayersPanel::findLayers()
{
    const bool changes = !filterOn_ || filter() != Filter::Name;
    setFilterOn(true);
    setFilter(Filter::Name);
    if (changes) deselectHidden();
    if (!filtersShown()) return; // des filtres masqués le restent ; les montrer plus tard ne prend pas le clavier (PhotoCraft find.rs)
    nameFilter_->setFocus();
    nameFilter_->selectAll();
}

void LayersPanel::toggleIsolate()
{
    if (isolating()) {
        setFilterOn(false);
        return;
    }
    setFilter(Filter::Selected);
    setFilterOn(true);
}

void LayersPanel::captureIsolation()
{
    if (!session_) return;
    isolation_ = {};
    if (isolating()) {
        const auto& doc = session_->doc();
        for (int i : doc.selectedLayers()) {
            const int frame = img::frameOf(doc, i);
            isolation_.listed.insert(doc.layer(frame >= 0 ? frame : i).uid);
        }
        for (int i = 0; i < doc.layerCount(); ++i) isolation_.known.insert(doc.layer(i).uid);
        const img::History& h = session_->history();
        for (int k = 0; k < h.count(); ++k) isolation_.top = std::max(isolation_.top, h.stateId(k));
        if (h.index() >= 0 && h.index() < h.count()) isolation_.state = h.stateId(h.index());
    }
    emit isolationChanged(isolating());
}

// Le filtre Sélectionné suit le document (PhotoCraft #27799, #27800). Un calque créé par une modification pendant
// qu'il agit rejoint les calques listés : une étape d'historique nouvelle l'a fait, et l'annuler le retire. Un calque
// listé puis supprimé est retenu à part : l'annulation de sa suppression, ou le rétablissement de sa création, le
// liste de nouveau. L'annulation de la suppression d'un calque qui n'était pas listé ne l'ajoute pas.
void LayersPanel::followIsolation()
{
    const img::Document& doc = session_->doc();
    const img::History& h = session_->history();
    Isolation& n = isolation_;
    const uint64_t state = h.index() >= 0 && h.index() < h.count() ? h.stateId(h.index()) : n.state;
    QSet<uint64_t> present, fresh;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const uint64_t uid = doc.layer(i).uid;
        present.insert(uid);
        if (!n.known.contains(uid)) fresh.insert(uid);
    }
    if (state > n.top) {
        // Avant le tri de ceux qui sont partis : remplacer le seul calque listé garde le filtre, sur le nouveau. Sans
        // calque listé, rien ne s'ajoute
        fresh.unite(n.pending);
        if (!n.listed.isEmpty())
            for (int i = 0; i < doc.layerCount(); ++i)
                if (fresh.contains(doc.layer(i).uid)) {
                    const int frame = img::frameOf(doc, i);
                    n.listed.insert(doc.layer(frame >= 0 ? frame : i).uid);
                }
        n.pending.clear();
        n.top = state;
    } else if (state == n.state) {
        n.pending.unite(fresh); // un geste en cours : son étape n'est pas encore enregistrée
    } else {
        n.pending.clear(); // annulation ou rétablissement
    }
    n.state = state;
    n.known = present;
    const QSet<uint64_t> all = n.listed + n.removed;
    n.listed.clear();
    n.removed.clear();
    for (const uint64_t uid : all) (present.contains(uid) ? n.listed : n.removed).insert(uid);
}

int LayersPanel::rowCount() const
{
    return list_->count();
}

std::vector<int> LayersPanel::visibleLayers(bool applyFilter) const
{
    std::vector<int> out;
    if (!session_) return out;
    const img::Document& doc = session_->doc();
    const auto matches = applyFilter && filtering() ? filterMatches() : std::vector<bool>{};
    const bool openAll = applyFilter && listsClosedContents();
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        if (matches.empty() || matches[static_cast<size_t>(i)]) out.push_back(i);
        const auto& l = doc.layer(i);
        if (l.group && (l.frame || (!openAll && !l.expanded))) i = doc.subtreeStart(i);
    }
    return out;
}

// Les raccourcis parcourent l'arbre sans le filtre ni les lignes d'effets (PhotoCraft layer_nav_cmds).
void LayersPanel::navigate(Step step, bool add)
{
    // Tant que le filtre écarte ce qu'il masque, les pas suivent les lignes listées (PhotoCraft)
    auto rows = visibleLayers(filterDeselects());
    if (rows.empty()) rows = visibleLayers(false);
    if (rows.empty()) return;
    const auto& doc = session_->doc();
    if (add && std::all_of(rows.begin(), rows.end(), [&](int i) { return doc.isSelected(i); })) return;
    int from = doc.activeOrNone();
    // Un enfant caché part de la ligne du groupe fermé qui le contient.
    const int held = std::ranges::count(rows, from) ? -1 : from;
    for (int i = held < 0 ? -1 : doc.parentOf(held); i >= 0; i = doc.parentOf(i))
        if (!doc.layer(i).expanded || doc.layer(i).frame) from = i;
    const auto at = std::ranges::find(rows, from);
    // Actif sans ligne : la ligne listée la plus proche dans le sens du pas. Les lignes vont du haut vers le bas.
    const auto below = at != rows.end() ? at + 1 : std::ranges::find_if(rows, [&](int i) { return from < 0 || i < from; });
    int target = rows.front();
    switch (step) {
    case Step::Top: break;
    case Step::Bottom: target = rows.back(); break;
    case Step::Above:
        if (const auto to = at != rows.end() ? at : below; from >= 0) target = to == rows.begin() ? rows.back() : *(to - 1);
        break;
    case Step::Below: target = from < 0 ? rows.back() : below == rows.end() ? rows.front() : *below; break;
    }
    const auto before = recorder::picked(doc);
    session_->setLayerSelection(add ? doc.selectedLayers() : std::vector<int>{}, target);
    recorder::selection(doc, before);
}

// Une transformation est ouverte. Un appui sur un autre calque ou sur un bouton du pied l'applique d'abord, puis agit (PhotoCraft
// #1400, #5667) ; sur la ligne du calque qu'elle transforme, il ne fait rien. L'œil des autres calques se règle sous la boîte
bool LayersPanel::holdsPress(QObject* watched, QEvent* event)
{
    const QEvent::Type t = event->type();
    const bool press = t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick;
    const auto settled = [this] { return endBox && endBox() && !hold_.rows; };
    if (watched != list_->viewport()) {
        const auto* button = qobject_cast<QAbstractButton*>(watched);
        return press && button && button->isEnabled() && footer_->isAncestorOf(button) && !settled();
    }
    if (!press) return t == QEvent::MouseButtonRelease || t == QEvent::ContextMenu || t == QEvent::DragEnter || t == QEvent::DragMove || t == QEvent::Drop;
    const auto* m = static_cast<QMouseEvent*>(event);
    const QPoint pos = m->position().toPoint();
    const int row = list_->indexAt(pos).row(), i = row < 0 ? -1 : layerIndexOfRow(row);
    if (m->button() == Qt::LeftButton && i >= 0 && effects_[static_cast<size_t>(row)] == -1) {
        const bool eye = pos.x() < list_->visualItemRect(list_->item(row)).left() + kEyeWidth;
        if (eye && !(m->modifiers() & Qt::AltModifier) && !session_->inBox(i)) {
            if (t == QEvent::MouseButtonPress) toggleVisible(i);
            return true;
        }
        if (!eye && t == QEvent::MouseButtonPress && !m->modifiers() && i == session_->doc().activeOrNone() && session_->doc().selectedLayers().size() == 1) return true;
    }
    return !settled();
}

bool LayersPanel::eventFilter(QObject* watched, QEvent* event)
{
    const QEvent::Type t = event->type();
    if (hold_.rows && holdsPress(watched, event)) return true;
    if (watched == blendPopup_) {
        if (t == QEvent::Hide && session_) session_->previewBlend(std::nullopt);
        if (t == QEvent::Show) { // la liste rouverte garde la ligne survolée avant Échap : y revenir ne dirait rien
            const QSignalBlocker block(blend_);
            blend_->view()->setCurrentIndex(blend_->model()->index(blend_->currentIndex(), blend_->modelColumn(), blend_->rootModelIndex()));
        }
        return QWidget::eventFilter(watched, event);
    }
    // Opacité et Fond : Entrée garde la valeur, Échap rend celle d'avant, et les touches reviennent à l'image (PhotoCraft #19861)
    if (watched == opacity_ || watched == fill_) {
        auto* field = static_cast<QSpinBox*>(watched);
        if (t == QEvent::FocusIn) fieldBefore_ = field->value();
        else if (t == QEvent::KeyPress || t == QEvent::ShortcutOverride) {
            const int key = static_cast<QKeyEvent*>(event)->key();
            const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
            const auto keep = [&] { // l'état d'historique aussitôt
                field->interpretText();
                QTimer* late = watched == opacity_ ? opacityCommit_ : fillCommit_;
                if (!late->isActive() || !session_) return;
                late->stop();
                watched == opacity_ ? session_->commitLayerOpacity(levelTyped_) : session_->commitLayerFillOpacity(levelTyped_);
            };
            // Tab et Maj + Tab gardent la valeur et vont à l'autre des deux champs, prêt à être remplacé (PhotoCraft #19889)
            if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
                event->accept();
                if (t == QEvent::KeyPress) {
                    keep();
                    QSpinBox* other = watched == opacity_ ? fill_ : opacity_;
                    if (!other->isEnabled()) other = field;
                    other->setFocus(Qt::TabFocusReason);
                    other->selectAll();
                }
                return true;
            }
            if (enter || key == Qt::Key_Escape) {
                event->accept();
                if (t == QEvent::KeyPress) {
                    if (enter) keep();
                    else field->setValue(fieldBefore_);
                    emit fieldLeft();
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }
    if (watched == list_->viewport()) {
        if (t == QEvent::Leave) emit layerHovered(-1);
        if (t == QEvent::Leave || t == QEvent::MouseMove) {
            auto* delegate = static_cast<LayerDelegate*>(list_->itemDelegate());
            QRect link;
            if (t == QEvent::MouseMove) {
                const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
                const QModelIndex index = list_->indexAt(pos);
                for (const bool vector : {false, true})
                    if (index.isValid() && (vector ? LayerDelegate::hasVectorMask(index) : LayerDelegate::hasMask(index)))
                        if (const QRect at = LayerDelegate::linkBox(list_->visualRect(index), index, vector); at.contains(pos)) link = at;
            }
            if (link != delegate->hoveredLink) {
                list_->viewport()->update(link);
                list_->viewport()->update(std::exchange(delegate->hoveredLink, link));
            }
            if (t == QEvent::MouseMove) {
                const auto* m = static_cast<QMouseEvent*>(event);
                updateLoadCursor(m->position().toPoint(), m->modifiers());
            } else updateLoadCursor({}, {});
        }
        // Un clic dans l'espace vide sous les calques les désélectionne tous (PhotoCraft)
        if (t == QEvent::MouseButtonPress && session_)
            if (const auto* m = static_cast<QMouseEvent*>(event); m->button() == Qt::LeftButton && !list_->indexAt(m->position().toPoint()).isValid()) {
                const auto before = recorder::picked(session_->doc());
                session_->deselectLayers();
                recorder::selection(session_->doc(), before);
            }
        return QWidget::eventFilter(watched, event);
    }
    if (t != QEvent::DragEnter && t != QEvent::DragMove && t != QEvent::Drop) return QWidget::eventFilter(watched, event);
    auto* drop = static_cast<QDropEvent*>(event);
    if (drop->source() != list_ || !session_) return false;
    if (drop->mimeData()->hasFormat(QLatin1String(kMaskMime))) {
        if (watched->objectName() != QLatin1String("deleteLayerButton")) return false;
        drop->acceptProposedAction();
        if (t == QEvent::Drop) {
            const auto uid = drop->mimeData()->data(QLatin1String(kMaskMime)).toULongLong();
            const bool alt = drop->modifiers() & Qt::AltModifier;
            QTimer::singleShot(0, this, [this, owner = session_, uid, alt] {
                if (owner && owner == session_ && owner->hasMask() && owner->doc().activeLayer()->uid == uid) droppedMaskOnTrash(alt);
            });
        }
        return true;
    }
    if (drop->mimeData()->hasFormat(QLatin1String(kVectorMaskMime))) {
        if (watched->objectName() != QLatin1String("deleteLayerButton")) return false;
        drop->acceptProposedAction();
        if (t == QEvent::Drop) {
            const auto uid = drop->mimeData()->data(QLatin1String(kVectorMaskMime)).toULongLong();
            const bool alt = drop->modifiers() & Qt::AltModifier;
            QTimer::singleShot(0, this, [this, owner = session_, uid, alt] {
                if (owner && owner == session_ && owner->doc().hasActive() && owner->doc().activeLayer()->uid == uid) droppedVectorMaskOnTrash(alt);
            });
        }
        return true;
    }
    if (const auto fx = fxDragged(drop->mimeData())) {
        if (watched->objectName() != QLatin1String("deleteLayerButton")) return false;
        drop->acceptProposedAction();
        if (t == QEvent::Drop)
            QTimer::singleShot(0, this, [this, owner = session_, fx = *fx] {
                if (owner && owner == session_) droppedFxOnTrash(fx.first, fx.second);
            });
        return true;
    }
    if (!drop->mimeData()->hasFormat(QLatin1String(kLayersMime))) return false;
    drop->setDropAction(Qt::CopyAction); // la ligne reste dans la liste
    drop->accept();
    if (t != QEvent::Drop) return true;
    const int row = list_->currentRow();
    const bool alt = drop->modifiers() & Qt::AltModifier;
    const QString name = watched->objectName();
    QTimer::singleShot(0, this, [this, owner = session_, row, alt, name] {
        if (owner == session_) droppedOnButton(row, name, alt);
    });
    return true;
}

// Un clic sur la corbeille agit sur la vignette ciblée. Le dépôt d’une ligne, lui, vise la ligne.
void LayersPanel::deleteTarget()
{
    if (!session_ || deletePickedFilter()) return;
    if (session_->editingFilterMask()) {
        const Session::Later later(session_);
        session_->editSmartFilters(session_->doc().active(), tr("Supprimer le masque filtrant"), [](img::SmartObject& sm) { sm.filterMask.reset(); });
        return;
    }
    if (session_->editingVectorMask()) {
        session_->deleteVectorMask();
        recorder::command("layer.vectorMask.delete");
        return;
    }
    if (session_->editingMask()) {
        session_->deleteMask();
        recorder::command("layer.layerMask.delete");
        return;
    }
    const auto owner = session_;
    const auto* layer = owner->doc().activeLayer();
    if (!layer) return;
    const auto uid = layer->uid;
    if (owner->deletionLocked()) return;
    const auto selection = owner->doc().selectedLayers();
    bool withContent = true;
    if (layer->group && selection.size() == 1) {
        const auto answer = askDeleteGroup(this);
        if (!answer) return;
        withContent = *answer;
    } else if (!(QGuiApplication::keyboardModifiers() & Qt::AltModifier)) {
        if (!askDeleteLayers(this, owner->doc())) return;
    }
    if (owner && owner == session_ && owner->doc().activeLayer() && owner->doc().activeLayer()->uid == uid && owner->doc().selectedLayers() == selection) {
        const bool group = owner->doc().activeLayer()->group && selection.size() == 1;
        owner->removeLayer(withContent);
        recorder::command("layer.delete", group ? std::vector<std::string>{withContent ? img::atn::kGroupAndContents : img::atn::kGroupOnly} : std::vector<std::string>{});
    }
}

bool LayersPanel::dropMask(int from, int to, bool vector, bool copy)
{
    if (!session_) return false;
    const auto drop = session_->maskDrop(vector, from, to, copy);
    if (drop == Session::MaskDrop::Refused) return false;
    const QString key = drop == Session::MaskDrop::ShapePath ? QString() : vector ? QStringLiteral("dialogs/replaceVectorMaskSkip") : QStringLiteral("dialogs/replaceLayerMaskSkip");
    if (drop != Session::MaskDrop::Free && (key.isEmpty() || !QSettings().value(key).toBool())) {
        const auto owner = session_;
        const uint64_t a = owner->doc().layer(from).uid, b = owner->doc().layer(to).uid;
        const int state = owner->history().index();
        QMessageBox box(QMessageBox::Question, QStringLiteral("Imagine"),
                        drop == Session::MaskDrop::ShapePath ? tr("Remplacer le tracé de la forme ?") : vector ? tr("Remplacer le masque vectoriel ?") : tr("Remplacer le masque de fusion ?"),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setObjectName(QStringLiteral("replaceMaskPrompt"));
        box.button(QMessageBox::Yes)->setText(tr("Oui"));
        box.button(QMessageBox::No)->setText(tr("Non"));
        box.setDefaultButton(QMessageBox::Yes);
        QCheckBox* skip = key.isEmpty() ? nullptr : new QCheckBox(tr("Ne plus afficher"));
        if (skip) box.setCheckBox(skip);
        if (box.exec() != QMessageBox::Yes || !owner || owner != session_ || owner->history().index() != state) return false;
        from = owner->doc().indexOfUid(a), to = owner->doc().indexOfUid(b);
        if (skip && skip->isChecked()) QSettings().setValue(key, true);
    }
    const auto& doc = session_->doc();
    const bool own = from == doc.activeOrNone() && doc.selectedLayers().size() == 1;
    const recorder::Op step{.kind = recorder::Kind::MoveMask,
                            .v = {double(vector) + 2 * double(copy), own ? 0. : double(recorder::ordinal(doc, from)), double(recorder::ordinal(doc, to))},
                            .text = img::atn::joined(own ? std::string() : doc.layer(from).name, doc.layer(to).name)};
    if (!session_->dropMask(vector, from, to, copy)) return false;
    recorder::add(step);
    return true;
}

void LayersPanel::droppedMaskOnTrash(bool alt)
{
    if (!session_ || !session_->hasMask()) return;
    if (alt) {
        session_->deleteMask();
        recorder::command("layer.layerMask.delete");
        return;
    }
    const auto owner = session_;
    const auto uid = owner->doc().activeLayer()->uid;
    const bool canApply = owner->canApplyMask();
    QMessageBox box(QMessageBox::Question, tr("Masque de fusion"),
                    canApply ? tr("Appliquer le masque aux pixels du calque ou le supprimer sans modifier les pixels ?")
                             : tr("Supprimer le masque de fusion ?"),
                    QMessageBox::NoButton, this);
    box.setObjectName(QStringLiteral("maskTrashPrompt"));
    auto* apply = box.addButton(tr("Appliquer"), QMessageBox::AcceptRole);
    apply->setEnabled(canApply);
    auto* remove = box.addButton(tr("Supprimer"), QMessageBox::DestructiveRole);
    box.addButton(tr("Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(remove);
    box.exec();
    if (!owner || owner != session_ || !owner->hasMask() || owner->doc().activeLayer()->uid != uid) return;
    if (box.clickedButton() == remove) {
        owner->deleteMask();
        recorder::command("layer.layerMask.delete");
    } else if (box.clickedButton() == apply && canApply) {
        owner->applyMask();
        recorder::command("layer.layerMask.apply");
    }
}

// La question, sauf avec Alt ou après « Ne plus afficher », retenu seulement avec OK (PhotoCraft #3119, #19602, #19603)
void LayersPanel::droppedVectorMaskOnTrash(bool alt)
{
    const auto owner = session_;
    const auto removable = [&] {
        const img::Layer* l = owner->doc().activeLayer();
        return l && l->vmask && !l->shape && !(l->allLocks() & img::LockAll);
    };
    if (!owner || !removable()) return;
    const QString key = QStringLiteral("dialogs/trashVectorMaskSkip");
    if (!alt && !QSettings().value(key).toBool()) {
        const auto uid = owner->doc().activeLayer()->uid;
        QMessageBox box(QMessageBox::Question, tr("Masque vectoriel"), tr("Supprimer le masque vectoriel ?"), QMessageBox::Ok | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("vectorMaskTrashPrompt"));
        box.button(QMessageBox::Ok)->setText(QStringLiteral("OK"));
        box.button(QMessageBox::Cancel)->setText(tr("Annuler"));
        box.setDefaultButton(QMessageBox::Ok);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        if (box.exec() != QMessageBox::Ok || !owner || owner != session_ || !removable() || owner->doc().activeLayer()->uid != uid) return;
        if (skip->isChecked()) QSettings().setValue(key, true);
    }
    owner->deleteVectorMask();
    recorder::command("layer.vectorMask.delete");
}

// Le geste vise ce calque : il devient actif s'il n'est pas déjà choisi
void LayersPanel::target(int layer)
{
    if (session_->doc().isSelected(layer)) return;
    const auto before = recorder::picked(session_->doc());
    session_->setActiveLayer(layer);
    recorder::selection(session_->doc(), before);
}

// L'ordre des calques, enregistré par le rang de Photoshop quand il suffit, sinon par le calque du dessous (before : la pile
// avant le geste)
static void recordOrder(const img::Document& before, const img::Document& after, int ref, bool into, int depth, bool copy)
{
    const auto blocks = after.selectedBlocks();
    if (!copy && blocks.size() == 1 && before.selectedBlocks().size() == 1) {
        const int at = after.subtreeStart(blocks[0]);
        const int rank = img::atn::moveRank(before, before.selectedBlocks()[0], {at, after.depth(blocks[0])});
        if (rank >= 0) return recorder::add({.kind = recorder::Kind::MoveTo, .v = {double(rank)}});
    }
    recorder::add({.kind = recorder::Kind::Reorder, .v = {ref < 0 ? 0 : double(recorder::ordinal(before, ref)), double(into), double(depth), double(copy)},
                   .text = ref < 0 ? std::string() : before.layer(ref).name});
}

void LayersPanel::droppedOnButton(int row, const QString& button, bool alt)
{
    rebuild();
    const int i = session_ ? layerIndexOfRow(row) : -1;
    if (i < 0) return;
    target(i);
    if (button == QLatin1String("newGroupButton")) {
        session_->groupSelected(session_->nextGroupName(), img::BlendMode::PassThrough, 100, false, true);
        recorder::command("layer.groupLayers");
    } else if (button == QLatin1String("deleteLayerButton")) {
        if (session_->deletionLocked()) return;
        const bool group = session_->activeIsGroup() && session_->doc().selectedLayers().size() == 1;
        session_->removeLayer(true);
        recorder::command("layer.delete", group ? std::vector<std::string>{img::atn::kGroupAndContents} : std::vector<std::string>{});
    } else if (alt) emit duplicateDialogRequested();
    else {
        session_->duplicateLayer();
        recorder::add({.kind = recorder::Kind::DuplicateLayer});
    }
}

// Le repère et le dépôt utilisent la même destination. La pile est numérotée du bas vers le haut,
// la liste du haut vers le bas. Le centre d’un dossier reçoit le calque, ses bords le rangent.
LayersPanel::DropTarget LayersPanel::dropTarget(QPoint pos) const
{
    if (!session_ || !session_->doc().layerCount() || rows_.empty() || !list_->viewport()->rect().contains(pos)) return {};
    const auto& doc = session_->doc();
    const auto rect = [this](int row) { return list_->visualItemRect(list_->item(row)); };
    const auto line = [&](int y, int depth) {
        const int x = depth == 0 ? 0 : kEyeWidth + 6 + depth * kIndent;
        return QRect(x, y, std::max(1, list_->viewport()->width() - x), 1);
    };
    const int row = list_->indexAt(pos).row();
    const int last = static_cast<int>(rows_.size()) - 1;
    if (row < 0) {
        // Dans le vide sous la liste, toujours au premier niveau, au-dessus d’un éventuel Arrière-plan.
        if (pos.y() <= rect(last).bottom()) return {};
        const bool background = doc.layer(0).background;
        const int y = background && rows_.back() == 0 ? rect(last).top() : rect(last).bottom();
        return {background ? 0 : -1, false, 0, line(y, 0)};
    }
    const int i = layerIndexOfRow(row);
    if (i < 0 || i >= doc.layerCount()) return {};
    const auto& layer = doc.layer(i);
    const QRect r = rect(row);
    const int depth = doc.depth(i);
    const bool openAll = listsClosedContents();
    if (effects_[static_cast<size_t>(row)] == -1) {
        const int edge = r.height() / (layer.group ? 4 : 2);
        if (layer.group && r.adjusted(0, edge, 0, -edge).contains(pos)) return {i, true, depth + 1, r};
        if (pos.y() < r.top() + edge || layer.background)
            return {i, false, depth, line(r.top(), depth)};
    }
    // Une ligne d’effet accompagne son calque. Un groupe fermé garde tout son contenu avec lui.
    int end = row;
    while (end < last && layerIndexOfRow(end + 1) == i) ++end;
    const int y = rect(end).bottom();
    const int below = layerIndexOfRow(end + 1);
    if (!openAll && layer.group && layer.expanded && below >= doc.subtreeStart(i) && below < i)
        return {i, true, depth + 1, line(y, depth + 1)};
    const int at = doc.subtreeStart(i);
    // Sous le dernier enfant, le retrait du pointeur choisit entre le groupe et ses ancêtres.
    // Le haut de la ligne suivante, lui, vise toujours le niveau de cette ligne.
    const int next = at > 0 ? doc.depth(at - 1) : 0;
    const int indent = (pos.x() - r.left() - kEyeWidth - 6) / kIndent;
    const int landed = openAll ? depth : std::clamp(indent, std::min(next, depth), depth);
    return {at - 1, false, landed, line(y, landed)};
}

void LayersPanel::toggleFxList(uint64_t uid)
{
    if (!fxClosed_.remove(uid)) fxClosed_.insert(uid);
    rebuild();
}

// Un filtre se pose au-dessus ou au-dessous d'un autre de sa pile, selon la moitié de la ligne visée, et tout en haut sur
// « Filtres dynamiques » (PhotoCraft #4897). Sur un autre calque, les effets et les filtres visent le calque entier
LayersPanel::FxDrop LayersPanel::fxDrop(uint64_t uid, int code, QPoint pos) const
{
    if (!session_ || !list_->viewport()->rect().contains(pos)) return {};
    const auto& doc = session_->doc();
    const int from = doc.indexOfUid(uid), row = list_->indexAt(pos).row(), to = row < 0 ? -1 : layerIndexOfRow(row);
    if (from < 0 || to < 0 || to >= doc.layerCount()) return {};
    const QRect r = list_->visualItemRect(list_->item(row));
    if (from == to) {
        const int over = effects_[static_cast<size_t>(row)], src = -10 - code;
        const int n = doc.layer(from).smart ? static_cast<int>(doc.layer(from).smart->filters.size()) : 0;
        if (code > -10 || src >= n || (over != -3 && over > -10) || over == code || (doc.layer(from).allLocks() & img::LockAll)) return {};
        const bool above = over != -3 && pos.y() < r.center().y();
        const int at = -10 - over;
        // Le filtre quitte d'abord sa place : ceux du dessus descendent d'un rang
        const int rank = over == -3 ? n - 1 : above ? (src < at ? at : at + 1) : (src < at ? at - 1 : at);
        if (rank == src || rank < 0 || rank >= n) return {};
        const int x = kEyeWidth + 6 + (doc.depth(from) + 1) * kIndent;
        return {from, rank, QRect(x, above ? r.top() : r.bottom(), std::max(1, list_->viewport()->width() - x), 1)};
    }
    const bool takes = code <= -3 ? session_->canTransferSmartFilters(from, code == -3 ? -1 : -10 - code, to)
                                  : session_->canTransferEffects(from, code == -2 ? -1 : code, to);
    if (!takes) return {};
    return {to, -1, r};
}

bool LayersPanel::dropFx(uint64_t uid, int code, QPoint pos, bool copy)
{
    const FxDrop drop = fxDrop(uid, code, pos);
    if (drop.layer < 0) return false;
    const int from = session_->doc().indexOfUid(uid);
    if (drop.filter >= 0) {
        const Session::Later later(session_);
        return session_->moveSmartFilter(from, -10 - code, drop.filter);
    }
    return code <= -3 ? session_->transferSmartFilters(from, code == -3 ? -1 : -10 - code, drop.layer, copy)
                      : session_->transferEffects(from, code == -2 ? -1 : code, drop.layer, copy);
}

bool LayersPanel::droppedFxOnTrash(uint64_t uid, int code)
{
    const int i = session_ ? session_->doc().indexOfUid(uid) : -1;
    if (i < 0 || (session_->doc().layer(i).allLocks() & img::LockAll)) return false;
    const img::Layer& l = session_->doc().layer(i);
    if (code > -3) {
        if (!l.style || code >= static_cast<int>(l.style->items.size())) return false;
        img::LayerStyle left = *l.style;
        if (code < 0) left.items.clear();
        else left.items.erase(left.items.begin() + code);
        return session_->setLayerStyle(i, std::move(left), code < 0 ? tr("Supprimer les effets de calque") : tr("Supprimer l'effet de calque"));
    }
    const int k = -10 - code;
    if (!l.smart || k >= static_cast<int>(l.smart->filters.size())) return false;
    const Session::Later later(session_);
    return session_->editSmartFilters(i, code == -3 ? Session::clearFiltersLabel() : tr("Supprimer le filtre dynamique"), [code, k](img::SmartObject& o) {
        if (code == -3) o.filters.clear();
        else o.filters.erase(o.filters.begin() + k);
        if (o.filters.empty()) o.filterMask.reset();
    });
}

int LayersPanel::pickedFilterRow() const
{
    const img::Layer* l = session_ && filterPick_ ? session_->doc().activeLayer() : nullptr;
    if (!l || l->uid != filterPick_->first || !l->smart || session_->doc().selectedLayers().size() > 1 || session_->editingFilterMask() || !list_->isVisible()) return -1;
    for (size_t row = 0; row < rows_.size() && row < effects_.size(); ++row)
        if (rows_[row] == session_->doc().active() && effects_[row] == filterPick_->second) return static_cast<int>(row);
    return -1;
}

void LayersPanel::pickFilter(std::optional<std::pair<uint64_t, int>> pick)
{
    const int before = pickedFilterRow();
    filterPick_ = pick;
    const int now = pickedFilterRow();
    if (before == now) return;
    if (before >= 0) list_->item(before)->setData(kSelectedRole, false);
    if (now >= 0) list_->item(now)->setData(kSelectedRole, true);
}

// Suppr ou la corbeille avec une ligne de filtre dynamique choisie : ce filtre s'en va, pas l'objet ; « Filtres dynamiques » les
// ôte tous. Un calque verrouillé garde tout (PhotoCraft #4751)
bool LayersPanel::deletePickedFilter()
{
    if (pickedFilterRow() < 0) return false;
    const auto [uid, code] = *filterPick_;
    pickFilter({});
    droppedFxOnTrash(uid, code);
    return true;
}

QRect LayersPanel::previewDrop(int row, QPoint pos, bool copy)
{
    const DropTarget target = dropTarget(pos);
    const int layer = layerIndexOfRow(row);
    if (target.mark.isEmpty() || layer < 0 || effects_[static_cast<size_t>(row)] != -1) {
        clearDropPreview();
        return {};
    }
    if (target.into && session_->doc().layer(target.ref).frame) session_->clearLayerDrop(); // l'ordre des calques n'y change pas
    else if (previewReorder_) session_->previewLayerDrop(layer, target.ref, target.into, target.depth, copy);
    return target.mark;
}

void LayersPanel::clearDropPreview()
{
    if (session_) session_->clearLayerDrop();
}

bool LayersPanel::dropLayers(int row, QPoint pos, bool copy)
{
    clearDropPreview();
    const DropTarget target = dropTarget(pos);
    const int layer = layerIndexOfRow(row);
    if (target.mark.isEmpty() || layer < 0 || layer >= session_->doc().layerCount() || effects_[static_cast<size_t>(row)] != -1) return false;
    if (const img::Document& doc = session_->doc(); target.into && doc.layer(target.ref).frame) {
        const bool several = doc.isSelected(layer) && doc.selectedBlocks().size() > 1;
        // Des pixels lâchés sur un cadre plein laissent tout en place ; un objet dynamique remplace l'image (PhotoCraft #17321)
        if (!several && !doc.layer(layer).smart && doc.layer(layer).hasPixels() && img::frameContent(doc, target.ref) >= 0) return false;
        QString why;
        if (several) why = tr("Un cadre ne contient qu'une image.");
        const recorder::Op content = recorder::layer(doc, layer);
        const recorder::Op fill{.kind = recorder::Kind::FillFrame, .v = {double(recorder::ordinal(doc, target.ref)), double(copy)}, .text = doc.layer(target.ref).name};
        if (!several && session_->fillFrame(doc.layer(target.ref).uid, doc.layer(layer).uid, copy, &why)) {
            recorder::add({content, fill});
            return true;
        }
        if (!why.isEmpty()) emit session_->refused(why);
        return false;
    }
    this->target(layer);
    const std::optional<img::Document> before = recorder::on() ? std::optional(session_->doc()) : std::nullopt;
    if (!session_->moveSelectedBlocks(target.ref, target.into, target.depth, copy)) return false;
    if (before) recordOrder(*before, session_->doc(), target.ref, target.into, target.depth, copy);
    return true;
}

// Entre deux lignes : juste sous un groupe ouvert, entrer en haut de ce groupe ; sinon se placer
// juste au-dessus du calque du dessous, à sa profondeur ; tout en bas, au bas de la pile.
void LayersPanel::dropped(int start, int toRow)
{
    // Les lignes d'effets ne comptent pas : seules les lignes des calques se déplacent
    if (effects_[static_cast<size_t>(start)] != -1) {
        rebuild();
        return;
    }
    {
        int s = 0, t = 0;
        for (int r = 0; r < start; ++r) s += effects_[static_cast<size_t>(r)] == -1;
        for (int r = 0; r < toRow && r < static_cast<int>(effects_.size()); ++r) t += effects_[static_cast<size_t>(r)] == -1 && r != start;
        start = s;
        toRow = t;
    }
    std::vector<int> rows;
    for (size_t r = 0; r < rows_.size(); ++r)
        if (effects_[r] == -1) rows.push_back(rows_[r]);
    const int i = rows[static_cast<size_t>(start)];
    rows.erase(rows.begin() + start);
    const img::Document& doc = session_->doc();
    // Plusieurs calques sélectionnés glissés ensemble, ou Alt + glisser : leurs copies (règles de PhotoCraft)
    const bool copy = QGuiApplication::keyboardModifiers() & Qt::AltModifier;
    if (copy || (doc.isSelected(i) && doc.selectedBlocks().size() > 1)) {
        target(i);
        const std::optional<img::Document> before = recorder::on() ? std::optional(doc) : std::nullopt;
        const auto place = [&](int ref, bool into, int depth) {
            if (session_->moveSelectedBlocks(ref, into, depth, copy) && before) recordOrder(*before, doc, ref, into, depth, copy);
        };
        const std::vector<int> blocks = session_->doc().selectedBlocks();
        const auto inMoved = [&](int k) {
            if (copy) return false; // les originaux restent : toute place compte
            for (const int t : blocks)
                if (k >= doc.subtreeStart(t) && k <= t) return true;
            return false;
        };
        int a = toRow - 1, b = toRow;
        while (a >= 0 && inMoved(rows[static_cast<size_t>(a)])) --a;
        while (b < static_cast<int>(rows.size()) && inMoved(rows[static_cast<size_t>(b)])) ++b;
        const int up = a >= 0 ? rows[static_cast<size_t>(a)] : -1, down = b < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(b)] : -1;
        if (up >= 0 && doc.isGroup(up) && doc.layers()[static_cast<size_t>(up)].expanded) place(up, true, doc.depth(up) + 1);
        else if (down >= 0) place(down, false, doc.depth(down));
        else place(-1, false, 0);
        return;
    }
    const int above = toRow > 0 ? rows[static_cast<size_t>(toRow - 1)] : -1;
    const int below = toRow < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(toRow)] : -1;
    int pos = 0, depth = 0; // pos : index d'insertion, le bloc encore en place
    if (above >= 0 && doc.isGroup(above) && doc.layers()[static_cast<size_t>(above)].expanded) {
        pos = above;
        depth = doc.depth(above) + 1;
    } else if (below >= 0) {
        pos = below + 1;
        depth = doc.depth(below);
    }
    const int s = doc.subtreeStart(i), count = i - s + 1;
    if (pos > s && pos <= i) { // dans son propre contenu
        rebuild();
        return;
    }
    const std::optional<img::Document> before = recorder::on() ? std::optional(doc) : std::nullopt;
    const uint64_t state = session_->history().stateId(session_->history().index());
    if (i != doc.activeOrNone()) target(i);
    session_->moveLayerBlock(i, pos > i ? pos - count : pos, depth);
    if (!before || session_->history().stateId(session_->history().index()) == state) return;
    const bool into = above >= 0 && doc.layerCount() > 0 && pos == above && before->isGroup(above);
    img::Document was = *before;
    was.setActive(i);
    recordOrder(was, doc, into ? above : below, into, depth, false);
}

void LayersPanel::editActiveName()
{
    if (session_ && img::isIndexLayer(session_->doc(), session_->doc().activeOrNone())) return; // il garde son nom
    // Dans des groupes fermés : ils s'ouvrent, pour que la ligne se montre (PhotoCraft #28448)
    QListWidgetItem* item = revealActive(true);
    if (!item) return;
    list_->setCurrentItem(item, QItemSelectionModel::NoUpdate);
    list_->editItem(item);
}

QListWidgetItem* LayersPanel::revealActive(bool openGroups)
{
    const int active = session_ ? session_->doc().activeOrNone() : -1;
    if (active < 0) return nullptr;
    if (openGroups && !listsClosedContents()) {
        bool opened = false;
        for (int k = session_->doc().parentOf(active); k >= 0; k = session_->doc().parentOf(k))
            if (!session_->doc().layer(k).expanded) {
                session_->setGroupExpanded(k, true);
                opened = true;
            }
        if (opened) rebuild();
    }
    QListWidgetItem* item = nullptr;
    for (int row = 0; row < list_->count() && !item; ++row)
        if (layerIndexOfRow(row) == active && effects_[static_cast<size_t>(row)] == -1) item = list_->item(row);
    if (item) list_->scrollToItem(item);
    return item;
}

// Le prochain calque affiché de la liste, du haut vers le bas ou l'inverse. L'Arrière-plan est choisi sans champ, et Maj+Tab
// depuis le haut y va ; au bout d'une liste sans Arrière-plan, le calque renommé reste choisi.
void LayersPanel::nameNeighbour(bool down)
{
    if (!session_) return;
    const img::Document& doc = session_->doc();
    const int active = doc.activeOrNone(), count = list_->count();
    if (active < 0) return;
    int row = 0;
    while (row < count && layerIndexOfRow(row) != active) ++row;
    int next = -1;
    for (row += down ? 1 : -1; next < 0 && row >= 0 && row < count; row += down ? 1 : -1)
        if (const int i = layerIndexOfRow(row); i >= 0 && i != active && doc.shown(i)) next = i;
    if (next < 0 && !down && active != 0 && doc.layer(0).background && doc.shown(0)) next = 0;
    if (next < 0) return;
    target(next);
    if (!doc.layer(next).background) editActiveName();
}

QVariantList LayersPanel::filterState() const
{
    QVariantList s{filterSwitch_->isChecked(), filterKind_->currentIndex()};
    for (const auto* b : filterPages_->findChildren<QAbstractButton*>()) s << b->isChecked();
    for (const auto* c : filterPages_->findChildren<QComboBox*>()) s << c->currentIndex();
    s << nameFilter_->text();
    return s;
}

void LayersPanel::setFilterState(const QVariantList& state)
{
    qsizetype k = 0;
    const auto next = [&](const QVariant& initial) { return k < state.size() ? state[k++] : initial; };
    filterSwitch_->setChecked(next(true).toBool());
    filterKind_->setCurrentIndex(next(0).toInt());
    for (auto* b : filterPages_->findChildren<QAbstractButton*>()) b->setChecked(next(false).toBool());
    for (auto* c : filterPages_->findChildren<QComboBox*>()) c->setCurrentIndex(next(0).toInt());
    nameFilter_->setText(next(QString()).toString());
}

void LayersPanel::setSession(Session* session)
{
    if (session_ == session) return;
    stopEyes_();
    keepTyped();
    if (session_) {
        clearDropPreview();
        filterStates_[session_] = {filterState(), isolation_, list_->verticalScrollBar()->value()};
        disconnect(session_, nullptr, this, nullptr);
    }
    // Rétablir les commandes sans reprendre la sélection du nouvel onglet.
    session_ = nullptr;
    list_->clear(); // deux documents peuvent avoir les mêmes identifiants de calques
    const bool known = filterStates_.contains(session);
    const auto state = filterStates_.value(session);
    if (session) setFilterState(state.criteria);
    isolation_ = state.isolation;
    session_ = session;
    settledHidden_.clear();
    settledFilter_.clear();
    if (session_) {
        // list_ : ce lien survit au changement de document
        if (!filterStates_.contains(session_)) connect(session_, &QObject::destroyed, list_, [this](QObject* o) { filterStates_.remove(o); });
        // Liste reconstruite après coup : jamais pendant qu'elle émet un de ses propres signaux.
        connect(session_, &Session::firstLayerEffect, this, [this](uint64_t uid) {
            if (QSettings().value(QStringLiteral("layers/expandNewEffects"), true).toBool()) fxClosed_.remove(uid);
            else fxClosed_.insert(uid);
        });
        connect(session_, &Session::layersChanged, this, &LayersPanel::rebuild, Qt::QueuedConnection);
        connect(session_, &Session::historyChanged, this, &LayersPanel::updateThumbnails, Qt::QueuedConnection);
        connect(session_, &Session::timelineChanged, this, &LayersPanel::updateThumbnails, Qt::QueuedConnection); // image des calques vidéo
    }
    rebuild();
    if (session_ && known) { // chaque document garde sa place dans la liste (PhotoCraft #5522)
        list_->doItemsLayout();
        list_->verticalScrollBar()->setValue(state.scroll);
    }
}

void LayersPanel::rebuild()
{
    const QSignalBlocker b1(list_), b2(blend_), b3(opacity_), b4(fill_);
    const bool on = session_ != nullptr;
    for (QWidget* w : {header_, static_cast<QWidget*>(list_), footer_}) w->setEnabled(on);
    rows_.clear();
    effects_.clear();
    if (!on) {
        list_->clear();
        return;
    }
    readBox();
    const auto greyed = qScopeGuard([this] { // rien ne s'y règle pendant un recadrage (PhotoCraft #17661)
        filterRow_->setEnabled(!cropPreview_ && !hold_.filter);
        lockLabel_->setEnabled(!hold_.locks);
        if (hold_.rows) { // une transformation ouverte retient une partie de l'en-tête (PhotoCraft #17889, #20038)
            if (hold_.blend) blend_->setEnabled(false), opacity_->setEnabled(false);
            if (hold_.fill) fill_->setEnabled(false);
            if (hold_.locks)
                for (QAbstractButton* lock : locks_) lock->setEnabled(false);
        }
        if (!cropPreview_) return;
        fill_->setEnabled(false);
        footer_->setEnabled(false);
        for (QAbstractButton* lock : locks_) lock->setEnabled(false);
    });
    if (!hold_.rows) settleHidden();

    const img::Document& doc = shownDoc();
    if (isolating() && !hold_.rows) followIsolation();
    const std::vector<int> layers = visibleLayers();
    // L’appui qui sélectionne un calque déclenche déjà layersChanged. Effacer la liste à ce moment
    // invalide l’index pressé de Qt avant le premier mouvement et empêche le glisser de démarrer.
    // Garder les lignes de même identité, y compris les sous-lignes des effets et des filtres.
    const auto trimRows = [this](int count) {
        if (count == 0) list_->clear();
        else {
            while (list_->count() > count) delete list_->takeItem(list_->count() - 1);
        }
    };
    const auto rowItem = [&](int i, int effect, const QString& text) {
        const int row = static_cast<int>(rows_.size());
        const auto uid = doc.layer(i).uid;
        auto* item = list_->item(row);
        if (item && (item->data(kLayerUidRole).toULongLong() != uid || item->data(kEffectRole).toInt() != effect)) {
            // Le premier changement de structure termine le préfixe réutilisable.
            trimRows(row);
            item = nullptr;
        }
        if (item) *item = QListWidgetItem(text); // retirer aussi les anciennes vignettes de masque
        else item = new QListWidgetItem(text, list_);
        rows_.push_back(i);
        effects_.push_back(effect);
        item->setData(kLayerUidRole, QVariant::fromValue(uid));
        item->setData(kEffectRole, effect);
        return item;
    };
    const bool openAll = listsClosedContents();
    for (size_t pos = 0; pos < layers.size(); ++pos) {
        const int i = layers[pos];
        const img::Layer& l = doc.layer(i);
        // L'arrière-plan en Couleurs indexées se lit « Index », sans changer de nom (PhotoCraft #16763)
        const bool indexed = l.background && doc.color.format.mode == img::ColorMode::Indexed;
        auto* item = rowItem(i, -1, indexed ? tr("Index") : QString::fromStdString(l.name));
        const bool styled = l.style && !l.style->items.empty();
        const bool filtered = l.smart && !l.smart->filters.empty();
        const bool composed = l.mask && l.mask->count() > 1;
        const bool listOpen = !fxClosed_.contains(l.uid); // effets, filtres et masques composés
        const bool fxOpen = styled && listOpen;
        item->setData(kFxRole, !styled && !filtered && !composed ? 0 : (styled ? 0 : 2) + (listOpen ? 2 : 1));
        item->setFlags((item->flags() | Qt::ItemIsEditable | Qt::ItemIsDragEnabled) & ~Qt::ItemIsDropEnabled);
        item->setData(kVisibleRole, l.visible);
        item->setData(kLockRole, l.locks);
        // Les marques d'un cadre sont celles de son contenu
        const int inside = l.frame ? img::frameContent(doc, i) : -1;
        const img::Layer& seen = inside >= 0 ? doc.layer(inside) : l;
        item->setData(kShapeRole, bool(seen.shape));
        const bool missing = l.text && !missingTextFonts(*l.text).isEmpty();
        const std::string unread = img::psd::keptAdjustment(l); // PhotoCraft #6541
        item->setData(kMissingFontRole, missing || !unread.empty());
        item->setData(kRolloverRole, rollover_ >= 0 && i == rollover_);
        if (missing || !unread.empty()) {
            // La ligne dit pourquoi elle porte le triangle (PhotoCraft #18326)
            const QString why = missing ? tr("Ce calque utilise une police qui n'est pas installée.")
                                        : tr("Sans effet : ce réglage (%1) est gardé tel qu'il a été lu.").arg(QString::fromStdString(unread));
            item->setToolTip(why);
            item->setData(Qt::AccessibleDescriptionRole, why);
        } else {
            // Le mode, l'opacité et le fond de cette ligne, quel que soit le calque actif (PhotoCraft #32059)
            const int mode = blend_->findData(static_cast<int>(l.blend));
            item->setToolTip(tr("Mode de fusion : %1\nOpacité : %2 %\nFond : %3 %")
                                 .arg(mode >= 0 ? blend_->itemText(mode) : l.group ? tr("Transfert") : tr("Normal"))
                                 .arg(qRound(l.opacity * 100 / 255.0))
                                 .arg(qRound(l.fillOpacity * 100 / 255.0)));
        }
        item->setData(kBackgroundRole, l.background);
        item->setData(kBlendRole, l.blend == img::BlendMode::Normal || l.blend == img::BlendMode::PassThrough ? QString() : blendGlyph(l.blend));
        item->setData(kIndexRole, img::isIndexLayer(doc, i));
        item->setData(kAdjustmentRole, l.adjustment || l.fill || (l.filterLayer && l.filterLayer->configurable()));
        item->setData(kTextRole, l.text != nullptr);
        item->setData(kArtboardRole, l.artboard.has_value());
        const auto state = smartState(seen, session_);
        item->setData(kSmartRole, state ? 1 + int(*state) : 0);
        item->setData(kVideoRole, img::isVideo(seen));
        item->setData(kDepthRole, l.depth); // le retrait réel reste visible quand un parent est filtré
        {
            const auto siblings = doc.childrenOf(doc.parentOf(i));
            const auto at = std::find(siblings.begin(), siblings.end(), i);
            const bool base = !l.clipped && at != siblings.end() && at + 1 != siblings.end() && doc.layer(*(at + 1)).clipped;
            item->setData(kClipRole, l.clipped && at != siblings.begin() ? 1 : base ? 2 : 0);
        }
        // Les recherches ouvrent les groupes pour la liste seulement.
        const bool opened = openAll ? l.group && pos + 1 < layers.size() && layers[pos + 1] >= doc.subtreeStart(i) : l.expanded;
        item->setData(kGroupRole, l.frame ? 3 : l.group ? (opened ? 2 : 1) : 0);
        item->setData(kSelectedRole, i != doc.activeOrNone() && doc.isSelected(i));
        item->setData(kShownRole, doc.parentOf(i) < 0 || doc.shown(doc.parentOf(i)));
        item->setData(kColorRole, int(l.color));
        bool linked = false;
        if (l.link)
            for (int k : doc.selectedLayers()) linked = linked || doc.layer(k).link == l.link;
        item->setData(kLinkedRole, linked);
        QString shared;
        if (l.shared) {
            QStringList names;
            for (const int k : img::propertyLinkMembers(doc, l.shared.group))
                if (k != i) names.prepend(QString::fromStdString(doc.layer(k).name));
            if (!names.isEmpty())
                shared = tr("Lié par propriété (%1) à : %2").arg(PropertyLinkDialog::names(l.shared.parts), names.join(QStringLiteral(", ")));
        }
        item->setData(kSharedRole, shared);
        item->setData(kMaskBadgeRole, maskBadges_ && thumbnailSize_ != ThumbnailSize::None);
        rowThumbnails(item, doc, i, thumbnailSide(thumbnailSize_), clipThumbnails_, pixelStretch_);
        if (l.frame) item->setData(kFrameTargetRole, int(session_->frameTarget(i)));
        int maskState = 0, maskTarget = -1; // rang du masque visé
        if (l.mask) {
            maskTarget = i == doc.activeOrNone() && session_->editingMask() && !session_->editingFilterMask() && !session_->editingVectorMask() ? doc.chosenMaskIndex() : -1;
            maskState = (l.mask->enabled ? 1 : 0) | (l.mask->linked ? 2 : 0) | (maskTarget == 0 ? 4 : maskTarget > 0 ? 32 : 0);
            item->setData(kMaskInvertedRole, l.mask->inverted);
            item->setData(kMaskDynamicRole, l.mask->dynamic ? QString::fromLatin1(Session::dynamicMaskIcon(l.mask->dynamic->kind)) : QString());
        }
        if (l.vmask) maskState |= (l.vmask->enabled ? 8 : 0) | (l.vmask->linked ? 16 : 0);
        item->setData(kMaskStateRole, maskState);
        item->setData(kVMaskTargetRole, i == doc.activeOrNone() && session_->editingVectorMask());
        item->setData(kMaskCountRole, composed ? l.mask->count() : 0);
        // Les masques composés suivants, dans l'ordre où ils se combinent
        for (int k = 1; composed && listOpen && k < l.mask->count(); ++k) {
            const img::LayerMask& m = l.mask->at(k);
            auto* e = rowItem(i, kMaskRowBase + k, Session::maskName(m, k));
            e->setFlags(e->flags() & ~Qt::ItemIsEditable & ~Qt::ItemIsDragEnabled & ~Qt::ItemIsDropEnabled);
            e->setData(kVisibleRole, m.enabled);
            e->setData(kShownRole, true);
            e->setData(kDepthRole, l.depth);
            e->setData(kClipRole, 0);
            e->setData(kSelectedRole, i != doc.activeOrNone() && doc.isSelected(i));
            e->setData(kMaskOpRole, int(m.op));
            e->setData(kMaskDynamicRole, m.dynamic ? QString::fromLatin1(Session::dynamicMaskIcon(m.dynamic->kind)) : QString());
            e->setData(kMaskStateRole, (m.enabled ? 1 : 0) | (m.linked ? 2 : 0) | (maskTarget == k ? 4 : 0) | (m.inverted ? 8 : 0));
            e->setData(kFilterMaskRole, maskThumbnail(m, doc.width(), doc.height()));
            QString what = m.inverted ? tr("%1, inversé").arg(Session::maskOpName(m.op)) : Session::maskOpName(m.op);
            if (m.dynamic) what = tr("%1, dynamique").arg(what);
            e->setToolTip(tr("%1 (%2)").arg(Session::maskName(m, k), what));
            e->setData(Qt::AccessibleDescriptionRole, what);
        }
        if (filtered && listOpen) { // « Filtres dynamiques » (masque filtrant), puis les filtres, le dernier en haut
            const img::SmartObject& sm = *l.smart;
            const auto addRow = [&](const QString& text, int code, bool visible, bool shown) {
                auto* e = rowItem(i, code, text);
                e->setFlags(e->flags() & ~Qt::ItemIsEditable & ~Qt::ItemIsDragEnabled & ~Qt::ItemIsDropEnabled);
                e->setData(kVisibleRole, visible);
                e->setData(kShownRole, shown);
                e->setData(kDepthRole, l.depth);
                e->setData(kClipRole, 0);
                e->setData(kSelectedRole, i != doc.activeOrNone() ? doc.isSelected(i) : filterPick_ == std::pair(l.uid, code) && !session_->editingFilterMask());
                return e;
            };
            QListWidgetItem* head = addRow(tr("Filtres dynamiques"), -3, sm.filtersEnabled, true);
            if (sm.filterMask) {
                head->setData(kFilterMaskRole, maskThumbnail(*sm.filterMask, doc.width(), doc.height()));
                const bool target = i == doc.activeOrNone() && session_->editingFilterMask();
                head->setData(kFilterStateRole, (sm.filterMask->enabled ? 1 : 0) | (target ? 2 : 0));
            }
            for (int k = static_cast<int>(sm.filters.size()) - 1; k >= 0; --k) {
                const img::SmartFilter& f = sm.filters[static_cast<size_t>(k)];
                addRow(QString::fromStdString(f.name), -10 - k, f.visible, sm.filtersEnabled);
            }
        }
        if (fxOpen) { // « Effets », puis chaque effet avec son œil
            const auto addRow = [&](const QString& text, int effect, bool visible) {
                auto* e = rowItem(i, effect, text);
                e->setFlags(e->flags() & ~Qt::ItemIsEditable & ~Qt::ItemIsDragEnabled & ~Qt::ItemIsDropEnabled);
                e->setData(kVisibleRole, visible);
                e->setData(kShownRole, l.style->enabled);
                e->setData(kDepthRole, l.depth);
                e->setData(kClipRole, 0);
                e->setData(kSelectedRole, i != doc.activeOrNone() && doc.isSelected(i));
            };
            addRow(tr("Effets"), -2, l.style->enabled);
            for (size_t k = 0; k < l.style->items.size(); ++k)
                addRow(QString::fromStdString(img::effectName(l.style->items[k].kind)), static_cast<int>(k), l.style->items[k].enabled);
        }
    }
    if (list_->count() > static_cast<int>(rows_.size())) trimRows(static_cast<int>(rows_.size()));
    if (pickedFilterRow() < 0) filterPick_.reset(); // sa ligne n'est plus montrée
    // L'image d'un cadre partage sa ligne. Un autre enfant masqué par un groupe fermé n'a pas de ligne.
    auto at = std::find(rows_.begin(), rows_.end(), doc.activeOrNone());
    if (at == rows_.end()) {
        const int frame = img::frameOf(doc, doc.activeOrNone());
        if (frame >= 0) at = std::find(rows_.begin(), rows_.end(), frame);
    }
    list_->setCurrentRow(at == rows_.end() ? -1 : static_cast<int>(at - rows_.begin()));
    // Ces deux boutons sont pour un seul calque, sans « Tout verrouiller » (PhotoCraft #31405) ; le masque refuse aussi le
    // verrou d'un groupe qui le contient
    const std::vector<int> chosen = doc.selectedLayers();
    const bool single = doc.hasActive() && chosen.size() < 2;
    fx_->setEnabled(single && session_->canStyle(doc.active()) && !(doc.activeLayer()->locks & img::LockAll));
    // Sans calque sélectionné, ni masque à ajouter ni calque à supprimer
    // Un calque qui a son masque de fusion reçoit ensuite un masque vectoriel, puis plus rien (PhotoCraft #2075)
    const bool masked = single && doc.activeLayer()->mask;
    addMask_->setEnabled(single && !(doc.activeLayer()->allLocks() & img::LockAll) && !(masked && (doc.activeLayer()->vmask || doc.activeLayer()->shape)));
    const QString give = masked ? tr("Ajouter un masque vectoriel") : tr("Ajouter un masque de fusion");
    addMask_->setToolTip(give);
    addMask_->setAccessibleName(give);
    if (auto* remove = footer_->findChild<QToolButton*>(QStringLiteral("deleteLayerButton"))) {
        remove->setEnabled(doc.hasActive() && (session_->editingMask() || session_->editingVectorMask() || !session_->deletionLocked()));
        const QString label = session_->editingFilterMask() ? tr("Supprimer le masque filtrant")
                              : session_->editingVectorMask() ? tr("Supprimer le masque vectoriel")
                              : session_->editingMask() ? tr("Supprimer le masque de fusion")
                              : session_->activeIsGroup() ? tr("Supprimer le groupe") : tr("Supprimer le calque");
        remove->setToolTip(label);
        remove->setAccessibleName(label);
    }
    // Comme les commandes Nouveau calque et Nouveau groupe (PhotoCraft #24475)
    if (auto* add = footer_->findChild<QToolButton*>(QStringLiteral("newLayerButton"))) add->setEnabled(doc.color.format.mode != img::ColorMode::Indexed);
    if (auto* add = footer_->findChild<QToolButton*>(QStringLiteral("newGroupButton"))) add->setEnabled(session_->layerModeRefusal().isEmpty());
    link_->setEnabled(session_->canLinkLayers());
    // Plusieurs calques : les valeurs du plus haut, quel que soit le dernier cliqué (PhotoCraft #31406)
    if (const img::Layer* a = doc.hasActive() && !chosen.empty() ? &doc.layer(*std::ranges::max_element(chosen)) : doc.activeLayer()) {
        setPassThroughOffered(blend_, a->group);
        selectBlendMode(blend_, a->blend);
        // Les modes que le mode de couleur ou la profondeur ne savent pas appliquer restent dans la liste, grisés ; le calque
        // garde le sien (PhotoCraft #31444)
        const std::vector<img::BlendMode> greyed = img::greyedModes(doc.color.format);
        if (auto* model = qobject_cast<QStandardItemModel*>(blend_->model()))
            for (int k = 0; k < blend_->count(); ++k)
                if (const QVariant v = blend_->itemData(k); v.isValid())
                    model->item(k)->setEnabled(std::ranges::find(greyed, static_cast<img::BlendMode>(v.toInt())) == greyed.end());
        // Les verrous qu'aucun des calques ne prend : ceux des pixels sans pixels propres, celui de la position sur un groupe
        // (PhotoCraft #32061)
        bool pixels = false, position = false;
        for (const int i : chosen.empty() ? std::vector<int>{doc.active()} : chosen) {
            const img::Layer& l = doc.layer(i);
            const bool board = l.artboard || l.frame;
            pixels |= board || (l.hasPixels() && !l.group && !l.text && !l.smart && !l.fill && !l.shape && !l.adjustment && !l.filterLayer);
            position |= board || !l.group;
        }
        // La même valeur n'est pas remise : elle effacerait celle qu'on tape
        if (const int v = (a->opacity * 100 + 127) / 255; opacity_->value() != v) opacity_->setValue(v);
        if (const int v = (a->fillOpacity * 100 + 127) / 255; fill_->value() != v) fill_->setValue(v);
        // « Tout verrouiller » coche les autres verrous et les grise, ainsi que le mode et l'opacité. L'arrière-plan
        // a ses pixels transparents et sa position verrouillés, et tous les verrous grisés, comme dans Photoshop.
        const bool all = a->locks & img::LockAll, background = a->background;
        const bool indexed = doc.color.format.mode == img::ColorMode::Indexed; // aucun verrou (PhotoCraft #17606)
        for (size_t k = 0; k < std::size(locks_); ++k) {
            const QSignalBlocker b(locks_[k]);
            const auto bit = kLockBits[k];
            const bool fixed = background && (bit == img::LockTransparency || bit == img::LockPosition);
            locks_[k]->setChecked(all || (a->locks & bit) || fixed);
            const bool applies = bit == img::LockTransparency || bit == img::LockPixels ? pixels : bit != img::LockPosition || position;
            locks_[k]->setEnabled(!background && !indexed && applies && (!all || bit == img::LockAll));
        }
        // Sur l'arrière-plan, changer le mode ou l'opacité le change en « Calque 0 » (comme PhotoCraft)
        // Le masque actif d'un calque de pixels RVB montré seul les grise aussi (PhotoCraft #19801)
        const img::Layer* shown = doc.activeLayer();
        const bool alone = session_->maskView() == 1 && doc.color.format.mode == img::ColorMode::Rgb && shown->mask->enabled && shown->hasPixels() &&
                           !shown->group && !shown->text && !shown->smart && !shown->fill && !shown->shape && !shown->adjustment;
        blend_->setEnabled(!all && !alone);
        opacity_->setEnabled(!all && !alone);
        fill_->setEnabled(!all && !alone && !a->group); // un groupe n'a pas de fond, comme dans Photoshop
    } else { // aucun calque actif (Désélectionner les calques) : grisés à Normal, 100 % et déverrouillés (PhotoCraft)
        setPassThroughOffered(blend_, false);
        selectBlendMode(blend_, img::BlendMode::Normal);
        opacity_->setValue(100);
        fill_->setValue(100);
        for (QWidget* w : {static_cast<QWidget*>(blend_), static_cast<QWidget*>(opacity_), static_cast<QWidget*>(fill_)}) w->setEnabled(false);
        for (QAbstractButton* lock : locks_) {
            const QSignalBlocker b(lock);
            lock->setChecked(false);
            lock->setEnabled(false);
        }
    }
}

bool LayersPanel::clickPastCrop(QObject* target, const QMouseEvent* press)
{
    if (target != cropRows_->viewport() || cropPreview_) return false;
    layout()->activate();
    QWidget* rows = list_->viewport();
    const QPointF at = rows->mapFromGlobal(press->globalPosition());
    if (press->button() == Qt::RightButton) { // la ligne est choisie, sans menu
        const QModelIndex row = list_->indexAt(at.toPoint());
        if (const int i = row.isValid() ? layerIndexOfRow(row.row()) : -1; session_ && i >= 0 && !session_->doc().isSelected(i)) session_->setActiveLayer(i);
        return true;
    }
    for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent e(type, at, press->globalPosition(), press->button(), type == QEvent::MouseButtonPress ? press->buttons() : Qt::NoButton, press->modifiers());
        QApplication::sendEvent(rows, &e);
    }
    return true;
}

void LayersPanel::setCropPreview(bool on, const QImage& image, const std::optional<QColor>& background)
{
    const bool was = std::exchange(cropPreview_, on);
    cropRows_->clear();
    const auto row = [this](const QString& name, const QPixmap& picture) {
        auto* item = new QListWidgetItem(name, cropRows_);
        item->setFlags(Qt::ItemIsEnabled);
        item->setData(kEffectRole, -1);
        item->setData(kVisibleRole, true);
        item->setData(kShownRole, true);
        const int side = thumbnailSide(thumbnailSize_);
        item->setData(kThumbSideRole, side);
        const QPixmap small = side > 0 ? picture.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation) : QPixmap();
        item->setData(kThumbHeightRole, side > 0 ? small.height() + 11 : 26); // la hauteur des vraies lignes : un appui y passe
        if (side > 0) item->setData(Qt::DecorationRole, small);
    };
    if (on) {
        const QPixmap picture = QPixmap::fromImage(image);
        row(tr("Aperçu du recadrage"), picture);
        if (background) {
            QPixmap plain(picture.isNull() ? QSize(1, 1) : picture.size());
            plain.fill(*background);
            row(tr("Arrière-plan"), plain);
        }
    }
    list_->setVisible(!on);
    cropRows_->setVisible(on);
    if (was != on) rebuild(); // les réglages grisés
}

const img::Document& LayersPanel::shownDoc() const
{
    const img::Document& doc = session_->doc();
    return resting_ && session_->isTransforming() && resting_->layerCount() == doc.layerCount() ? *resting_ : doc;
}

void LayersPanel::readBox()
{
    hold_ = session_ ? session_->headerHold(boxChanged && boxChanged()) : Session::HeaderHold();
    // Les calques qui se transforment sont hors de la pile : les lignes montrent ceux d'avant la boîte
    resting_ = hold_.rows ? std::make_unique<img::Document>(session_->restingDocument()) : nullptr;
    list_->setFocusPolicy(hold_.rows ? Qt::NoFocus : Qt::StrongFocus); // les flèches y choisiraient un autre calque
}

void LayersPanel::transformMoved()
{
    if ((session_ ? session_->headerHold(boxChanged && boxChanged()) : Session::HeaderHold()) == hold_) return;
    if (!hold_.rows && list_->hasFocus()) emit fieldLeft(); // Entrée et Échap vont à la boîte
    rebuild();
}

void LayersPanel::updateThumbnails()
{
    if (!session_) return;
    readBox();
    const img::Document& doc = shownDoc();
    std::vector<int> layerRows;
    for (size_t r = 0; r < rows_.size(); ++r)
        if (effects_[r] == -1) layerRows.push_back(rows_[r]);
    // Une retouche peut faire entrer ou sortir un calque du filtre (Vide, objet externe...)
    // sans changer la pile ni émettre layersChanged.
    if (visibleLayers() != layerRows || static_cast<int>(rows_.size()) != list_->count()) {
        rebuild();
        return;
    }
    const QSignalBlocker block(list_);
    for (int row = 0; row < list_->count(); ++row) {
        if (effects_[static_cast<size_t>(row)] == -3) {
            const img::Layer& l = doc.layer(layerIndexOfRow(row));
            if (l.smart && l.smart->filterMask) list_->item(row)->setData(kFilterMaskRole, maskThumbnail(*l.smart->filterMask, doc.width(), doc.height()));
            continue;
        }
        if (const int k = effects_[static_cast<size_t>(row)] - kMaskRowBase; k > 0) {
            const img::Layer& l = doc.layer(layerIndexOfRow(row));
            if (l.mask && k < l.mask->count()) list_->item(row)->setData(kFilterMaskRole, maskThumbnail(l.mask->at(k), doc.width(), doc.height()));
            continue;
        }
        if (effects_[static_cast<size_t>(row)] != -1) continue;
        const img::Layer& l = doc.layer(layerIndexOfRow(row));
        if (!l.text && list_->item(row)->data(kMissingFontRole).toBool() && img::psd::keptAdjustment(l).empty()) {
            rebuild(); // peint, ce n'est plus un réglage gardé
            return;
        }
        if (l.psd && !l.smart && !l.frame) {
            const auto state = smartState(l, session_);
            list_->item(row)->setData(kSmartRole, state ? 1 + int(*state) : 0);
        }
        rowThumbnails(list_->item(row), doc, layerIndexOfRow(row), thumbnailSide(thumbnailSize_), clipThumbnails_, pixelStretch_);
    }
}

void LayersPanel::setAdjustmentMenu(QMenu* menu)
{
    addAdjustment_->setMenu(menu);
}

QMenu* LayersPanel::adjustmentMenu() const { return addAdjustment_->menu(); }

void LayersPanel::setStyleMenu(QMenu* menu)
{
    fx_->setMenu(menu);
}

void LayersPanel::toggleVisible(int i)
{
    const img::Document& doc = session_->doc();
    const bool visible = !doc.layer(i).visible;
    const recorder::Op shown{.kind = recorder::Kind::ShowLayer, .v = {double(visible), double(recorder::ordinal(doc, i))}, .text = doc.layer(i).name};
    session_->setLayerVisible(i, visible);
    if (doc.layer(i).visible == visible) recorder::add(shown);
}

void LayersPanel::addColorItems(QMenu* menu)
{
    if (!session_) return;
    const int active = session_->doc().activeOrNone();
    const int current = active >= 0 ? session_->doc().layer(active).color : 0;
    for (int c = 0; c < static_cast<int>(layerColors().size()); ++c) {
        QAction* a = menu->addAction(layerColorIcon(c), layerColorName(c));
        a->setCheckable(true);
        a->setChecked(c == current);
        a->setData(c);
        a->setObjectName(QStringLiteral("layerColor%1").arg(c));
        // La couleur va à tous les calques sélectionnés
        connect(a, &QAction::triggered, this, [this, c] {
            if (!session_) return;
            session_->setLayerColor(c);
            recorder::add({.kind = recorder::Kind::LayerColor, .v = {double(c)}});
        });
    }
}

void LayersPanel::collapseAllGroups()
{
    if (!session_) return;
    session_->collapseAllGroups();
    recorder::add({.kind = recorder::Kind::CollapseGroups});
}

void LayersPanel::collapseEffects(const img::Document& doc)
{
    for (const img::Layer& l : doc.layers())
        if ((l.style && !l.style->items.empty()) || (l.smart && !l.smart->filters.empty())) fxClosed_.insert(l.uid);
}

// Ctrl sur une vignette qu'un clic récupère comme sélection : la main, et le signe de ce qu'il fait (PhotoCraft #7824)
// Alt sur la ligne entre deux calques : le crochet vers le calque du dessous, avec un signe interdit pour libérer (#1642)
void LayersPanel::updateLoadCursor(std::optional<QPoint> over, Qt::KeyboardModifiers mods)
{
    const QPoint pos = hoverAt_ = over.value_or(QPoint());
    const QModelIndex at = over && session_ ? list_->indexAt(pos) : QModelIndex();
    if (!over) modifierWatch_.reset();
    else if (!modifierWatch_) {
        struct Watch : QObject {
            LayersPanel* panel;
            explicit Watch(LayersPanel* p) : panel(p) { qApp->installEventFilter(this); }
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) && !QApplication::mouseButtons()) {
                    const auto* key = static_cast<QKeyEvent*>(event);
                    if (key->key() == Qt::Key_Alt || key->key() == Qt::Key_Control || key->key() == Qt::Key_Shift) panel->updateLoadCursor(panel->hoverAt_, key->modifiers());
                }
                return QObject::eventFilter(watched, event);
            }
        };
        modifierWatch_ = std::make_unique<Watch>(this);
    }
    const int i = at.isValid() ? layerIndexOfRow(at.row()) : -1;
    bool loads = false;
    if (i >= 0 && i < session_->doc().layerCount() && (mods & Qt::ControlModifier)) {
        const img::Layer& l = session_->doc().layer(i);
        const MenuPart part = LayerDelegate::menuPartAt(list_->visualRect(at), at, pos);
        loads = part == MenuPart::VectorMask || (part == MenuPart::Thumbnail && !l.group && !l.background) ||
                (part == MenuPart::Mask && (!LayerDelegate::isMaskRow(at) || LayerDelegate::filterMaskBox(list_->visualRect(at), at).contains(pos)));
    }
    if (const int row = over && mods == Qt::AltModifier ? clipLineRow(pos) : -1; row >= 0) {
        const bool release = session_->doc().layer(layerIndexOfRow(row)).clipped;
        return list_->viewport()->setCursor(paintcursors::iconAt(release ? QStringLiteral("clip-release") : QStringLiteral("clip-below"), {14, 16}, devicePixelRatioF()));
    }
    if (!loads) return list_->viewport()->unsetCursor();
    using paintcursors::Mark;
    const bool add = mods & Qt::ShiftModifier, cut = mods & Qt::AltModifier;
    list_->viewport()->setCursor(paintcursors::iconAt(QStringLiteral("pointer"), {8, 2}, devicePixelRatioF(),
                                                      add && cut ? Mark::Intersect : add ? Mark::Add : cut ? Mark::Subtract : Mark::None));
}

// 3 px au-dessus de la ligne, 5 au-dessous, comme Photoshop ; les deux calques se suivent dans le même groupe (PhotoCraft #1642)
int LayersPanel::clipLineRow(QPoint pos) const
{
    const QModelIndex at = list_->indexAt(pos);
    if (!session_ || !at.isValid() || pos.x() < LayerDelegate::eyeEnd(list_->visualRect(at), at)) return -1;
    const QRect r = list_->visualRect(at);
    const int above = pos.y() > r.bottom() - 3 ? at.row() : pos.y() < r.top() + 5 ? at.row() - 1 : -1;
    if (above < 0 || above + 1 >= list_->count()) return -1;
    const img::Document& doc = session_->doc();
    const int upper = layerIndexOfRow(above), lower = layerIndexOfRow(above + 1);
    if (upper < 0 || lower < 0 || upper >= doc.layerCount() || lower >= doc.layerCount() || upper == lower || doc.parentOf(upper) != doc.parentOf(lower) ||
        doc.subtreeStart(upper) - 1 != lower) return -1;
    return doc.layer(upper).clipped || doc.canClip(upper) ? above : -1;
}

// Un clic qui choisit un calque rend la cible à l'image : la prochaine retouche atteint tout le calque, plus la seule couche
// choisie. Le même calque recliqué quitte une couche alpha, pas une couche de couleur (PhotoCraft #29031)
void LayersPanel::targetComposite(bool same)
{
    if (!session_ || session_->inQuickMask() || session_->doc().color.format.mode == img::ColorMode::Multichannel) return;
    if (session_->alphaTarget() >= 0 || (!same && !session_->allColorsTargeted())) session_->selectChannel(-1, false);
}

// Un masque lâché sans dépôt choisit son calque et vise l'image, sans étape d'historique (PhotoCraft #20875)
void LayersPanel::maskReleased(uint64_t uid)
{
    const int i = session_ ? session_->doc().indexOfUid(uid) : -1;
    if (i < 0) return;
    targetComposite(session_->doc().selectedLayers() == std::vector<int>{i});
    session_->setActiveLayer(i);
    session_->setEditingMask(false);
    if (session_->editingVectorMask()) session_->setEditingVectorMask(false);
}

void LayersPanel::clicked(int row, Click what, Qt::KeyboardModifiers mods)
{
    if (!session_ || row < 0 || row >= list_->count()) return;
    const int i = layerIndexOfRow(row);
    // Ligne d'un masque composé : les gestes de la vignette du premier, sur ce masque
    const int code = effects_[static_cast<size_t>(row)];
    int k = 0;
    switch (what) {
    case Click::MaskRow: what = Click::MaskThumb; break;
    case Click::MaskRowToggle: what = Click::MaskToggle; break;
    case Click::MaskRowLink: what = Click::Link; break;
    case Click::SelectMaskRow: what = Click::SelectMask; break;
    case Click::MaskRowAlone: what = Click::MaskAlone; break;
    case Click::MaskRowOverlay: what = Click::MaskOverlay; break;
    default: break;
    }
    if (code >= kMaskRowBase) k = code - kMaskRowBase;
    const bool filterRow = what == Click::Row || what == Click::SmartFilterEdit || what == Click::SmartFilterOptions;
    if (!filterRow) pickFilter({});
    // L'Arrière-plan n'a pas de transparence à charger : un simple clic (PhotoCraft #7165)
    if (what == Click::SelectPixels && session_->doc().layer(i).background) what = Click::LayerThumb, mods = {};
    if (what == Click::SelectPixels || what == Click::SelectMask || what == Click::SelectVectorMask) {
        // Ctrl + clic : nouvelle sélection ; Maj l'ajoute, Alt la soustrait, les deux gardent l'intersection
        const img::Mask::Op op = (mods & Qt::ShiftModifier) && (mods & Qt::AltModifier) ? img::Mask::Op::Intersect
                                 : (mods & Qt::ShiftModifier)                           ? img::Mask::Op::Add
                                 : (mods & Qt::AltModifier)                             ? img::Mask::Op::Subtract
                                                                                        : img::Mask::Op::Replace;
        if (what == Click::SelectVectorMask) session_->selectFromVectorMask(i, op);
        else session_->selectFromLayer(i, what == Click::SelectMask, op, k);
        const img::Document& doc = session_->doc();
        if (const img::Layer& l = doc.layer(i); what == Click::SelectPixels && img::isVideo(l) && l.video->path.empty() && !doc.hasSelection() &&
                                                op == img::Mask::Op::Replace)
            emit blankVideoEmpty();
        const bool own = i == doc.activeOrNone();
        const auto source = what == Click::SelectMask ? recorder::Op::LayerMask : what == Click::SelectVectorMask ? recorder::Op::VectorMask : recorder::Op::Transparency;
        const auto& masks = doc.layer(i).mask;
        const int rank = what == Click::SelectMask && masks && masks->count() > 1 ? k + 1 : 0;
        recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), double(source), own ? 0 : double(recorder::ordinal(doc, i)), double(rank)},
                       .text = own ? std::string() : doc.layer(i).name});
        return;
    }
    if (what == Click::MaskToggle || what == Click::Link || what == Click::VectorMaskToggle || what == Click::VectorMaskLink) {
        // Le masque de cette ligne ; le calque actif reste choisi (PhotoCraft)
        const img::Layer& l = session_->doc().layer(i);
        const bool vector = what == Click::VectorMaskToggle || what == Click::VectorMaskLink;
        if (vector ? !l.vmask : !l.mask || k >= l.mask->count()) return;
        const int active = session_->doc().activeOrNone();
        if (i != active) recorder::add(recorder::layer(session_->doc(), i));
        const auto turned = [&](const auto& mask, bool link) { return link ? !mask.linked : !mask.enabled; };
        switch (what) {
        case Click::MaskToggle: session_->setMaskEnabled(turned(l.mask->at(k), false), i, k); break;
        case Click::Link: session_->setMaskLinked(turned(l.mask->at(k), true), i, k); break;
        case Click::VectorMaskToggle: session_->setVectorMaskEnabled(turned(*l.vmask, false), i); break;
        default: session_->setVectorMaskLinked(turned(*l.vmask, true), i); break;
        }
        if (const auto& mask = session_->doc().layer(i).mask; !vector && mask && mask->count() > 1)
            recorder::maskEdit(what == Click::MaskToggle ? recorder::Op::MaskEnabled : recorder::Op::MaskLinked,
                               what == Click::MaskToggle ? mask->at(k).enabled : mask->at(k).linked, k);
        else recorder::command(what == Click::MaskToggle    ? "layer.layerMask.enabled"
                          : what == Click::Link             ? "layer.layerMask.linked"
                          : what == Click::VectorMaskToggle ? "layer.vectorMask.enabled"
                                                            : "layer.vectorMask.linked");
        if (i != active && active >= 0) recorder::add(recorder::layer(session_->doc(), active));
        return;
    }
    if (what == Click::ShowOnly) {
        const int active = session_->doc().activeOrNone();
        if (i != active) recorder::add(recorder::layer(session_->doc(), i));
        if (session_->showOnly(i)) recorder::add({.kind = recorder::Kind::ShowOnly});
        if (i != active && active >= 0) recorder::add(recorder::layer(session_->doc(), active));
        return;
    }
    if (what == Click::ColorMenu) {
        target(i);
        QMenu menu(this);
        // D'abord un clic sur l'œil, puis Alt + clic (PhotoCraft #17359)
        connect(menu.addAction(session_->doc().layer(i).visible ? tr("Masquer ce calque") : tr("Afficher ce calque")), &QAction::triggered, this,
                [this, i] { toggleVisible(i); });
        connect(menu.addAction(tr("Afficher/Masquer tous les autres calques")), &QAction::triggered, this, [this, row] { clicked(row, Click::ShowOnly); });
        menu.addSeparator();
        addColorItems(&menu);
        menu_ = &menu;
        QAction* chosen = colorChoice_ >= 0 ? menu.actions().value(colorChoice_) : menu.exec(QCursor::pos());
        menu_ = nullptr;
        if (chosen) chosen->trigger();
        return;
    }
    if (what == Click::Unlock && !session_->doc().layer(i).background) { // le cadenas d'un autre calque ôte ses verrous (PhotoCraft #4723)
        const uint8_t locks = session_->doc().layer(i).locks;
        session_->unlockLayer(i);
        if (i == session_->doc().activeOrNone()) recorder::add({.kind = recorder::Kind::Lock, .v = {double(locks), 0}});
        return;
    }
    if (what == Click::Unlock || what == Click::FromBackground)
        if (const QString why = session_->layerModeRefusal(); !why.isEmpty()) { // l'Arrière-plan y reste (PhotoCraft #16762)
            emit refused(why);
            return;
        }
    if (what == Click::Unlock) { // directement « Calque 0 », sans boîte de dialogue
        session_->setActiveLayer(i);
        session_->layerFromBackground(tr("Calque 0"));
        recorder::command("layer.new.layerFromBackground", {"l:" + tr("Calque 0").toStdString()}, true);
        return;
    }
    if (what == Click::ToggleClip) {
        // Écrêter garde le calque actif, libérer choisit celui du dessus (PhotoCraft #1642)
        const int active = session_->doc().activeOrNone();
        const auto before = recorder::picked(session_->doc());
        const auto line = recorder::layer(session_->doc(), i);
        if (!session_->toggleClippingAt(i)) return;
        const bool on = session_->doc().layer(i).clipped;
        if (i != active) on ? recorder::add(line) : recorder::selection(session_->doc(), before);
        recorder::command("layer.createClippingMask", {on ? img::atn::kClippingOn : img::atn::kClippingOff});
        if (on && i != active && active >= 0) recorder::add(recorder::layer(session_->doc(), active));
        return;
    }
    if (what == Click::EditText) {
        session_->setActiveLayer(i);
        emit editTextRequested(i);
        return;
    }
    if (what == Click::EditAdjustment) {
        session_->setActiveLayer(i);
        emit editAdjustment(i);
        return;
    }
    if (what == Click::EditContents) {
        session_->setActiveLayer(i);
        if (session_->doc().layer(i).smart) emit editContentsRequested(i);
        return;
    }
    if (what == Click::FromBackground) {
        session_->setActiveLayer(i);
        if (const auto l = askNewLayer(this, tr("Calque 0"), 0, session_->doc().color.format)) {
            session_->layerFromBackground(l->name, l->mode, l->opacity);
            session_->amendLayerColor(l->color);
            recorder::command("layer.new.layerFromBackground", {"l:" + l->name.toStdString()}, true);
            if (l->mode != img::BlendMode::Normal || l->opacity != 100) recorder::add({.kind = recorder::Kind::SetLayer, .v = {double(l->opacity), double(l->mode)}});
            if (l->color != 0) recorder::add({.kind = recorder::Kind::LayerColor, .v = {double(l->color)}});
        }
        return;
    }
    if (what == Click::FilterMask || what == Click::FilterMaskToggle || what == Click::SmartFilterEdit || what == Click::SmartFilterOptions ||
        what == Click::Row) {
        session_->setActiveLayer(i);
        const img::Layer& l = session_->doc().layer(i);
        if (!l.smart) return;
        if (filterRow) pickFilter({{l.uid, code}});
        if (what == Click::FilterMask) session_->setEditingFilterMask(true);
        else if (what == Click::FilterMaskToggle && l.smart->filterMask) {
            const bool on = !l.smart->filterMask->enabled;
            session_->editSmartFilters(i, on ? tr("Activer le masque filtrant") : tr("Désactiver le masque filtrant"),
                                       [on](img::SmartObject& sm) { sm.filterMask->enabled = on; });
        } else if (what == Click::SmartFilterEdit) emit editSmartFilterRequested(i, -10 - code);
        else if (what == Click::SmartFilterOptions) emit smartFilterOptionsRequested(i, -10 - code);
        return;
    }
    if (what == Click::Style) {
        target(i);
        session_->setActiveLayer(i);
        const int effect = effects_[static_cast<size_t>(row)];
        const img::Layer& l = session_->doc().layer(i);
        int kind = -1;
        if (effect >= 0 && l.style && effect < static_cast<int>(l.style->items.size())) kind = static_cast<int>(l.style->items[static_cast<size_t>(effect)].kind);
        emit editStyle(i, kind);
        return;
    }
    if (what == Click::FxExpand) {
        toggleFxList(session_->doc().layer(i).uid);
        return;
    }
    if (what == Click::Expand || what == Click::ExpandAll) {
        if (session_->doc().layer(i).frame || listsClosedContents()) return; // l'ouverture est imposée dans cette vue
        const auto scope = what == Click::ExpandAll ? Session::GroupScope::All : Session::GroupScope::Single;
        session_->setGroupExpanded(i, !session_->doc().layer(i).expanded, scope);
        return;
    }
    const std::vector<int> chosen = session_->doc().selectedLayers();
    if (what == Click::Toggle || what == Click::Range) {
        const auto before = recorder::picked(session_->doc());
        if (what == Click::Toggle) session_->toggleLayerSelected(i);
        else session_->selectLayerRange(i, rows_);
        recorder::selection(session_->doc(), before);
        targetComposite(session_->doc().selectedLayers() == chosen);
        return;
    }
    targetComposite(chosen == std::vector<int>{i});
    const auto before = recorder::picked(session_->doc());
    session_->setActiveLayer(i);
    recorder::selection(session_->doc(), before);
    const img::Layer& l = session_->doc().layer(i);
    const bool masked = session_->editingMask();
    switch (what) {
    case Click::LayerThumb:
    case Click::MaskThumb:
    {
        const int chosen = session_->doc().chosenMaskIndex();
        if (what == Click::MaskThumb && session_->hasMask()) session_->chooseMask(k);
        session_->setEditingMask(what == Click::MaskThumb);
        if (session_->doc().chosenMaskIndex() != chosen) recorder::maskEdit(recorder::Op::MaskChosen, 0, k);
        else if (session_->editingMask() != masked) recorder::add({.kind = recorder::Kind::TargetMask, .v = {double(!masked)}});
        emit thumbnailClicked(i, what == Click::MaskThumb);
        break;
    }
    case Click::VectorMaskProperties: emit propertiesRequested(); break;
    // Un second clic sur le masque vectoriel visé rend la cible au calque (PhotoCraft #16783)
    case Click::VectorMaskThumb:
        session_->setEditingVectorMask(!session_->editingVectorMask());
        recorder::add({.kind = recorder::Kind::TargetMask, .v = {session_->editingVectorMask() ? 2. : 0.}});
        break;
    // Alt + clic : le masque seul, ou l'image s'il l'était déjà ; Alt + Maj + clic : la surimpression (Photoshop)
    case Click::MaskAlone:
    case Click::MaskOverlay: {
        const int view = what == Click::MaskAlone ? 1 : 2;
        const bool other = session_->hasMask() && session_->doc().chosenMaskIndex() != k;
        if (other) session_->chooseMask(k); // la vue passe d'un masque à l'autre sans se fermer
        session_->setMaskView(session_->maskView() == view && !other ? 0 : view);
        break;
    }
    default: break;
    }
}

// Clic sur le nom d'un calque de dégradé : son masque redevient la cible, comme à la création (PhotoCraft, target_on_click) ;
// les autres remplissages visent toujours le leur. Sur celui d'un plan de travail masqué, son masque aussi
void LayersPanel::fillNameClicked(int i)
{
    if (!session_ || i < 0 || i != session_->doc().activeOrNone()) return;
    const img::Layer& l = session_->doc().layer(i);
    if (l.fill && l.mask && !l.shape && l.fill->kind == img::FillContent::Kind::Gradient) session_->setEditingMask(true);
    // Un plan de travail masqué vise son masque ; la couche de couleur choisie s'en va avant lui (PhotoCraft #28376)
    if (l.artboard && l.mask) {
        if (session_->alphaTarget() < 0 && !session_->allColorsTargeted() && !session_->maskView()) session_->selectChannel(-1, false);
        session_->setEditingMask(true);
    }
}

// Clic droit sur « Filtres dynamiques » ou sur un filtre : le menu de Photoshop
void LayersPanel::smartFilterMenu(int layer, int code, QPoint globalPos)
{
    if (!session_ || layer < 0 || layer >= session_->doc().layerCount() || !session_->doc().layer(layer).smart) return;
    const img::SmartObject& sm = *session_->doc().layer(layer).smart;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("smartFilterMenu"));
    QPointer<Session> s = session_;
    const auto edit = [s, layer](const QString& label, std::function<void(img::SmartObject&)> fn) {
        const Session::Later later(s);
        return s && s->editSmartFilters(layer, label, fn);
    };
    if (code <= -10) {
        const int k = -10 - code;
        if (k >= static_cast<int>(sm.filters.size())) return;
        const bool visible = sm.filters[static_cast<size_t>(k)].visible;
        connect(menu.addAction(tr("Modifier le filtre dynamique")), &QAction::triggered, this, [this, layer, k] { emit editSmartFilterRequested(layer, k); });
        connect(menu.addAction(tr("Modifier les options de fusion du filtre dynamique")), &QAction::triggered, this,
                [this, layer, k] { emit smartFilterOptionsRequested(layer, k); });
        connect(menu.addAction(visible ? tr("Désactiver le filtre dynamique") : tr("Activer le filtre dynamique")), &QAction::triggered, this,
                [this, edit, layer, k, visible, step = Session::filterEyeLabel(sm.filters[static_cast<size_t>(k)], !visible)] {
                    edit(step,
                         [k, visible](img::SmartObject& o) { o.filters[static_cast<size_t>(k)].visible = !visible; });
                    if (session_ && layer < session_->doc().layerCount() && session_->doc().layer(layer).smart) recordFilterEye(session_->doc(), layer, k, !visible);
                });
        connect(menu.addAction(tr("Supprimer le filtre dynamique")), &QAction::triggered, this, [edit, k] {
            edit(tr("Supprimer le filtre dynamique"), [k](img::SmartObject& o) {
                o.filters.erase(o.filters.begin() + k);
                if (o.filters.empty()) o.filterMask.reset(); // le masque part avec le dernier filtre (PhotoCraft)
            });
        });
    } else {
        const bool mask = sm.filterMask.has_value(), maskOn = mask && sm.filterMask->enabled;
        QAction* toggleMask = menu.addAction(maskOn || !mask ? tr("Désactiver le masque filtrant") : tr("Activer le masque filtrant"));
        toggleMask->setEnabled(mask);
        connect(toggleMask, &QAction::triggered, this, [edit, maskOn] {
            edit(maskOn ? tr("Désactiver le masque filtrant") : tr("Activer le masque filtrant"),
                 [maskOn](img::SmartObject& o) { o.filterMask->enabled = !maskOn; });
        });
        QAction* deleteMask = menu.addAction(tr("Supprimer le masque filtrant"));
        deleteMask->setEnabled(mask);
        connect(deleteMask, &QAction::triggered, this, [edit] { edit(tr("Supprimer le masque filtrant"), [](img::SmartObject& o) { o.filterMask.reset(); }); });
        QAction* addMask = menu.addAction(tr("Ajouter un masque filtrant"));
        addMask->setEnabled(!mask && !img::keptFilter(sm));
        connect(addMask, &QAction::triggered, this, [this, layer] {
            if (session_) session_->addFilterMask(layer);
        });
        menu.addSeparator();
        const bool on = sm.filtersEnabled;
        connect(menu.addAction(on ? tr("Désactiver les filtres dynamiques") : tr("Activer les filtres dynamiques")), &QAction::triggered, this, [this, edit, layer, on] {
            const bool edited = edit(Session::filtersEyeLabel(!on), [on](img::SmartObject& o) { o.filtersEnabled = !on; });
            if (edited && session_) recordFilterEye(session_->doc(), layer, -1, !on);
        });
        connect(menu.addAction(tr("Effacer les filtres dynamiques")), &QAction::triggered, this, [edit] {
            edit(Session::clearFiltersLabel(), [](img::SmartObject& o) {
                o.filters.clear();
                o.filterMask.reset();
            });
        });
    }
    if (menuChoice_ >= 0) { // tests : le choix sans ouvrir le menu
        const QList<QAction*> actions = menu.actions();
        QList<QAction*> items;
        for (QAction* a : actions)
            if (!a->isSeparator()) items << a;
        const int c = std::exchange(menuChoice_, -1);
        if (c < items.size() && items[c]->isEnabled()) items[c]->trigger();
        return;
    }
    menu.exec(globalPos);
}

void LayersPanel::setRollover(int layer)
{
    rollover_ = layer;
    for (int r = 0; r < list_->count() && r < static_cast<int>(rows_.size()); ++r) {
        QListWidgetItem* item = list_->item(r);
        const bool on = layer >= 0 && rows_[static_cast<size_t>(r)] == layer && item->data(kEffectRole).toInt() == -1;
        if (item->data(kRolloverRole).toBool() != on) item->setData(kRolloverRole, on);
    }
}

bool LayersPanel::rolloverTinted(int row) const
{
    return row >= 0 && row < list_->count() && list_->item(row)->data(kRolloverRole).toBool();
}

void LayersPanel::setPixelStretch(double stretch)
{
    if (std::exchange(pixelStretch_, stretch) == stretch) return;
    rebuild();
    list_->doItemsLayout();
}

void LayersPanel::setThumbnails(ThumbnailSize size, bool clip)
{
    if (thumbnailSize_ == size && clipThumbnails_ == clip) return;
    thumbnailSize_ = size;
    clipThumbnails_ = clip;
    QSettings settings;
    settings.setValue(QStringLiteral("layers/thumbnailSize"), int(size));
    settings.setValue(QStringLiteral("layers/clipThumbnails"), clip);
    rebuild();
    list_->doItemsLayout();
}

void LayersPanel::setFiltersShown(bool on)
{
    filterRow_->setVisible(on);
    QSettings().setValue(QStringLiteral("layers/showFilters"), on);
}

bool LayersPanel::filtersShown() const
{
    return !filterRow_->isHidden();
}
