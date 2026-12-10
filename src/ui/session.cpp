#include "session.h"

#include <algorithm>

#include <cmath>

#include "core/fileformat.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace {
// Comme dans Photoshop (et PhotoCraft) : avant une modification que l'arrière-plan ne peut pas recevoir
// (transformation, masque de fusion), il devient un calque ordinaire, « Calque 0 ».
void unlockBackground(img::Layer& layer)
{
    if (!layer.background) return;
    layer.background = false;
    layer.name = QCoreApplication::translate("Session", "Calque 0").toStdString();
}

// Verrou de position posé par l'utilisateur (celui de l'arrière-plan n'empêche pas de le transformer)
bool positionLockedByUser(const img::Layer& layer)
{
    return layer.locks & (img::LockPosition | img::LockAll);
}
} // namespace

Session::Session(img::Document doc, const QString& firstStateLabel, QObject* parent) : QObject(parent), doc_(std::move(doc))
{
    history_.reset(doc_, firstStateLabel.toStdString());
    // Les noms des nouveaux calques et groupes continuent la numérotation du document (« Calque 1 », …)
    for (const img::Layer& l : doc_.layers()) {
        const QString name = QString::fromStdString(l.name);
        const QString prefix = l.group ? tr("Groupe ") : tr("Calque ");
        bool ok = false;
        const int n = name.startsWith(prefix) ? name.mid(prefix.size()).toInt(&ok) : 0;
        if (ok) (l.group ? groupCounter_ : layerCounter_) = std::max(l.group ? groupCounter_ : layerCounter_, n);
    }
}

img::Document Session::documentFromImage(const QImage& image)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    img::Document doc(rgba.width(), rgba.height());
    // Comme dans Photoshop : une image opaque s'ouvre en calque Arrière-plan, une image transparente en « Calque 0 »
    bool opaque = true;
    for (int y = 0; y < rgba.height() && opaque; ++y) {
        const uchar* line = rgba.constScanLine(y);
        for (int x = 0; x < rgba.width(); ++x)
            if (line[x * 4 + 3] != 255) {
                opaque = false;
                break;
            }
    }
    doc.addLayer((opaque ? tr("Arrière-plan") : tr("Calque 0")).toStdString());
    doc.layer(0).pixels.writeRect(doc.bounds(), rgba.constBits(), rgba.bytesPerLine());
    doc.layer(0).background = opaque;
    return doc;
}

bool Session::readNative(const QString& path, img::Document& doc, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    const QByteArray data = file.readAll();
    std::string why;
    if (!img::decodeDocument(reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size()), doc, why)) {
        error = QString::fromStdString(why);
        return false;
    }
    return true;
}

