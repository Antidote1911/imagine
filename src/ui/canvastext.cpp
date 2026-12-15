// Outils Texte de la vue : un clic pose un texte de point, un glisser un cadre de texte de paragraphe ; un clic sur
// un calque de texte le reprend. La frappe, les flèches, Maj, Ctrl + A, le presse-papiers et les touches mortes
// (méthode de saisie) modifient le texte ; Ctrl + Entrée ou ✓ valident, Échap annule, comme dans Photoshop.
#include "canvaswidget.h"
#include "textrender.h"

#include <QApplication>
#include <QClipboard>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>

#include <cmath>

namespace {

QTransform matrixOf(const img::TextContent& t) { return QTransform(t.m[0], t.m[1], t.m[2], t.m[3], t.m[4], t.m[5]); }

bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('\''); }

} // namespace

QTransform CanvasWidget::textToWidget() const
{
    if (!text_) return {};
    return matrixOf(text_->t) * QTransform(zoom_, 0, 0, zoom_, offset_.x(), offset_.y());
}

QRectF CanvasWidget::textEditRect() const
{
    if (!text_ || !textLayout_) return {};
    const QTransform m = textToWidget();
    if (text_->t.box) return m.mapRect(QRectF(0, 0, text_->t.boxW, text_->t.boxH));
    // Texte de point : l'union des lignes (des colonnes en texte vertical)
    QRectF r;
    for (const auto& l : textLayout_->lines) {
        const double a = l.carets.empty() ? 0 : l.carets.front(), b = l.carets.empty() ? 1 : std::max(l.carets.back(), a + 1);
        const QRectF line = textLayout_->vertical ? QRectF(l.base - std::max(l.ascent, l.descent), a, 2 * std::max(l.ascent, l.descent), b - a)
                                                  : QRectF(a, l.base - l.ascent, b - a, l.ascent + l.descent);
        r = r.united(line);
    }
    return m.mapRect(r);
}

std::pair<const void*, int> CanvasWidget::textEditContext() const
{
    if (!text_) return {nullptr, -2};
    return {session_, text_->layer};
}

int CanvasWidget::textLayerAt(QPointF docPos) const
{
    // Le calque de texte visible le plus haut sous le point (cadre de paragraphe, ou encre du texte avec une marge)
    const img::Document& doc = session_->doc();
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc.layer(i);
        if (!l.text || !doc.shown(i)) continue;
        const auto u = l.text->unmap(docPos.x(), docPos.y());
        if (!u) continue;
        const QPointF q(u->first, u->second);
        if (l.text->box) {
            if (QRectF(0, 0, l.text->boxW, l.text->boxH).contains(q)) return i;
            continue;
        }
        const auto info = layoutText(*l.text);
        const double m = l.text->size * 0.25;
        if (info->bounds.adjusted(-m, -m, m, m).contains(q)) return i;
    }
    return -1;
}

