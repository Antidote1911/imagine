// Plan de travail. Les poignées et les boutons restent de taille fixe dans la vue.
#include "canvaswidget.h"
#include "paintcursors.h"

#include "core/artboard.h"
#include "core/effects.h"
#include "core/stroke.h"
#include "core/nativepixels.h"
#include "core/fileformat.h"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

#include <cmath>

namespace {
constexpr QPoint directions[] = {{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}};
constexpr int firstPlus = 8;
constexpr double plusOffset = 22, plusRadius = 9;

QRect pixels(img::Rect r) { return {r.x, r.y, r.w, r.h}; }

QRectF onScreen(const CanvasWidget& view, QRect r)
{
    return {view.fromDoc(r.topLeft()), view.fromDoc(r.topLeft() + QPoint(r.width(), r.height()))};
}

QPointF handle(QRectF r, int part)
{
    const bool plus = part >= firstPlus;
    const QPoint d = directions[plus ? 2 * (part - firstPlus) + 1 : part];
    const double gap = plus ? plusOffset : 0;
    return r.center() + QPointF(d.x() * (r.width() / 2 + gap), d.y() * (r.height() / 2 + gap));
}

QFont labelFont(QFont font, bool bold = false)
{
    font.setPointSizeF(std::max(7.0, font.pointSizeF() * 0.9));
    font.setBold(bold);
    return font;
}

// Un bord peut croiser son opposé. Maj sur un coin conserve les proportions, Alt fixe le centre.
QRect resized(QRect r, QPoint dir, QPoint delta, Qt::KeyboardModifiers mods)
{
    const bool centre = mods & Qt::AltModifier;
    const auto span = [centre](int start, int length, int side, int move) {
        const int a = start + (side < 0 ? move : side && centre ? -move : 0);
        const int b = start + length + (side > 0 ? move : side && centre ? -move : 0);
        return std::pair{std::min(a, b), std::max(1, std::abs(b - a))};
    };
    if ((mods & Qt::ShiftModifier) && dir.x() && dir.y()) {
        const int factor = centre ? 2 : 1;
        const double dx = dir.x() * r.width() + factor * delta.x();
        const double dy = dir.y() * r.height() + factor * delta.y();
        const double ratio = std::max(std::abs(dx) / r.width(), std::abs(dy) / r.height());
        const auto axis = [centre, ratio](int start, int size, int side, double towards) {
            const int length = std::clamp(qRound(size * ratio), 1, img::kMaxDocumentSide);
            if (centre) return std::pair{qRound(start + (size - length) / 2.0), length};
            return std::pair{start + (side < 0 ? size : 0) - (towards < 0 ? length : 0), length};
        };
        const auto [x, w] = axis(r.x(), r.width(), dir.x(), dx);
        const auto [y, h] = axis(r.y(), r.height(), dir.y(), dy);
        return {x, y, w, h};
    }
    const auto [x, w] = span(r.x(), r.width(), dir.x(), delta.x());
    const auto [y, h] = span(r.y(), r.height(), dir.y(), delta.y());
    return {x, y, w, h};
}
} // namespace

int CanvasWidget::activeArtboard() const
{
    const auto& d = session_->doc();
    const int b = img::artboardOf(d, d.activeOrNone());
    return b >= 0 && d.layer(b).visible ? b : -1;
}

int CanvasWidget::artboardPartAt(QPointF pos) const
{
    const int b = activeArtboard();
    if (b < 0) return -1;
    const auto& layer = session_->doc().layer(b);
    const QRectF r = onScreen(*this, pixels(layer.artboard->rect));
    int hit = -1;
    double best = 1e9;
    for (int part = 0; part < 12; ++part) {
        const double distance = QLineF(pos, handle(r, part)).length();
        if (distance <= (part < firstPlus ? 6.0 : plusRadius + 2) && distance < best) {
            hit = part;
            best = distance;
        }
    }
    return hit;
}

int CanvasWidget::artboardLabelAt(QPointF pos) const
{
    if (!extras_.artboardNames) return -1;
    const auto& d = session_->doc();
    const QFontMetricsF plain(labelFont(font())), bold(labelFont(font(), true));
    const int active = activeArtboard();
    for (int i = d.layerCount() - 1; i >= 0; --i) {
        const auto& layer = d.layer(i);
        if (!layer.artboard || !layer.visible) continue;
        const QPointF at = fromDoc(pixels(layer.artboard->rect).topLeft()) - QPointF(0, 5);
        if ((i == active ? bold : plain).boundingRect(QString::fromStdString(layer.name)).translated(at).adjusted(-2, -2, 2, 2).contains(pos)) return i;
    }
    return -1;
}