bool Session::writeNative(const QString& path, QString& error) const
{
    const std::vector<uint8_t> data = img::encodeDocument(doc_);
    // Écriture dans un fichier temporaire puis remplacement : un fichier existant n'est jamais abîmé.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(data.data()), static_cast<qint64>(data.size())) < 0 || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

QString Session::title() const
{
    return path_.isEmpty() ? untitled_ : QFileInfo(path_).fileName();
}

void Session::markSaved(const QString& path)
{
    path_ = path;
    modified_ = false;
    emit titleChanged();
}

void Session::setModified(bool m)
{
    if (modified_ == m) return;
    modified_ = m;
    emit titleChanged();
}

QImage Session::render() const
{
    QImage out(doc_.width(), doc_.height(), QImage::Format_RGBA8888_Premultiplied);
    doc_.composite(doc_.bounds(), out.bits(), out.bytesPerLine());
    return out;
}

void Session::commit(const QString& label)
{
    history_.push(doc_, label.toStdString());
    setModified(true);
    emit historyChanged();
}

void Session::afterRestore(QSize before)
{
    setModified(true);
    if (!hasMask()) editingMask_ = false;
    if (before != docRect().size()) emit sizeChanged();
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit selectionChanged();
    emit historyChanged();
}

void Session::undo()
{
    const QSize before = docRect().size();
    if (history_.undo(doc_)) afterRestore(before);
}

void Session::redo()
{
    const QSize before = docRect().size();
    if (history_.redo(doc_)) afterRestore(before);
}

void Session::jumpTo(int index)
{
    const QSize before = docRect().size();
    if (history_.jumpTo(index, doc_)) afterRestore(before);
}

void Session::setActiveLayer(int i)
{
    if (i == doc_.active() || i < 0 || i >= doc_.layerCount()) return;
    doc_.setActive(i);
    editingMask_ = false; // un autre calque : la cible redevient ses pixels
    emit layersChanged();
}

void Session::addLayer()
{
    doc_.addLayer(tr("Calque %1").arg(++layerCounter_).toStdString());
    emit layersChanged();
    commit(tr("Nouveau calque"));
}

void Session::toggleLayerSelected(int i)
{
    if (i < 0 || i >= doc_.layerCount()) return;
    if (i != doc_.active()) {
        if (doc_.layer(i).selected) doc_.setLayerSelected(i, false);
        else { // il rejoint la sélection et devient actif
            doc_.setLayerSelected(doc_.active(), true);
            doc_.setActive(i, true);
        }
    } else { // le calque actif quitte la sélection : un autre calque sélectionné devient actif
        const std::vector<int> picked = doc_.selectedLayers();
        if (picked.size() < 2) return;
        doc_.setLayerSelected(i, false);
        const int next = picked.back() == i ? picked[picked.size() - 2] : picked.back();
        doc_.setLayerSelected(next, false);
        doc_.setActive(next, true);
    }
    editingMask_ = false;
    emit layersChanged();
}

void Session::selectLayerRange(int i, const std::vector<int>& rows)
{
    const auto a = std::find(rows.begin(), rows.end(), doc_.active()), b = std::find(rows.begin(), rows.end(), i);
    if (a == rows.end() || b == rows.end()) return setActiveLayer(i);
    const int active = doc_.active();
    doc_.setActive(active); // repart d'une sélection vide
    for (auto k = std::min(a, b); k <= std::max(a, b); ++k) doc_.setLayerSelected(*k, *k != active);
    editingMask_ = false;
    emit layersChanged();
}

void Session::removeLayer(bool withContent)
{
    if (!withContent && activeIsGroup() && doc_.selectedLayers().size() == 1) {
        if (!doc_.ungroup(doc_.active())) return;
        emit layersChanged();
        emit pixelsChanged(docRect());
        commit(tr("Supprimer le groupe"));
        return;
    }
    // Du haut vers le bas : supprimer un bloc ne change pas l'index des blocs du dessous
    std::vector<int> blocks = doc_.selectedBlocks();
    bool removed = false;
    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) removed = doc_.removeLayer(*it) || removed;
    if (!removed) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(blocks.size() > 1 ? tr("Supprimer les calques") : tr("Supprimer le calque"));
}

void Session::duplicateLayer()
{
    const int copy = doc_.duplicateLayer(doc_.active());
    if (copy < 0) return;
    doc_.layer(copy).name = tr("%1 copie").arg(QString::fromStdString(doc_.layer(copy).name)).toStdString();
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Dupliquer le calque"));
}

void Session::moveLayer(int delta)
{
    if (!doc_.stepLayer(doc_.active(), delta)) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ordre des calques"));
}

void Session::moveLayerToEdge(bool top)
{
    if (!doc_.moveLayerToEdge(doc_.active(), top)) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ordre des calques"));
}

