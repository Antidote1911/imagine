// Fichier › Imprimer… et Imprimer une copie : la boîte « Paramètres d'impression Photoshop » (aperçu de la feuille à
// gauche ; à droite Configuration d'imprimante, Gestion des couleurs, Position et taille, Repères d'impression,
// Fonctions). Mise en page et repères de PhotoCraft (core/printlayout.h) ; l'impression passe par Qt PrintSupport,
// vers une imprimante du système ou un fichier PDF.
#pragma once

#include "core/printlayout.h"

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QPageLayout>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPrinter;
class QRadioButton;
class QSpinBox;
class Session;

struct PrintOptions {
    img::PrintSettings settings;
    QString printer;                                       // vide : l'imprimante par défaut ; kPdfPrinter : un fichier PDF
    int copies = 1;
    QPageLayout::Orientation orientation = QPageLayout::Portrait;
    QString paper = QStringLiteral("A4");                  // nom de QPageSize
    bool labels = false, description = false, emulsionDown = false, negative = false, selectionOnly = false;
    QColor background = Qt::white; // Fond : couleur de toute la feuille autour de l'image

    void load();       // réglages retenus (QSettings « print/… »)
    void save() const;
};

// Nom de l'imprimante virtuelle qui écrit un fichier PDF
extern const char* const kPdfPrinter;

// Imprime le document ; pdfPath : le fichier écrit quand l'imprimante est kPdfPrinter (demandé s'il est vide)
bool printDocument(QWidget* parent, Session* session, const PrintOptions& o, QString pdfPath = QString(), QString* error = nullptr);
// Dessine la feuille (en points, origine en haut à gauche) : l'image, les repères et l'étiquette
void paintPrintPage(class QPainter& p, const QSizeF& paper, const QImage& image, const img::PrintLayout& layout, const PrintOptions& o,
                    const QString& label, const QString& description = QString());

class PrintDialog : public QDialog {
    Q_OBJECT
public:
    PrintDialog(QWidget* parent, Session* session);
    PrintOptions options() const;
    QImage pagePreview() const; // la feuille telle qu'elle est montrée

private:
    void updatePreview();
    void positionChanged();
    void scaleEdited(int which); // 0 : échelle, 1 : hauteur, 2 : largeur

    Session* session_;
    QComboBox *printer_ = nullptr, *paper_ = nullptr, *handling_ = nullptr;
    QSpinBox* copies_ = nullptr;
    QRadioButton *portrait_ = nullptr, *landscape_ = nullptr;
    QCheckBox *center_ = nullptr, *fit_ = nullptr, *selection_ = nullptr;
    QDoubleSpinBox *top_ = nullptr, *left_ = nullptr, *scale_ = nullptr, *height_ = nullptr, *width_ = nullptr;
    QLabel *resolution_ = nullptr, *preview_ = nullptr, *warning_ = nullptr;
    QCheckBox *cornerCrop_ = nullptr, *centerCrop_ = nullptr, *registration_ = nullptr, *labels_ = nullptr, *description_ = nullptr;
    QCheckBox *emulsion_ = nullptr, *negative_ = nullptr;
    double bleed_ = 0;  // Fond perdu, en points
    double border_ = 0; // Contour, en points
    QColor background_ = Qt::white;
    bool syncing_ = false;
};

bool runPrint(QWidget* parent, Session* session);
// L'imprimante d'Imprimer une copie : celle retenue, sinon celle par défaut si elle n'est plus dans la liste (vide : la liste ne
// décide de rien)
QString oneCopyPrinter(const QString& kept, const QStringList& available, const QString& defaultPrinter);
bool printOneCopy(QWidget* parent, Session* session);
