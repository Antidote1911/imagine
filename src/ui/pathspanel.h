// Panneau « Tracés », comme dans Photoshop : les tracés enregistrés et le tracé de travail (en italique), avec
// leur vignette ; un clic choisit le tracé, un clic dans le vide n'en choisit aucun, un double-clic renomme (ou
// enregistre le tracé de travail), Ctrl + clic sur la vignette récupère le tracé comme sélection. Boutons du bas,
// dans l'ordre de Photoshop ; Alt + clic ouvre la boîte de dialogue de la commande.
#pragma once

#include "core/path.h"
#include "core/symmetry.h"

#include <optional>

#include <QPointer>
#include <QWidget>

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
    // La symétrie de peinture (celle des outils), pour griser les lignes de la symétrie et marquer le tracé d'où elle vient
    void setSymmetry(const std::optional<img::Symmetry>* symmetry);

signals:
    // Commande demandée par un bouton ou par le menu du panneau ; dialog : avec sa boîte de dialogue (Alt)
    void actionRequested(PathsPanel::Action action, bool dialog);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void panelOptions();
    void rebuild();
    void updateButtons();
    QImage thumbnail(const img::Path& path) const;
    int indexOfRow(int row) const; // tracé d'une ligne : les tracés du document, puis celui du calque actif

    QPointer<Session> session_;
    QListWidget* list_;
    QToolButton *fill_, *stroke_, *selection_, *workPath_, *mask_, *add_, *remove_;
    bool rebuilding_ = false;
    const std::optional<img::Symmetry>* symmetry_ = nullptr;
};