namespace {
// Zone que laisse apparaître un calque libre, effets compris. styleFrame garde en mémoire
// les limites exactes des pixels tant que les tuiles n'ont pas changé.
img::Rect looseBounds(const img::Document& doc, int index)
{
    const img::Layer& l = doc.layer(index);
    if (!l.visible || l.opacity == 0 || l.adjustment) return {};
    img::Rect r;
    if (l.group) {
        for (const int child : doc.childrenOf(index)) r = r.united(looseBounds(doc, child));
    } else if (l.filterLayer) r = doc.bounds();
    else if (l.vmask && l.vmask->enabled && !l.vmask->inverted) {
        r = img::shownBounds(doc, index);
        if (!l.fill) r = r.intersected(doc.styleFrame(index));
    } else r = doc.styleFrame(index);
    if (r.empty()) return {};
    int margin = l.style && l.style->active() ? img::effectsMargin(*l.style) : 0;
    if (l.stroke) margin += qCeil(img::strokeReach(*l.stroke));
    return {r.x - margin, r.y - margin, r.w + 2 * margin, r.h + 2 * margin};
}

// Vrai si tous les pixels du plan dans canvas sont opaques. Le résultat ne dépend que du contenu : gardé en mémoire
// par révision du tampon.
bool opaqueOver(const img::Plane& p, img::Rect canvas)
{
    struct Known {
        uint64_t revision;
        img::Rect area;
        bool opaque;
    };
    static std::vector<Known> known; // fil de l'interface seulement
    const img::Rect area = canvas.translated(-p.x, -p.y);
    for (const Known& k : known)
        if (k.revision == p.pixels.revision() && k.area == area) return k.opaque;
    const auto& color = p.pixels.color();
    const bool outside = p.pixels.fillValue().a == 255;
    bool opaque = true;
    std::vector<float> native;
    for (int ty = img::floorDiv(area.y, img::kTile); opaque && ty <= img::floorDiv(area.bottom() - 1, img::kTile); ++ty)
        for (int tx = img::floorDiv(area.x, img::kTile); opaque && tx <= img::floorDiv(area.right() - 1, img::kTile); ++tx) {
            const img::Rect part = area.intersected({tx * img::kTile, ty * img::kTile, img::kTile, img::kTile});
            const img::Tile* tile = p.pixels.tile(tx, ty);
            if (!tile) opaque = outside;
            else if (tile->gray) continue; // masque : opaque partout
            else if (color) {
                const auto n = static_cast<size_t>(color->format.channels());
                native.resize(static_cast<size_t>(part.w) * static_cast<size_t>(part.h) * n);
                img::readNative(p.pixels, *color, part, native.data());
                for (size_t i = static_cast<size_t>(color->format.colors()); opaque && i < native.size(); i += n) opaque = native[i] >= 1;
            } else
                for (int y = part.y; opaque && y < part.bottom(); ++y) {
                    const uint8_t* px = tile->at(part.x - tx * img::kTile, y - ty * img::kTile);
                    for (int x = 0; opaque && x < part.w; ++x) opaque = px[4 * x + 3] == 255;
                }
        }
    if (known.size() >= 16) known.erase(known.begin());
    known.push_back({p.pixels.revision(), area, opaque});
    return opaque;
}

// Calques visibles qui couvrent tout le document, hors des plans de travail, ajoutés de bas en haut. Les pixels (calque
// de pixels ou objet dynamique, aussi dans un groupe ordinaire) ouvrent l'espace entre les plans, sauf si un calque de
// remplissage reste visible au-dessus d'eux ; des pixels opaques le cachent (PhotoCraft #19313).
struct CanvasWide {
    const img::Document& doc;
    bool layer = false, pixels = false, fill = false;

    static bool plain(const img::Layer& l)
    {
        return (l.group || l.blend == img::BlendMode::Normal) && !l.clipped && l.opacity == 255 && l.fillOpacity == 255 && !(l.mask && l.mask->shown()) &&
               !(l.vmask && l.vmask->enabled) && !(l.style && l.style->active()) && l.advanced.isDefault();
    }
    void add(int index, bool passes)
    {
        const img::Layer& l = doc.layer(index);
        if (l.fill) fill = true;
        else if (l.group) {
            passes = passes && (l.blend == img::BlendMode::Normal || l.blend == img::BlendMode::PassThrough) && plain(l);
            for (const int child : doc.childrenOf(index))
                if (looseBounds(doc, child).intersected(doc.bounds()) == doc.bounds()) add(child, passes);
        } else if (l.hasPixels() && !l.text) {
            pixels = true;
            if (fill && passes && plain(l) && opaqueOver(l, doc.bounds())) fill = false;
        }
    }
};
} // namespace

