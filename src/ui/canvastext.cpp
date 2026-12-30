// Outils Texte de la vue : un clic pose un texte de point, un glisser un cadre de texte de paragraphe ; un clic sur
// un calque de texte le reprend. La frappe, les flèches, Maj, Ctrl + A, le presse-papiers et les touches mortes
// (méthode de saisie) modifient le texte ; Ctrl + Entrée, Échap ou ✓ valident, Ctrl + . annule, comme dans PhotoCraft.
#include "actionrecorder.h"
#include "canvaswidget.h"
#include "core/colormanage.h"
#include "core/base64.h"
#include "core/color.h"
#include "core/fileformat.h"
#include "core/geometry.h"
#include "core/psd/psddata.h"
#include "glyphalternates.h"
#include "spellingdialog.h"
#include "textrender.h"
#include "textlayeroptions.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QFontInfo>
#include <QFutureWatcher>
#include <QRawFont>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QPromise>
#include <QStyleHints>
#include <QThreadPool>
#include <QTextBoundaryFinder>
#include <QTextLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <utility>

namespace {

QTransform matrixOf(const img::TextContent& t) { return QTransform(t.m[0], t.m[1], t.m[2], t.m[3], t.m[4], t.m[5]); }

bool paragraphEnd(QChar c) { return c == QLatin1Char('\n'); }

size_t bytes(const QString& s, qsizetype chars) { return static_cast<size_t>(QStringView(s).left(chars).toUtf8().size()); }

// Texte et ses styles dans le presse-papiers, à côté du texte brut
const QString kTextMime = QStringLiteral("application/x-imagine-text");
const QString kTextStylesMime = QStringLiteral("application/x-imagine-textstyles");

// Distance de p au polygone fermé q
double polygonDistance(const QPolygonF& q, QPointF p)
{
    double best = 1e300;
    for (qsizetype k = 0; k < q.size(); ++k) {
        const QPointF a = q[k], d = q[(k + 1) % q.size()] - a;
        const double n = QPointF::dotProduct(d, d), u = n > 0 ? std::clamp(QPointF::dotProduct(p - a, d) / n, 0.0, 1.0) : 0;
        best = std::min(best, QLineF(p, a + d * u).length());
    }
    return best;
}

} // namespace

// Rouge à 50 % en lumière linéaire sur le canevas, damier compris (PhotoCraft #12083).
// Les trois composantes de chaque pixel affiché se lisent directement dans deux tables.
static void linearMaskTint(QImage& image)
{
    static const auto tables = [] {
        std::array<std::array<uchar, 256>, 2> t{};
        for (int i = 0; i < 256; ++i) {
            const float half = .5f * img::srgbToLinear(i / 255.f);
            t[0][i] = static_cast<uchar>(std::lround(255 * img::linearToSrgb(half + .5f)));
            t[1][i] = static_cast<uchar>(std::lround(255 * img::linearToSrgb(half)));
        }
        return t;
    }();
    for (int y = 0; y < image.height(); ++y) {
        uchar* px = image.scanLine(y);
        for (int x = 0; x < image.width(); ++x, px += 4) {
            if (!px[3]) continue;
            px[0] = tables[0][px[0]];
            px[1] = tables[1][px[1]];
            px[2] = tables[1][px[2]];
        }
    }
}

QTransform CanvasWidget::textToWidget() const
{
    if (!text_) return {};
    return matrixOf(text_->t) * QTransform(zoom_, 0, 0, zoom_, offset_.x(), offset_.y());
}

QRectF CanvasWidget::textEditRect() const { return textToWidget().mapRect(textFrameRect()); }

QRectF CanvasWidget::textLayerRect(int layer) const
{
    const img::Layer& l = session_->doc().layer(layer);
    if (!l.text) return {};
    if (textRect_.layer != l.uid || textRect_.text != l.text) {
        const auto info = layoutText(*l.text);
        textRect_ = {l.uid, l.text, matrixOf(*l.text).mapRect(textFrame(*l.text, *info))};
    }
    return QRectF(fromDoc(textRect_.rect.topLeft()), fromDoc(textRect_.rect.bottomRight()));
}

QRectF CanvasWidget::textFrameRect() const { return text_ && textLayout_ ? textFrame(text_->t, *textLayout_) : QRectF(); }

QRectF CanvasWidget::textFrame(const img::TextContent& t, const TextLayoutInfo& info)
{
    if (t.box) return QRectF(0, 0, t.boxW, t.boxH);
    if (info.onPath) return info.bounds;
    // Texte de point : l'union des lignes (des colonnes en texte vertical)
    QRectF r;
    for (const auto& l : info.lines) {
        const double a = l.carets.empty() ? 0 : l.carets.front(), b = l.carets.empty() ? 1 : std::max(l.carets.back(), a + 1);
        const QRectF line = info.vertical ? QRectF(l.base - std::max(l.ascent, l.descent), a, 2 * std::max(l.ascent, l.descent), b - a)
                                                  : QRectF(a, l.base - l.ascent, b - a, l.ascent + l.descent);
        r = r.united(line);
        l.forEachExtra([&](const TextLayoutInfo& extra, QPointF at) { r = r.united(extra.bounds.translated(at)); });
    }
    return r;
}

// L'état vrai du clavier, pas celui du dernier événement : sous X11, l'appui sur Ctrl ne se compte pas encore lui-même
bool CanvasWidget::textMoveKeyHeld() const
{
    return ToolState::typeTool(tools_->tool) && !spaceDown_ && (QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier);
}

namespace {

// Les huit poignées d'un cadre, depuis le coin haut gauche, dans le sens horaire
std::array<QPointF, 8> frameHandles(const QRectF& r)
{
    const QPointF c = r.center();
    return {r.topLeft(), {c.x(), r.top()}, r.topRight(), {r.right(), c.y()}, r.bottomRight(), {c.x(), r.bottom()}, r.bottomLeft(), {r.left(), c.y()}};
}

constexpr double kTextMoveReach = 38, kTextRotateReach = 28; // points d'écran autour du cadre (PhotoCraft)

} // namespace

// Le centre de rotation du cadre, dans l'espace du texte : au milieu, ou là où Ctrl + glisser l'a posé
QPointF CanvasWidget::textPivot() const { return text_ && text_->pivot ? *text_->pivot : textFrameRect().center(); }

int CanvasWidget::textFramePartAt(QPointF pos) const
{
    const QRectF r = textFrameRect();
    const QTransform m = textToWidget();
    if (r.isEmpty()) return -1;
    if (QLineF(m.map(textPivot()), pos).length() <= 6) return kTextPivot;
    const std::array<QPointF, 8> handles = frameHandles(r);
    for (int k : {0, 2, 4, 6, 1, 3, 5, 7}) // les coins d'abord
        if (QLineF(m.map(handles[static_cast<size_t>(k)]), pos).length() <= 6) return k;
    const QPolygonF quad = m.map(QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}));
    if (quad.containsPoint(pos, Qt::OddEvenFill)) return 8;
    return polygonDistance(quad, pos) <= kTextRotateReach ? 9 : -1;
}

bool CanvasWidget::textBoxOverflows() const
{
    return text_ && textLayout_ && text_->t.box && textLayout_->shownLines < static_cast<int>(textLayout_->lines.size());
}

int CanvasWidget::textBoxHandleAt(QPointF pos) const
{
    if (!text_ || !textLayout_ || !text_->t.box || text_->t.shape) return -1;
    const std::array<QPointF, 8> handles = frameHandles(textFrameRect());
    const QTransform m = textToWidget();
    const double corner = textBoxOverflows() ? 5.5 * M_SQRT2 : 6;
    for (int k : {4, 0, 2, 6, 1, 3, 5, 7}) // les coins d'abord, celui du « + » en tête
        if (QLineF(m.map(handles[static_cast<size_t>(k)]), pos).length() <= (k == 4 ? corner : 6)) return k;
    return -1;
}

void CanvasWidget::textBoxResize(QPointF pos, Qt::KeyboardModifiers mods)
{
    const auto& a = textFrame_.start;
    const QTransform start(a[0], a[1], a[2], a[3], a[4], a[5]);
    bool usable = false;
    const QTransform back = start.inverted(&usable);
    if (!usable) return;
    const int part = textFrame_.part - 10;
    const double w = textFrame_.box.width(), h = textFrame_.box.height();
    const QPointF from = frameHandles(QRectF(QPointF(), textFrame_.box))[static_cast<size_t>(part)];
    // La poignée suit le pointeur, aimantée sauf avec Ctrl ; Maj garde les proportions, Alt le centre
    QPointF to = start.map(from) + toDoc(pos) - textFrame_.press;
    if (!(mods & Qt::ControlModifier)) to = snapPoint(to);
    const QPointF by = back.map(to) - from;
    const int sx = part == 0 || part >= 6 ? -1 : part >= 2 && part <= 4 ? 1 : 0, sy = part <= 2 ? -1 : part >= 4 && part <= 6 ? 1 : 0;
    const bool centred = mods & Qt::AltModifier;
    double nw = w + sx * by.x() * (centred ? 2 : 1), nh = h + sy * by.y() * (centred ? 2 : 1);
    if (mods & Qt::ShiftModifier) {
        const double kx = nw / w, ky = nh / h, k = std::max(!sx ? ky : !sy ? kx : std::abs(kx - 1) > std::abs(ky - 1) ? kx : ky, 1 / std::min(w, h));
        nw = w * k, nh = h * k;
    }
    nw = std::clamp(nw, 1.0, 300000.0), nh = std::clamp(nh, 1.0, 300000.0);
    const auto edge = [centred](int side, double was, double now) { return centred || !side ? (was - now) / 2 : side < 0 ? was - now : 0; };
    const QPointF origin = start.map(QPointF(edge(sx, w, nw), edge(sy, h, nh)));
    img::TextContent& t = text_->t;
    if (nw == t.boxW && nh == t.boxH && origin == QPointF(t.m[4], t.m[5])) return;
    if (!textFrame_.moved) pushTextUndo(); // un seul pas pour tout le geste
    textFrame_.moved = true;
    t.boxW = nw, t.boxH = nh;
    t.m[4] = origin.x(), t.m[5] = origin.y();
    textEdited();
}

void CanvasWidget::paintTextBoxHandles(QPainter& p, const QTransform& m) const
{
    p.save();
    p.resetTransform();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(Qt::black, 1));
    p.setBrush(Qt::white);
    const std::array<QPointF, 8> handles = frameHandles(textFrameRect());
    for (int k = 0; k < 8; ++k) {
        const QPoint at = viewRotation().map(m.map(handles[static_cast<size_t>(k)])).toPoint();
        const int reach = k == 4 && textBoxOverflows() ? 5 : 3;
        p.drawRect(at.x() - reach, at.y() - reach, 2 * reach, 2 * reach);
        if (reach != 5) continue;
        p.fillRect(at.x() - 3, at.y(), 7, 1, Qt::black);
        p.fillRect(at.x(), at.y() - 3, 1, 7, Qt::black);
    }
    p.restore();
}

bool CanvasWidget::textFramePress(QPointF pos, bool whole)
{
    const img::Layer* l = text_->layer >= 0 ? &session_->doc().layer(text_->layer) : nullptr;
    if (l && ((l->locks & (img::LockAll | img::LockPosition)) || !session_->doc().shown(text_->layer))) return false;
    int part = 8;
    if (whole) {
        part = textFramePartAt(pos);
    } else {
        // Sans Ctrl : un peu hors du texte, sauf pour un masque ou au-dessus d'un autre texte
        const QRectF r = textFrameRect();
        const QPolygonF quad = textToWidget().map(QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}));
        if (!l || r.isEmpty() || textLayerAt(toDoc(pos)) >= 0 || polygonDistance(quad, pos) > kTextMoveReach) return false;
    }
    if (part < 0) return false;
    textFrame_ = {part, text_->t.m, {}, toDoc(pos)};
    drag_ = Drag::TextFrame;
    return true;
}

void CanvasWidget::textFrameMove(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF p = toDoc(pos);
    const QRectF r = textFrameRect();
    const auto& a = textFrame_.start;
    const QTransform start(a[0], a[1], a[2], a[3], a[4], a[5]);
    const bool shift = mods & Qt::ShiftModifier;
    QTransform now = start;
    if (textFrame_.part == kTextPivot) { // le texte ne change pas
        text_->pivot = start.inverted().map(p);
        return update();
    }
    if (textFrame_.part == 8) { // en pixels entiers, comme l'outil Déplacement
        QPointF d = p - textFrame_.press;
        if (shift) (std::abs(d.x()) > std::abs(d.y()) ? d.ry() : d.rx()) = 0;
        now = start * QTransform::fromTranslate(std::round(d.x()), std::round(d.y()));
    } else if (textFrame_.part == 9) {
        const QPointF c = start.map(textPivot());
        double angle = QLineF(c, textFrame_.press).angleTo(QLineF(c, p));
        if (shift) angle = std::round(angle / 15) * 15;
        now = start * QTransform::fromTranslate(-c.x(), -c.y()) * QTransform().rotate(-angle) * QTransform::fromTranslate(c.x(), c.y());
    } else {
        // La poignée suit le pointeur, l'opposée (le centre avec Alt) reste ; Maj garde les proportions
        const std::array<QPointF, 8> handles = frameHandles(r);
        const QPointF from = handles[static_cast<size_t>(textFrame_.part)];
        const QPointF anchor = mods & Qt::AltModifier ? r.center() : handles[static_cast<size_t>((textFrame_.part + 4) % 8)];
        const QPointF to = from + start.inverted().map(p) - start.inverted().map(textFrame_.press), span = from - anchor;
        double sx = span.x() != 0 ? (to.x() - anchor.x()) / span.x() : 1, sy = span.y() != 0 ? (to.y() - anchor.y()) / span.y() : 1;
        if (shift) sx = sy = span.x() == 0 ? sy : span.y() == 0 ? sx : std::abs(sx) > std::abs(sy) ? sx : sy;
        now = QTransform::fromTranslate(-anchor.x(), -anchor.y()) * QTransform::fromScale(sx, sy) * QTransform::fromTranslate(anchor.x(), anchor.y()) * start;
        // Un cadre écrasé ou démesuré est refusé (PhotoCraft)
        const QRectF b = now.mapRect(r);
        if (std::abs(now.determinant()) < 1e-8 || b.width() < 0.05 || b.height() < 0.05 || b.width() * b.height() > 64.0 * 1024 * 1024) return;
    }
    const std::array<double, 6> m{now.m11(), now.m12(), now.m21(), now.m22(), now.dx(), now.dy()};
    if (m == text_->t.m) return;
    if (!textFrame_.moved) pushTextUndo(); // un seul pas pour tout le geste
    textFrame_.moved = true;
    text_->t.m = m;
    textEdited();
}

std::pair<const void*, int> CanvasWidget::textEditContext() const
{
    if (!text_) return {nullptr, -2};
    return {session_, text_->layer};
}

int CanvasWidget::textLayerAt(QPointF docPos) const
{
    // Le calque du haut qui a une ligne sous le point ; sinon celui dont les limites le contiennent ; sinon le plus
    // proche, à 6 points d'écran au plus (PhotoCraft)
    const img::Document& doc = session_->doc();
    int best = -1;
    double bestD = 1e300;
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc.layer(i);
        if (!l.text || !doc.shown(i)) continue;
        const double d = textDistance(*l.text, &l, docPos);
        if (d >= 0 && d < bestD) {
            best = i;
            bestD = d;
        }
    }
    return best;
}

// Le PSD peut garder des pixels composés avec une autre police. Comparer les quatre bords dans le
// document, à une demi-hauteur de ligne près, y compris après rotation ou changement d'échelle (#24476).
static bool matchesTextPixels(const img::TextContent& t, const TextLayoutInfo& info, const QRectF& lines, const img::Rect& ink)
{
    if (lines.isEmpty() || info.lines.empty()) return false;
    const auto* first = &info.lines.front();
    for (const auto& line : info.lines) {
        if (QStringView(info.text).mid(line.start, line.end - line.start).trimmed().isEmpty()) continue;
        first = &line;
        break;
    }
    const double scale = info.vertical ? std::hypot(t.m[0], t.m[1]) : std::hypot(t.m[2], t.m[3]);
    const double tolerance = (first->ascent + first->descent) * scale / 2;
    const QRectF laid = matrixOf(t).mapRect(lines);
    return std::isfinite(tolerance) && tolerance > 0 && std::abs(laid.left() - ink.x) <= tolerance &&
           std::abs(laid.top() - ink.y) <= tolerance && std::abs(laid.right() - (ink.x + ink.w)) <= tolerance &&
           std::abs(laid.bottom() - (ink.y + ink.h)) <= tolerance;
}