void Session::moveLayerBlock(int i, int at, int depth)
{
    if (doc_.moveSubtree(i, at, depth) < 0) {
        emit layersChanged(); // la liste du panneau a peut-être bougé : elle se remet d'accord
        return;
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ordre des calques"));
}

void Session::mergeDown()
{
    QString label = tr("Fusionner avec le calque inférieur");
    if (doc_.selectedBlocks().size() > 1) {
        // Plusieurs calques : rassemblés dans un groupe isolé, puis fusionnés ; le résultat prend le nom du plus haut
        const std::string top = doc_.layer(doc_.selectedBlocks().back()).name;
        const std::vector<img::Layer> before = doc_.layers();
        const int active = doc_.active();
        const int g = doc_.groupSelected(top);
        if (g < 0) return;
        doc_.layer(g).blend = img::BlendMode::Normal;
        if (!doc_.mergeDown(g)) {
            doc_.restore(before, active);
            return;
        }
        label = tr("Fusionner les calques");
    } else if (activeIsGroup()) {
        if (!doc_.mergeDown(doc_.active())) return;
        label = tr("Fusionner le groupe");
    } else if (!doc_.mergeDown(doc_.active())) {
        return;
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
}

// ---------------------------------------------------------------- groupes

void Session::newGroup(const QString& name, img::BlendMode mode, int opacity)
{
    ++groupCounter_;
    const int g = doc_.addGroup(name.toStdString());
    doc_.layer(g).blend = mode;
    doc_.layer(g).opacity = static_cast<uint8_t>(std::clamp(opacity, 0, 100) * 255 / 100);
    emit layersChanged();
    if (mode != img::BlendMode::PassThrough || opacity < 100) emit pixelsChanged(docRect());
    commit(tr("Nouveau groupe"));
}

bool Session::groupSelected(const QString& name, img::BlendMode mode, int opacity)
{
    const int g = doc_.groupSelected(name.toStdString());
    if (g < 0) return false;
    ++groupCounter_;
    doc_.layer(g).blend = mode;
    doc_.layer(g).opacity = static_cast<uint8_t>(std::clamp(opacity, 0, 100) * 255 / 100);
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Associer les calques"));
    return true;
}

bool Session::ungroupLayers()
{
    const int i = doc_.active();
    if (doc_.layers().empty()) return false;
    if (activeIsGroup()) {
        if (!doc_.ungroup(i)) return false;
    } else {
        const int parent = doc_.parentOf(i);
        if (parent < 0) return false;
        // Le calque sort du groupe et se place juste au-dessus
        if (doc_.moveSubtree(i, parent, doc_.depth(i) - 1) < 0) return false;
    }
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Dissocier les calques"));
    return true;
}

void Session::setGroupExpanded(int i, bool on)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.isGroup(i) || doc_.layer(i).expanded == on) return;
    doc_.layer(i).expanded = on;
    emit layersChanged();
}

void Session::flatten()
{
    if (doc_.layerCount() <= 1) return;
    doc_.flatten(tr("Arrière-plan").toStdString());
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Aplatir l'image"));
}

void Session::setLayerVisible(int i, bool visible)
{
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).visible == visible) return;
    doc_.layer(i).visible = visible;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(visible ? tr("Afficher le calque") : tr("Masquer le calque"));
}

void Session::setLayerBlend(int i, img::BlendMode mode)
{
    if (i >= 0 && i < doc_.layerCount() && (doc_.layer(i).locks & img::LockAll)) return; // « Tout verrouiller »
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).blend == mode) return;
    unlockBackground(doc_.layer(i)); // l'arrière-plan reste en Normal : il devient « Calque 0 » (PhotoCraft)
    doc_.layer(i).blend = mode;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Mode de fusion"));
}

void Session::renameLayer(int i, const QString& name)
{
    if (i < 0 || i >= doc_.layerCount() || name.isEmpty()) return;
    if (doc_.layer(i).name == name.toStdString()) return;
    doc_.layer(i).name = name.toStdString();
    emit layersChanged();
    commit(tr("Renommer le calque"));
}

void Session::setLayerOpacity(int i, int percent)
{
    if (i >= 0 && i < doc_.layerCount() && (doc_.layer(i).locks & img::LockAll)) return; // « Tout verrouiller »
    if (i < 0 || i >= doc_.layerCount()) return;
    const auto v = static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
    if (doc_.layer(i).opacity == v) return;
    // L'arrière-plan reste opaque : il devient « Calque 0 » (PhotoCraft)
    if (doc_.layer(i).background) {
        unlockBackground(doc_.layer(i));
        emit layersChanged();
    }
    doc_.layer(i).opacity = v;
    emit pixelsChanged(docRect());
}

void Session::commitLayerOpacity()
{
    emit layersChanged();
    commit(tr("Opacité du calque"));
}

