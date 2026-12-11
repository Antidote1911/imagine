// Panneau Touches de modification, comme dans Photoshop (pour le tactile et le stylet) : Maj, Ctrl et Alt restent
// enfoncés tant que leur bouton est coché ; les clics, les traits et la molette sur l'image les reçoivent comme
// s'ils étaient tenus au clavier.
#pragma once

#include <QWidget>

class QToolButton;

class ModifierKeysPanel : public QWidget {
    Q_OBJECT
public:
    explicit ModifierKeysPanel(QWidget* parent = nullptr);
    Qt::KeyboardModifiers latched() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QToolButton *shift_ = nullptr, *ctrl_ = nullptr, *alt_ = nullptr;
};
