// Fichier › Informations… : la boîte de Photoshop, catégories à gauche. Élémentaire se modifie ; Données brutes
// montre le paquet XMP de ces champs ; les autres catégories sont présentes et grisées.
#pragma once

#include "core/document.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QStackedWidget;

class FileInfoDialog : public QDialog {
    Q_OBJECT
public:
    FileInfoDialog(QWidget* parent, const img::Document::FileInfo& info, const QString& documentName, const img::GpsRows& gps = {});
    img::Document::FileInfo info() const;

private:
    QLineEdit *title_ = nullptr, *author_ = nullptr, *authorTitle_ = nullptr, *copyrightUrl_ = nullptr;
    QPlainTextEdit *description_ = nullptr, *keywords_ = nullptr, *copyright_ = nullptr, *raw_ = nullptr;
    QComboBox* status_ = nullptr;
};

// Le paquet XMP (Dublin Core, Photoshop, XMP Rights) des informations
QString fileInfoXmp(const img::Document::FileInfo& info);
// Lecture d'un paquet XMP ; et des textes d'une image (XMP « XML:com.adobe.xmp », sinon Title, Author…)
img::Document::FileInfo fileInfoFromXmp(const QString& xmp);
class QImage;
img::Document::FileInfo fileInfoFromImage(const QImage& image);
// Les informations d'un fichier image : le paquet XMP d'un PNG ou d'un JPEG, sinon les textes lus par Qt
img::Document::FileInfo fileInfoFromFile(const QString& path, const QImage& image);
// Les données GPS d'un fichier image (EXIF, puis XMP)
img::GpsRows gpsFromFile(const QString& path);
// Un PNG avec le paquet XMP de ces informations
QByteArray pngWithXmp(const QByteArray& png, const img::Document::FileInfo& info);
// Ajoute le paquet XMP à un JPEG fraîchement encodé. Renvoie un tableau vide en cas d'erreur.
QByteArray jpegWithXmp(QByteArray jpeg, const QByteArray& xmp, QString* error);
// Copyright et coordonnées seulement (Exporter sous)
img::Document::FileInfo copyrightAndContact(const img::Document::FileInfo& info);
// La clé des textes PNG qui porte le paquet XMP
inline constexpr const char* kXmpKey = "XML:com.adobe.xmp";

class Session;
bool runFileInfo(QWidget* parent, Session* session);