void Session::moveActiveLayerBy(int dx, int dy)
{
    img::Layer* layer = doc_.activeLayer();
    if ((dx == 0 && dy == 0) || !layer || layer->positionLocked()) return;
    // Un masque délié se déplace seul quand il est la cible ; sinon le calque bouge (avec son masque s'il est lié)
    if (layer->mask && !layer->mask->linked && editingMask()) {
        doc_.moveMaskBy(doc_.active(), dx, dy);
        emit pixelsChanged(docRect());
        return;
    }
    const std::vector<int> blocks = doc_.selectedBlocks();
    if (blocks.size() > 1 || layer->group) { // plusieurs calques, ou un groupe : tout son contenu
        for (int i : blocks)
            if (!doc_.layer(i).positionLocked()) doc_.moveLayerBy(i, dx, dy);
        emit pixelsChanged(docRect());
        return;
    }
    const QRect before = toQRect(layer->bounds());
    doc_.moveLayerBy(doc_.active(), dx, dy);
    emit pixelsChanged(layer->mask ? docRect() : before.united(before.translated(dx, dy)));
}

// ---------------------------------------------------------------- sélection

void Session::setSelection(img::Mask mask, const QString& label)
{
    if (mask.empty() && !doc_.hasSelection()) return;
    if (mask.empty()) lastSelection_ = doc_.selection();
    doc_.setSelection(std::move(mask));
    emit selectionChanged();
    commit(label);
}

void Session::combineSelection(const img::Mask& shape, img::Mask::Op op, const QString& label)
{
    img::Mask result = doc_.hasSelection() ? doc_.selection() : img::Mask(doc_.width(), doc_.height());
    result.combine(shape, op);
    setSelection(std::move(result), label);
}

void Session::selectAll()
{
    setSelection(img::Mask::all(doc_.width(), doc_.height()), tr("Tout sélectionner"));
}

void Session::deselect()
{
    setSelection({}, tr("Désélectionner"));
}

void Session::reselect()
{
    if (canReselect()) setSelection(lastSelection_, tr("Resélectionner"));
}

void Session::invertSelection()
{
    if (!doc_.hasSelection()) return;
    img::Mask m = doc_.selection();
    m.invert();
    setSelection(std::move(m), tr("Intervertir la sélection"));
}

// ---------------------------------------------------------------- presse-papiers

QImage Session::copyImage(bool merged, QPoint* topLeft) const
{
    const img::Layer* layer = doc_.layers().empty() ? nullptr : &doc_.layers()[static_cast<size_t>(doc_.active())];
    if (!layer || !doc_.hasSelection()) return {};
    const img::Rect r = doc_.selection().bounds();
    QImage out(r.w, r.h, QImage::Format_RGBA8888_Premultiplied);
    if (merged) doc_.composite(r, out.bits(), out.bytesPerLine());
    else if (editingMask()) layer->mask->pixels.readRect(r.translated(-layer->mask->x, -layer->mask->y), out.bits(), out.bytesPerLine()); // le masque, en gris
    else layer->pixels.readRect(r.translated(-layer->x, -layer->y), out.bits(), out.bytesPerLine());
    img::maskPixels(out.bits(), r, out.bytesPerLine(), doc_.selection());
    if (topLeft) *topLeft = QPoint(r.x, r.y);
    return out;
}

bool Session::painted(const img::Rect& changed, const QString& label)
{
    if (changed.empty()) return false;
    emit pixelsChanged(toQRect(changed));
    emit layersChanged(); // vignette du calque
    commit(label);
    return true;
}

bool Session::clearSelected(const QString& label, img::Rgba8 background)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !doc_.hasSelection() || targetLocked()) return false;
    if (editingMask()) return painted(img::fillColor(*layer->mask, doc_.bounds(), img::maskGray(background), doc_.selection(), {}), label);
    if (layer->transparencyLocked()) { // pixels transparents verrouillés : la sélection prend l'arrière-plan
        img::FillOptions keep;
        keep.preserveTransparency = true;
        return painted(img::fillColor(*layer, doc_.bounds(), background, doc_.selection(), keep), label);
    }
    return painted(img::clearPixels(*layer, doc_.bounds(), doc_.selection()), label);
}

