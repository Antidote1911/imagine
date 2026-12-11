// Filtre › Rendu › Flamme…, Cadre photo… et Arbre… : boîtes de Photoshop (aperçu à gauche, onglets De base et
// Avancé), rendus de PhotoCraft (core/renderart.h).
#pragma once

class QWidget;
class Session;

bool runFlame(QWidget* parent, Session* session);
bool runPictureFrame(QWidget* parent, Session* session);
bool runTree(QWidget* parent, Session* session);
