#pragma once

#include <optional>
#include <string_view>

namespace img {

// La valeur d'un calcul (« 1920/2 », « (30+15)*2 », « 2^3 »), aux priorités usuelles ; nullopt s'il est incomplet, impossible
// ou s'il n'a pas de valeur finie (PhotoCraft #2252). Le signe décimal est le point
std::optional<double> evaluateArithmetic(std::string_view text);

} // namespace img
