// Les options d'un ou de plusieurs calques de texte, indépendantes du brouillon de l'outil Masque de texte.
#pragma once

class QString;
class Session;
struct ToolState;
namespace img {
class Document;
}

void showLayerTextOptions(ToolState& tools, const img::Document& doc);
void applyLayerTextOptions(const ToolState& tools, Session& session, const QString& label);
