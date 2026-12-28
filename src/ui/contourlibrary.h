// Les contours de l'utilisateur, venus de fichiers .shc : les styles de calque les proposent après les contours standard, et le
// Gestionnaire des paramètres prédéfinis les renomme et les supprime (PhotoCraft #26023).
#pragma once

#include "core/effects.h"

#include <QIcon>
#include <QObject>
#include <QString>

#include <functional>
#include <vector>

class ContourLibrary : public QObject {
    Q_OBJECT
public:
    static constexpr int kMax = 1000, kMaxName = 255;
    static ContourLibrary& instance();
    const std::vector<img::FxContour>& contours() const { return contours_; } // ceux de l'utilisateur
    std::vector<img::FxContour> all() const;                                  // les standards d'abord
    bool rename(int index, const QString& name); // un nom déjà pris reçoit un numéro
    void remove(int index);
    void reset(); // pour les tests
    void reload(); // relire la bibliothèque sur disque
    bool importFile(const QString& path, QString& error);
    bool askImport(QWidget* parent);
    bool add(img::FxContour contour); // sous un nom libre ; faux : bibliothèque pleine

signals:
    void changed();

private:
    ContourLibrary() { reload(); }
    void save();
    QString freeName(QString name, int except) const;
    std::vector<img::FxContour> contours_;
};

QIcon contourIcon(const img::FxContour& contour);
// Éditeur de contour d'un style de calque ; live suit chaque changement. Faux : annulé, à l'appelant de rendre le contour d'avant
bool editContour(QWidget* parent, img::FxContour& contour, const std::function<void(const img::FxContour&)>& live);
