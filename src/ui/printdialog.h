// Fichier › Imprimer… et Imprimer une copie : la boîte « Paramètres d'impression Photoshop » (aperçu de la feuille à
// gauche ; à droite Configuration d'imprimante, Gestion des couleurs, Position et taille, Repères d'impression,
// Fonctions). Mise en page, repères et gestion des couleurs de PhotoCraft (core/printlayout.h, cmd/print_cmds.rs) ;
// l'impression passe par Qt PrintSupport vers une imprimante du système ; un fichier PDF est écrit ici, avec son profil ICC.
#pragma once

#include "core/color.h"
#include "core/printlayout.h"

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QPageLayout>

namespace img {
class Document;
}
class QCheckBox;
class QComboBox;
class QFormLayout;
class QDoubleSpinBox;
class QLabel;
class QPrinter;
class QRadioButton;
class QSpinBox;
class Session;

// Gestion des couleurs : qui convertit l'image vers les couleurs de l'imprimante
enum class PrintColors {
    Printer,     // l'imprimante : l'image part avec le profil du document
    Application, // Imagine : l'image est convertie dans le profil choisi
    Separations, // une feuille grise par encre d'un document CMJN
    None,        // personne : les valeurs du document, sans profil
};

struct PrintOptions {
    img::PrintSettings settings;
    QString printer;                                       // vide : l'imprimante par défaut ; kPdfPrinter : un fichier PDF
    int copies = 1;
    QPageLayout::Orientation orientation = QPageLayout::Portrait;
    QString paper = QStringLiteral("A4");                  // nom de QPageSize, clé d'un autre format, ou « custom:largeurxhauteur » en points
    bool labels = false, description = false, emulsionDown = false, negative = false, selectionOnly = false;
    PrintColors colors = PrintColors::Printer;
    QString profile = QStringLiteral("coated-cmyk"); // profil de l'imprimante : intégré ou fichier (img::resolveProfile)
    img::RenderingIntent intent = img::RenderingIntent::RelativeColorimetric;
    bool blackPoint = true;
    QColor background = Qt::white; // Fond : couleur de toute la feuille autour de l'image

    void load();       // réglages retenus (QSettings « print/… »)
    void save() const;
    // Les séparations n'impriment qu'un document CMJN : ailleurs, Imagine gère les couleurs (règle de PhotoCraft)
    PrintColors colorsFor(img::ColorMode mode) const { return colors == PrintColors::Separations && mode != img::ColorMode::Cmyk ? PrintColors::Application : colors; }
};

// Nom de l'imprimante virtuelle qui écrit un fichier PDF
extern const char* const kPdfPrinter;

// Imprime le document ; pdfPath : le fichier écrit quand l'imprimante est kPdfPrinter (demandé s'il est vide)
bool printDocument(QWidget* parent, Session* session, const PrintOptions& o, QString pdfPath = QString(), QString* error = nullptr);
// Ce que deviennent les tons directs, ou les encres d'un document Multicouche, à l'impression ; vide sans eux
QString printInkNote(const img::Document& doc, const PrintOptions& o);
// La même impression sur un périphérique de Qt : ce que reçoit une imprimante du système
bool printOnDevice(QPrinter& printer, Session* session, const PrintOptions& o, QString* error = nullptr);
// Dessine la feuille (en points, origine en haut à gauche) : l'image, les repères et l'étiquette
void paintPrintPage(class QPainter& p, const QSizeF& paper, const QImage& image, const img::PrintLayout& layout, const PrintOptions& o,
                    const QString& label, const QString& description = QString());

class PrintDialog : public QDialog {
    Q_OBJECT
public:
    PrintDialog(QWidget* parent, Session* session);
    PrintOptions options() const;
    QImage pagePreview() const; // la feuille telle qu'elle est montrée
    void done(int result) override;

private:
    void updatePreview();
    void positionChanged();
    void colorsChanged();
    QImage shownImage(const PrintOptions& o, QColor& paper) const; // réduite, en couleurs de l'écran
    void unitChanged(); // Unités : les mêmes longueurs, écrites autrement
    QString paperChoice() const; // la clé du format, ou « custom:largeurxhauteur »
    void setPaper(const QString& key);
    void showPaperSize(); // Largeur et Hauteur du format Personnalisé
    double unitPoints() const; // points dans l'unité choisie
    void scaleEdited(int which); // 0 : échelle, 1 : hauteur, 2 : largeur

    Session* session_;
    QComboBox *printer_ = nullptr, *paper_ = nullptr, *handling_ = nullptr, *profile_ = nullptr, *intent_ = nullptr, *units_ = nullptr;
    QFormLayout *colorForm_ = nullptr, *setupForm_ = nullptr;
    QDoubleSpinBox *paperWidth_ = nullptr, *paperHeight_ = nullptr;
    QSizeF customPaper_; // en points
    QLabel *colorNote_ = nullptr, *documentProfile_ = nullptr;
    QCheckBox *blackPoint_ = nullptr, *match_ = nullptr, *gamut_ = nullptr, *paperWhite_ = nullptr;
    bool blackPointKept_ = true; // choix gardé pendant que la case est grisée
    mutable QImage reduced_[2];  // l'image, puis la zone sélectionnée, réduites pour l'aperçu
    QSpinBox* copies_ = nullptr;
    QRadioButton *portrait_ = nullptr, *landscape_ = nullptr;
    QCheckBox *center_ = nullptr, *fit_ = nullptr, *selection_ = nullptr;
    QDoubleSpinBox *top_ = nullptr, *left_ = nullptr, *scale_ = nullptr, *height_ = nullptr, *width_ = nullptr;
    QLabel *resolution_ = nullptr, *preview_ = nullptr, *warning_ = nullptr, *inkNote_ = nullptr;
    QCheckBox *cornerCrop_ = nullptr, *centerCrop_ = nullptr, *registration_ = nullptr, *labels_ = nullptr, *description_ = nullptr;
    QCheckBox *emulsion_ = nullptr, *negative_ = nullptr;
    double bleed_ = 0;  // Fond perdu, en points
    double border_ = 0; // Contour, en points
    QColor background_ = Qt::white;
    QString pendingDescription_;
    double topInches_ = 0, leftInches_ = 0; // position exacte, que l'affichage arrondit
    bool syncing_ = false;
};

bool runPrint(QWidget* parent, Session* session);
// L'imprimante d'Imprimer une copie : celle retenue, sinon celle par défaut si elle n'est plus dans la liste (vide : la liste ne
// décide de rien)
QString oneCopyPrinter(const QString& kept, const QStringList& available, const QString& defaultPrinter);
bool printOneCopy(QWidget* parent, Session* session);
QString lastPrintInkNote(const Session* session); // printInkNote pour Imprimer une copie, qui n'a pas de boîte
