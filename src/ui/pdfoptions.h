// La boîte « Enregistrer au format PDF » : un PDF ordinaire, ou un PDF/X pour l'imprimeur (PhotoCraft pdf_options_ui)
#pragma once

#include "core/pdfx.h"

#include <QString>

#include <optional>

class QWidget;

namespace pdfoptions {

// Vrai : OK, answer reçoit la norme choisie (vide : un PDF ordinaire) ; faux : Annuler
bool ask(QWidget* parent, const img::Document& doc, std::optional<img::PdfXOptions>& answer);
// Pourquoi ce document ne s'écrit pas ainsi ; vide si rien ne l'empêche
QString problem(const img::Document& doc, const img::PdfXOptions& options);

// L'étape d'une action : « norme|conversion|fond perdu|profil ». Un profil qui est un fichier doit être parmi ceux du système,
// comme dans la boîte : une action reçue d'ailleurs ne fait pas lire un fichier quelconque
QString toText(const img::PdfXOptions& options);
std::optional<img::PdfXOptions> fromText(const QString& text);

} // namespace pdfoptions
