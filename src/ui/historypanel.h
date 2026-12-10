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

private:
    void rebuild();

    QPointer<Session> session_;
    QListWidget* list_;
};