void Session::pasteImage(const QImage& image, QPoint topLeft)
{
    if (image.isNull()) return;
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    const int at = doc_.addLayer(tr("Calque %1").arg(++layerCounter_).toStdString());
    img::Layer& layer = doc_.layer(at);
    layer.x = topLeft.x();
    layer.y = topLeft.y();
    layer.pixels.writeRect({0, 0, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    if (doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    emit layersChanged();
    emit pixelsChanged(QRect(topLeft, rgba.size()));
    commit(tr("Coller"));
}

// ---------------------------------------------------------------- remplissages

bool Session::fill(img::Rgba8 color, const img::FillOptions& options, const QString& label)
{
    img::Plane* target = paintTarget();
    if (!target || targetLocked()) return false;
    img::FillOptions o = options;
    if (editingMask()) o.preserveTransparency = false; // un masque n'a pas de transparence
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    return painted(img::fillColor(*target, doc_.bounds(), targetColor(color), doc_.selection(), o), label);
}

bool Session::bucketFill(QPoint at, img::Rgba8 color, int tolerance, bool contiguous, bool antialias, bool allLayers, const img::FillOptions& options)
{
    img::Plane* layer = paintTarget();
    if (!layer || !docRect().contains(at) || targetLocked()) return false;
    if (doc_.hasSelection() && doc_.selection().at(at.x(), at.y()) == 0) return false; // clic hors de la sélection
    // La région se cherche dans le calque actif, ou dans l'image fusionnée avec « Tous les calques »
    QImage sample(doc_.width(), doc_.height(), QImage::Format_RGBA8888_Premultiplied);
    if (allLayers) doc_.composite(doc_.bounds(), sample.bits(), sample.bytesPerLine());
    else layer->pixels.readRect(doc_.bounds().translated(-layer->x, -layer->y), sample.bits(), sample.bytesPerLine());
    img::Mask region = img::floodRegion(sample.constBits(), sample.width(), sample.height(), sample.bytesPerLine(), at.x(), at.y(), tolerance, contiguous, antialias);
    if (doc_.hasSelection()) region.combine(doc_.selection(), img::Mask::Op::Intersect);
    if (region.empty()) return false;
    img::FillOptions o = options;
    if (editingMask()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    return painted(img::fillColor(*layer, doc_.bounds(), targetColor(color), region, o), tr("Pot de peinture"));
}

bool Session::gradient(QPointF from, QPointF to, const img::GradientOptions& options)
{
    img::Plane* layer = paintTarget();
    if (!layer || from == to || targetLocked()) return false;
    const img::PointF a{static_cast<float>(from.x()), static_cast<float>(from.y())}, b{static_cast<float>(to.x()), static_cast<float>(to.y())};
    img::GradientOptions o = options;
    o.from = targetColor(o.from);
    o.to = targetColor(o.to);
    if (editingMask()) o.fill.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.fill.preserveTransparency = true;
    return painted(img::fillGradient(*layer, doc_.bounds(), a, b, o, doc_.selection()), tr("Dégradé"));
}

// ---------------------------------------------------------------- géométrie

void Session::geometryChanged(QSize before, const QString& label)
{
    if (before != docRect().size()) emit sizeChanged();
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit selectionChanged();
    commit(label);
}

void Session::crop(const QRect& r, bool deletePixels, const QString& label, img::Rgba8 fill)
{
    if (r.isEmpty() || (r == docRect() && !deletePixels)) return;
    const QSize before = docRect().size();
    img::cropDocument(doc_, toRect(r), deletePixels);
    // L'arrière-plan n'a pas de transparence : ce qui s'ajoute prend la couleur demandée
    if (doc_.hasBackground()) img::fillBehind(doc_.layer(0), doc_.bounds(), fill);
    geometryChanged(before, label);
}

void Session::resizeImage(int width, int height, img::Resample method)
{
    if (width < 1 || height < 1 || QSize(width, height) == docRect().size()) return;
    const QSize before = docRect().size();
    img::resizeDocument(doc_, width, height, method);
    geometryChanged(before, tr("Taille de l'image"));
}

void Session::turn(img::Turn turn)
{
    const QSize before = docRect().size();
    img::turnDocument(doc_, turn);
    const bool flip = turn == img::Turn::FlipHorizontal || turn == img::Turn::FlipVertical;
    geometryChanged(before, flip ? tr("Symétrie de la zone de travail") : tr("Rotation de l'image"));
}

void Session::turnLayer(img::Turn turn)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || layer->group || positionLockedByUser(*layer) || layer->pixelsLocked() || img::contentBounds(*layer).empty()) return;
    unlockBackground(*layer);
    img::turnLayer(*layer, turn);
    const bool flip = turn == img::Turn::FlipHorizontal || turn == img::Turn::FlipVertical;
    geometryChanged(docRect().size(), flip ? tr("Symétrie") : tr("Rotation"));
}

bool Session::trim(img::TrimBasis basis, img::TrimSides sides)
{
    const img::Rect r = img::trimBounds(doc_, basis, sides);
    if (r.empty()) return false;
    if (r == doc_.bounds()) return true; // rien à rogner
    crop(toQRect(r), true, tr("Rogner"));
    return true;
}

void Session::revealAll()
{
    const img::Rect r = img::revealAllBounds(doc_);
    if (r == doc_.bounds()) return;
    crop(toQRect(r), false, tr("Tout faire apparaître"));
}

void Session::rotateImage(double degrees, img::Rgba8 fill)
{
    if (std::fmod(degrees, 360.0) == 0) return;
    const QSize before = docRect().size();
    img::rotateDocument(doc_, degrees, img::Resample::Bicubic);
    if (doc_.hasBackground()) img::fillBehind(doc_.layer(0), doc_.bounds(), fill);
    geometryChanged(before, tr("Rotation de l'image"));
}

// ---------------------------------------------------------------- transformation manuelle

bool Session::beginTransform()
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || floating_ || layer->group || positionLockedByUser(*layer) || layer->pixelsLocked()) return false;
    Floating f;
    f.layer = doc_.active();
    f.original = *layer;
    f.selection = doc_.selection();
    f.source = *layer;
    img::Layer rest = *layer;
    if (doc_.hasSelection()) {
        // Les pixels sélectionnés flottent ; le reste du calque reste en place
        f.source.pixels.clear();
        f.source.x = f.source.y = 0;
        const img::Rect b = f.selection.bounds().intersected(layer->bounds());
        if (!b.empty()) {
            std::vector<uint8_t> px(static_cast<size_t>(b.w) * b.h * 4);
            layer->pixels.readRect(b.translated(-layer->x, -layer->y), px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
            img::maskPixels(px.data(), b, static_cast<std::ptrdiff_t>(b.w) * 4, f.selection);
            f.source.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
            f.source.pixels.pruneEmpty();
        }
        img::clearPixels(rest, b, f.selection);
    } else {
        rest.pixels.clear();
    }
    const img::Rect b = img::contentBounds(f.source);
    if (b.empty()) return false; // rien à transformer
    f.rect = toQRect(b);
    f.image = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
    f.source.pixels.readRect(b.translated(-f.source.x, -f.source.y), f.image.bits(), f.image.bytesPerLine());
    const QRect changed = toQRect(layer->bounds());
    *layer = std::move(rest);
    floating_ = std::move(f);
    emit pixelsChanged(changed);
    emit selectionChanged();
    return true;
}


void Session::endTransform(const img::Affine* m, img::Resample method)
{
    if (!floating_) return;
    Floating f = std::move(*floating_);
    floating_.reset();
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    if (!m || m->isIdentity() || !m->invertible()) {
        emit pixelsChanged(before);
        emit selectionChanged();
        return;
    }
    unlockBackground(layer); // validée seulement : une transformation annulée laisse l'arrière-plan tel quel
    const img::Layer moved = img::transformedLayer(f.source, *m, method);
    if (f.selection.empty()) {
        layer.pixels = moved.pixels;
        layer.x = moved.x;
        layer.y = moved.y;
        if (layer.mask && layer.mask->linked) img::transformMask(*layer.mask, *m, method); // le masque lié suit
    } else {
        img::clearPixels(layer, f.selection.bounds(), f.selection);
        img::compositeOver(layer, moved);
        // La sélection suit les pixels
        doc_.setSelection(img::transformedMask(f.selection, *m, method == img::Resample::Nearest ? method : img::Resample::Bilinear, doc_.width(), doc_.height()));
    }
    emit pixelsChanged(before.united(toQRect(moved.bounds())));
    emit selectionChanged();
    commit(tr("Transformation manuelle"));
}

// ---------------------------------------------------------------- masque de fusion

img::Plane* Session::paintTarget()
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer) return nullptr;
    if (editingMask()) return &*layer->mask;
    if (layer->group) return nullptr; // un groupe n'a pas de pixels
    return layer;
}

