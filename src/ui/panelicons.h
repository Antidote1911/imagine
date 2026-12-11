// Colonne de panneaux réduits en icônes, comme dans Photoshop et PhotoCraft (espace de travail « Les
// indispensables » : Navigation, Historique et Formes, à gauche des panneaux ouverts). Un clic sur une icône
// déploie son groupe dans un volet à côté de la colonne ; un clic ailleurs ou Échap le referme.
#pragma once

#include <QIcon>
#include <QString>
#include <QWidget>

#include <vector>

class QFrame;
class QStackedWidget;
class QTabBar;
class QToolButton;

class PanelIcons : public QWidget {
    Q_OBJECT
public:
    struct Panel {
        QString id, title, icon;
        QWidget* content;
    };
    explicit PanelIcons(QWidget* parent = nullptr);
    // Ajoute un groupe de panneaux (une poignée au-dessus, une icône par panneau)
    void addGroup(const std::vector<Panel>& panels);
    // Déploie le volet du panneau id, ou le replie s'il est déjà ouvert
    void toggle(const QString& id);
    void open(const QString& id);
    void close();
    QString openPanel() const { return open_; }
    // Groupes montrés par l'espace de travail : un groupe est montré si l'un de ses panneaux est dans ids
    void setShown(const QStringList& ids);
    QStringList shown() const;  // les panneaux des groupes montrés
    QStringList allPanels() const;
    QWidget* flyout() const;

signals:
    void openChanged(const QString& id); // vide quand le volet se referme

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Entry {
        Panel panel;
        int group;
        QToolButton* button;
    };
    std::vector<QWidget*> grips_; // une poignée par groupe
    const Entry* find(const QString& id) const;
    void place();

    std::vector<Entry> entries_;
    int groups_ = 0;
    QString open_;
    QFrame* flyout_ = nullptr;
    QTabBar* tabs_ = nullptr;
    QStackedWidget* stack_ = nullptr;
};
