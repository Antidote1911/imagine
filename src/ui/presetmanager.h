// Edition › Paramètres prédéfinis › Gestionnaire des paramètres prédéfinis… (boîte de PhotoCraft) : le type de paramètre
// prédéfini en haut (Formes, Formes personnalisées, Motifs), la liste de ses éléments, que l'on renomme (double-clic ou
// menu du clic droit) et supprime (menu, touche Suppr ou corbeille sous la liste) ; Charger… (formes .abr) et Terminé.
#pragma once

#include <QDialog>

class QComboBox;
class QListWidget;
class QPushButton;

class PresetManagerDialog : public QDialog {
    Q_OBJECT
public:
    enum Kind { Brushes, CustomShapes, Patterns };
    explicit PresetManagerDialog(QWidget* parent = nullptr);

    // Pour les tests et les menus : mêmes opérations que la boîte
    void setKind(Kind kind);
    QListWidget* list() const { return list_; }
    bool renameAt(int index, const QString& name);
    void removeAt(int index);

signals:
    // Une forme renommée : les outils qui la portaient prennent le nouveau nom
    void brushRenamed(const QString& from, const QString& to);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void reload();
    Kind kind() const;

    QComboBox* kind_ = nullptr;
    QListWidget* list_ = nullptr;
    QPushButton* load_ = nullptr;
    bool filling_ = false;
};