// Le texte importé montre ses lignes en bandes de pixels (PhotoCraft #25623) : des rangées occupées qui se suivent, ou
// des colonnes quand les lignes descendent, du premier au dernier pixel, écarts entre les lettres compris. Deux bandes
// proches comme un point et sa lettre n'en font qu'une. Rien pour des lignes en biais : leurs pixels seuls comptent.
static std::shared_ptr<const std::vector<img::Rect>> importedLineBands(const img::TextContent& t, const img::Layer& l, const TextLayoutInfo* info)
{
    constexpr double straight = 1e-3; // un pixel sur mille
    const double alongX = std::abs(t.vertical ? t.m[2] : t.m[0]), alongY = std::abs(t.vertical ? t.m[3] : t.m[1]);
    const bool across = alongX > 0 && alongY <= alongX * straight, columns = !across && alongY > 0 && alongX <= alongY * straight;
    if (!across && !columns) return nullptr;
    // D'après la ligne visible la plus mince et les deux plus proches : un sixième de ligne est plus que l'écart sous un
    // point ou un accent, et moins que celui de deux lignes ; ensemble, les deux bandes ne dépassent pas une ligne.
    int gap = 0, thick = 0;
    if (info) {
        double line = 1e300;
        const TextLayoutInfo::Line* before = nullptr;
        for (const auto& row : info->lines) {
            if (QStringView(info->text).mid(row.start, row.end - row.start).trimmed().isEmpty()) continue;
            for (const double v : {row.ascent + row.descent, before ? std::abs(row.base - before->base) : 0.0})
                if (v > 0) line = std::min(line, v);
            before = &row;
        }
        line *= std::abs(info->vertical ? t.m[columns ? 0 : 1] : t.m[columns ? 2 : 3]);
        if (line < 1e9) gap = static_cast<int>(line / 6), thick = static_cast<int>(line);
    }
    using Key = std::tuple<uint64_t, int, int, bool, int, int>;
    using Bands = std::shared_ptr<const std::vector<img::Rect>>;
    thread_local std::deque<std::pair<Key, Bands>> known;
    const Key key{l.pixels.revision(), l.x, l.y, columns, gap, thick};
    for (const auto& [k, bands] : known)
        if (k == key) return bands;
    std::map<int, std::pair<int, int>> spans; // rangée ou colonne : premier pixel, et celui d'après le dernier
    for (const auto& [at, tile] : l.pixels.tiles()) {
        const int x0 = img::tileKeyX(at) * img::kTile + l.x, y0 = img::tileKeyY(at) * img::kTile + l.y;
        const int along = columns ? y0 : x0, first = columns ? x0 : y0;
        for (int row = 0; row < img::kTile; ++row) {
            int from = -1, to = -1;
            for (int k = 0; k < img::kTile; ++k)
                if (tile->at(columns ? row : k, columns ? k : row)[3] > 0) {
                    if (from < 0) from = k;
                    to = k + 1;
                }
            if (from < 0) continue;
            const auto [it, added] = spans.try_emplace(first + row, along + from, along + to);
            if (!added) it->second = {std::min(it->second.first, along + from), std::max(it->second.second, along + to)};
        }
    }
    struct Band {
        int first, last, from, to; // rangées [first, last[, pixels [from, to[
    };
    const auto merge = [](const std::vector<Band>& parts, const auto& one) {
        std::vector<Band> out;
        for (const Band& b : parts)
            if (!out.empty() && one(b.first - out.back().last, b.last - out.back().first))
                out.back() = {out.back().first, b.last, std::min(out.back().from, b.from), std::max(out.back().to, b.to)};
            else out.push_back(b);
        return out;
    };
    std::vector<Band> rows;
    for (const auto& [row, span] : spans) rows.push_back({row, row + 1, span.first, span.second});
    rows = merge(merge(rows, [](int space, int) { return space <= 0; }), [&](int space, int height) { return space <= gap && height <= thick; });
    auto bands = std::make_shared<std::vector<img::Rect>>();
    for (const Band& b : rows)
        bands->push_back(columns ? img::Rect{b.first, b.from, b.last - b.first, b.to - b.from} : img::Rect{b.from, b.first, b.to - b.from, b.last - b.first});
    if (known.size() >= 64) known.pop_front();
    known.emplace_back(key, bands);
    return bands;
}

double CanvasWidget::textDistance(const img::TextContent& t, const img::Layer* l, QPointF p) const
{
    // Sur un tracé : les lignes courbées seules, le creux d'un cercle reste libre
    if (t.onPath()) {
        const auto info = layoutText(t);
        const QTransform m = matrixOf(t);
        double d = 1e300;
        for (const auto& line : info->lines) {
            const auto [lo, hi] = std::minmax_element(line.carets.begin(), line.carets.end());
            const double span = std::max(*hi - *lo, 1.0), height = line.ascent + line.descent;
            const QPolygonF q = m.map(info->placed(info->vertical ? QRectF(line.base - line.ascent, *lo, height, span) : QRectF(*lo, line.base - line.ascent, span, height), line.base));
            if (q.containsPoint(p, Qt::WindingFill)) return 0;
            if (!q.isEmpty()) d = std::min(d, polygonDistance(q, p));
        }
        return d * zoom_ <= 6 ? 2 + d : -1;
    }
    // 0 : sur une ligne ou un pixel visible décalé ; 1 : dans les limites ; 2 et plus : à côté ; -1 : trop loin
    double d = 1e300;
    const img::Rect ink = l ? img::contentBounds(*l) : img::Rect{};
    if (!ink.empty()) {
        const double dx = std::max({ink.x - p.x(), 0.0, p.x() - (ink.x + ink.w)}), dy = std::max({ink.y - p.y(), 0.0, p.y() - (ink.y + ink.h)});
        d = std::hypot(dx, dy);
    }
    const bool imported = l && !ink.empty() && l->psd && l->psd->frozen && l->pixels.revision() == l->psd->revision && !t.warped();
    bool offLayout = imported;
    std::unique_ptr<TextLayoutInfo> info;
    if (const auto u = t.unmap(p.x(), p.y())) {
        const QPointF q(u->first, u->second);
        info = layoutText(t);
        QRectF bounds;
        bool onLine = false;
        for (size_t k = 0; k < info->lines.size(); ++k) {
            if (t.box && static_cast<int>(k) >= info->shownLines) break;
            const auto& line = info->lines[k];
            if (line.carets.empty()) continue;
            const auto [lo, hi] = std::minmax_element(line.carets.begin(), line.carets.end());
            QRectF r = info->vertical ? QRectF(line.base - line.ascent, *lo, line.ascent + line.descent, *hi - *lo)
                                            : QRectF(*lo, line.base - line.ascent, *hi - *lo, line.ascent + line.descent);
            line.forEachExtra([&](const TextLayoutInfo& extra, QPointF at) { r = r.united(extra.bounds.translated(at)); });
            if (!t.warped() && !r.isEmpty() && r.contains(q)) onLine = true;
            bounds = bounds.united(r);
        }
        offLayout = imported && !matchesTextPixels(t, *info, bounds, ink);
        if (!offLayout) {
            if (onLine) return 0;
            if (t.box) bounds = QRectF(0, 0, t.boxW, t.boxH);
            d = std::min(d, bounds.contains(q) ? 0.0 : polygonDistance(matrixOf(t).map(QPolygonF(bounds)), p));
        }
    }
    const auto bands = offLayout ? importedLineBands(t, *l, info.get()) : nullptr;
    if (bands) {
        if (std::any_of(bands->begin(), bands->end(), [p](const img::Rect& r) { return p.x() >= r.x && p.x() < r.x + r.w && p.y() >= r.y && p.y() < r.y + r.h; })) return 0;
    } else if (l && (offLayout || t.warped()) && d == 0 &&
        l->pixels.pixel(static_cast<int>(std::floor(p.x())) - l->x, static_cast<int>(std::floor(p.y())) - l->y).a > 0) return 0;
    if (d == 0) return 1;
    return d * zoom_ <= 6 ? 2 + d : -1;
}

// Le texte garde ses longueurs en pixels ; tools_->text et le style en attente les ont en points, comme les panneaux
double CanvasWidget::textPoints() const { return img::pointsPerPixel(session_->doc().resolution); }

void CanvasWidget::startText(img::TextContent t, int layer, bool isNew, int caret)
{
    TextEdit e;
    e.layer = layer;
    e.isNew = isNew;
    e.mask = ToolState::typeMaskTool(tools_->tool);
    e.s = QString::fromStdString(t.text);
    e.had = !isNew && !e.s.isEmpty();
    e.t = std::move(t);
    e.t.tabs = img::TextContent::TabStop::at(session_->doc().resolution);
    e.caret = e.anchor = std::clamp(caret, 0, static_cast<int>(e.s.size()));
    text_ = std::move(e);
    textLayout_ = layoutText(text_->t);
    refreshSpelling();
    showTextOptions(); // la barre d'options montre les réglages du texte repris
    setAttribute(Qt::WA_InputMethodEnabled, true);
    setFocus();
    QGuiApplication::inputMethod()->update(Qt::ImEnabled);
    caretOn_ = true;
    caretTimer_.start(530);
    emit textEditChanged();
    update();
}

bool CanvasWidget::editTextLayer(int i, std::optional<QPointF> docPos)
{
    if (i < 0 || i >= session_->doc().layerCount() || !session_->doc().layer(i).text) return false;
    if (session_->doc().layer(i).allLocks() & img::LockAll) {
        emit message(tr("Impossible de modifier le texte : le calque est verrouillé."));
        return false;
    }
    if (text_) commitText();
    session_->setActiveLayer(i);
    img::TextContent t = *session_->doc().layer(i).text;
    const int size = static_cast<int>(QString::fromStdString(t.text).size());
    startText(std::move(t), i, false, size);
    if (docPos) textCaretTo(textIndexAt(fromDoc(*docPos)), false);
    else text_->anchor = 0; // tout le texte sélectionné
    update();
    return true;
}

bool CanvasWidget::textPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF d = toDoc(pos);
    textMods_ = textLive_ = mods;
    textAfterCommit_ = textMoved_ = textSnapX_ = textSnapY_ = false;
    if (text_) {
        if ((mods & Qt::ControlModifier) && textFramePress(pos, true)) return true;
        if (const int handle = textBoxHandleAt(pos); handle >= 0) {
            textFrame_ = {10 + handle, text_->t.m, QSizeF(text_->t.boxW, text_->t.boxH), d};
            drag_ = Drag::TextFrame;
            return true;
        }
        // Dans le texte en cours (ou son cadre) : le point d'insertion, Maj étend la sélection. Un autre texte mieux
        // placé sous le pointeur l'emporte
        double own = textDistance(text_->t, text_->layer >= 0 ? &session_->doc().layer(text_->layer) : nullptr, d);
        if (own < 0 && inWarpedText(pos)) own = 1; // sur une lettre déformée, même loin de sa place droite
        const int other = text_->layer >= 0 ? textLayerAt(d) : -1;
        if (own >= 0 && (other < 0 || other == text_->layer)) {
            if (const int clicks = mods & Qt::ShiftModifier ? 1 : textClick(pos, false); clicks > 1) {
                selectTextRun(pos, clicks);
                return true;
            }
            textCaretTo(textIndexAt(pos), mods & Qt::ShiftModifier);
            drag_ = Drag::TextSelect;
            return true;
        }
        if (!(mods & (Qt::ControlModifier | Qt::ShiftModifier)) && textFramePress(pos, false)) return true;
        if (!dropEmptiedText()) commitText(); // un clic ailleurs valide le texte, comme dans Photoshop
        if (tools_->tool != Tool::Type || !(mods & Qt::ShiftModifier)) return true;
        textAfterCommit_ = true; // Maj + clic : un nouveau texte au relâchement
        textStart_ = textEnd_ = d;
        drag_ = Drag::TextBox;
        return true;
    }
    if (!(mods & Qt::ShiftModifier)) { // Maj : un nouveau texte par-dessus l'ancien
        // Un calque de texte sous le pointeur : on le reprend. Les Masques de texte aussi, sauf s'il est verrouillé en partie
        // (PhotoCraft #12075)
        const bool mask = ToolState::typeMaskTool(tools_->tool);
        if (const int i = textLayerAt(d); i >= 0 && !(mask && session_->doc().layer(i).allLocks() && !(session_->doc().layer(i).allLocks() & img::LockAll))) {
            if (session_->doc().layer(i).allLocks() & img::LockAll) {
                session_->setActiveLayer(i); // le calque cliqué devient actif, avec une alerte (PhotoCraft #12040)
                emit refused(tr("Impossible d'utiliser l'outil Texte, car le calque est verrouillé."));
                return true;
            }
            const QStringList missing = missingTextFonts(*session_->doc().layer(i).text);
            if (!missing.isEmpty()) {
                emit editMissingFontsRequested(i, d, missing);
                return true;
            }
            if (mask) { // avec l'outil Texte ; le masque revient après la saisie
                emit editTextRequested(i, d);
                return true;
            }
            session_->setActiveLayer(i);
            img::TextContent t = *session_->doc().layer(i).text;
            startText(std::move(t), i, false, 0);
            textCaretTo(textIndexAt(pos), false);
            drag_ = Drag::TextSelect;
            return true;
        }
    }
    textStart_ = textEnd_ = d;
    drag_ = Drag::TextBox;
    update();
    return true;
}

void CanvasWidget::textMove(QPointF pos, Qt::KeyboardModifiers mods)
{
    textLive_ = mods;
    if (drag_ == Drag::TextBox) {
        // Le coin mobile s'aimante (outil Texte horizontal, sans Alt ; Ctrl suspend) ; un repère placé au départ ou
        // de l'autre côté ne replie pas le cadre
        const QPointF raw = toDoc(pos);
        textEnd_ = raw;
        textSnapX_ = textSnapY_ = false;
        if (pos != fromDoc(textStart_)) textMoved_ = true;
        if (std::abs(raw.x() - textStart_.x()) * zoom_ >= 4 && std::abs(raw.y() - textStart_.y()) * zoom_ >= 4 && tools_->tool == Tool::Type &&
            !(textMods_ & Qt::AltModifier) && !(mods & Qt::ControlModifier)) {
            const QPointF to = snapPoint(raw);
            textSnapX_ = to.x() != raw.x() && (to.x() - textStart_.x()) * (raw.x() - textStart_.x()) > 0;
            textSnapY_ = to.y() != raw.y() && (to.y() - textStart_.y()) * (raw.y() - textStart_.y()) > 0;
            if (textSnapX_) textEnd_.setX(to.x());
            if (textSnapY_) textEnd_.setY(to.y());
        }
        updateCursorShape();
        update();
    } else if (drag_ == Drag::TextFrame && text_) {
        if (textFrame_.part >= 10 && textFrame_.part != kTextPivot) textBoxResize(pos, mods);
        else textFrameMove(pos, mods);
    } else if (drag_ == Drag::TextSelect && text_) {
        textCaretTo(textIndexAt(pos), true);
    }
}

// Le cadre part de l'appui comme centre avec Alt, vers le bas à droite : outil Texte horizontal, Alt enfoncée n'importe quand ;
// Masque vertical sans sélection, Alt dès l'appui. Maj + Alt dès l'appui en fait un carré du plus petit côté (PhotoCraft #29444)
QRectF CanvasWidget::textBoxRect() const
{
    QPointF half = textEnd_ - textStart_;
    const bool type = tools_->tool == Tool::Type;
    const bool centred = (textLive_ & Qt::AltModifier) && half.x() >= 0 && half.y() >= 0 &&
                         (type || (tools_->tool == Tool::VerticalTypeMask && (textMods_ & Qt::AltModifier) && !session_->doc().hasSelection()));
    if (!centred) return QRectF(textStart_, textEnd_).normalized();
    if (type && textMods_.testFlags(Qt::ShiftModifier | Qt::AltModifier) && (textLive_ & Qt::ShiftModifier)) half.rx() = half.ry() = std::min(half.x(), half.y());
    return {textStart_ - half, textStart_ + half};
}

