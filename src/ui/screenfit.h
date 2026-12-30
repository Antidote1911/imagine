#pragma once

#include <QScrollArea>

class QDialog;

// Une boîte de dialogue ne dépasse jamais de l'écran : la place des plus grandes se réduit, et ce qui ne tient toujours pas
// défile, les boutons du pied restant en vue
namespace screenfit {
void install(QObject* app);        // surveille toutes les boîtes, à leur ouverture
QSize room(const QWidget* window); // la place libre de l'écran, sans la barre de titre
void fit(QDialog* dialog);
void fitWindow(QWidget* window);   // avant de la montrer : agrandie si sa taille dépasse de l'écran

// Un contenu qui défile s'il est plus haut que l'écran ; tant qu'il tient, sa taille est celle du contenu
class Scroll final : public QScrollArea {
public:
    explicit Scroll(QWidget* content, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
};
} // namespace screenfit
