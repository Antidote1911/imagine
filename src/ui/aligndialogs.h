// Edition › Alignement automatique des calques et Fusion automatique des calques, Fichier › Automatisation ›
// Photomerge : les trois boîtes, sur le modèle de PhotoCraft (crates/ui-egui/src/dialogs/auto_align_ui.rs,
// auto_blend_ui.rs). Chacune retient ses derniers réglages.
#pragma once

#include "core/autoalign.h"

#include <QString>
#include <QStringList>

#include <optional>

class QWidget;

struct AutoBlendChoice {
    img::AutoBlendOptions options;
    bool fill = false; // Remplissage des zones transparentes d'après le contenu
};
struct PhotomergeChoice {
    img::PhotomergeOptions options;
    QString folder;
    QStringList paths; // ces fichiers à la place du dossier (imagine-cli)
    bool useOpen = false; // Utiliser les documents ouverts
};

// metadata : les photos disent leur appareil ; sinon la boîte prévient
std::optional<img::AutoAlignOptions> askAutoAlign(QWidget* parent, bool metadata);
std::optional<AutoBlendChoice> askAutoBlend(QWidget* parent);
std::optional<PhotomergeChoice> askPhotomerge(QWidget* parent, int openDocuments);