bool CanvasWidget::textDragIsClick() const
{
    const QRectF drawn = QRectF(textStart_, textEnd_).normalized();
    return drawn.width() * zoom_ < 4 || drawn.height() * zoom_ < 4;
}

void CanvasWidget::textRelease()
{
    const Drag was = drag_;
    drag_ = Drag::None;
    if (was == Drag::TextFrame) updateCursorShape();
    if (was == Drag::TextSelect && text_ && tools_->textPrefs.alternates && text_->caret != text_->anchor &&
        nextCharacter(text_->s, std::min(text_->caret, text_->anchor)) == std::max(text_->caret, text_->anchor))
        alternatesTimer_.start(1000);
    if (was != Drag::TextBox) return;
    if (textAfterCommit_ && textMoved_) return update();
    // Un clic pose un texte de point (ligne de base au point cliqué, au pixel), un glisser un cadre, arrondi au pixel
    // sauf sur un axe aimanté
    const QRectF r = textBoxRect();
    if (textDragIsClick()) return newText(QRectF());
    const auto whole = [](double origin, double span, bool snapped) {
        const double n = std::round(span);
        return snapped || n == 0 ? std::pair(origin, span) : std::pair(std::round(origin), n);
    };
    const auto [x, w] = whole(r.x(), r.width(), textSnapX_);
    const auto [y, h] = whole(r.y(), r.height(), textSnapY_);
    const QRectF box(x, y, w, h);
    if (textMods_ & Qt::AltModifier) {
        // Alt + glisser : la boîte « Taille du texte de paragraphe », avec le cadre tracé ; elle en garde le coin supérieur
        // gauche. Hors du texte horizontal, un glisser vers le haut ou la gauche pose le cadre tel quel (PhotoCraft #29448)
        const bool rightAndDown = textEnd_.x() >= textStart_.x() && textEnd_.y() >= textStart_.y();
        const bool sized = tools_->tool == Tool::VerticalType || tools_->tool == Tool::HorizontalTypeMask;
        if (tools_->tool == Tool::Type || (tools_->tool == Tool::VerticalTypeMask && rightAndDown)) return emit paragraphSizeRequested(r); // décimales gardées
        if (sized && rightAndDown) return emit paragraphSizeRequested(box);
    }
    newText(box);
}

void CanvasWidget::showGlyphAlternates(int at, bool picks)
{
    if (!text_ || !textLayout_) return;
    const int end = nextCharacter(text_->s, at);
    std::vector<GlyphForm> glyphs = glyphAlternates(textLayout_->spanAt(at).style, text_->s.mid(at, end - at));
    const std::vector<QPolygonF> cells = textRangeShapes(*textLayout_, at, end, textWarp(text_->t, *textLayout_));
    if (glyphs.empty() || cells.empty()) {
        if (picks) emit message(tr("La police n'a pas de variantes pour le caractère sélectionné."));
        return;
    }
    alternates_ = new GlyphAlternatesFlyout(std::move(glyphs), picks, this);
    // Poser la variante ferme le volet : après la fin de son clic
    connect(alternates_, &GlyphAlternatesFlyout::picked, this, [this, at, end](const img::GlyphAlternate& alternate) {
        if (!alternates_) return; // le texte ou la sélection a changé entre-temps
        editText([&](img::TextContent& t, size_t, size_t) {
            t.restyle(bytes(text_->s, at), bytes(text_->s, end), [&](img::CharStyle& c) { c.alternate = alternate; });
        });
        closeGlyphAlternates();
    }, Qt::QueuedConnection);
    const QRectF cell = viewRotation().mapRect(textToWidget().map(cells.front()).boundingRect()); // sous le caractère
    alternates_->move(std::clamp(static_cast<int>(cell.center().x()) - alternates_->width() / 2, 0, std::max(0, width() - alternates_->width())),
                      static_cast<int>(std::ceil(cell.bottom())));
    alternates_->show();
}

std::pair<int, int> CanvasWidget::selectedGlyphRange() const
{
    if (!text_) return {0, 0};
    const int from = std::min(text_->caret, text_->anchor), to = std::max(text_->caret, text_->anchor);
    for (int end = to; end > from;) {
        const int start = previousCharacter(text_->s, end);
        if (!text_->s[start].isSpace()) return {std::max(start, from), end};
        end = start;
    }
    return {from == to ? to : previousCharacter(text_->s, to), to}; // que des blancs : le dernier
}

std::pair<QString, img::CharStyle> CanvasWidget::selectedGlyph() const
{
    const auto [from, to] = selectedGlyphRange();
    if (from == to) return {};
    return {text_->s.mid(from, to - from), text_->t.styleAt(bytes(text_->s, from))};
}

bool CanvasWidget::selectionInOneLine() const
{
    if (!text_ || !textLayout_ || text_->caret == text_->anchor) return false;
    const int from = std::min(text_->caret, text_->anchor), to = std::max(text_->caret, text_->anchor);
    return std::ranges::count_if(textLayout_->lines, [&](const TextLayoutInfo::Line& l) { return l.start < to && l.end > from; }) == 1;
}

void CanvasWidget::insertGlyph(const QString& ch, const std::function<img::CharPatch(const img::CharStyle&)>& change)
{
    if (!text_) return;
    if (text_->s.mid(std::min(text_->caret, text_->anchor), std::abs(text_->caret - text_->anchor)) != ch) return insertText(ch, false, change);
    editText([&](img::TextContent& t, size_t from, size_t to) { t.restyle(from, to, [&](img::CharStyle& c) { change(c).apply(c, t.shownScale()); }); });
}

void CanvasWidget::newText(const QRectF& r)
{
    if (tools_->textChange().fields & img::CharPatch::Size) textSize_ = tools_->text.size;
    tools_->keepTextChange();
    const auto target = r.isEmpty() ? textPathTarget(textStart_) : std::nullopt; // un clic sur un tracé ou dans une forme
    const img::Layer* model = r.isEmpty() && !(target && target->area) ? newTextModel() : nullptr;
    const float size = model ? model->text->firstStyle().shown(model->text->shownScale(), textPoints()).size : newTextSize();
    tools_->showTextDefaults(size);
    img::TextContent t = tools_->text;
    t.scaleLengths(1 / textPoints());
    t.dynamic.reset(); // la disposition est celle d'un calque
    if (model) {
        t.family = model->text->family;
        t.style = model->text->style;
    }
    t.vertical = tools_->tool == Tool::VerticalType || tools_->tool == Tool::VerticalTypeMask;
    // Texte de substitution, sélectionné : la frappe le remplace. Le Masque vertical commence vide (PhotoCraft)
    if (tools_->textPrefs.placeholder && tools_->tool != Tool::VerticalTypeMask)
        t.text = r.isEmpty() && !(target && target->area) ? "Lorem Ipsum"
                             : "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Quis ipsum "
                               "suspendisse ultrices gravida. Risus commodo viverra maecenas accumsan lacus vel facilisis.";
    const int end = static_cast<int>(t.text.size());
    if (!r.isEmpty()) {
        t.box = true;
        t.boxW = r.width();
        t.boxH = r.height();
        t.m = {1, 0, 0, 1, r.x(), r.y()};
    } else {
        t.m = {1, 0, 0, 1, std::round(textStart_.x()), std::round(textStart_.y())};
    }
    if (target && target->area) img::putTextInArea(t, target->path);
    else if (target) img::putTextOnPath(t, target->path.subpaths.front(), target->start);
    if (ToolState::typeMaskTool(tools_->tool)) {
        // Maj à l'appui d'un clic : ajouter à la sélection ; Alt à l'appui d'un glisser : en soustraire ; sinon remplacer
        const bool shift = textMods_ & Qt::ShiftModifier, alt = textMods_ & Qt::AltModifier;
        const img::Mask::Op op = r.isEmpty() && shift && !alt                                     ? img::Mask::Op::Add
                                 : !r.isEmpty() && alt && !shift && session_->doc().hasSelection() ? img::Mask::Op::Subtract
                                                                                                   : img::Mask::Op::Replace;
        startText(std::move(t), -1, true, end);
        text_->op = op;
        text_->anchor = 0;
        showTextOptions();
        return;
    }
    const int at = session_->newTextLayer(t, true, r.isEmpty() && (textMods_ & Qt::ShiftModifier));
    const QString name = QString::fromStdString(session_->doc().layer(at).name);
    if (target) session_->setActivePath(-1); // les Sélections de tracé visent alors le tracé du texte
    startText(std::move(t), at, true, end);
    text_->firstName = name;
    text_->anchor = 0;
    showTextOptions();
}

// La zone où la déformation dessine le texte en cours : ses lettres dépassent la boîte du texte droit (PhotoCraft drawn_frame)
bool CanvasWidget::inWarpedText(QPointF widgetPos) const
{
    if (!text_ || !textLayout_) return false;
    const auto warp = textWarp(text_->t, *textLayout_);
    if (!warp) return false;
    constexpr int steps = 32; // l'intérieur aussi : un style renflé pousse le milieu dehors
    const QRectF b = textLayout_->bounds;
    QPolygonF drawn;
    for (int i = 0; i <= steps; ++i)
        for (int j = 0; j <= steps; ++j) {
            const QPointF at = bentPoint(*warp, {b.left() + b.width() * i / steps, b.top() + b.height() * j / steps});
            if (std::isfinite(at.x()) && std::isfinite(at.y())) drawn << at;
        }
    return textToWidget().map(QPolygonF(textFrameRect().united(drawn.boundingRect()))).containsPoint(widgetPos, Qt::WindingFill);
}

// Le trait du point d'insertion dans l'espace du texte, là où la déformation dessine les lettres
QLineF CanvasWidget::drawnCaret() const
{
    const QLineF l = caretLine(*textLayout_, text_->caret);
    const auto warp = textWarp(text_->t, *textLayout_);
    if (!warp) return l;
    return {bentPoint(*warp, l.p1()), bentPoint(*warp, l.p2())};
}

int CanvasWidget::textIndexAt(QPointF widgetPos) const
{
    if (!text_ || !textLayout_) return 0;
    bool ok = false;
    const QPointF q = textToWidget().inverted(&ok).map(widgetPos);
    if (!ok) return text_->caret;
    // Texte déformé : la lettre dessinée là est celle dont la place droite est amenée ici (PhotoCraft #9701)
    if (const auto warp = textWarp(text_->t, *textLayout_))
        if (const auto flat = warp->unmap(q.x(), q.y())) return hitText(*textLayout_, {flat->first, flat->second});
    return hitText(*textLayout_, q);
}

void CanvasWidget::textCaretTo(int index, bool extend)
{
    if (!text_) return;
    index = std::clamp(index, 0, static_cast<int>(text_->s.size()));
    // Jamais au milieu d'un caractère composé (emoji, lettre et ses accents)
    if (index > 0 && index < text_->s.size())
        if (const int from = previousCharacter(text_->s, index); nextCharacter(text_->s, from) != index) index = from;
    closeGlyphAlternates();
    text_->deleting.invalidate();
    text_->caret = index;
    if (!extend) text_->anchor = text_->caret;
    caretOn_ = true;
    caretTimer_.start(530);
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    emit textCaretMoved();
    update();
}

void CanvasWidget::selectTextWord(QPointF widgetPos)
{
    if (!text_) return;
    QTextBoundaryFinder word(QTextBoundaryFinder::Word, text_->s);
    const int at = textIndexAt(widgetPos);
    word.setPosition(at);
    if (!word.isAtBoundary() || at == text_->s.size()) word.toPreviousBoundary();
    text_->anchor = static_cast<int>(std::max<qsizetype>(word.position(), 0));
    const qsizetype end = word.toNextBoundary();
    textCaretTo(end < 0 ? static_cast<int>(text_->s.size()) : static_cast<int>(end), true);
}

// Une suite de clics rapides au même endroit ; après cinq, elle recommence par un point d'insertion (PhotoCraft #3493)
int CanvasWidget::textClick(QPointF pos, bool doubled)
{
    const int wait = QApplication::doubleClickInterval();
    const bool follows = textClicks_.count > 0 && QLineF(pos, textClicks_.at).length() <= QGuiApplication::styleHints()->mouseDoubleClickDistance() &&
                         textClicks_.since.isValid() && textClicks_.since.elapsed() <= wait &&
                         (!clickStamp_ || !textClicks_.stamp || clickStamp_ - textClicks_.stamp <= quint64(wait));
    const int count = follows ? textClicks_.count % 5 + 1 : doubled ? 2 : 1;
    textClicks_.at = pos;
    textClicks_.stamp = clickStamp_;
    textClicks_.since.start();
    textClicks_.count = count;
    return count;
}

// Deux clics choisissent le mot, trois la ligne affichée (la colonne d'un texte vertical), quatre le paragraphe sans son retour,
// cinq tout le texte
void CanvasWidget::selectTextRun(QPointF pos, int clicks)
{
    if (!text_ || !textLayout_) return;
    if (clicks == 2) return selectTextWord(pos);
    const int at = textIndexAt(pos), size = static_cast<int>(text_->s.size());
    int from = at, to = at;
    if (clicks == 5) from = 0, to = size;
    else if (clicks >= 3) {
        from = at > 0 ? static_cast<int>(text_->s.lastIndexOf(QLatin1Char('\n'), at - 1)) + 1 : 0;
        to = static_cast<int>(text_->s.indexOf(QLatin1Char('\n'), at));
        if (to < 0) to = size;
        if (clicks == 3) // au point de coupure de deux lignes, la seconde
            for (const TextLayoutInfo::Line& l : textLayout_->lines)
                if (l.start >= from && l.end <= to + 1 && l.start <= at && at <= l.end) from = l.start, to = std::min(l.end, to);
    }
    textCaretTo(from, false);
    if (to > from) textCaretTo(to, true);
}

void CanvasWidget::insertText(const QString& s, bool typed, const std::function<img::CharPatch(const img::CharStyle&)>& change)
{
    if (!text_) return;
    pushTextUndo();
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    QString clean = s;
    clean.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const std::optional<img::CharPatch> pending = pendingStyle() ? text_->pending : std::nullopt;
    const size_t from = bytes(text_->s, a);
    replaceText(a, b, clean);
    const int end = a + static_cast<int>(clean.size());
    if (pending)
        text_->t.restyle(from, bytes(text_->s, end), [&, scale = text_->t.shownScale()](img::CharStyle& c) { pending->apply(c, scale, textPoints()); });
    if (change)
        text_->t.restyle(from, bytes(text_->s, end), [&, scale = text_->t.shownScale()](img::CharStyle& c) { change(c).apply(c, scale); });
    text_->pending.reset();
    text_->caret = text_->anchor = end;
    if (typed && tools_->textPrefs.autoLists && clean == QLatin1String(" ")) detectList();
    textEdited();
}

// Seul l'espace tapé à la suite du préfixe déclenche la conversion. Un collage reste littéral.
void CanvasWidget::detectList()
{
    using List = img::TextContent::List;
    const int end = text_->caret;
    const int start = static_cast<int>(text_->s.lastIndexOf(QLatin1Char('\n'), end - 1)) + 1;
    const auto prefix = QStringView(text_->s).mid(start, end - start);
    const auto type = prefix == u"1. " ? List::Decimal : prefix == u"a) " ? List::LowerAlpha
                    : prefix == u"* " ? List::Star : prefix == u"- " ? List::Dash : List::None;
    if (type == List::None) return;
    auto& t = text_->t;
    const size_t from = bytes(text_->s, start), paragraph = t.paragraphAt(from);
    if (t.listAt(paragraph) != List::None) return;
    pushTextUndo(); // en annulant la conversion on retrouve le préfixe, espace compris
    img::CharStyle style = t.styleAt(from + static_cast<size_t>(prefix.size()) - 1); // espace du préfixe ASCII
    replaceText(start, end, QString());
    t.setList(paragraph, type);
    text_->caret = text_->anchor = start;
    // Le style choisi au point d'insertion reste celui du premier caractère après le marqueur.
    text_->pending = img::CharPatch::all(style.shown(t.shownScale(), textPoints()));
    text_->pendingAt = start;
}

