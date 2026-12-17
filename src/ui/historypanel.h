// Panneau « Historique » : liste des états du document courant ; un clic y revient.
#pragma once

#include <QPointer>
#include <QWidget>

class QListWidget;
class Session;

class HistoryPanel : public QWidget {
    Q_OBJECT
public:
    explicit HistoryPanel(QWidget* parent = nullptr);
    void setSession(Session* session);
    int contextChoice_ = -1; // pour les tests : l'entrée du menu du clic droit à lancer sans l'ouvrir

    void fillPanelMenu(QMenu& menu); // lignes du menu du panneau

signals:
    void commandRequested(const QString& id); // une commande de la fenêtre (Nouveau document, Effacer l'historique)

private:
    void fillMenu(QMenu& menu, int row);
    void rebuild();

    QPointer<Session> session_;
    QListWidget* list_;
};
