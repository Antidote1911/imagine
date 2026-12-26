#pragma once
// Les boîtes Options JPEG, AVIF, JPEG 2000, JPEG XL, TIFF, Targa, DDS et PDF que Fichier › Enregistrer, Enregistrer sous et
// Enregistrer une copie ouvrent avant d'écrire (PhotoCraft format_prompts, jpeg_options_ui, tiff_options_ui,
// targa_options_ui, dds_options_ui). Le traitement par lots, les scripts et les tests écrivent sans elles
// (MainWindow::writeFile avec des options données, ou sans : les réglages par défaut).
#include "imageio.h"

#include <QString>
#include <QColor>

#include <optional>

class QWidget;

namespace saveoptions {

enum class Kind { None, Jpeg, Avif, Jp2, Jxl, Tiff, Targa, Dds, Pdf };
// La boîte qu'enregistrer doc sous l'extension suffix demande (PhotoCraft wants_prompt) : tout JPEG, tout TIFF, tout
// DDS, tout PDF, et un Targa sauf en gris ou en bitmap (un Targa en gris n'a que 8 bits, rien à choisir)
Kind kindFor(const img::Document& doc, const QString& suffix);

// La boîte du format de suffix (rien à demander : vrai tout de suite) ; vrai : OK, options reçoit la réponse ; faux :
// Annuler. À défaut de qualité connue, fallbackPercent donne celle des préférences d'exportation (1 à 100).
bool ask(QWidget* parent, const img::Document& doc, const QString& suffix, int fallbackPercent, imageio::WriteOptions& options,
         QColor foreground = Qt::black, QColor background = Qt::white);

// Enregistrer une copie d'un PSD, d'un PSB ou d'un TIFF à calques : la copie garde-t-elle les Calques et les Couches alpha ?
// Rien à demander, vrai tout de suite, si le document n'a ni les uns ni les autres. Un TIFF choisit ses calques dans sa boîte
bool askCopy(QWidget* parent, const img::Document& doc, const QString& suffix, imageio::WriteOptions& options);
// Le document qu'une telle copie écrit ; vide : le document lui-même. Le mode Masque compte comme une couche alpha, les tons
// directs restent (PhotoCraft drop_alpha_channels_for_copy)
std::optional<img::Document> copyOf(const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options);

// Où la boîte Options JPEG commence (PhotoCraft Start::for_active) : la qualité du JPEG ouvert, sinon la dernière
// réponse (gardée d'une session à l'autre), sinon celle des préférences ; le format de la dernière réponse
struct JpegStart {
    int quality = 8;     // 0 à 12
    int ownPercent = 0;  // la qualité du fichier ouvert (1 à 100), écrite telle quelle si la boîte la garde ; 0 : aucune
    imageio::JpegFormat format = imageio::JpegFormat::Baseline;
};
JpegStart jpegStart(const img::Document& doc, int fallbackPercent);

// Les réponses gardées par une étape « Enregistrer sous » du panneau Actions ; vide : les réglages par défaut du format.
// La qualité d'un JPEG est à part : l'étape de Photoshop la dit
QString answers(imageio::WriteOptions options, bool jpeg);
bool setAnswers(imageio::WriteOptions& options, const QString& text);

} // namespace saveoptions