void CanvasWidget::insertText(const img::TextContent& styled)
{
    if (!text_) return;
    pushTextUndo();
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    const size_t from = bytes(text_->s, a);
    const QString s = QString::fromStdString(styled.text);
    replaceText(a, b, s);
    if (!styled.lists.empty()) {
        // Un fragment collé au milieu d'un paragraphe ne lui impose pas sa puce.
        const size_t paragraph = text_->t.paragraphAt(from);
        const size_t first = a == 0 || text_->s[a - 1] == QLatin1Char('\n') ? 0 : 1;
        auto& lists = text_->t.lists;
        const size_t count = styled.paragraphAt(styled.text.size()) + 1;
        if (lists.size() < paragraph + count) lists.resize(paragraph + count);
        for (size_t i = first; i < count; ++i) lists[paragraph + i] = styled.listAt(i);
        while (!lists.empty() && lists.back() == img::TextContent::List::None) lists.pop_back();
    }
    {
        // Le premier et le dernier paragraphe collés se joignent à ceux d'ici ; ceux qui sont entiers gardent leurs réglages
        const bool starts = a == 0 || text_->s[a - 1] == QLatin1Char('\n');
        const int after = a + static_cast<int>(s.size());
        const bool ends = after == text_->s.size() || text_->s[after] == QLatin1Char('\n');
        std::vector<img::ParaStyle> all = text_->t.paraStyles();
        const size_t paragraph = text_->t.paragraphAt(from), count = styled.paragraphAt(styled.text.size()) + 1;
        for (size_t i = 0; i < count; ++i)
            if ((i > 0 || starts) && (i + 1 < count || ends)) all[paragraph + i] = styled.paraAt(i);
        text_->t.setParaStyles(std::move(all));
    }
    const std::vector<img::CharRun> runs = styled.charRuns();
    for (size_t i = 0; i < runs.size(); ++i)
        text_->t.restyle(from + runs[i].start, from + (i + 1 < runs.size() ? runs[i + 1].start : styled.text.size()),
                         [&](img::CharStyle& c) { c = runs[i].style; });
    text_->pending.reset();
    text_->caret = text_->anchor = a + static_cast<int>(s.size());
    textEdited();
}

void CanvasWidget::replaceText(int from, int to, const QString& with)
{
    text_->t.replaceText(bytes(text_->s, from), bytes(text_->s, to), with.toStdString());
    text_->s.replace(from, to - from, with);
}

std::pair<size_t, size_t> CanvasWidget::textBytes() const
{
    if (!text_) return {0, 0};
    return {bytes(text_->s, std::min(text_->anchor, text_->caret)), bytes(text_->s, std::max(text_->anchor, text_->caret))};
}

void CanvasWidget::setPendingStyle(const img::CharPatch& p)
{
    if (pendingStyle()) text_->pending->add(p);
    else text_->pending = p;
    text_->pendingAt = text_->caret;
    nameTextPaste({});
    emit textCaretMoved();
}

void CanvasWidget::copyText(bool cut)
{
    if (!text_ || text_->caret == text_->anchor) return;
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    auto* data = new QMimeData;
    data->setText(text_->s.mid(a, b - a).replace(QChar(QChar::LineSeparator), QLatin1Char('\n')));
    // Les caractères avec leurs styles, et les styles de caractères du document qu'ils portent
    const img::TextContent part = selectedText();
    const std::vector<uint8_t> blob = img::encodeText(part);
    data->setData(kTextMime, QByteArray(reinterpret_cast<const char*>(blob.data()), static_cast<qsizetype>(blob.size())));
    img::TextStyles used;
    for (const img::TextStyle& s : session_->doc().textStyles.character)
        for (const img::CharRun& r : part.charRuns())
            if (r.style.charStyle == s.name) {
                used.character.push_back(s);
                break;
            }
    if (!used.empty()) {
        const std::vector<uint8_t> sheets = img::encodeTextStyles(used);
        data->setData(kTextStylesMime, QByteArray(reinterpret_cast<const char*>(sheets.data()), static_cast<qsizetype>(sheets.size())));
    }
    QApplication::clipboard()->setMimeData(data);
    if (cut) insertText(QString());
}

// Le nom du collage dans Édition ne dure que jusqu'au prochain changement de la saisie (#28249).
void CanvasWidget::nameTextPaste(const QString& label)
{
    if (!text_ || text_->pasteUndo == label) return;
    text_->pasteUndo = label;
    emit textEditChanged();
}

void CanvasWidget::pasteStyledText()
{
    const QMimeData* data = QApplication::clipboard()->mimeData();
    if (!text_ || !data) return;
    const QByteArray blob = data->data(kTextMime), sheets = data->data(kTextStylesMime);
    const auto part = img::decodeText(reinterpret_cast<const uint8_t*>(blob.constData()), static_cast<size_t>(blob.size()));
    if (part) {
        if (const auto used = img::decodeTextStyles(reinterpret_cast<const uint8_t*>(sheets.constData()), static_cast<size_t>(sheets.size())))
            session_->addTextStyles(*used);
        insertText(*part);
    } else {
        const QString plain = data->text();
        if (plain.isEmpty()) return;
        insertText(plain);
    }
    nameTextPaste(tr("Annuler le collage de texte"));
}

// Coller sans mise en forme : le texte brut du presse-papiers, au style de la frappe (PhotoCraft)
void CanvasWidget::pastePlainText()
{
    const QString plain = QApplication::clipboard()->text();
    if (!text_ || plain.isEmpty()) return;
    insertText(plain);
    nameTextPaste(tr("Annuler le collage de texte sans mise en forme"));
}

// Coller les attributs de texte : le style du premier caractère copié va aux caractères sélectionnés, le texte ne change
// pas (PhotoCraft #19578). Proposé dès que le presse-papiers porte du texte ; sans sélection, ce style attend les
// caractères tapés ensuite (#28247) ; d'une autre application, rien ne change (#28245)
bool CanvasWidget::canPasteTextAttributes() const
{
    const QMimeData* data = QApplication::clipboard()->mimeData();
    return text_ && data && (data->hasFormat(kTextMime) || !data->text().isEmpty());
}

void CanvasWidget::pasteTextAttributes()
{
    const QMimeData* data = QApplication::clipboard()->mimeData();
    if (!text_ || !data || !data->hasFormat(kTextMime)) return;
    const QByteArray blob = data->data(kTextMime), sheets = data->data(kTextStylesMime);
    const auto part = img::decodeText(reinterpret_cast<const uint8_t*>(blob.constData()), static_cast<size_t>(blob.size()));
    if (!part) return;
    if (const auto used = img::decodeTextStyles(reinterpret_cast<const uint8_t*>(sheets.constData()), static_cast<size_t>(sheets.size())))
        session_->addTextStyles(*used);
    img::CharStyle source = part->styleAt(0);
    source.alternate.reset(); // celle de son seul caractère
    // L'alignement, les retraits, les espaces et la césure du premier paragraphe copié (PhotoCraft #28246)
    img::ParaPatch paragraph = img::ParaPatch::all(part->paraAt(0));
    {
        using P = img::ParaPatch;
        paragraph.fields &= P::Alignment | P::IndentLeft | P::IndentRight | P::IndentFirst | P::SpaceBefore | P::SpaceAfter | P::Hyphenate;
    }
    const auto alike = [&paragraph](img::TextContent& t, size_t from, size_t to) {
        t.restyleParagraphs(from, to, [&paragraph](img::ParaStyle& p) { paragraph.apply(p); });
    };
    if (text_->caret == text_->anchor) {
        const size_t steps = text_->undo.size();
        editText(alike);
        if (text_ && text_->undo.size() != steps) nameTextPaste(tr("Annuler le collage de la mise en forme"));
        text_->pending.reset();
        setPendingStyle(img::CharPatch::all(source.shown(part->shownScale(), textPoints())));
        showTextOptions();
        return;
    }
    const size_t steps = text_->undo.size();
    editText([&](img::TextContent& t, size_t from, size_t to) {
        if (from < to) t.restyle(from, to, [&source](img::CharStyle& st) { st = source; });
        alike(t, from, to);
    });
    if (text_ && text_->undo.size() != steps) nameTextPaste(tr("Annuler le collage de la mise en forme"));
}

// Afficher les variantes pour la sélection : le volet des variantes sous la sélection (PhotoCraft #19579)
void CanvasWidget::showAlternatesForSelection()
{
    closeGlyphAlternates();
    if (selectionInOneLine()) showGlyphAlternates(selectedGlyphRange().first, true);
}

void CanvasWidget::deleteSelectedText()
{
    if (text_ && text_->caret != text_->anchor) insertText(QString());
}

void CanvasWidget::selectAllText()
{
    if (!text_) return;
    text_->anchor = 0;
    textCaretTo(static_cast<int>(text_->s.size()), true);
}

void CanvasWidget::pushTextUndo()
{
    const bool first = text_->undo.empty() || !text_->redo.empty() || !text_->pasteUndo.isEmpty();
    text_->pasteUndo.clear();
    text_->undo.push_back({text_->t});
    text_->redo.clear();
    text_->deleting.invalidate();
    if (first) emit textEditChanged(); // commandes Annuler et Rétablir
}

// Le point d'insertion après un pas d'Annuler ou de Rétablir : la fin de ce qui a changé, comme après l'avoir tapé. Un style
// laisse le texte tel quel, et la sélection qu'il visait reste (PhotoCraft #16374)
void CanvasWidget::caretAfterStep(const QString& before)
{
    const QString& after = text_->s;
    if (before == after) return;
    const qsizetype most = std::min(before.size(), after.size());
    qsizetype start = 0, end = 0;
    while (start < most && before[start] == after[start]) ++start;
    while (end < most - start && before[before.size() - 1 - end] == after[after.size() - 1 - end]) ++end;
    int at = static_cast<int>(after.size() - end);
    if (at > 0 && at < after.size() && after[at].isLowSurrogate() && after[at - 1].isHighSurrogate()) ++at;
    text_->caret = text_->anchor = at;
}

void CanvasWidget::textUndo()
{
    if (!text_) return;
    if (text_->undo.empty()) return cancelText();
    text_->pasteUndo.clear();
    text_->deleting.invalidate();
    const QString before = text_->s;
    TextEdit::State last = std::move(text_->undo.back());
    text_->undo.pop_back();
    text_->redo.push_back({text_->t});
    text_->t = std::move(last.t);
    text_->s = QString::fromStdString(text_->t.text);
    caretAfterStep(before);
    text_->pending.reset();
    textEdited();
    emit textEditChanged();
}

void CanvasWidget::textRedo()
{
    if (!canRedoText()) return;
    text_->pasteUndo.clear();
    text_->deleting.invalidate();
    const QString before = text_->s;
    TextEdit::State next = std::move(text_->redo.back());
    text_->redo.pop_back();
    text_->undo.push_back({text_->t});
    text_->t = std::move(next.t);
    text_->s = QString::fromStdString(text_->t.text);
    caretAfterStep(before);
    text_->pending.reset();
    textEdited();
    emit textEditChanged();
}

void CanvasWidget::closeGlyphAlternates()
{
    alternatesTimer_.stop();
    delete alternates_;
}

void CanvasWidget::textEdited()
{
    if (!text_) return;
    if (text_->layer >= 0 && (session_->doc().layer(text_->layer).allLocks() & img::LockAll)) { // verrouillé pendant la saisie
        text_->t = *session_->doc().layer(text_->layer).text;
        text_->s = QString::fromStdString(text_->t.text);
        text_->caret = std::min(text_->caret, static_cast<int>(text_->s.size()));
        text_->anchor = std::min(text_->anchor, static_cast<int>(text_->s.size()));
        textLayout_ = layoutText(text_->t);
        emit message(tr("Impossible de modifier le texte : le calque est verrouillé."));
        update();
        return;
    }
    closeGlyphAlternates();
    textLayout_ = layoutText(text_->t);
    refreshSpelling();
    text_->stepped = true;
    if (text_->layer >= 0) {
        const KnownTextLayout known(text_->t, *textLayout_); // le calque se dessine d'après elle
        session_->setLayerText(text_->layer, text_->t);
    }
    caretOn_ = true;
    showTextOptions();
    emit textCaretMoved();
    emit textLayoutChanged();
    caretTimer_.start(530);
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    update();
}

CanvasWidget* CanvasWidget::textView() const { return qobject_cast<CanvasWidget*>(session_->textView.data()); }

// Une autre vue du même document devient active : la saisie en cours y continue, avec le clavier (PhotoCraft #16897)
void CanvasWidget::takeTextEdit()
{
    CanvasWidget* from = textView();
    if (!from || from == this || !from->text_ || text_) return;
    text_ = std::exchange(from->text_, std::nullopt);
    textLayout_ = std::exchange(from->textLayout_, nullptr);
    from->closeGlyphAlternates();
    from->caretTimer_.stop();
    from->setAttribute(Qt::WA_InputMethodEnabled, false);
    if (from->drag_ == Drag::TextSelect || from->drag_ == Drag::TextFrame) from->drag_ = Drag::None;
    setAttribute(Qt::WA_InputMethodEnabled, true);
    setFocus();
    caretOn_ = true;
    caretTimer_.start(530);
    showTextOptions();
    emit from->textEditChanged();
    emit textEditChanged();
    from->update();
    update();
}

void paintFlatText(ToolState& tools, Session& session, img::TextContent text)
{
    session.paintGlyphs(std::move(text), CanvasWidget::tr("Calque de texte"));
    tools.textDefault.antialias = img::TextContent::AntiAlias::None; // celui du texte suivant (PhotoCraft #28617)
    if (tools.textIsDefault) tools.text.antialias = tools.textShown.antialias = tools.textDefault.antialias;
}

bool CanvasWidget::typeMaskTool() const { return ToolState::typeMaskTool(tools_->tool); }

void CanvasWidget::commitText(bool byUser)
{
    if (!text_) return;
    if (text_->composing) QGuiApplication::inputMethod()->reset(); // le texte composé reste ; ce que la méthode enverrait ensuite, non
    TextEdit e = std::move(*text_);
    text_.reset();
    textLayout_.reset();
    closeGlyphAlternates();
    caretTimer_.stop();
    setAttribute(Qt::WA_InputMethodEnabled, false);
    if (e.mask) {
        // Masque de texte : la sélection prend la forme du texte
        if (!e.s.isEmpty() || !e.t.lists.empty())
            session_->combineText(e.t, e.op, tr("Outil Masque de texte"));
    } else if ((!byUser || e.shown) && !e.isNew && !e.stepped) {
        // rien à valider
    } else if (e.t.lists.empty() && (e.isNew ? e.s.trimmed().isEmpty() : e.s.isEmpty())) {
        if (e.isNew) session_->cancelText(); // rien de tapé : pas de calque
        else {
            if (e.had) session_->nameEmptiedText(e.layer);
            session_->commitText(tr("Modifier le calque de texte"));
        }
    } else if (e.isNew && session_->textBecomesPixels(e.t)) {
        img::TextContent t = *session_->doc().layer(e.layer).text;
        recordText(e.layer, true); // l'action garde le texte et sa place, avant que les lettres deviennent des pixels
        session_->cancelText(); // le calque de travail s'en va
        paintFlatText(*tools_, *session_, std::move(t));
    } else {
        if (e.isNew) session_->nameText(e.layer, e.firstName);
        const bool vertical = session_->doc().layer(e.layer).text && session_->doc().layer(e.layer).text->vertical;
        session_->commitText(e.isNew ? (vertical ? tr("Calque de texte vertical") : tr("Calque de texte")) : tr("Modifier le calque de texte"));
        recordText(e.layer, e.isNew);
    }
    emit textEditChanged();
    update();
}

// Le texte posé devient une étape : celle de Photoshop quand elle dit tout, sinon le calque de texte d'Imagine
void CanvasWidget::recordText(int layer, bool isNew) const
{
    const img::Document& d = session_->doc();
    if (!recorder::on() || layer < 0 || layer >= d.layerCount() || !d.layer(layer).text) return;
    const img::TextContent& t = *d.layer(layer).text;
    if (const auto op = isNew ? img::atn::newTextOp(t, d.width(), d.height(), d.resolution) : std::nullopt) return recorder::add(*op);
    img::Document own(1, 1);
    own.resolution = d.resolution;
    own.addLayer("");
    img::Layer& l = own.layer(own.layerCount() - 1);
    l.name = d.layer(layer).name;
    l.text = d.layer(layer).text;
    recorder::add({.kind = recorder::Kind::AddText, .v = {t.m[4] * 100 / d.width(), t.m[5] * 100 / d.height(), double(!isNew)}, .text = img::base64Encode(img::encodeDocument(own))});
}

