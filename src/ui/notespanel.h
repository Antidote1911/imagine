// Panneau Annotations, comme celui de Photoshop : auteur et texte de la note choisie, note précédente et
// suivante, rang (« 1 / 3 ») et suppression.
#pragma once

#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QTimer;
class QToolButton;
class Session;

class NotesPanel : public QWidget {
    Q_OBJECT
public:
    explicit NotesPanel(QWidget* parent = nullptr);
    void setSession(Session* session); // nullptr : aucun document
    // Écrit tout de suite dans la note le texte en cours de saisie
    void flush();

    QPlainTextEdit* editor() const { return text_; }
    QString counter() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void deleteRequested(int index); // la fenêtre demande confirmation

private:
    void refresh();
    void step(int delta);

    Session* session_ = nullptr;
    QLabel* author_ = nullptr;
    QPlainTextEdit* text_ = nullptr;
    QToolButton *previous_ = nullptr, *next_ = nullptr, *delete_ = nullptr;
    QLabel* counter_ = nullptr;
    QTimer* save_ = nullptr;
    int editing_ = -1; // note dont le texte est en cours de saisie
};
