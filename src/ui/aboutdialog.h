// Aide › À propos d'Imagine : papillon animé, version, présentation, informations système, crédits et licences.
#pragma once

#include <QDialog>

class AboutDialog : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(QWidget* parent = nullptr);
    // Texte copié par « Copier les informations » : version, environnement technique et système
    QString informations() const;
};