// Échap et un clic ailleurs quittent un calque de texte vidé en lui rendant son texte (PhotoCraft #33088)
bool CanvasWidget::dropEmptiedText()
{
    if (!text_ || text_->mask || text_->isNew || !text_->had || !text_->s.isEmpty()) return false;
    cancelText();
    return true;
}

void CanvasWidget::cancelText()
{
    if (!text_) return;
    const bool mask = text_->mask, composing = text_->composing.has_value();
    text_.reset();
    if (composing) QGuiApplication::inputMethod()->reset();
    textLayout_.reset();
    closeGlyphAlternates();
    caretTimer_.stop();
    setAttribute(Qt::WA_InputMethodEnabled, false);
    if (!mask) session_->cancelText();
    emit textEditChanged();
    update();
}

bool CanvasWidget::textTarget() const
{
    if (text_) return true;
    const img::Layer* l = session_->doc().activeLayer();
    return l && l->text; // avec tout outil, un masque de texte compris (PhotoCraft)
}

void CanvasWidget::holdTextPreset()
{
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    if (text_ || !l || !l->text) return tools_->chosenType.reset();
    tools_->chosenType = {session_, l->uid, doc.selectedLayers(), *l->text};
}

bool CanvasWidget::presetForNewText() const
{
    const auto& held = tools_->chosenType;
    if (!held || held->session != session_ || text_) return false;
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    if (!l || !l->text || l->uid != held->layer || doc.selectedLayers() != held->selected) return false;
    img::TextContent now = *l->text;
    now.m = held->text.m; // déplacer ou transformer le calque ne change pas sa mise en forme
    return now == held->text;
}

const img::Layer* CanvasWidget::newTextModel() const
{
    if (presetForNewText()) return nullptr;
    // Un clic de l'outil Texte : calque de texte de point horizontal actif, hors de tout groupe ; du Masque horizontal :
    // calque de texte horizontal (PhotoCraft)
    const img::Document& doc = session_->doc();
    const img::Layer* l = doc.activeLayer();
    if (!l || !l->text || l->text->vertical) return nullptr;
    if (tools_->tool == Tool::HorizontalTypeMask) return l;
    return tools_->tool == Tool::Type && !l->text->box && doc.parentOf(doc.active()) < 0 ? l : nullptr;
}

float CanvasWidget::newTextSize() const
{
    if (tools_->tool != Tool::Type || !tools_->textPrefs.autoSize) return tools_->textDefault.size;
    if (textSize_) return *textSize_;
    // 50 pixels d'écran au zoom de la vue, en points entiers à la résolution du document
    return static_cast<float>(std::clamp(std::round(50 / (zoom_ * devicePixelRatioF()) * textPoints()), 1.0, 1296.0));
}

void showLayerTextOptions(ToolState& tools, const img::Document& doc)
{
    const img::TextContent& t = *doc.activeLayer()->text;
    std::vector<const img::TextContent*> others;
    const img::TextContent* bottom = nullptr;
    for (int i : doc.selectedLayers()) {
        if (!doc.layer(i).text) continue;
        if (!bottom) bottom = doc.layer(i).text.get();
        if (i != doc.active()) others.push_back(doc.layer(i).text.get());
    }
    tools.showText(t, 0, t.text.size(), img::pointsPerPixel(doc.resolution), others, bottom);
}

void CanvasWidget::showTextOptions()
{
    tools_->textMask = text_ && text_->mask;
    if (text_) {
        auto [from, to] = textBytes();
        const std::pair paragraphs(from, to);
        // Sans sélection : le caractère avant le point d'insertion
        if (from == to && text_->caret > 0) from = bytes(text_->s, previousCharacter(text_->s, text_->caret));
        tools_->showText(text_->t, from, to, textPoints(), {}, nullptr, paragraphs);
        if (const img::CharPatch* p = pendingStyle()) {
            p->apply(tools_->text);
            tools_->textShown = tools_->text;
        }
    } else if (textTarget() && !presetForNewText()) {
        tools_->chosenType.reset();
        showLayerTextOptions(*tools_, session_->doc());
    } else {
        // Un réglage choisi sans calque de texte est celui de l'outil
        if (tools_->textIsDefault) {
            if (tools_->textChange().fields & img::CharPatch::Size) textSize_ = tools_->text.size;
            tools_->keepTextChange();
        }
        tools_->showTextDefaults(newTextSize());
    }
}

void CanvasWidget::clearFamilyPreview()
{
    auto& preview = familyPreview_;
    if (preview.requested.isEmpty()) return;
    ++preview.revision;
    preview.requested.clear();
    preview.paragraphs.reset();
    preview.color = QColor();
    if (!preview.shown) return;
    preview.shown.reset();
    preview.layout.reset();
    onPixelsChanged(std::exchange(preview.damage, QRect()));
    update(); // la sélection peut déborder de l'encre
}

void CanvasWidget::previewTextFamily(const QString& family)
{
    // Au point d'insertion, la police ne s'appliquera qu'aux prochains caractères tapés.
    if (family.isEmpty() || !textTarget() || (text_ && (text_->mask || text_->caret == text_->anchor))) return clearFamilyPreview();
    auto& preview = familyPreview_;
    if (preview.requested == family) return;
    ++preview.revision;
    preview.requested = family;
    preview.paragraphs.reset();
    preview.color = QColor();
    if (!preview.rendering) renderFamilyPreview();
}

// La couleur en cours de choix se voit sur le texte qu'elle prendra, sans étape d'historique (PhotoCraft #9886)
void CanvasWidget::previewTextColor(const QColor& color)
{
    if (!color.isValid() || !textTarget() || (text_ && text_->mask)) return clearFamilyPreview();
    auto& preview = familyPreview_;
    if (preview.color == color) return;
    ++preview.revision;
    preview.requested = QStringLiteral("\u25a0");
    preview.paragraphs.reset();
    preview.color = color;
    if (!preview.rendering) renderFamilyPreview();
}

void CanvasWidget::previewParagraphs(const img::ParaPatch& change)
{
    if (!text_ || text_->mask || !change.fields) return clearFamilyPreview();
    auto& preview = familyPreview_;
    if (preview.paragraphs == change) return;
    ++preview.revision;
    preview.requested = QStringLiteral("\u00b6");
    preview.paragraphs = change;
    preview.color = QColor();
    if (!preview.rendering) renderFamilyPreview();
}

// La boîte de transformation étire les pixels lus à son ouverture. Un texte agrandi est redessiné à l'échelle qu'a laissée le
// dernier geste, hors du fil de l'interface, comme la validation le montrera (PhotoCraft #5901)
QImage CanvasWidget::movingImage(const QTransform& world)
{
    const QImage& plain = session_->floatingImage();
    const img::Layer& layer = session_->floatingLayer();
    const QRect rect = session_->floatingRect();
    if (!layer.text || layer.mask || layer.vmask || !session_->floatsWholeLayer() || !world.isAffine() || rect.isEmpty() || Session::keepsTextPixels(layer)) {
        sharpType_ = {};
        return plain;
    }
    SharpType& sharp = sharpType_;
    if (sharp.of != layer.text || sharp.rect != rect) sharp = {.of = layer.text, .rect = rect, .scale = 1, .image = {}};
    const double scale = std::max(std::hypot(world.m11(), world.m12()), std::hypot(world.m21(), world.m22()));
    if (scale <= 1.1) return plain;
    constexpr double kTexels = 4096.0 * 4096.0, kSide = 16384;
    const double most = std::min(kSide / std::max(rect.width(), rect.height()), std::sqrt(kTexels / (double(rect.width()) * rect.height())));
    const int k = static_cast<int>(std::min(std::ceil(scale), std::floor(most)));
    if (k > sharp.scale && drag_ != Drag::Transform) {
        sharp.scale = k;
        auto drawn = std::make_shared<img::Layer>();
        drawn->pixels.setColor(layer.pixels.color());
        img::TextContent t = *layer.text;
        t.transform({double(k), 0, 0, double(k), 0, 0});
        drawn->text = std::make_shared<const img::TextContent>(std::move(t));
        const auto image = std::make_shared<QImage>();
        auto* watcher = new QFutureWatcher<void>(this);
        connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, image, of = layer.text, rect, k] {
            watcher->deleteLater();
            if (sharpType_.of != of || sharpType_.rect != rect || sharpType_.scale != k || image->isNull()) return; // la boîte a changé
            sharpType_.image = *image;
            update();
        });
        const auto job = std::make_shared<QPromise<void>>();
        watcher->setFuture(job->future());
        QThreadPool::globalInstance()->start(img::withColorSettings([drawn, image, job, rect, k] {
            job->start();
            const img::Rect area{rect.x() * k, rect.y() * k, rect.width() * k, rect.height() * k};
            if (renderTextLayer(*drawn)) {
                QImage out(area.w, area.h, QImage::Format_RGBA8888_Premultiplied);
                if (!out.isNull()) {
                    out.fill(Qt::transparent);
                    drawn->pixels.readRect(area.translated(-drawn->x, -drawn->y), out.bits(), out.bytesPerLine());
                    *image = std::move(out);
                }
            }
            job->finish();
        }));
    }
    return sharp.image.isNull() ? plain : sharp.image;
}

void CanvasWidget::renderFamilyPreview()
{
    // Un seul rendu à la fois. Si le pointeur passe sur d'autres lignes, seule la dernière sera calculée ensuite.
    auto& preview = familyPreview_;
    const auto& doc = session_->doc();
    const int i = text_ ? text_->layer : doc.activeOrNone();
    if (i < 0 || i >= doc.layerCount() || !doc.layer(i).text) return clearFamilyPreview();
    // Une couleur ira à tous les calques de texte choisis, si aucun n'est verrouillé (applyLayerTextOptions)
    using Drawn = std::vector<std::pair<int, img::Layer>>;
    const auto result = std::make_shared<Drawn>();
    for (int k = 0; k < doc.layerCount(); ++k) {
        const img::Layer& layer = doc.layer(k);
        const bool chosen = preview.color.isValid() && !text_ && layer.text && doc.isSelected(k);
        if (k != i && !chosen) continue;
        if (preview.color.isValid() && !text_ && (layer.allLocks() & img::LockAll)) return clearFamilyPreview();
        auto t = std::make_shared<img::TextContent>(*layer.text);
        auto [a, b] = text_ ? textBytes() : std::pair<size_t, size_t>{0, t->text.size()};
        if (preview.paragraphs) t->restyleParagraphs(a, b, [&](img::ParaStyle& s) { preview.paragraphs->apply(s); });
        else if (preview.color.isValid()) {
            if (a == b) a = 0, b = t->text.size(); // au point d'insertion : à tout le texte, comme applyTextOptions
            tools_->previewTextColor(*t, a, b, preview.color);
        } else tools_->previewTextFamily(*t, a, b, preview.requested);
        if (*t == *layer.text) continue;
        auto& drawn = result->emplace_back(k, img::Layer{}).second;
        drawn.pixels.setColor(layer.pixels.color());
        drawn.text = std::move(t);
    }
    if (result->empty()) {
        // La couleur en place : les pixels du document, sans fermer l'essai
        if (!preview.color.isValid()) return clearFamilyPreview();
        preview.shown.reset();
        preview.layout.reset();
        onPixelsChanged(std::exchange(preview.damage, QRect()));
        return update();
    }
    preview.rendering = true;
    // Le travailleur ne connaît ni la vue ni la session. Leur fermeture n'attend pas le calcul.
    auto* watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, result, revision = preview.revision] {
        watcher->deleteLater();
        auto& current = familyPreview_;
        current.rendering = false;
        if (current.requested.isEmpty()) return;
        if (current.revision != revision) return renderFamilyPreview();
        current.shown = std::make_unique<img::Document>(session_->doc());
        img::Rect bounds;
        for (auto& [k, drawn] : *result) {
            if (k >= current.shown->layerCount()) continue;
            auto& target = current.shown->layer(k);
            bounds = bounds.united(img::contentBounds(target)).united(img::contentBounds(drawn));
            target.text = drawn.text;
            target.pixels = std::move(drawn.pixels);
            target.x = target.y = 0;
            if (text_) current.layout = layoutText(*target.text);
        }
        const QRect damage(bounds.x, bounds.y, bounds.w, bounds.h);
        onPixelsChanged(std::exchange(current.damage, damage).united(damage));
        update();
    });
    const auto job = std::make_shared<QPromise<void>>();
    watcher->setFuture(job->future());
    QThreadPool::globalInstance()->start(img::withColorSettings([result, job] {
        job->start();
        for (auto& [k, drawn] : *result) renderTextLayer(drawn);
        job->finish();
    }));
}

void CanvasWidget::applyTextOptions(const QString& label)
{
    using P = img::CharPatch;
    const P change = tools_->textChange();
    if (change.fields & P::Size) textSize_ = tools_->text.size;
    if (!textTarget()) return showTextOptions();
    // Les réglages de caractère et l'alignement deviennent aussi ceux de l'outil (PhotoCraft #12463), sauf la couleur :
    // un nouveau texte prend celle de premier plan
    tools_->keepTextChange(~(P::Color | P::Sheet));
    if (text_) {
        img::TextContent t = text_->t;
        auto [from, to] = textBytes();
        const std::pair paragraphs(from, to); // les réglages de paragraphe : au paragraphe du point d'insertion ou à ceux de la sélection
        std::optional<P> pending;
        if (from == to && !t.text.empty()) {
            P typed = change;
            typed.fields &= P::Family | P::FontStyle | P::Size;
            typed.styles = 0, typed.openType = typed.stylisticSets = 0;
            if (!(typed.fields & P::FontStyle)) typed.axes.clear();
            if (typed.fields) {
                // La police et le corps choisis au point d'insertion : aux seuls caractères tapés ensuite (PhotoCraft #34075)
                pending = typed;
                tools_->textShown.family = tools_->text.family;
                tools_->textShown.style = tools_->text.style;
                if (typed.fields & P::Size) tools_->textShown.size = tools_->text.size;
            }
            if (change.fields & P::Kern) { // le crénage : à la paire du point d'insertion
                if (text_->caret > 0)
                    t.restyle(bytes(text_->s, previousCharacter(text_->s, text_->caret)), from, [&](img::CharStyle& c) {
                        c.kerning = change.value.kerning;
                        c.kern = change.value.kern;
                    });
                tools_->textShown.kerning = tools_->text.kerning;
                tools_->textShown.kern = tools_->text.kern;
            }
            from = 0, to = t.text.size(); // les autres : à tout le texte
        }
        tools_->applyTextChange(t, from, to, textPoints(), paragraphs);
        if (t != text_->t) {
            pushTextUndo();
            text_->t = std::move(t);
            textEdited();
        }
        if (pending) setPendingStyle(*pending);
        showTextOptions();
        return;
    }
    // Sans saisie en cours : aux calques de texte choisis, comme dans Photoshop
    if (!applyLayerTextOptions(*tools_, *session_, label)) emit message(tr("Impossible de modifier le texte : le calque est verrouillé."));
    showTextOptions();
}

// Les réglages posés hors saisie, en une étape (PhotoCraft #26175 pour les listes) ; une liste seule garde la sienne
static void recordTextOptions(const img::atn::TextOptions& o)
{
    if (!recorder::on() || o.empty()) return; // rien de choisi : une étape vide ne se jouerait pas
    if (o.list && o.chars.empty() && !o.paras.fields && !o.antialias) return recorder::add({.kind = recorder::Kind::TextList, .v = {double(*o.list)}});
    recorder::add(img::atn::textOptionsOp(o), recorder::Merge::Replace); // une valeur glissée ne laisse que la dernière
}

