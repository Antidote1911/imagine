// Calque › Lier par propriété : le choix de ce que partagent des calques liés (core/propertylink.h).
#pragma once

#include <QDialog>
#include <QString>

#include <cstdint>
#include <vector>

class QCheckBox;
class QPushButton;
class Session;

class PropertyLinkDialog : public QDialog {
    Q_OBJECT
public:
    enum Result { Link = Accepted, LeaveLink = 2, UnlinkAll };
    PropertyLinkDialog(const Session& session, QWidget* parent);
    uint16_t parts() const; // les propriétés cochées

    static QString names(uint16_t parts); // « Mode de fusion, Style de calque »

private:
    struct Row {
        QCheckBox* box;
        uint16_t part;
    };
    std::vector<Row> rows_;
    QPushButton* ok_ = nullptr;
};
