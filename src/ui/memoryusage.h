// Préférences › Performances › Utilisation de la mémoire (PhotoCraft memory_share_rows, #25957) : une quantité en Mo, son
// pourcentage, les boutons − et + d'un centième et une barre. Le réglage gardé est le pourcentage entier.
#pragma once

#include <QWidget>

class QLabel;
class QSlider;
class QSpinBox;
class QToolButton;

class MemoryUsage : public QWidget {
    Q_OBJECT
public:
    static constexpr int kLeast = 96; // la plus petite quantité, en Mo
    // total : la mémoire que l'ordinateur permet, en Mo, au-dessus de kLeast ; field : le champ de la quantité
    MemoryUsage(int total, int percent, QSpinBox* field, QWidget* parent = nullptr);
    int percent() const { return percent_; }
    double amount() const { return mb_; }
    static int wholeMb(double mb); // un pas d'un centième n'est pas une fraction binaire exacte : à un cheveu près, l'entier du dessus
    static int percentOf(double mb, int total); // le plus haut dont la quantité ne dépasse pas mb, au moins 1

private:
    void setAmount(double mb);
    void refresh();

    int total_, percent_, first_;
    double mb_; // entre deux pourcentages, la quantité saisie n'est gardée qu'ici
    QSpinBox* field_;
    QLabel* share_;
    QToolButton *less_, *more_;
    QSlider* bar_;
};