bool applyLayerTextOptions(const ToolState& tools, Session& session, const QString& label)
{
    const img::Document& doc = session.doc();
    const double points = img::pointsPerPixel(doc.resolution);
    std::vector<std::pair<int, img::TextContent>> changed;
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.layer(i).text || (i != doc.activeOrNone() && !doc.isSelected(i))) continue;
        img::TextContent t = *doc.layer(i).text;
        tools.applyTextChange(t, 0, t.text.size(), points);
        // Le corps de l'outil va de 0,01 à 1 296 pt ; sous le minimum d'un calque agrandi, le minimum (PhotoCraft #12053)
        if (tools.resetText && t.size * points > 1296) return true;
        if (tools.resetText && t.size * points < 0.01f) t.restyle([points](img::CharStyle& c) { c.size = static_cast<float>(0.01 / points); });
        if (t != *doc.layer(i).text) changed.emplace_back(i, std::move(t));
    }
    if (std::ranges::any_of(changed, [&](const auto& c) { return (doc.layer(c.first).allLocks() & img::LockAll) != 0; })) return false;
    if (changed.empty()) return true;
    // L'étape dit ce qui a changé, les caractères ou les paragraphes ; les deux ensemble n'ont pas de nom à eux (PhotoCraft #12048)
    bool characters = false, paragraphs = false;
    for (const auto& [i, t] : changed) {
        const img::TextContent& was = *doc.layer(i).text;
        characters |= t.charRuns() != was.charRuns();
        paragraphs |= t.paraStyles() != was.paraStyles() || t.lists != was.lists;
    }
    const img::atn::TextOptions chosen = tools.chosenTextOptions(); // le calque changé remet les réglages choisis à zéro
    for (const auto& [i, t] : changed) session.setLayerText(i, t);
    recordTextOptions(chosen);
    session.commitText(!label.isEmpty()            ? label
                       : characters == paragraphs ? CanvasWidget::tr("Modifier le calque de texte")
                       : characters               ? CanvasWidget::tr("Définir le style de caractère")
                                                  : CanvasWidget::tr("Définir le style de paragraphe"));
    return true;
}

void CanvasWidget::editText(const std::function<void(img::TextContent&, size_t, size_t)>& change)
{
    if (!text_) return;
    img::TextContent t = text_->t;
    const auto [from, to] = textBytes();
    change(t, from, to);
    if (t == text_->t) return;
    pushTextUndo();
    text_->t = std::move(t);
    textEdited();
}

// L'orientation du texte en cours, masque de texte compris (PhotoCraft #34015)
void CanvasWidget::turnText(bool vertical)
{
    editText([vertical](img::TextContent& t, size_t, size_t) { t.vertical = vertical; });
}

// Les caractères gardent leurs réglages, et une police choisie au point d'insertion l'attend toujours (PhotoCraft #31471)
void CanvasWidget::resetParagraphs()
{
    if (text_) return editText([](img::TextContent& t, size_t from, size_t to) { t.resetParagraphs(from, to); });
    session_->changeTexts(session_->selectedTextLayers(), [](const img::TextContent& was) {
        img::TextContent t = was;
        t.resetParagraphs(0, t.text.size());
        return t;
    }, tr("Effacer les remplacements de paragraphe"));
    showTextOptions();
}

void CanvasWidget::applyTextStyle(bool paragraph, const std::string& name, bool clear)
{
    editText([&](img::TextContent& t, size_t from, size_t to) { t = img::withTextStyle(session_->doc().textStyles, t, paragraph, name, from, to, clear); });
}

void CanvasWidget::clearTextStyleOverrides(bool paragraph)
{
    editText([&](img::TextContent& t, size_t from, size_t to) { t = img::withoutTextOverrides(session_->doc().textStyles, t, paragraph, from, to); });
}

img::TextContent CanvasWidget::selectedText() const
{
    img::TextContent part = text_->t;
    auto [from, to] = textBytes();
    const bool bare = from == to;
    const size_t paragraph = text_->t.paragraphAt(from);
    if (bare && text_->caret > 0) from = bytes(text_->s, previousCharacter(text_->s, text_->caret));
    part.lists.clear();
    part.replaceText(to, part.text.size(), "");
    part.replaceText(0, from, "");
    const auto& lists = text_->t.lists;
    if (!lists.empty()) {
        const size_t first = text_->t.paragraphAt(from);
        const size_t end = std::min(lists.size(), text_->t.paragraphAt(to) + 1);
        if (first < end) part.lists.assign(lists.begin() + first, lists.begin() + end);
        while (!part.lists.empty() && part.lists.back() == img::TextContent::List::None) part.lists.pop_back();
    }
    if (bare) part.setParaStyles({text_->t.paraAt(paragraph)}); // celui du point d'insertion, pas du caractère d'avant
    return part;
}

void CanvasWidget::stepTextSize(int by)
{
    if (!text_) return;
    const auto [from, to] = textBytes();
    const bool bare = from == to && !text_->s.isEmpty();
    // Corps montré : ±1 point entre 1 et 1 296 (à partir de 0,1 sous 1 point) ; ±5 (±10 au point d'insertion) sans effet
    // hors de ces bornes
    const auto step = [](float size, int n) {
        const float next = size + static_cast<float>(n);
        return size < 1 ? std::clamp(next, 0.1f, 1296.f) : std::abs(n) > 1 && (next < 1 || next > 1296) ? size : std::clamp(next, 1.f, 1296.f);
    };
    if (bare) {
        img::CharPatch p;
        p.fields = img::CharPatch::Size;
        p.value.size = step(tools_->text.size, std::abs(by) > 1 ? 2 * by : by);
        textSize_ = p.value.size;
        setPendingStyle(p);
        showTextOptions();
        return;
    }
    editText([&](img::TextContent& t, size_t a, size_t b) {
        t.restyle(a, b, [&, scale = t.shownScale() * textPoints()](img::CharStyle& c) { c.size = static_cast<float>(step(static_cast<float>(c.size * scale), by) / scale); });
    });
    textSize_ = tools_->textDefault.size = tools_->text.size;
}

// Ctrl + Maj + L, C, R, J et F : à gauche, au centre, à droite, justifié, tout justifié
static std::optional<std::pair<img::ParaStyle::Align, img::ParaStyle::Justify>> alignKey(int key)
{
    using P = img::ParaStyle;
    switch (key) {
    case Qt::Key_L: return std::pair{P::Align::Left, P::Justify::None};
    case Qt::Key_C: return std::pair{P::Align::Center, P::Justify::None};
    case Qt::Key_R: return std::pair{P::Align::Right, P::Justify::None};
    case Qt::Key_J: return std::pair{P::Align::Left, P::Justify::LastLeft};
    case Qt::Key_F: return std::pair{P::Align::Left, P::Justify::All};
    default: return {};
    }
}

// Ctrl + Maj + Q ou X, Ctrl + Alt + Maj + X ou A : le réglage de caractère que la touche remet à sa valeur de départ
static std::optional<img::CharPatch> resetKey(const QKeyEvent* e)
{
    const Qt::KeyboardModifiers m = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    const bool alt = m & Qt::AltModifier;
    if ((m & ~Qt::KeyboardModifiers(Qt::AltModifier)) != (Qt::ControlModifier | Qt::ShiftModifier)) return std::nullopt;
    img::CharPatch p; // sa valeur est celle d'un style neuf
    if (e->key() == Qt::Key_X) p.fields = alt ? img::CharPatch::VScale : img::CharPatch::HScale;
    else if (e->key() == Qt::Key_Q && !alt) p.fields = img::CharPatch::Tracking;
    else if (e->key() == Qt::Key_A && alt) p.fields = img::CharPatch::Leading;
    else return std::nullopt;
    return p;
}

bool CanvasWidget::textStyleKey(QKeyEvent* e)
{
    // Touches de mise en forme de Photoshop, pendant la saisie. Haut et Bas, Gauche et Droite échangent leurs rôles en
    // texte vertical, où les flèches suivent la colonne
    using S = img::CharStyle;
    const Qt::KeyboardModifiers m = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    const auto [from, to] = textBytes();
    const bool bare = from == to && !text_->s.isEmpty();
    // Approche à 0, échelles à 100 %, interligne automatique : la sélection, ou la frappe qui vient (PhotoCraft #28588)
    if (const auto reset = resetKey(e)) {
        if (bare) return pendReset(*reset), true;
        editText([&](img::TextContent& t, size_t a, size_t b) {
            if (a == b) a = 0, b = t.text.size();
            t.restyle(a, b, [&](S& c) { reset->apply(c, t.shownScale()); });
        });
        showTextOptions();
        return true;
    }
    if (m == (Qt::ControlModifier | Qt::ShiftModifier)) {
        // Aligner ou justifier tous les paragraphes, où que soit le point d'insertion (PhotoCraft #28586)
        if (const auto as = alignKey(e->key())) {
            editText([&](img::TextContent& t, size_t, size_t) { t.restyleParagraphs([&](img::ParaStyle& p) { std::tie(p.align, p.justify) = *as; }); });
            return true;
        }
        uint8_t bit = 0;
        switch (e->key()) {
        case Qt::Key_K: bit = S::AllCaps; break;
        case Qt::Key_H: bit = S::SmallCaps; break; // PhotoCraft #28587
        case Qt::Key_Plus: case Qt::Key_Equal: bit = S::Superscript; break;
        case Qt::Key_U: bit = S::Underline; break;
        case Qt::Key_B: bit = S::FauxBold; break;
        case Qt::Key_I: bit = S::FauxItalic; break;
        case Qt::Key_Slash: bit = S::Strikethrough; break;
        default: return false;
        }
        if (bare) {
            pendTextStyle(bit);
            return true;
        }
        if (const std::string face = bit == S::FauxBold || bit == S::FauxItalic ? realStyleFor(bit == S::FauxBold) : std::string(); !face.empty())
            editText([&](img::TextContent& t, size_t a, size_t b) {
                if (a == b) a = 0, b = t.text.size();
                t.restyle(a, b, [&](S& c) { c.style = face; });
            });
        else toggleTextStyle(bit);
        return true;
    }
    if (m == (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier) && (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal)) {
        bare ? pendTextStyle(S::Subscript) : toggleTextStyle(S::Subscript);
        return true;
    }
    if (m == (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier) && e->key() == Qt::Key_H) {
        // Césure des paragraphes de la sélection ou du point d'insertion : retirée si tous l'ont (PhotoCraft)
        editText([](img::TextContent& t, size_t a, size_t b) {
            const auto [first, last] = t.paragraphsIn(a, b);
            bool all = true;
            for (size_t i = first; i <= last; ++i) all = all && t.paraAt(i).hyphenate;
            t.restyleParagraphs(a, b, [all](img::ParaStyle& p) { p.hyphenate = !all; });
        });
        return true;
    }
    if (!(m & Qt::AltModifier)) return false;
    int key = e->key();
    if (key != Qt::Key_Up && key != Qt::Key_Down && key != Qt::Key_Left && key != Qt::Key_Right) return false;
    const bool shift = m & Qt::ShiftModifier, far = m & Qt::ControlModifier;
    if (text_->t.vertical && !shift) key = key == Qt::Key_Up ? Qt::Key_Left : key == Qt::Key_Down ? Qt::Key_Right : key == Qt::Key_Left ? Qt::Key_Down : Qt::Key_Up;
    const bool less = key == Qt::Key_Up || key == Qt::Key_Left;
    if (key == Qt::Key_Left || key == Qt::Key_Right) {
        if (shift) return false;
        const int by = (less ? -20 : 20) * (far ? 5 : 1);
        if (!bare) {
            editText([by](img::TextContent& t, size_t a, size_t b) {
                t.restyle(a, b, [by](S& c) { c.tracking = std::clamp(c.tracking + by, -1000, 10000); });
            });
            return true;
        }
        // Sans sélection : le crénage de la paire, à partir de celui qu'on voit
        const int at = text_->caret;
        if (at == 0 || at >= text_->s.size() || paragraphEnd(text_->s[at - 1]) || paragraphEnd(text_->s[at])) return true;
        const int before = previousCharacter(text_->s, at);
        const int now = pairKerning(*textLayout_, text_->s, before);
        editText([&, start = bytes(text_->s, before)](img::TextContent& t, size_t a, size_t) {
            t.restyle(start, a, [&](S& c) {
                c.kerning = S::Kerning::Zero;
                c.kern = std::clamp(now + by, -1000, 10000);
            });
        });
        return true;
    }
    // Une sélection d'une seule valeur, en texte horizontal : 1 point (5 avec Ctrl) ; sinon 2 (10)
    const img::TextContent& t = text_->t;
    const double points = textPoints(), scale = t.shownScale() * points;
    const auto leading = [](const img::TextContent& of, size_t at) { return of.paraAt(of.paragraphAt(at)).leadingStepBase(of.styleAt(at)); };
    bool uniform = !bare && !t.vertical;
    for (const img::CharRun& r : t.charRuns())
        if (r.start > from && r.start < to && (shift ? r.style.baselineShift != t.styleAt(from).baselineShift : leading(t, r.start) != leading(t, from))) uniform = false;
    if (!shift && !t.paras.empty()) // l'interlignage automatique peut changer d'un paragraphe à l'autre
        for (size_t k = t.text.find('\n', from); k != std::string::npos && k + 1 < to; k = t.text.find('\n', k + 1))
            if (leading(t, k + 1) != leading(t, from)) uniform = false;
    const float by = (uniform ? 1.f : 2.f) * (far ? 5 : 1);
    if (shift) {
        if (bare) {
            img::CharPatch p;
            p.fields = img::CharPatch::Shift;
            p.value.baselineShift = std::clamp(tools_->text.baselineShift + (less ? 1 : -1) * (far ? 10.f : 1.f), -5000.f, 5000.f);
            setPendingStyle(p);
            showTextOptions();
        } else {
            editText([&](img::TextContent& to_, size_t a, size_t b) {
                to_.restyle(a, b, [&](S& c) { c.baselineShift = static_cast<float>(std::clamp(c.baselineShift * points + (less ? by : -by), -5000., 5000.) / points); });
            });
        }
    } else if (!bare) {
        editText([&](img::TextContent& to_, size_t a, size_t b) {
            for (size_t at = a; at < b;) { // paragraphe par paragraphe
                const size_t end = to_.paras.empty() ? b : std::min(b, std::min(to_.text.find('\n', at), to_.text.size() - 1) + 1);
                const img::ParaStyle para = to_.paraAt(to_.paragraphAt(at));
                to_.restyle(at, end, [&](S& c) { c.leading = static_cast<float>(std::clamp(para.leadingStepBase(c) * scale + (less ? -by : by), 0.01, 5000.0) / scale); });
                at = end;
            }
        });
    }
    return true;
}

// Ctrl + Maj + B et I : le vrai style de la famille quand elle l'a (PhotoCraft #28584). Italique va et vient à la même
// graisse ; Regular et les graisses légères deviennent Bold, Bold redevient Regular. Vide : le faux style (sélection
// mélangée, autre graisse, style absent de la famille ou police variable)
std::string CanvasWidget::realStyleFor(bool bold) const
{
    if (!text_ || text_->mask) return {};
    auto [from, to] = textBytes();
    if (from == to) from = 0, to = text_->t.text.size();
    const img::CharStyle& c = text_->t.styleAt(from);
    for (const img::CharRun& r : text_->t.runs)
        if (r.start > from && r.start < to && (r.style.family != c.family || r.style.style != c.style)) return {};
    const QFont font = textFont(c, text_->t.antialias, text_->t.vertical);
    const QString family = c.family.empty() ? QFontInfo(font).family() : QString::fromStdString(c.family);
    if (!c.variations.empty() || !QRawFont::fromFont(font).fontTable("fvar").isEmpty()) return {};
    return toggledFontStyle(QFontDatabase::styles(family), c.style, bold);
}

// Le style que celui-ci remplace : Capitales et Petites capitales, Exposant et Indice (PhotoCraft #28587)
static uint8_t rivalStyle(uint8_t bit)
{
    using S = img::CharStyle;
    return bit == S::AllCaps ? S::SmallCaps : bit == S::SmallCaps ? S::AllCaps : bit == S::Superscript ? S::Subscript : bit == S::Subscript ? S::Superscript : 0;
}

