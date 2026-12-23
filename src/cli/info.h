// La description JSON d'un document (imagine-cli info), avec les clés de photocraft-cli (engine-core/src/inspect.rs)
#pragma once

#include "core/document.h"
#include "core/json.h"

#include <QString>

namespace cli {

img::json::Value describe(const img::Document& doc, const QString& path, bool detail, const QString& name = {}); // name : celui d'un document sans fichier
QString pretty(const img::json::Value& v); // deux espaces par niveau, comme serde_json

} // namespace cli