// Le nom d'un plan se lit sur toute table de montage (contraste de 4,5 au moins), et celui du plan choisi ressort
// (PhotoCraft #25943)
QColor boardNameInk(const QColor& ground, bool chosen)
{
    const auto light = [](const QColor& c) {
        const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
    };
    const auto contrast = [&](int gray) {
        const double a = light(QColor(gray, gray, gray)), b = light(ground);
        return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
    };
    int gray = chosen ? 230 : 170;
    if (contrast(170) >= 4.5) return QColor(gray, gray, gray);
    // Sur un fond plus clair : vers le blanc ou le noir, celui des deux qui se lit le mieux ; le plan choisi y va jusqu'au bout
    const bool up = contrast(255) >= contrast(0);
    for (gray = chosen ? (up ? 255 : 0) : 170; contrast(gray) < 4.5 && gray > 0 && gray < 255;) gray += up ? 1 : -1;
    return QColor(gray, gray, gray);
}

bool CanvasWidget::hasArtboardPasteboard() const
{
    return !patternPreview_ && std::ranges::any_of(session_->doc().layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
}

void CanvasWidget::paintArtboardPasteboard(QPainter& painter, const QRect& exposed)
{
    if (!hasArtboardPasteboard()) return;
    // Le plan de montage recouvre seulement l'affichage. Les plans et les calques
    // libres y ouvrent des fenêtres dont les recouvrements restent visibles (#5712).
    const auto& d = displayDocument();
    const auto canvas = d.bounds();
    QRegion cover(pixels(canvas));
    CanvasWide wide{d};
    for (const int i : d.childrenOf(-1)) {
        const auto& l = d.layer(i);
        if (l.artboard) {
            cover -= pixels(l.artboard->rect);
            continue;
        }
        if (!l.visible || l.background) continue;
        const img::Rect bounds = looseBounds(d, i).intersected(canvas);
        if (bounds == canvas) {
            wide.layer = true;
            wide.add(i, true);
        } else if (!bounds.empty()) cover -= pixels(bounds);
    }
    // Un fond global ne découvre pas l'espace entre les plans (#17309). Un ancien
    // arrière-plan ne découvre que la partie qu'il couvrait avant agrandissement (#9549).
    if (wide.pixels && !wide.fill) cover = {};
    if (!wide.layer && d.hasBackground() && d.layer(0).visible) cover -= pixels(looseBounds(d, 0));
    QPainterPath path;
    for (const QRect& r : cover) path.addRect(onScreen(*this, r));
    if (!cover.isEmpty()) painter.fillPath(path, pasteboard_);
    if (border_ != Border::Shadow) return;

    // Les ombres passent sous tous les plans et les calques libres, même si deux plans se touchent (#25948).
    // Au fond entre les plans, la règle pair-impair ajoute la partie de la vue hors du document.
    path.addRect(QRectF(exposed));
    path.addRect(onScreen(*this, pixels(canvas)));
    painter.save();
    painter.setClipPath(path, Qt::IntersectClip);
    for (const auto& layer : d.layers()) {
        if (!layer.artboard || !layer.visible) continue;
        const QRectF page = onScreen(*this, pixels(layer.artboard->rect));
        // Ne pas allouer l'image de toute la page pour en dessiner seulement les bords.
        const QRegion sides = QRegion(exposed) - page.toAlignedRect().adjusted(1, 1, -1, -1);
        for (const QRect& side : sides) paintShadow(painter, page, side);
    }
    painter.restore();
}

void CanvasWidget::paintArtboards(QPainter& p)
{
    const auto& d = session_->doc();
    const bool tool = tools_->tool == Tool::Artboard && !isTransforming();
    const QColor accent(0, 120, 215);
    p.save();
    const int active = activeArtboard();
    const int chosen = tool || tools_->tool == Tool::Move ? active : -1;
    QRectF selected;
    for (int i = 0; i < d.layerCount(); ++i) {
        const auto& l = d.layer(i);
        if (!l.artboard || !l.visible) continue;
        const bool preview = drag_ == Drag::Artboard && boardDrag_.uid == l.uid;
        const QRectF r = onScreen(*this, preview ? boardDrag_.preview : pixels(l.artboard->rect));
        if (i == chosen) selected = r;
        p.setBrush(Qt::NoBrush);
        if (i == chosen || border_ == Border::Line) { // la bordure de sélection reste visible dans les trois modes
            p.setPen(QPen(i == chosen ? accent : QColor(110, 110, 110), 1));
            p.drawRect(r.adjusted(-0.5, -0.5, 0.5, 0.5));
        }
        if (!extras_.artboardNames) continue;
        p.setPen(boardNameInk(pasteboard_, i == chosen));
        p.setFont(labelFont(font(), i == active)); // celui du calque actif en gras (PhotoCraft #25454)
        p.drawText(r.topLeft() - QPointF(0, 5), QString::fromStdString(l.name));
    }
    if (tool && chosen >= 0 && drag_ != Drag::BoardMove && drag_ != Drag::Shape) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::white);
        p.setPen(QPen(accent, 1.2));
        for (int part = 0; part < firstPlus; ++part) p.drawRect(QRectF(handle(selected, part) - QPointF(3, 3), QSizeF(6, 6)));
        if (drag_ != Drag::Artboard || boardDrag_.part >= firstPlus) {
            const int hot = hover_ ? artboardPartAt(lastPos_) : -1;
            for (int part = firstPlus; part < 12; ++part) {
                const QPointF at = handle(selected, part);
                p.setBrush(part == hot ? accent : QColor(250, 250, 250));
                p.setPen(QPen(accent, 1));
                p.drawEllipse(at, plusRadius, plusRadius);
                p.setPen(QPen(part == hot ? Qt::white : accent, 1.6));
                p.drawLine(at - QPointF(4, 0), at + QPointF(4, 0));
                p.drawLine(at - QPointF(0, 4), at + QPointF(0, 4));
            }
        }
    }
    p.restore();
}

