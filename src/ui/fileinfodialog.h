// Fichier › Informations… : la boîte de Photoshop, ses douze catégories à gauche. Comme dans PhotoCraft, Élémentaire se
// modifie, Données audio et Données vidéo en partie, Données de l'appareil photo, Données GPS et Historique se lisent, Données
// brutes montre le paquet XMP que laisserait OK, et les pages Origine, IPTC, Extension IPTC, DICOM et Balises de ressource sont vides.
#pragma once

#include "core/document.h"
#include "core/xmp.h"

#include <QDialog>
#include <QMap>
#include <QSet>

#include <optional>

class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QStackedWidget;

class FileInfoDialog : public QDialog {
    Q_OBJECT
public:
    FileInfoDialog(QWidget* parent, const img::Document& doc, const QString& documentName);
    img::Document::FileInfo info() const;
    // Le paquet où des lignes audio ou vidéo ont changé ; rien si elles sont intactes
    std::optional<std::string> packet() const { return packet_; }
    void accept() override;

private:
    struct MediaRow {
        QLineEdit* line = nullptr;
        QPlainTextEdit* text = nullptr;
        QString label, opening;
        QString now() const;
    };
    QWidget* audioPage(const img::MediaInfo& media);
    QWidget* videoPage(const img::MediaInfo& media);
    void mediaRow(QFormLayout* form, const QString& label, const char* key, const img::MediaInfo& media, bool tall = false);
    void mediaDateRow(QFormLayout* form, const QString& label, const char* key, const img::MediaInfo& media);
    img::MediaInfo mediaEdits() const;
    QString refusal(std::string& packet) const; // la raison qui empêche OK, ou le paquet qu'il écrirait
    void showRaw();

    QMap<QString, MediaRow> media_;
    QSet<QString> refusedDates_; // montrées vides, sans effacer la date du paquet
    bool dateJustRefused_ = false;
    QLabel* error_ = nullptr;
    std::optional<std::string> packet_;
    QLineEdit *title_ = nullptr, *author_ = nullptr, *authorTitle_ = nullptr, *copyrightUrl_ = nullptr;
    QPlainTextEdit *description_ = nullptr, *keywords_ = nullptr, *copyright_ = nullptr, *raw_ = nullptr;
    QComboBox* status_ = nullptr;
    std::string xmp_; // le paquet du document
};

// Le paquet XMP (Dublin Core, Photoshop, XMP Rights) des informations
QString fileInfoXmp(const img::Document::FileInfo& info);
// L'historique de Photoshop que garde le paquet (photoshop:History) ; vide si le paquet n'est pas lisible
QString xmpHistory(const QString& xmp);
// Le paquet d'un document qu'on vient de créer
std::string newDocumentXmp(const img::Document& doc);
// Lecture d'un paquet XMP ; et des textes d'une image (XMP « XML:com.adobe.xmp », sinon Title, Author…)
img::Document::FileInfo fileInfoFromXmp(const QString& xmp);
class QImage;
img::Document::FileInfo fileInfoFromImage(const QImage& image);
// Les informations d'un fichier image : le paquet XMP d'un PNG ou d'un JPEG, sinon les textes lus par Qt
img::Document::FileInfo fileInfoFromFile(const QString& path, const QImage& image);
// Le paquet, les informations, les données GPS et celles de l'appareil photo d'un fichier image, mis dans doc
void readFileMetadata(const QString& path, const QImage& image, img::Document& doc, QStringList* notes = nullptr);
// Un PNG avec le paquet XMP de ces informations
QByteArray pngWithExif(const QByteArray& png, const QByteArray& exif);
QByteArray pngWithTexts(const QByteArray& png, const img::Document& doc); // blocs tEXt et iTXt (Document::textMetadata)
QByteArray pngWithStereo(const QByteArray& png, int mode); // bloc sTER (Document::pngStereo) ; -1 : rien
QByteArray pngWithXmp(const QByteArray& png, const img::Document::FileInfo& info);
QByteArray pngWithXmp(const QByteArray& png, const QByteArray& xmp);
// Ajoute le paquet XMP à un JPEG fraîchement encodé. Renvoie un tableau vide en cas d'erreur.
QByteArray jpegWithXmp(QByteArray jpeg, const QByteArray& xmp, QString* error);
// De même avec le paquet entier du document. S'il ne tient pas dans un segment, il perd les propriétés qui ne décrivent que
// les calques ; sinon, tout sauf Fichier › Informations
// Le bloc EXIF du document pour un fichier de cette taille ; et un JPEG qui le reçoit, sauf s'il ne tient pas dans un segment
QByteArray documentExif(const img::Document& doc, int width, int height, bool addDensity = false);
QByteArray jpegWithExif(QByteArray jpeg, const QByteArray& exif);
QByteArray jpegWithDocumentXmp(QByteArray jpeg, const img::Document& doc, QString* error);
bool jpegKeepsXmp(const img::Document& doc); // le paquet y tient-il, au moins sans ce qui ne décrit que les calques ?
// Copyright et coordonnées seulement (Exporter sous)
img::Document::FileInfo copyrightAndContact(const img::Document::FileInfo& info);
// La clé des textes PNG qui porte le paquet XMP
inline constexpr const char* kXmpKey = "XML:com.adobe.xmp";

class Session;
bool runFileInfo(QWidget* parent, Session* session);
