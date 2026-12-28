// Réglages d'affichage communs aux vues : Affichage › Règles, Afficher › Repères / Grille, Verrouiller les
// repères, Magnétisme et ses cibles, et les préférences de couleur et de style (Repères, grille et tranches)
#pragma once

#include "preferences.h"

// Graduations d'une règle dans l'unité choisie (Preferences::unitPixels) : pas entre deux chiffres et nombre de parts
struct RulerTicks {
    double step = 1;
    int parts = 10;
};
// `digits` : règle de gauche, qui empile les chiffres d'un nombre ; ceux de la partie entière du plus long (0 : en haut)
RulerTicks rulerTicks(int unit, double screenPerUnit, int digits = 0);

struct ViewExtras {
    bool rulers = false, guides = true, grid = false, lockGuides = false;
    bool snap = true, snapGuides = true, snapGrid = true, snapLayers = true, snapSlices = true, snapBounds = true;
    // Affichage › Afficher : Grille de pixels (au-delà de 500 %), Contours de la sélection, Contours du calque
    bool pixelGrid = true, selectionEdges = true, layerEdges = false;
    bool smartGuides = true; // Repères commentés, actifs par défaut comme dans Photoshop
    bool artboardNames = true;
    bool samplers = true; // repères des échantillonnages et ligne de la règle, cachés avec Extras (PhotoCraft #11741, #11987)
    // Repères de la zone de travail et repères de plan de travail (ceux qui tombent dans un plan, règle de PhotoCraft)
    bool canvasGuides = true, artboardGuides = true; // Noms des plans de travail
    bool tileBounds = true; // Limites des carreaux de l'aperçu du motif (du document de la vue, Extras compris)
    bool transformControls = true; // les options de transformation de l'outil Déplacement, cachées avec Extras (PhotoCraft #6699)
    Preferences prefs;
};
