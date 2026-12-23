// La description JSON d'un document (imagine-cli info), avec les clés de photocraft-cli (engine-core/src/inspect.rs)
#pragma once

#include "core/document.h"
#include "core/json.h"

#include <QString>

#include <optional>

namespace cli {

std::optional<img::BlendMode> blendModeNamed(const QString& name); // « Color Dodge », « colorDodge », « linear_dodge »…
img::json::Value describe(const img::Document& doc, const QString& path, bool detail, const QString& name = {}); // name : celui d'un document sans fichier
// « textCut » d'un texte que son cadre coupe : drawn, characters, heightNeeded ou widthNeeded ; nul s'il tient
img::json::Value cutTextReport(const img::TextContent& t);
QString pretty(const img::json::Value& v); // deux espaces par niveau, comme serde_json

} // namespace cli
