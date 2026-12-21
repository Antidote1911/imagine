#pragma once

#include <QString>
#include <cstdint>
#include <functional>
#include <vector>

namespace img { class Document; }

namespace dicom {

// Les images se suivent de haut en bas dans la pile. L'annulation laisse le document
// intact et ne produit pas de message d'erreur.
bool read(const std::vector<uint8_t>& data, img::Document& doc, QString& error);
bool readFolder(const QString& path, img::Document& doc, QString& error, const std::function<bool(double)>& progress = {});

} // namespace dicom
