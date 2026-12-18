// Paint.NET (.pdn), en lecture seule (PhotoCraft crates/io/src/pdn.rs et craft-pdn). Seule la disposition PDN3 : la
// signature « PDN3 », un en-tête XML (sauté), un flux de sérialisation binaire .NET (MS-NRBF) qui contient un
// PaintDotNet.Document et ses calques de pixels, puis un bloc de pixels par surface, en morceaux numérotés chacun gzip
// ou brut. Lecture : calques de pixels BVRA 8 bits à la taille du canevas, noms, visibilité, opacité et modes de
// Paint.NET ; aucun type .NET n'est créé ni exécuté.
#pragma once

#include "document.h"

#include <cstdint>
#include <string>
#include <vector>

namespace img {

bool isPdn(const std::vector<uint8_t>& bytes); // par la signature « PDN3 »
// Lit un document Paint.NET ; warnings : ce que le portage ne reproduit pas
bool readPdn(const std::vector<uint8_t>& bytes, Document& doc, std::string& error, std::vector<std::string>* warnings = nullptr);

} // namespace img