void CanvasWidget::startText(img::TextContent t, int layer, bool isNew, int caret)
{
    TextEdit e;
    e.layer = layer;
    e.isNew = isNew;
    e.mask = ToolState::typeMaskTool(tools_->tool);
    e.s = QString::fromStdString(t.text);
    e.t = std::move(t);
    e.caret = e.anchor = std::clamp(caret, 0, static_cast<int>(e.s.size()));
    text_ = std::move(e);
    textLayout_ = layoutText(text_->t);
    // La barre d'options montre les réglages du texte repris
    tools_->text.family = text_->t.family;
    tools_->text.style = text_->t.style;
    tools_->text.size = text_->t.size;
    tools_->text.align = text_->t.align;
    tools_->text.antialias = text_->t.antialias;
    tools_->text.color = text_->t.color;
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
    if (session_->doc().layer(i).locks & img::LockAll) {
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
    if (text_) {
        // Dans le texte en cours (ou son cadre) : le point d'insertion, Maj étend la sélection
        const auto u = text_->t.unmap(d.x(), d.y());
        const double m = text_->t.size * 0.5;
        const QRectF area = text_->t.box ? QRectF(0, 0, text_->t.boxW, text_->t.boxH).adjusted(-m, -m, m, m) : textLayout_->bounds.adjusted(-m, -m, m, m);
        if (u && area.contains(QPointF(u->first, u->second))) {
            textCaretTo(textIndexAt(pos), mods & Qt::ShiftModifier);
            drag_ = Drag::TextSelect;
            return true;
        }
        commitText(); // un clic ailleurs valide le texte, comme dans Photoshop
        return true;
    }
    if (!ToolState::typeMaskTool(tools_->tool)) {
        // Un calque de texte sous le pointeur : on le reprend
        if (const int i = textLayerAt(d); i >= 0) {
            if (session_->doc().layer(i).locks & img::LockAll) {
                emit message(tr("Impossible de modifier le texte : le calque est verrouillé."));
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

void CanvasWidget::textMove(QPointF pos)
{
    if (drag_ == Drag::TextBox) {
        textEnd_ = toDoc(pos);
        update();
    } else if (drag_ == Drag::TextSelect && text_) {
        textCaretTo(textIndexAt(pos), true);
    }
}

void CanvasWidget::textRelease()
{
    const Drag was = drag_;
    drag_ = Drag::None;
    if (was != Drag::TextBox) return;
    // Nouveau texte : un clic pose un texte de point (ligne de base au point cliqué), un glisser un cadre
    img::TextContent t = tools_->text;
    t.text.clear();
    t.color = {static_cast<float>(tools_->foreground.redF()), static_cast<float>(tools_->foreground.greenF()), static_cast<float>(tools_->foreground.blueF())};
    t.vertical = tools_->tool == Tool::VerticalType || tools_->tool == Tool::VerticalTypeMask;
    const QRectF r = QRectF(textStart_, textEnd_).normalized();
    if (r.width() * zoom_ >= 4 && r.height() * zoom_ >= 4) {
        t.box = true;
        t.boxW = r.width();
        t.boxH = r.height();
        t.m = {1, 0, 0, 1, r.x(), r.y()};
    } else {
        t.m = {1, 0, 0, 1, textStart_.x(), textStart_.y()};
    }
    if (ToolState::typeMaskTool(tools_->tool)) {
        startText(std::move(t), -1, true, 0);
        return;
    }
    const int at = session_->newTextLayer(t);
    startText(std::move(t), at, true, 0);
}

int CanvasWidget::textIndexAt(QPointF widgetPos) const
{
    if (!text_ || !textLayout_) return 0;
    bool ok = false;
    const QPointF q = textToWidget().inverted(&ok).map(widgetPos);
    return ok ? hitText(*textLayout_, q) : text_->caret;
}

void CanvasWidget::textCaretTo(int index, bool extend)
{
    if (!text_) return;
    text_->caret = std::clamp(index, 0, static_cast<int>(text_->s.size()));
    if (!extend) text_->anchor = text_->caret;
    caretOn_ = true;
    caretTimer_.start(530);
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    update();
}

void CanvasWidget::selectTextWord(QPointF widgetPos)
{
    if (!text_) return;
    int a = textIndexAt(widgetPos), b = a;
    const QString& s = text_->s;
    while (a > 0 && isWordChar(s[a - 1])) --a;
    while (b < s.size() && isWordChar(s[b])) ++b;
    text_->anchor = a;
    textCaretTo(b, true);
}

void CanvasWidget::insertText(const QString& s)
{
    if (!text_) return;
    text_->undo.emplace_back(text_->s, text_->caret);
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    QString clean = s;
    clean.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text_->s.replace(a, b - a, clean);
    text_->caret = text_->anchor = a + static_cast<int>(clean.size());
    textEdited(false);
}

void CanvasWidget::textEdited(bool undoable)
{
    if (!text_) return;
    if (undoable) text_->undo.emplace_back(text_->s, text_->caret);
    text_->t.text = text_->s.toStdString();
    textLayout_ = layoutText(text_->t);
    if (text_->layer >= 0) session_->setLayerText(text_->layer, text_->t);
    caretOn_ = true;
    emit textLayoutChanged();
    caretTimer_.start(530);
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    update();
}

void CanvasWidget::commitText()
{
    if (!text_) return;
    TextEdit e = std::move(*text_);
    text_.reset();
    textLayout_.reset();
    caretTimer_.stop();
    setAttribute(Qt::WA_InputMethodEnabled, false);
    if (e.mask) {
        // Masque de texte : la sélection prend la forme du texte
        if (!e.s.isEmpty())
            session_->combineSelection(textMask(e.t, session_->doc().width(), session_->doc().height()), img::Mask::Op::Replace, tr("Masque de texte"));
    } else if (e.s.isEmpty()) {
        if (e.isNew) session_->cancelText(); // rien de tapé : pas de calque
        else session_->commitText(tr("Modifier le calque de texte"));
    } else {
        session_->commitText(e.isNew ? tr("Calque de texte") : tr("Modifier le calque de texte"));
    }
    emit textEditChanged();
    update();
}

void CanvasWidget::cancelText()
{
    if (!text_) return;
    const bool mask = text_->mask;
    text_.reset();
    textLayout_.reset();
    caretTimer_.stop();
    setAttribute(Qt::WA_InputMethodEnabled, false);
    if (!mask) session_->cancelText();
    emit textEditChanged();
    update();
}

void CanvasWidget::applyTextOptions()
{
    const auto apply = [&](img::TextContent& t) {
        t.takeCharacter(tools_->text);
        t.takeParagraph(tools_->text);
    };
    if (text_) {
        apply(text_->t);
        textEdited();
        return;
    }
    // Sans saisie en cours : au calque de texte actif, comme dans Photoshop
    const img::Layer* l = session_->doc().activeLayer();
    if (!l || !l->text || !ToolState::typeTool(tools_->tool) || ToolState::typeMaskTool(tools_->tool)) return;
    img::TextContent t = *l->text;
    apply(t);
    if (t == *l->text) return;
    session_->setLayerText(session_->doc().active(), t);
    session_->commitText(tr("Modifier le calque de texte"));
}

bool CanvasWidget::textOverride(QKeyEvent* e) const
{
    // Pendant la saisie, le clavier va au texte : seuls les raccourcis avec Ctrl autres que ceux du texte passent
    if (!text_) return false;
    const Qt::KeyboardModifiers m = e->modifiers();
    if (!(m & Qt::ControlModifier) || (m & Qt::AltModifier)) return true;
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
    case Qt::Key_Backspace:
    case Qt::Key_Delete: return true;
    default: return false;
    }
}

bool CanvasWidget::textKey(QKeyEvent* e)
{
    if (!text_) return false;
    const bool shift = e->modifiers() & Qt::ShiftModifier, ctrl = (e->modifiers() & Qt::ControlModifier) && !(e->modifiers() & Qt::AltModifier);
    QString& s = text_->s;
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    const auto wordLeft = [&](int i) {
        while (i > 0 && !isWordChar(s[i - 1])) --i;
        while (i > 0 && isWordChar(s[i - 1])) --i;
        return i;
    };
    const auto wordRight = [&](int i) {
        while (i < s.size() && !isWordChar(s[i])) ++i;
        while (i < s.size() && isWordChar(s[i])) ++i;
        return i;
    };
    switch (e->key()) {
    case Qt::Key_Escape: cancelText(); return true;
    case Qt::Key_Enter: commitText(); return true; // Entrée du pavé numérique : valider
    case Qt::Key_Return:
        if (ctrl) commitText();
        else insertText(QStringLiteral("\n"));
        return true;
    case Qt::Key_Backspace:
        if (a == b && a == 0) return true;
        text_->undo.emplace_back(s, text_->caret);
        if (a != b) s.remove(a, b - a);
        else {
            const int from = ctrl ? wordLeft(a) : a - 1;
            s.remove(from, a - from);
            text_->caret = text_->anchor = from;
            textEdited(false);
            return true;
        }
        text_->caret = text_->anchor = a;
        textEdited(false);
        return true;
    case Qt::Key_Delete:
        if (a == b && a >= s.size()) return true;
        text_->undo.emplace_back(s, text_->caret);
        if (a != b) s.remove(a, b - a);
        else s.remove(a, (ctrl ? wordRight(a) : a + 1) - a);
        text_->caret = text_->anchor = a;
        textEdited(false);
        return true;
    case Qt::Key_Left:
        if (a != b && !shift) textCaretTo(a, false);
        else textCaretTo(ctrl ? wordLeft(text_->caret) : text_->caret - 1, shift);
        return true;
    case Qt::Key_Right:
        if (a != b && !shift) textCaretTo(b, false);
        else textCaretTo(ctrl ? wordRight(text_->caret) : text_->caret + 1, shift);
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
            const int to = li + (textLayout_->vertical ? (forward ? 0 : 0) : (forward ? 1 : -1));
            if (textLayout_->vertical) { // vertical : Haut et Bas parcourent la colonne
                textCaretTo(text_->caret + (forward ? 1 : -1), shift);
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
        case Qt::Key_A:
            text_->anchor = 0;
            textCaretTo(static_cast<int>(s.size()), true);
            return true;
        case Qt::Key_C:
        case Qt::Key_X:
            if (a == b) return true;
            QApplication::clipboard()->setText(s.mid(a, b - a));
            if (e->key() == Qt::Key_X) insertText(QString());
            return true;
        case Qt::Key_V: insertText(QApplication::clipboard()->text()); return true;
        case Qt::Key_Z:
            if (!text_->undo.empty()) {
                std::tie(s, text_->caret) = text_->undo.back();
                text_->undo.pop_back();
                text_->caret = text_->anchor = std::min(text_->caret, static_cast<int>(s.size()));
                textEdited(false);
            }
            return true;
        default: return false;
        }
    }
    const QString typed = e->text();
    if (!typed.isEmpty() && typed.front().isPrint()) {
        insertText(typed);
        return true;
    }
    return true; // les autres touches ne font rien pendant la saisie
}

void CanvasWidget::inputMethodEvent(QInputMethodEvent* e)
{
    // Touches mortes et méthodes de saisie (^ puis e : ê)
    if (text_ && !e->commitString().isEmpty()) insertText(e->commitString());
    e->accept();
}

QVariant CanvasWidget::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled: return text_.has_value();
    case Qt::ImCursorRectangle:
        if (text_ && textLayout_) {
            const QLineF l = caretLine(*textLayout_, text_->caret);
            return viewRotation().map(textToWidget().map(QPolygonF({l.p1(), l.p2()}))).boundingRect().toAlignedRect();
        }
        return QRect();
    default: return QWidget::inputMethodQuery(query);
    }
}

void CanvasWidget::paintTextEdit(QPainter& p)
{
    if (drag_ == Drag::TextBox) {
        // Cadre de texte en cours de tracé
        p.save();
        p.setPen(QPen(QColor(0, 0, 0), 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(fromDoc(textStart_), fromDoc(textEnd_)).normalized());
        p.restore();
    }
    if (!text_ || !textLayout_) return;
    const QTransform m = textToWidget();
    p.save();
    if (text_->mask) {
        // Masque de texte : un voile rouge sur l'image, le texte en clair, comme le mode Masque de Photoshop
        QImage veil(size(), QImage::Format_ARGB32_Premultiplied);
        veil.fill(Qt::transparent);
        QPainter v(&veil);
        v.fillRect(QRectF(fromDoc({0, 0}), fromDoc(QPointF(session_->doc().width(), session_->doc().height()))), QColor(255, 0, 0, 128));
        v.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        v.setTransform(m);
        const QColor black(Qt::black);
        paintText(v, text_->t, *textLayout_, &black);
        v.end();
        p.drawImage(0, 0, veil);
    }
    p.setTransform(m, true);
    // Sélection du texte
    const int a = std::min(text_->anchor, text_->caret), b = std::max(text_->anchor, text_->caret);
    for (const QRectF& r : textRangeRects(*textLayout_, a, b)) p.fillRect(r, QColor(0, 120, 215, 110));
    QPen thin(QColor(0, 0, 0), 0);
    thin.setCosmetic(true);
    // Cadre du texte de paragraphe, ou ligne de base du texte de point
    if (text_->t.box) {
        thin.setStyle(Qt::DashLine);
        p.setPen(thin);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(0, 0, text_->t.boxW, text_->t.boxH));
        thin.setStyle(Qt::SolidLine);
    } else {
        thin.setColor(QColor(0, 120, 215));
        p.setPen(thin);
        for (const auto& l : textLayout_->lines) {
            if (l.carets.empty()) continue;
            if (textLayout_->vertical) p.drawLine(QPointF(l.base + l.descent, l.carets.front()), QPointF(l.base + l.descent, l.carets.back()));
            else p.drawLine(QPointF(l.carets.front(), l.base), QPointF(l.carets.back(), l.base));
        }
    }
    // Point d'insertion : trait sombre bordé de clair, visible sur toutes les couleurs
    if (caretOn_ && a == b) {
        const QLineF l = caretLine(*textLayout_, text_->caret);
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