// Au point d'insertion : le style s'inverse pour les seuls caractères tapés ensuite (PhotoCraft #28585)
void CanvasWidget::pendTextStyle(uint8_t bit)
{
    using S = img::CharStyle;
    const double scale = text_->t.shownScale();
    const S& inherited = text_->t.styleAt(bytes(text_->s, text_->caret > 0 ? previousCharacter(text_->s, text_->caret) : 0));
    S now = inherited;
    if (const img::CharPatch* p = pendingStyle()) p->apply(now, scale, textPoints());
    img::CharPatch change;
    change.styles = bit | rivalStyle(bit);
    change.value.styles = now.styles & bit ? 0 : bit;
    pendReset(change);
}

void CanvasWidget::pendReset(const img::CharPatch& change)
{
    const img::CharStyle& inherited = text_->t.styleAt(bytes(text_->s, text_->caret > 0 ? previousCharacter(text_->s, text_->caret) : 0));
    setPendingStyle(change);
    img::CharStyle next = inherited;
    text_->pending->apply(next, text_->t.shownScale(), textPoints());
    if (next == inherited) text_->pending.reset(); // revenu à ce qu'il hérite : la frappe rejoint ses voisins
    showTextOptions();
}

void CanvasWidget::toggleTextStyle(uint8_t bit)
{
    editText([this, bit](img::TextContent& t, size_t from, size_t to) {
        if (from == to) from = 0, to = t.text.size();
        // Posé, sauf si tous les caractères l'ont
        bool all = t.styleAt(from).styles & bit;
        for (const img::CharRun& r : t.runs)
            if (r.start > from && r.start < to) all = all && (r.style.styles & bit);
        tools_->textDefault.styles = static_cast<uint8_t>(all ? tools_->textDefault.styles & ~bit : tools_->textDefault.styles | bit); // et pour le prochain texte (#26425)
        t.restyle(from, to, [&](img::CharStyle& c) {
            c.styles &= static_cast<uint8_t>(~rivalStyle(bit));
            c.styles = static_cast<uint8_t>(all ? c.styles & ~bit : c.styles | bit);
        });
    });
}

namespace {

// Ctrl + Maj + . et Ctrl + Maj + , : +1 et -1 point, 5 avec Alt ; 0 : une autre touche
int sizeKey(const QKeyEvent* e)
{
    const Qt::KeyboardModifiers m = e->modifiers();
    if (!(m & Qt::ControlModifier) || !(m & Qt::ShiftModifier)) return 0;
    const int by = m & Qt::AltModifier ? 5 : 1;
    if (e->key() == Qt::Key_Greater || e->key() == Qt::Key_Period) return by;
    return e->key() == Qt::Key_Less || e->key() == Qt::Key_Comma ? -by : 0;
}

} // namespace

bool CanvasWidget::textOverride(QKeyEvent* e) const
{
    // Les commandes de la vue qui valident la saisie gardent leur raccourci personnalisé (PhotoCraft #11645).
    if (!text_) return false;
    for (const QAction* a : actions())
        if (a->isEnabled() && a->shortcuts().contains(QKeySequence(e->keyCombination()))) return false;
    // Les autres touches vont au texte, sauf les raccourcis avec Ctrl qui ne le concernent pas.
    const Qt::KeyboardModifiers m = e->modifiers();
    if (sizeKey(e) != 0) return true;
    if (!(m & Qt::ControlModifier) || (m & Qt::AltModifier)) return true;
    if ((m & Qt::ShiftModifier) && alignKey(e->key())) return true;
    if (m & Qt::ShiftModifier) // Capitales, Souligné, Faux gras, Faux italique, Barré
        for (int key : {Qt::Key_K, Qt::Key_U, Qt::Key_B, Qt::Key_I, Qt::Key_Slash, Qt::Key_Q})
            if (e->key() == key) return true;
    switch (e->key()) {
    case Qt::Key_A:
    case Qt::Key_C:
    case Qt::Key_X:
    case Qt::Key_V:
    case Qt::Key_Z:
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Home:
    case Qt::Key_End:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Period:
    case Qt::Key_Backspace:
    case Qt::Key_Delete: return true;
    default: return false;
    }
}

bool CanvasWidget::textKey(QKeyEvent* e)
{
    if (!text_) return false;
    if (e->key() == Qt::Key_Control) update(); // le cadre de transformation
    const bool shift = e->modifiers() & Qt::ShiftModifier, ctrl = (e->modifiers() & Qt::ControlModifier) && !(e->modifiers() & Qt::AltModifier);
    const QString& s = text_->s;
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    const auto wordLeft = [&](int i) { return QTextLayout(s).previousCursorPosition(i, QTextLayout::SkipWords); };
    const auto wordRight = [&](int i) { return QTextLayout(s).nextCursorPosition(i, QTextLayout::SkipWords); };
    if (const int step = sizeKey(e)) {
        stepTextSize(step);
        return true;
    }
    if (textStyleKey(e)) return true;
    // Ctrl + Alt + V : Coller les attributs de texte, pas le Point de fuite (PhotoCraft #28244)
    if (e->key() == Qt::Key_V && (e->modifiers() & ~Qt::KeypadModifier) == (Qt::ControlModifier | Qt::AltModifier)) {
        if (!text_->mask) pasteTextAttributes();
        return true;
    }
    switch (e->key()) {
    case Qt::Key_Escape: // Ctrl + . annule toujours
        if (dropEmptiedText()) return true;
        if (text_->mask || tools_->textPrefs.escCommits) commitText();
        else cancelText();
        return true;
    case Qt::Key_Enter: commitText(); return true; // Entrée du pavé numérique : valider
    case Qt::Key_Return:
        if (ctrl) commitText();
        else insertText(shift ? QString(QChar(QChar::LineSeparator)) : QStringLiteral("\n")); // Maj : retour forcé, dans le même paragraphe
        return true;
    case Qt::Key_Backspace:
    case Qt::Key_Delete: {
        // Alt seul : le mot, sans passer un saut de paragraphe ; rien quand du texte est choisi (PhotoCraft #28594)
        if (ctrl && shift) return true; // rien, même avec une sélection (PhotoCraft #28596)
        const bool word = (e->modifiers() & Qt::AltModifier) && !(e->modifiers() & Qt::ControlModifier);
        if (word && a != b) return true;
        if (a != b) {
            insertText(QString());
            return true;
        }
        const bool back = e->key() == Qt::Key_Backspace;
        if (ctrl && !back) return true; // Ctrl + Suppr : rien au point d'insertion (PhotoCraft #28593)
        if (back && !ctrl && !word && !text_->t.lists.empty() && (a == 0 || s[a - 1] == QLatin1Char('\n'))) {
            const size_t paragraph = text_->t.paragraphAt(bytes(s, a));
            if (text_->t.listAt(paragraph) != img::TextContent::List::None) {
                pushTextUndo();
                text_->t.setList(paragraph, img::TextContent::List::None);
                textEdited();
                return true;
            }
        }
        // Ctrl + Retour arrière supprime le caractère qui suit (PhotoCraft #28593)
        int to = back ? (ctrl ? nextCharacter(s, a) : word ? wordLeft(a) : previousCharacter(s, a)) : (word ? wordRight(a) : nextCharacter(s, a));
        if (word && back) {
            for (int i = a - 1; i >= to; --i)
                if (paragraphEnd(s[i])) to = std::min(i + 1, a - 1);
        } else if (word) {
            for (int i = a; i < to; ++i)
                if (paragraphEnd(s[i])) to = std::max(i, a + 1);
        }
        if (to == a) return true;
        // Une suite de Ctrl + Retour arrière est une seule étape ; une pause d'une seconde et demie l'arrête (PhotoCraft #28597)
        const bool run = ctrl && back;
        if (!run || !text_->deleting.isValid() || text_->deleting.hasExpired(1500)) pushTextUndo();
        if (run) text_->deleting.start();
        const bool pending = pendingStyle(); // la police choisie au point d'insertion le suit
        replaceText(std::min(a, to), std::max(a, to), QString());
        text_->caret = text_->anchor = std::min(a, to);
        if (pending) text_->pendingAt = text_->caret;
        textEdited();
        return true;
    }
    // Page précédente et suivante : les bouts du texte ; sans Maj, un texte de point garde son point d'insertion et sa
    // sélection (PhotoCraft #17905)
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        if (!ctrl && (shift || text_->t.box)) textCaretTo(e->key() == Qt::Key_PageUp ? 0 : static_cast<int>(s.size()), shift);
        return true;
    case Qt::Key_Left:
        if (a != b && !shift) textCaretTo(a, false);
        else textCaretTo(ctrl ? wordLeft(text_->caret) : previousCharacter(s, text_->caret), shift);
        return true;
    case Qt::Key_Right:
        if (a != b && !shift) textCaretTo(b, false);
        else textCaretTo(ctrl ? wordRight(text_->caret) : nextCharacter(s, text_->caret), shift);
        return true;
    case Qt::Key_Home:
    case Qt::Key_End:
    case Qt::Key_Up:
    case Qt::Key_Down: {
        if (ctrl && (e->key() == Qt::Key_Home || e->key() == Qt::Key_End)) {
            textCaretTo(e->key() == Qt::Key_Home ? 0 : static_cast<int>(s.size()), shift);
            return true;
        }
        // Ligne du point d'insertion
        const auto& lines = textLayout_->lines;
        int li = 0;
        for (int i = 0; i < static_cast<int>(lines.size()); ++i)
            if (text_->caret >= lines[static_cast<size_t>(i)].start && text_->caret <= lines[static_cast<size_t>(i)].end) {
                li = i;
                if (text_->caret < lines[static_cast<size_t>(i)].end) break;
            }
        if (lines.empty()) return true;
        const auto& line = lines[static_cast<size_t>(li)];
        if (e->key() == Qt::Key_Home) textCaretTo(line.start, shift);
        else if (e->key() == Qt::Key_End) textCaretTo(line.end, shift);
        else {
            // Haut, Bas : la ligne voisine (colonne voisine en vertical), au plus près du point d'insertion
            const bool forward = e->key() == Qt::Key_Down;
            // Ctrl : le début du paragraphe, ou du suivant, quand chacun tient sur une ligne
            if (ctrl && !shift && !textLayout_->vertical) {
                const auto whole = [&](const TextLayoutInfo::Line& l) {
                    return l.end > l.start && (l.start == 0 || paragraphEnd(s[l.start - 1])) && (l.end == s.size() || paragraphEnd(s[l.end]));
                };
                const bool here = whole(line) && (forward ? li + 1 < static_cast<int>(lines.size()) && whole(lines[static_cast<size_t>(li) + 1]) : text_->caret > line.start);
                if (here) {
                    textCaretTo(forward ? lines[static_cast<size_t>(li) + 1].start : line.start, false);
                    return true;
                }
            }
            const int to = li + (textLayout_->vertical ? (forward ? 0 : 0) : (forward ? 1 : -1));
            if (textLayout_->vertical) { // vertical : Haut et Bas parcourent la colonne
                textCaretTo(forward ? nextCharacter(s, text_->caret) : previousCharacter(s, text_->caret), shift);
                return true;
            }
            if (to < 0 || to >= static_cast<int>(lines.size())) {
                textCaretTo(to < 0 ? 0 : static_cast<int>(s.size()), shift);
                return true;
            }
            const double x = line.carets[static_cast<size_t>(std::clamp(text_->caret - line.start, 0, static_cast<int>(line.carets.size()) - 1))];
            const auto& next = lines[static_cast<size_t>(to)];
            int k = 0;
            double kd = 1e300;
            for (size_t i = 0; i < next.carets.size(); ++i)
                if (std::abs(next.carets[i] - x) < kd) {
                    kd = std::abs(next.carets[i] - x);
                    k = static_cast<int>(i);
                }
            textCaretTo(next.start + k, shift);
        }
        return true;
    }
    default: break;
    }
    if (ctrl) {
        switch (e->key()) {
        case Qt::Key_A: selectAllText(); return true;
        case Qt::Key_C:
        case Qt::Key_X: copyText(e->key() == Qt::Key_X); return true;
        case Qt::Key_V: pasteStyledText(); return true;
        case Qt::Key_Z:
            if (shift) textRedo();
            else textUndo();
            return true;
        case Qt::Key_Period: cancelText(); return true;
        default: return false;
        }
    }
    const QString typed = e->text();
    if (!typed.isEmpty() && typed.front().isPrint()) {
        insertText(typed, true);
        return true;
    }
    return true; // les autres touches ne font rien pendant la saisie
}

void CanvasWidget::inputMethodEvent(QInputMethodEvent* e)
{
    // Touches mortes et méthodes de saisie (^ puis e : ê). Ce qui se compose se voit dans le texte et suit la saisie sur place ; la
    // composition entière ne fait qu'un pas d'annulation. Vide, sans composition en cours, rien ne change (PhotoCraft #101, #1381)
    e->accept();
    if (!text_) return;
    const QString commit = e->commitString(), next = e->preeditString();
    auto& composing = text_->composing;
    if (composing && text_->s.mid(composing->at, composing->text.size()) != composing->text) composing.reset(); // le texte a changé dessous
    if (e->replacementLength() > 0 && !composing) { // la méthode reprend ce qui entoure le point d'insertion
        const int size = static_cast<int>(text_->s.size()), from = std::clamp(text_->caret + e->replacementStart(), 0, size);
        text_->anchor = from;
        text_->caret = std::clamp(from + e->replacementLength(), from, size);
        if (commit.isEmpty() && next.isEmpty()) return insertText(QString());
    }
    const auto put = [&](const QString& s) {
        replaceText(composing->at, composing->at + static_cast<int>(composing->text.size()), s);
        composing->text = s;
        text_->caret = text_->anchor = composing->at + static_cast<int>(s.size());
    };
    if (composing && (!commit.isEmpty() || next.isEmpty())) {
        put(commit);
        if (commit.isEmpty()) {
            text_->pending = composing->pending;
            text_->pendingAt = composing->at;
            if (!text_->undo.empty() && text_->undo.back().t.text == text_->t.text) text_->undo.pop_back(); // abandonnée : aucun pas
        }
        composing.reset();
        textEdited();
    } else if (!commit.isEmpty()) {
        insertText(commit, true);
    }
    if (next.isEmpty()) return;
    if (composing) {
        put(next);
        textEdited();
    } else {
        TextEdit::Composing begun{std::min(text_->anchor, text_->caret), next, pendingStyle() ? text_->pending : std::nullopt};
        insertText(next);
        if (text_) text_->composing = std::move(begun);
    }
    update();
}

QVariant CanvasWidget::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled: return text_.has_value();
    case Qt::ImCursorRectangle:
        if (text_ && textLayout_) {
            const QLineF l = drawnCaret();
            return viewRotation().map(textToWidget().map(QPolygonF({l.p1(), l.p2()}))).boundingRect().toAlignedRect();
        }
        return QRect();
    // Le paragraphe du point d'insertion, que certaines méthodes relisent
    case Qt::ImSurroundingText:
    case Qt::ImCursorPosition:
    case Qt::ImAnchorPosition: {
        if (!text_) return {};
        const int from = text_->caret > 0 ? static_cast<int>(text_->s.lastIndexOf(QLatin1Char('\n'), text_->caret - 1)) + 1 : 0;
        const auto to = text_->s.indexOf(QLatin1Char('\n'), text_->caret);
        if (query == Qt::ImSurroundingText) return text_->s.mid(from, to < 0 ? -1 : to - from);
        return std::max(0, (query == Qt::ImCursorPosition ? text_->caret : text_->anchor) - from);
    }
    default: return QWidget::inputMethodQuery(query);
    }
}

void CanvasWidget::correctWord(int from, int to, const QString& replacement)
{
    if (!text_ || from < 0 || from >= to || to > text_->s.size()) return;
    // Un seul pas qui rend aussi la sélection d'avant le clic droit. Le style reste celui du mot corrigé.
    pushTextUndo();
    replaceText(from, to, replacement);
    text_->pending.reset();
    text_->caret = text_->anchor = from + static_cast<int>(replacement.size());
    textEdited();
}

