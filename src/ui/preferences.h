// Préférences d'Imagine (Edition › Préférences), enregistrées dans les réglages de l'application. La boîte de
// dialogue a les pages de Photoshop, dans le même ordre ; les réglages pas encore faits sont grisés.
#pragma once

#include <QString>
#include <QStringList>

class QWidget;

struct Preferences {
    // Général
    bool resetOnQuit = false; // « Réinitialiser les préférences à la fermeture »
    // Outils
    bool showTooltips = true;
    bool wheelZooms = false; // « Zoom avec la molette de défilement »
    // Gestion des fichiers
    int recentFiles = 20; // « La liste des fichiers récents contient »
    // Performances
    int historyStates = 50;
    bool useGpu = true; // prend effet au prochain lancement

    static Preferences load();
    void save() const;
    bool operator==(const Preferences&) const = default;
};

// Identifiants des commandes Edition › Préférences, dans l'ordre des pages.
QStringList preferencePageIds();
// Ouvre la boîte à la page demandée ; vrai si l'utilisateur a validé (prefs contient alors les réglages).
bool askPreferences(QWidget* parent, Preferences& prefs, int page);
