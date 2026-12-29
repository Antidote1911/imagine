// Les options d'un ou de plusieurs calques de texte, indépendantes du brouillon de l'outil Masque de texte.
#pragma once

class QString;
class Session;
struct ToolState;
namespace img {
class Document;
struct TextContent;
namespace atn {
struct TextOptions;
}
}

void showLayerTextOptions(ToolState& tools, const img::Document& doc);
// Faux, sans rien changer, si l'un de ces textes est à Tout verrouiller (PhotoCraft #4188, #7718)
bool applyLayerTextOptions(const ToolState& tools, Session& session, const QString& label);
// Le corps et l'interligne de o, multipliés par k : des points d'une étape d'action aux tailles montrées, et retour
void scaleTextOptions(img::atn::TextOptions& o, double k);
// Validation et rejeu d'un texte de point en Couleurs indexées ou Bitmap, une fois le calque de travail retiré.
void paintFlatText(ToolState& tools, Session& session, img::TextContent text);
