// Boîte Nouvelle forme prédéfinie (PhotoCraft, dialogs/brush_preset_dialog.rs) : la pointe et la taille de l'outil actif, le
// nom, et ce que la forme retient. Le panneau Formes, Paramètres de forme et le sélecteur de la barre d'options l'ouvrent.
#pragma once

#include <QDialog>

#include "core/brushpresets.h"

class QCheckBox;
class QLineEdit;
class ToolState;

class NewBrushDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewBrushDialog(ToolState& tools, QWidget* parent = nullptr);
    img::BrushPreset preset() const; // la forme telle que la boîte la décrit
    // « Rond dur 40 1 », ou « Craie 1 » pour une pointe échantillonnée : le nom de la pointe elle-même, pas celui de la forme
    // choisie, sa taille et le numéro après le plus grand déjà pris (PhotoCraft #20184, #28227, #28228)
    static QString suggestedName(const img::BrushSettings& brush);
    // Ouvre la boîte ; la forme acceptée rejoint la bibliothèque, hors des groupes, et devient celle de l'outil
    static bool ask(ToolState& tools, QWidget* parent);

public slots:
    void accept() override;

private:
    ToolState& tools_;
    QLineEdit* name_;
    QCheckBox *size_, *options_, *color_, *pattern_;
};
