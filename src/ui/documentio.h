// Lecture et écriture des documents, sans fenêtre : ce que partagent la fenêtre principale (Ouvrir, Enregistrer) et la
// ligne de commande imagine-cli (src/cli). Les messages, le curseur d'attente et les boîtes restent à l'appelant.
#pragma once

#include "core/pdfimport.h"
#include "imageio.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

class Session;

namespace documentio {

// Les formats à calques (Imagine, PSD et PSB, OpenRaster, Krita, GIMP, Paint.NET, Affinity), par le format choisi, sinon par le nom ou
// le contenu ; vide : le fichier n'en est pas un, doc ne change pas. wait : appelé
// tant que dure une lecture faite dans un autre fil (Affinity) ; faux l'arrête, avec une erreur vide
std::optional<bool> readLayered(const QString& path, const QString& format, img::Document& doc, QString& error, QStringList& notes, const std::function<bool()>& wait = {});

// Un PDF, un EPS, ou un fichier Illustrator (.ai) : ses octets, à lire par readPages ; vide : le fichier n'en est pas un
std::optional<bool> pdfBytes(const QString& path, const QString& format, QByteArray& bytes, QString& error);

// Les pages de ces octets : importPdf, ou importEps pour du PostScript
img::PdfImportResult readPages(const QByteArray& bytes, const img::PdfImportOptions& options, const std::function<bool(float)>& progress = {});

// Tout autre fichier : une image à plat ou un raw, avec Fichier › Informations
bool readImage(const QString& path, const QString& format, img::Document& doc, QString& error, QStringList& notes, bool asStored = false, bool svgPage = true); // svgPage : voir imageio::read

QString lostXmp(const img::Document& doc); // le paquet d'origine, mal formé, remplacé par un neuf : à dire ; vide sinon

// L'image aplatie de doc (imageio::write), avec le paquet XMP de source en JPEG et en PNG ; vide en cas d'échec
QByteArray encodeImage(const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options, const img::Document& source, QString& error,
                       QStringList* notes = nullptr);

// Le même fichier écrit au fur et à mesure (TIFF, PNG et JPEG), sans le garder en mémoire ; en cas d'échec le fichier en place
// reste entier
bool saveImage(const QString& path, const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options, const img::Document& source, QString& error,
               QStringList* notes = nullptr);

// Écrit d'un coup : le fichier en place reste entier en cas d'échec
bool writeBytes(const QString& path, const QByteArray& bytes, QString& error);

// Appelée dans le fil de l'interface avant d'écrire par-dessus un fichier : attend un enregistrement en cours
inline std::function<void()> beforeOverwrite;

// Pourquoi une exportation qui n'a pas demandé avant de remplacer path le laisse : une photo RAW, le fichier du document s, celui
// d'un objet lié ou d'un métrage, celui d'un autre document ouvert ; vide : elle peut l'écrire. s nul : photo RAW seulement
QString keptOriginal(const Session* s, const QString& path);
// De même pour le seul fichier d'un document ouvert, sauf s
QString keptOpen(const Session* s, const QString& path);
// Appelée dans le fil de cette comparaison, avant elle : pour les essais
inline std::function<void()> comparing;

} // namespace documentio
