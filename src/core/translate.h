// Traduction des textes du cœur montrés dans l'interface (messages, noms des préréglages). Le cœur ne dépend pas
// de Qt : l'interface installe la fonction qui traduit (src/ui/i18n.cpp) ; sans elle, le texte français reste.
// Les textes sont écrits img::translate("core", "…") pour que lupdate les trouve (translations/imagine_en.ts).
#pragma once

#include <string>

namespace img {

using TranslateFn = std::string (*)(const char* context, const char* text);
void setTranslator(TranslateFn fn);

std::string translate(const char* context, const char* text);

// Remplace dans text le paramètre %1 (puis %2 au prochain appel…) par value, comme QString::arg.
std::string arg(std::string text, const std::string& value);

} // namespace img
