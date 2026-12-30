// Panneau « Tracés », comme dans Photoshop : les tracés enregistrés et le tracé de travail (en italique), avec
// leur vignette ; un clic choisit le tracé, un clic dans le vide n'en choisit aucun, un double-clic renomme (ou
// enregistre le tracé de travail), Ctrl + clic sur la vignette récupère le tracé comme sélection. Boutons du bas,
// dans l'ordre de Photoshop ; Alt + clic ouvre la boîte de dialogue de la commande. Une ligne se glisse sur Récupérer le
// tracé comme sélection, Créer un tracé (une copie) et Supprimer le tracé.
#pragma once

#include "core/path.h"

#include <QPointer>
#include <QWidget>
#include <functional>

class QListWidget;
class QToolButton;
class Session;

class PathsPanel : public QWidget {
    Q_OBJECT
public:
    explicit PathsPanel(QWidget* parent = nullptr);
    void setSession(Session* session);
    QListWidget* list() const { return list_; }

    // Clipping : « Tracé de détourage… » ; Symmetry, SymmetryOff : « Créer un tracé de symétrie » et « Désactiver le tracé
    // de symétrie » du clic droit sur une ligne (PhotoCraft symmetry_entries)
    enum class Action { Fill, Stroke, Selection, WorkPath, Mask, New, Delete, Duplicate, Rename, Clipping, Symmetry, SymmetryOff };

    void fillPanelMenu(QMenu& menu); // lignes du menu du panneau
    void fillRowMenu(QMenu& menu);   // clic droit : celles du panneau, puis les deux lignes de la symétrie

    std::function<bool(bool press)> deleteKey; // Suppr dans la liste : l'outil de tracé la prend-il ? press : elle agit

signals:
    // Commande demandée par un bouton ou par le menu du panneau ; dialog : avec sa boîte de dialogue (Alt)
    // operation : celle que propose d'abord « Définir une sélection » (img::Mask::Op) ; -1 : une nouvelle. Sans la boîte, -1 charge le
    // tracé avec les réglages de la dernière fois, une opération sans contour progressif et lissé (PhotoCraft #29272)
    void actionRequested(PathsPanel::Action action, bool dialog, int operation = -1);
    void enterPressed(); // Entrée dans la liste

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void panelOptions();
    void rebuild();
    void updateButtons();
    void recordPath(int index) const; // panneau Actions
    void recordActive() const;
    QImage thumbnail(const img::Path& path) const;
    int indexOfRow(int row) const; // tracé d'une ligne : les tracés du document, puis celui du calque actif

    QPointer<Session> session_;
    QListWidget* list_;
    QToolButton *fill_, *stroke_, *selection_, *workPath_, *mask_, *add_, *remove_;
    bool rebuilding_ = false;
    void dropAt(QPoint viewportPos); // la ligne lâchée sur un bouton du bas
    int dragRow_ = -1;
    QPoint dragFrom_;
    bool dragging_ = false;
};
