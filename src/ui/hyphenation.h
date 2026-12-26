#pragma once
// Césure des mots (Paragraphe › Césure) : les règles de craft-proof, comme PhotoCraft, et les motifs français de TeX.
#include <QString>
#include <functional>
#include <string>
#include <vector>

namespace hyphenation {

// Points de coupe d'un paragraphe : les positions UTF-16 devant lesquelles un trait d'union peut finir la ligne, croissantes.
// language donne la langue (étiquette BCP 47, vide : l'anglais) du caractère à une position. Une langue sans règle : aucun point.
std::vector<int> points(const QString& text, const std::function<std::string(int)>& language);

// Un mot avec un trait d'union à chaque point (essais)
QString hyphenated(const QString& word, const std::string& language);

} // namespace hyphenation
