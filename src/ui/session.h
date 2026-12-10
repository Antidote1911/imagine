// Un document ouvert : pixels, historique, fichier, et les opérations qui les modifient ensemble.
#pragma once

#include "core/document.h"
#include "core/history.h"

#include <QImage>
#include <QObject>
#include <QRect>
#include <QString>

inline QRect toQRect(const img::Rect& r) { return {r.x, r.y, r.w, r.h}; }
inline img::Rect toRect(const QRect& r) { return {r.x(), r.y(), r.width(), r.height()}; }

class Session : public QObject {
    Q_OBJECT
public:
    Session(img::Document doc, const QString& firstStateLabel, QObject* parent = nullptr);

    // Document d'un seul calque rempli par l'image.
    static img::Document documentFromImage(const QImage& image, const QString& layerName);

    img::Document& doc() { return doc_; }
    const img::History& history() const { return history_; }
    QRect docRect() const { return {0, 0, doc_.width(), doc_.height()}; }

    QString path() const { return path_; }
    QString title() const;
    void setUntitledName(const QString& name) { untitled_ = name; }
    bool isModified() const { return modified_; }
    void markSaved(const QString& path);

    // Image fusionnée de tout le document (RGBA prémultiplié).
    QImage render() const;

    // Les outils modifient les pixels eux-mêmes, signalent la zone, puis valident l'action.
    void notifyPixels(const QRect& r) { emit pixelsChanged(r); }
    void commit(const QString& label);

    void undo();
    void redo();
    void jumpTo(int index);

    void setActiveLayer(int i);
    void addLayer();
    void removeLayer();
    void duplicateLayer();
    void moveLayer(int delta); // +1 : vers le haut de la pile
    void moveLayerUp() { moveLayer(+1); }
    void moveLayerDown() { moveLayer(-1); }
    void moveLayerToFront() { moveLayerTo(doc_.active(), doc_.layerCount() - 1); }
    void moveLayerToBack() { moveLayerTo(doc_.active(), 0); }
    void moveLayerTo(int from, int to);
    void mergeDown();
    void flatten();
    void setLayerVisible(int i, bool visible);
    void setLayerBlend(int i, img::BlendMode mode);
    void renameLayer(int i, const QString& name);
    // L'opacité se règle en direct ; commitLayerOpacity() valide l'action une fois le réglage fini.
    void setLayerOpacity(int i, int percent);
    void commitLayerOpacity();

signals:
    void pixelsChanged(const QRect& r);
    void layersChanged(); // pile, calque actif ou propriétés d'un calque
    void historyChanged();
    void titleChanged();

private:
    void afterRestore();
    void setModified(bool m);

    img::Document doc_;
    img::History history_;
    QString path_, untitled_;
    bool modified_ = false;
    int layerCounter_ = 1;
};