void CanvasWidget::refreshSpelling()
{
    if (!text_ || text_->mask) return;
    text_->errors.clear();
    if (tools_->textPrefs.spelling) {
        auto check = spell::asYouType(text_->t, SpellingDialog::acceptedWords().unite(tools_->ignoredSpelling));
        text_->errors = std::move(check.errors);
        QStringList missing;
        for (const auto& language : check.unchecked) {
            if (text_->warnedLanguages.contains(language)) continue;
            text_->warnedLanguages.insert(language);
            missing.append(language);
        }
        if (!missing.isEmpty()) emit message(tr("Aucun dictionnaire pour %1. L'orthographe de ces mots n'est pas vérifiée.").arg(missing.join(QStringLiteral(", "))));
    }
    update();
}

std::optional<spell::Misspelling> CanvasWidget::spellingAt(QPointF docPos) const
{
    if (!canFormatText() || !textLayout_ || !std::isfinite(docPos.x()) || !std::isfinite(docPos.y())) return {};
    // Le clic droit consulte aussi le mot en cours de saisie, comme Édition › Orthographe.
    const int at = textIndexAt(fromDoc(docPos));
    const auto accepted = SpellingDialog::acceptedWords().unite(tools_->ignoredSpelling);
    for (auto& error : spell::misspellings(text_->t, accepted, 0)) {
        if (error.start <= at && at <= error.end) {
            error.suggestions = spell::Dictionary::of(error.language).suggest(error.word, 3);
            return error;
        }
    }
    return {};
}

namespace {

// Le pas et la hauteur des vagues sont en pixels de la vue, quel que soit le zoom ou l'échelle du calque.
void spellWave(QPainterPath& path, QLineF segment, QRectF viewport)
{
    const double length = segment.length();
    if (!std::isfinite(length) || length < 1e-6) return;
    const QPointF dir = (segment.p2() - segment.p1()) / length;
    const QPointF normal(-dir.y(), dir.x());
    // Même à très fort grossissement, ne tracer que la partie qui peut atteindre la vue.
    const double middle = QPointF::dotProduct(viewport.center() - segment.p1(), dir);
    const double radius = (viewport.width() + viewport.height()) * 0.5 + 6;
    const double steps = std::max(1.0, std::round(length / 3.0));
    const double first = std::max(0.0, std::floor((middle - radius) * steps / length));
    const double last = std::min(steps, std::ceil((middle + radius) * steps / length));
    if (last <= first) return;
    for (int i = 0; i <= last - first; ++i) {
        const double n = first + i;
        const QPointF point = segment.pointAt(n / steps) + normal * (std::fmod(n, 2.0) == 0 ? -2.25 : 2.25);
        if (!i) path.moveTo(point);
        else path.lineTo(point);
    }
}

} // namespace

void CanvasWidget::paintSpelling(QPainter& p, const TextLayoutInfo& layout) const
{
    if (text_->errors.isEmpty() || !tools_->textPrefs.spelling) return;
    const int caret = text_->caret;
    const auto [lo, hi] = std::minmax(caret, text_->anchor);
    const auto warp = textWarp(text_->t, layout);
    const auto screen = [&p, &warp, &layout](QPointF point, double line) {
        point = layout.placed(point, line);
        if (warp) point = bentPoint(*warp, point);
        return p.worldTransform().map(point);
    };
    struct Wave {
        QRectF reach; // la place de son trait
        QPainterPath path;
        int words = 1;
    };
    std::vector<Wave> waves;
    int firstLine = 0;
    for (const auto& error : text_->errors) {
        if ((error.start < hi && lo < error.end) || (error.start <= caret && caret <= error.end)) continue;
        // Les mots sont dans l'ordre du texte. Les lignes en débordement n'ont pas de soulignement.
        while (firstLine < layout.shownLines && layout.lines[firstLine].end <= error.start) ++firstLine;
        for (int n = firstLine; n < layout.shownLines; ++n) {
            const auto& line = layout.lines[n];
            if (line.start >= error.end) break;
            const int a = std::max(line.start, error.start), b = std::min(line.end, error.end);
            if (a >= b) continue;
            double start = line.carets[a - line.start], end = line.carets[b - line.start];
            if (layout.onPath) { // la partie que le tracé montre
                const auto [from, to] = layout.onPath->shown(line.base);
                start = std::clamp(start, from, to), end = std::clamp(end, from, to);
            }
            const double shift = layout.shiftOver(a, b);
            const double base = line.base + line.descent * 0.5 + (layout.vertical ? shift : -shift);
            const auto point = [&](double x) { return screen(layout.vertical ? QPointF(base, x) : QPointF(x, base), line.base); };
            const int parts = warp || layout.onPath ? static_cast<int>(std::clamp(std::ceil(std::abs(end - start) / 8), 1.0, 2048.0)) : 1;
            QPointF previous = point(start);
            QPainterPath wave;
            for (int i = 1; i <= parts; ++i) {
                const QPointF next = point(start + (end - start) * i / parts);
                spellWave(wave, QLineF(previous, next), rect());
                previous = next;
            }
            // Une vague à part, ou avec celle d'avant si elles se touchent : Qt trace un tracé en un temps qui grandit avec le carré de
            // ce qu'une rangée traverse. Seize au plus : en petits caractères toutes se touchent, et une longue page prenait 0,7 s
            if (wave.isEmpty()) continue;
            const QRectF reach = wave.controlPointRect().adjusted(-2.5, -2.5, 2.5, 2.5);
            if (waves.empty() || waves.back().words >= 16 || !waves.back().reach.intersects(reach)) {
                waves.push_back({reach, std::move(wave)});
            } else {
                Wave& last = waves.back();
                last.reach |= reach, ++last.words;
                last.path.addPath(wave);
            }
        }
    }
    if (waves.empty()) return;
    p.save();
    p.resetTransform();
    p.setRenderHint(QPainter::Antialiasing);
    for (const QPen& pen : {QPen(QColor(255, 255, 255, 210), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin), QPen(QColor(215, 30, 45), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)})
        for (const Wave& w : waves) p.strokePath(w.path, pen);
    p.restore();
}

void CanvasWidget::showTextMatch(std::optional<TextMatch> match)
{
    textMatch_ = match;
    update();
    if (!match) return;
    const img::Document& doc = session_->doc();
    for (int i = 0; i < doc.layerCount(); ++i)
        if (const img::Layer& l = doc.layer(i); l.uid == match->layer && l.text) {
            const auto info = layoutText(*l.text);
            revealText(*l.text, *info, match->start, match->end);
            return;
        }
}

void CanvasWidget::revealTextSelection()
{
    if (text_ && textLayout_) revealText(text_->t, *textLayout_, std::min(text_->anchor, text_->caret), std::max(text_->anchor, text_->caret));
}

// La vue ne bouge que si la plage n'est pas entière à l'écran ; elle vient alors au milieu, dans les bords de l'image
void CanvasWidget::revealText(const img::TextContent& t, const TextLayoutInfo& layout, int from, int to)
{
    const QTransform m = matrixOf(t);
    QRectF box, seen;
    for (const QPolygonF& q : textRangeShapes(layout, from, to, textWarp(t, layout))) {
        QPolygonF view;
        for (const QPointF& p : m.map(q)) view << viewRotation().map(fromDoc(p));
        box = box.united(m.map(q).boundingRect());
        seen = seen.united(view.boundingRect());
    }
    if (box.isEmpty() || openArea().contains(seen)) return;
    centerOn(box.center());
    if (QRectF(0, 0, session_->doc().width(), session_->doc().height()).contains(box)) keepInEdges();
}

// Extras (Ctrl + H) pendant la saisie : la surbrillance de la sélection et la ligne sous le texte se cachent, puis se
// remontrent ; Affichage › Extras ne change pas. Le point d'insertion et le cadre restent (PhotoCraft #28589)
void CanvasWidget::toggleTextMarks()
{
    if (!text_) return;
    syncTextMarks();
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    if (text_->marks && (a == b || text_->marks->selection)) text_->marks.reset();
    else text_->marks = TextEdit::HiddenMarks{std::pair(a, b), text_->s};
    update();
}

// Une autre sélection remontre sa surbrillance, un autre texte la ligne aussi ; la mise en forme ne remontre rien
void CanvasWidget::syncTextMarks()
{
    if (!text_ || !text_->marks) return;
    auto& marks = *text_->marks;
    if (marks.text != text_->s) text_->marks.reset();
    else if (marks.selection && *marks.selection != std::pair(std::min(text_->anchor, text_->caret), std::max(text_->anchor, text_->caret))) marks.selection.reset();
}

void CanvasWidget::paintTextEdit(QPainter& p, const QRect& exposed, const Frame& picture)
{
    if (drag_ == Drag::TextBox) {
        // Cadre de texte en cours de tracé
        p.save();
        p.setPen(QPen(QColor(0, 0, 0), 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        const QRectF frame = textBoxRect();
        p.drawRect(QRectF(fromDoc(frame.topLeft()), fromDoc(frame.bottomRight())).normalized());
        p.restore();
    }
    if (textMatch_ && !text_) {
        const img::Document& doc = session_->doc();
        for (int i = 0; i < doc.layerCount(); ++i) {
            const img::Layer& l = doc.layer(i);
            if (l.uid != textMatch_->layer || !l.text) continue;
            const auto info = layoutText(*l.text);
            const QTransform to = matrixOf(*l.text) * QTransform(zoom_, 0, 0, zoom_, offset_.x(), offset_.y());
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 120, 215, 110));
            for (const QPolygonF& q : textRangeShapes(*info, textMatch_->start, textMatch_->end, textWarp(*l.text, *info))) p.drawPolygon(to.map(q));
            p.restore();
        }
    }
    // Une autre vue du document tient la saisie : celle-ci en montre le voile et le contour seulement (PhotoCraft #16897)
    syncTextMarks();
    const bool line = !text_ || !text_->marks;
    const CanvasWidget* from = text_ ? this : textView();
    if (!from || !from->text_ || !from->textLayout_) return;
    const bool own = from == this;
    const TextEdit& edit = *from->text_;
    const QTransform m = matrixOf(edit.t) * QTransform(zoom_, 0, 0, zoom_, offset_.x(), offset_.y());
    p.save();
    if (edit.mask) {
        // Ne calculer que la partie exposée, au zoom courant. Les glyphes découpent
        // le voile et laissent voir le canevas d’origine, même sur un fond transparent.
        // En pixels de l'écran : à une densité fractionnaire, une image en points de Qt répéterait et perdrait des colonnes
        const QTransform to = p.deviceTransform();
        const bool upright = to.type() <= QTransform::TxScale;
        const double ratio = p.device()->devicePixelRatioF();
        const QTransform grid = upright ? to : QTransform::fromScale(ratio, ratio);
        const QRect cells = grid.mapRect(picture.document.intersected(exposed)).toAlignedRect();
        const QTransform toVeil = grid * QTransform::fromTranslate(-cells.x(), -cells.y());
        const QRectF area = grid.inverted().mapRect(QRectF(cells));
        QImage veil(cells.size(), QImage::Format_RGBA8888_Premultiplied);
        if (!veil.isNull()) {
            veil.fill(Qt::transparent);
            const auto& options = tools_->quickMaskOptions;
            const auto& rgb = options.color;
            if (rgb == std::array<float, 3>{1, 0, 0} && options.opacity == .5f) {
                QPainter backdrop(&veil);
                backdrop.setTransform(toVeil);
                paintPicture(backdrop, picture, area.toAlignedRect());
                backdrop.end();
                linearMaskTint(veil);
            } else {
                // Une couleur ou une opacité personnalisée utilise le mélange ordinaire
                // du peintre. Le texte reste en clair même en mode Zones sélectionnées.
                QPainter tint(&veil);
                tint.setTransform(toVeil);
                tint.fillRect(picture.document, QColor::fromRgbF(rgb[0], rgb[1], rgb[2], options.opacity));
            }
            QPainter v(&veil);
            v.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            v.setTransform(m * toVeil);
            const QColor black(Qt::black);
            paintText(v, edit.t, *from->textLayout_, &black);
            v.end();
            p.drawImage(area, veil);
        }
    }
    p.setTransform(m, true);
    const auto& layout = own && familyPreview_.layout ? *familyPreview_.layout : *from->textLayout_;
    // Sélection du texte
    const bool lit = own && !(edit.marks && edit.marks->selection);
    const int a = lit ? std::min(edit.anchor, edit.caret) : 0, b = lit ? std::max(edit.anchor, edit.caret) : 0;
    const auto bent = textWarp(edit.t, layout); // la sélection et le point d'insertion suivent les lettres (PhotoCraft #9701)
    for (const QPolygonF& r : textRangeShapes(layout, a, b, bent)) {
        QPainterPath area;
        area.addPolygon(r);
        area.closeSubpath();
        p.fillPath(area, QColor(0, 120, 215, 110));
    }
    QPen thin(QColor(0, 0, 0), 0);
    thin.setCosmetic(true);
    if (own && edit.composing) { // ce qui se compose est souligné
        p.setPen(thin);
        for (const QRectF& r : textRangeRects(layout, edit.composing->at, edit.composing->at + static_cast<int>(edit.composing->text.size()))) {
            const QLineF under = layout.vertical ? QLineF(r.topLeft(), r.bottomLeft()) : QLineF(r.bottomLeft(), r.bottomRight());
            if (!bent) p.drawLine(under);
            else {
                p.drawLine(bentPoint(*bent, under.p1()), bentPoint(*bent, under.p2()));
            }
        }
    }
    // Cadre du texte de paragraphe, ou ligne de base du texte de point
    if (edit.t.box) {
        thin.setStyle(Qt::DashLine);
        p.setPen(thin);
        p.setBrush(Qt::NoBrush);
        if (!edit.t.shape) p.drawRect(QRectF(0, 0, edit.t.boxW, edit.t.boxH)); // la forme : paintTextPath()
        thin.setStyle(Qt::SolidLine);
    } else if (!edit.t.shape && line) {
        thin.setColor(QColor(0, 120, 215));
        p.setPen(thin);
        for (const auto& l : layout.lines) {
            if (l.carets.empty()) continue;
            const QLineF base = layout.vertical ? QLineF(l.base + l.descent, l.carets.front(), l.base + l.descent, l.carets.back())
                                                : QLineF(l.carets.front(), l.base, l.carets.back(), l.base);
            if (!bent) {
                p.drawLine(base);
                continue;
            }
            const int parts = std::clamp(static_cast<int>(std::ceil(base.length() / 4)), 1, 512); // courbée avec les lettres (PhotoCraft)
            QPolygonF curve;
            for (int i = 0; i <= parts; ++i) {
                curve << bentPoint(*bent, base.pointAt(double(i) / parts));
            }
            p.drawPolyline(curve);
        }
    }
    const bool resized = drag_ == Drag::TextFrame && textFrame_.part >= 10 && textFrame_.part != kTextPivot;
    if (own && edit.t.box && !edit.t.shape && (resized || (drag_ != Drag::TextFrame && !textMoveKeyHeld()))) paintTextBoxHandles(p, m);
    if (own && !resized && (drag_ == Drag::TextFrame || textMoveKeyHeld())) { // le cadre de transformation
        thin.setColor(QColor(0, 120, 215));
        p.setPen(thin);
        p.setBrush(Qt::NoBrush);
        const QRectF r = textFrameRect();
        p.drawRect(r);
        p.save();
        p.resetTransform();
        for (const QPointF& h : frameHandles(r)) p.fillRect(QRectF(viewRotation().map(m.map(h)) - QPointF(3, 3), QSizeF(6, 6)), QColor(0, 120, 215));
        const QPointF centre = viewRotation().map(m.map(textPivot()));
        p.setPen(QPen(QColor(0, 120, 215), 1));
        p.drawEllipse(centre, 4, 4);
        p.drawLine(centre - QPointF(6, 0), centre + QPointF(6, 0));
        p.drawLine(centre - QPointF(0, 6), centre + QPointF(0, 6));
        p.restore();
    }
    if (!own) {
        p.restore();
        return;
    }
    paintSpelling(p, layout);
    // Point d'insertion : trait sombre bordé de clair, visible sur toutes les couleurs
    if (caretOn_ && a == b) {
        const QLineF l = drawnCaret();
        QPen halo(QColor(255, 255, 255), 3);
        halo.setCosmetic(true);
        p.setPen(halo);
        p.drawLine(l);
        QPen dark(QColor(0, 0, 0), 1);
        dark.setCosmetic(true);
        p.setPen(dark);
        p.drawLine(l);
    }
    p.restore();
}