void CanvasWidget::artboardCursor(QPointF pos)
{
    const int part = drag_ == Drag::Artboard ? boardDrag_.part : artboardPartAt(pos);
    if (part >= firstPlus) setCursor(Qt::PointingHandCursor);
    else if (part >= 0) setCursor(resizeShape(handleDirection(part)));
    else if (drag_ == Drag::BoardMove || artboardLabelAt(pos) >= 0 ||
             (!tools_->artboard.adding && img::artboardAt(session_->doc(), toDoc(pos).x(), toDoc(pos).y()) >= 0)) setCursor(Qt::SizeAllCursor);
    else {
        // Un appui trace un plan : la croix et l'icône de l'outil ; la croix seule en Précis (PhotoCraft)
        const bool precise = (extras_.prefs.otherCursors == 1) != CapsLock::instance().on();
        setCursor(precise ? paintcursors::cross(devicePixelRatioF()) : paintcursors::crossWithIcon(QLatin1String(toolInfo(Tool::Artboard).icon), devicePixelRatioF()));
    }
}

void CanvasWidget::artboardPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    const img::Document& d = session_->doc();
    const QPointF point = toDoc(pos);
    if (const int part = artboardPartAt(pos); part >= 0) {
        const auto& layer = d.layer(activeArtboard());
        const QRect rect = pixels(layer.artboard->rect);
        boardDrag_ = {layer.uid, part, rect, rect, bool(mods & Qt::AltModifier)};
        pressDoc_ = point;
        drag_ = Drag::Artboard;
        update();
        return;
    }
    const int label = artboardLabelAt(pos);
    const int b = label >= 0 ? label : img::artboardAt(d, point.x(), point.y());
    if (b >= 0) {
        if (label < 0) {
            // Un plan se déplace par son nom : dedans, sur un calque ou dans le vide, l'appui passe à l'outil Déplacement,
            // qui choisit et déplace le calque (PhotoCraft #33046)
            emit moveToolRequested();
            if (tools_->tool == Tool::Move) movePress(pos, mods, false);
            return;
        }
        session_->setActiveLayer(b);
        boardLocked_ = d.layer(b).positionLocked();
        boardMove_ = b;
        boardMoved_ = {};
        boardCopy_ = false;
        moveBounds_ = d.layer(b).artboard->rect;
        pressDoc_ = point;
        drag_ = Drag::BoardMove;
        emit toolOptionsChanged();
        return;
    }
    if (tools_->artboard.adding) {
        const QSize size = tools_->artboard.board.value_or(QSize(tools_->artboard.width, tools_->artboard.height));
        const QRect rect(QPoint(qFloor(point.x()), qFloor(point.y())), size);
        // Un plan posé, l'outil revient à son geste ordinaire ; un refus laisse le bouton enfoncé (PhotoCraft #33160)
        const int before = d.layerCount();
        session_->makeArtboard(rect, QString::fromStdString(img::nextArtboardName(d, tr("Plan de travail").toStdString())), tools_->artboard.next);
        if (session_->doc().layerCount() != before) tools_->artboard.adding = false;
        emit toolOptionsChanged();
        return;
    }
    shapeStart_ = shapeEnd_ = point;
    shapeMods_ = mods;
    drag_ = Drag::Shape;
}