void Session::setEditingMask(bool on)
{
    on = on && hasMask();
    if (on == editingMask_) return;
    editingMask_ = on;
    emit layersChanged();
}

bool Session::addMask(MaskKind kind)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || layer->mask) return false;
    if ((kind == MaskKind::RevealSelection || kind == MaskKind::HideSelection) && !doc_.hasSelection()) return false;
    unlockBackground(*layer); // l'arrière-plan n'a pas de masque : il devient « Calque 0 »
    QString label = tr("Ajouter un masque de fusion");
    switch (kind) {
    case MaskKind::RevealAll: layer->mask = img::LayerMask(255); break;
    case MaskKind::HideAll: layer->mask = img::LayerMask(0); break;
    case MaskKind::RevealSelection:
    case MaskKind::HideSelection:
        if (!doc_.hasSelection()) return false;
        layer->mask = img::maskFromSelection(doc_.selection(), kind == MaskKind::RevealSelection);
        // Comme dans Photoshop, la sélection devient le masque : elle est retirée
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
        break;
    case MaskKind::FromTransparency:
        layer->mask = img::maskFromTransparency(*layer);
        label = tr("Masque d'après la transparence");
        break;
    }
    editingMask_ = true; // le nouveau masque devient la cible
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
    return true;
}

void Session::deleteMask()
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask) return;
    layer->mask.reset();
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer le masque de fusion"));
}

