// Affichage du document par la carte graphique (OpenGL ou OpenGL ES) : le damier, puis les tuiles de l'image
// fusionnée en textures, puis les tracés de la vue (contour de sélection, forme du pinceau).
//
// GlView est posé sur CanvasWidget et le recouvre ; il ne reçoit pas la souris. C'est CanvasWidget qui
// décide quoi montrer (zoom, tuiles visibles) et qui garde l'affichage logiciel pour les machines sans
// carte graphique utilisable.
#pragma once

#include "canvaswidget.h"
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>

#include <array>
#include <memory>
#include <unordered_map>

class CanvasWidget;

class GlView : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    explicit GlView(CanvasWidget* canvas);
    ~GlView() override;

    // La carte graphique est-elle utilisable ? (essai fait une fois ; IMAGINE_SOFTWARE=1 force l'affichage logiciel)
    static bool available();
    // L'interface graphique utilisée, pour la boîte « A propos » : « OpenGL 4.6 » ou « OpenGL ES 3.2 », et la carte
    // (« OpenGL 4.6, AMD Radeon RX 7800 XT ») ; vide sans carte graphique
    static QString description();

    size_t textureCount() const { return textures_.size(); }
    // Contenu de la texture d'une tuile, avec un texel de bord de chaque côté
    static constexpr int kTextureSide = img::kTile + 2;
    // Une texture range pageTiles() × pageTiles() tuiles voisines, avec leurs bords : 1 pour les petites tailles de
    // Préférences › Performances › Taille de cache des tuiles, 2 pour les grandes. Lu une fois, au lancement
    static int pageTiles();
    static std::vector<uint8_t> borderedTile(const CanvasWidget::TileQuad& q);

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    struct Texture {
        struct Slot {
            uint64_t version = 0;
            uint64_t edges = 0; // bords repris des voisines
            bool filled = false;
        };
        GLuint id = 0;
        std::array<Slot, 4> tiles{};
        uint64_t frame = 0; // dernière image où elle a servi
    };
    void releaseResources();

    CanvasWidget* canvas_;
    std::unique_ptr<QOpenGLShaderProgram> tiles_, checker_, shadow_; // refaits avec le contexte
    QOpenGLBuffer vbo_;
    QOpenGLVertexArrayObject vao_;
    std::unordered_map<uint64_t, Texture> textures_;
    uint64_t frame_ = 0;
};