void CanvasWidget::artboardDrag(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (boardDrag_.part < firstPlus) {
        const QPoint delta = (toDoc(pos) - pressDoc_).toPoint();
        boardDrag_.preview = resized(boardDrag_.from, directions[boardDrag_.part], delta, mods);
    }
    update();
}

void CanvasWidget::artboardRelease()
{
    const int b = activeArtboard();
    update();
    if (b < 0) return;
    const auto& layer = session_->doc().layer(b);
    if (layer.uid != boardDrag_.uid || boardDrag_.from != pixels(layer.artboard->rect)) return;
    if (boardDrag_.part >= firstPlus) {
        if (artboardPartAt(lastPos_) == boardDrag_.part) addArtboardBeside(b, boardDrag_.part - firstPlus, boardDrag_.copy);
    } else if (layer.positionLocked()) {
        // Une poignée revenue à sa place ne demande rien (PhotoCraft #33171)
        if (boardDrag_.preview != boardDrag_.from) emit refused(tr("Impossible de redimensionner le plan de travail, car il est verrouillé."));
    } else {
        const QRect canvas = session_->docRect().united(boardDrag_.preview);
        if (canvas.width() > img::kMaxDocumentSide || canvas.height() > img::kMaxDocumentSide)
            emit message(tr("Le plan de travail dépasserait la taille maximale du document."));
        else session_->setArtboardRect(b, boardDrag_.preview);
    }
    updateCursorShape();
}

void CanvasWidget::addArtboardBeside(int board, int side, bool copy)
{
    const bool added = session_->editLayers([&](img::Document& doc) {
        const auto name = copy ? doc.copyName(doc.layer(board).name, Session::copySuffix())
                               : img::nextArtboardName(doc, tr("Plan de travail").toStdString());
        return img::addArtboardBeside(doc, board, static_cast<img::ArtboardSide>(side), copy, name) >= 0;
    }, copy ? tr("Dupliquer le plan de travail") : tr("Nouveau plan de travail"));
    if (!added) emit message(tr("Le plan de travail dépasserait la taille maximale du document."));
}

bool CanvasWidget::artboardKey(QKeyEvent* e, QPoint delta)
{
    if (e->key() == Qt::Key_Escape && (drag_ == Drag::Artboard || drag_ == Drag::Shape || drag_ == Drag::BoardMove)) {
        if (drag_ == Drag::BoardMove && !boardLocked_ && !boardMoved_.isNull() && boardMove_ == activeArtboard())
            session_->moveActiveLayerBy(-boardMoved_.x(), -boardMoved_.y());
        boardMove_ = -1;
        drag_ = Drag::None;
        smartGuides_.clear();
        updateCursorShape();
        update();
        return true;
    }
    if (drag_ != Drag::None || (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) return false;
    const int b = activeArtboard();
    if (b < 0) return false;
    if (e->key() == Qt::Key_Insert && e->modifiers() == Qt::NoModifier) {
        addArtboardBeside(b, int(img::ArtboardSide::Right), false);
        return true;
    }
    if (delta.isNull()) return false;
    const auto& layer = session_->doc().layer(b);
    const bool resize = e->modifiers() & Qt::AltModifier;
    if (layer.positionLocked()) {
        emit refused(resize ? tr("Impossible de redimensionner le plan de travail, car il est verrouillé.")
                            : tr("Impossible de décaler le plan de travail, car il est verrouillé."));
        return true;
    }
    const QRect r = pixels(layer.artboard->rect);
    const QRect next = resize ? r.adjusted(0, 0, delta.x(), delta.y()) : r.translated(delta);
    const QRect canvas = session_->docRect().united(next);
    if (next.isEmpty() || canvas.width() > img::kMaxDocumentSide || canvas.height() > img::kMaxDocumentSide) return true;
    session_->nudge(QStringLiteral("artboard/%1/%2").arg(layer.uid).arg(resize), nudgePause(), [&] {
        if (resize) session_->setArtboardRect(b, next);
        else session_->editLayers([&](img::Document& doc) {
            doc.moveLayerBy(b, delta.x(), delta.y());
            img::fitCanvasToArtboards(doc);
            return true;
        }, tr("Déplacement"));
    });
    return true;
}
