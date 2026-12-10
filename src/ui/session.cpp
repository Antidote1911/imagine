#include "session.h"

#include <QFileInfo>

Session::Session(img::Document doc, const QString& firstStateLabel, QObject* parent) : QObject(parent), doc_(std::move(doc))
{
    history_.reset(doc_, firstStateLabel.toStdString());
}

img::Document Session::documentFromImage(const QImage& image, const QString& layerName)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    img::Document doc(rgba.width(), rgba.height());
    doc.addLayer(layerName.toStdString());
    doc.layer(0).pixels.writeRect(doc.bounds(), rgba.constBits(), rgba.bytesPerLine());
    return doc;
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

void Session::afterRestore()
{
    setModified(true);
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit historyChanged();
}

void Session::undo()
{
    if (history_.undo(doc_)) afterRestore();
}

void Session::redo()
{
    if (history_.redo(doc_)) afterRestore();
}

void Session::jumpTo(int index)
{
    if (history_.jumpTo(index, doc_)) afterRestore();
}

void Session::setActiveLayer(int i)
{
    if (i == doc_.active() || i < 0 || i >= doc_.layerCount()) return;
    doc_.setActive(i);
    emit layersChanged();
}

void Session::addLayer()
{
    doc_.addLayer(tr("Calque %1").arg(++layerCounter_).toStdString());
    emit layersChanged();
    commit(tr("Nouveau calque"));
}

void Session::removeLayer()
{
    if (!doc_.removeLayer(doc_.active())) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer le calque"));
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
    moveLayerTo(doc_.active(), doc_.active() + delta);
}

void Session::moveLayerTo(int from, int to)
{
    if (!doc_.moveLayer(from, to)) {
        emit layersChanged(); // la liste du panneau a peut-être bougé : elle se remet d'accord
        return;
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ordre des calques"));
}

void Session::mergeDown()
{
    if (!doc_.mergeDown(doc_.active())) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Fusionner avec le calque inférieur"));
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
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).blend == mode) return;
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
    if (i < 0 || i >= doc_.layerCount()) return;
    const auto v = static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
    if (doc_.layer(i).opacity == v) return;
    doc_.layer(i).opacity = v;
    emit pixelsChanged(docRect());
}

void Session::commitLayerOpacity()
{
    emit layersChanged();
    commit(tr("Opacité du calque"));
}
