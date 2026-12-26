// Réglages communs aux exports de calques, de compositions et de plans de travail en fichiers séparés.
#pragma once

#include <QString>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QImage;
namespace img { class Document; }
namespace imageio { struct WriteOptions; }

namespace fileexport {

struct Options {
    bool transparency = true, interlaced = false; // PNG-8
    bool transparency24 = true, interlaced24 = false; // PNG-24
    int tgaBits = 32; // 24 sur fond blanc, 32 avec la transparence
    int bmpBits = 24; // 24 sur fond blanc, 32 avec la transparence
};

class FormatFields {
public:
    FormatFields(QFormLayout* form, const QString& key, const QString& prefix);
    Options save() const;
    QComboBox* type;
    QCheckBox* icc;

private:
    QString key_;
    QComboBox *bits_, *bmpBits_;
    QCheckBox *transparency_, *interlaced_, *transparency24_, *interlaced24_;
};

// Les deux types de PNG partagent l'extension .png, y compris pour le calcul des noms de compositions.
QString suffix(const QString& format);
bool write(const img::Document& doc, QImage image, const QString& path, const QString& format,
           imageio::WriteOptions settings, const Options& options, QString* error);

} // namespace fileexport