void Session::applyMask()
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask) return;
    img::applyLayerMask(*layer);
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Appliquer le masque de fusion"));
}

void Session::setMaskEnabled(bool on)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask || layer->mask->enabled == on) return;
    layer->mask->enabled = on;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(on ? tr("Activer le masque de fusion") : tr("Désactiver le masque de fusion"));
}

void Session::setMaskLinked(bool on)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask || layer->mask->linked == on) return;
    layer->mask->linked = on;
    emit layersChanged();
    commit(on ? tr("Lier le masque de fusion") : tr("Délier le masque de fusion"));
}

void Session::selectFromLayer(int i, bool fromMask)
{
    if (i < 0 || i >= doc_.layerCount()) return;
    const img::Layer& l = doc_.layer(i);
    if (fromMask && !l.mask) return;
    img::Mask m = fromMask ? img::selectionFromMask(*l.mask, doc_.width(), doc_.height()) : img::selectionFromLayer(l, doc_.width(), doc_.height());
    if (m.empty()) {
        deselect();
        return;
    }
    setSelection(std::move(m), tr("Récupérer la sélection"));
}

// ---------------------------------------------------------------- verrous

bool Session::targetLocked() const
{
    const img::Layer* layer = doc_.layers().empty() ? nullptr : &doc_.layers()[static_cast<size_t>(doc_.active())];
    return layer && !editingMask() && layer->pixelsLocked();
}

void Session::setLayerLocks(int i, uint8_t locks)
{
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).background || doc_.layer(i).locks == locks) return;
    doc_.layer(i).locks = locks;
    emit layersChanged();
    commit(tr("Verrouillage du calque"));
}

void Session::setHistoryLimit(int states)
{
    if (history_.limit() == states) return;
    history_.setLimit(states);
    emit historyChanged();
}

// ---------------------------------------------------------------- arrière-plan

void Session::layerFromBackground(const QString& name, img::BlendMode mode, int opacity)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->background) return;
    layer->background = false;
    layer->name = name.toStdString();
    layer->blend = mode;
    layer->opacity = static_cast<uint8_t>(std::clamp(opacity, 0, 100) * 255 / 100);
    emit layersChanged();
    if (mode != img::BlendMode::Normal || opacity < 100) emit pixelsChanged(docRect());
    commit(tr("Calque d'après l'arrière-plan"));
}

bool Session::backgroundFromLayer(img::Rgba8 fill)
{
    if (!img::makeBackground(doc_, doc_.active(), fill)) return false;
    doc_.layer(0).name = tr("Arrière-plan").toStdString();
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Arrière-plan d'après un calque"));
    return true;
}
