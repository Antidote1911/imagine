// Navigation, mesures et rendu de détail du filtre de développement RAW.
#pragma once

#include "core/cameraraw.h"
#include "core/layer.h"
#include "core/mask.h"
#include "core/nativepixels.h"

#include <QFutureWatcher>
#include <QImage>
#include <QTimer>
#include <QWidget>

class CameraRawDialog;
class CameraRawHistogram;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QVBoxLayout;
class Session;

class CameraRawPreview : public QWidget
{
    Q_OBJECT
  public:
    CameraRawPreview(CameraRawDialog* dialog, Session* session, QHBoxLayout* tools, QVBoxLayout* side);
    void develop(const img::CameraRaw& settings, bool before);
    const QImage& image() const { return proxyImage_.rgb; }
    const std::vector<float>& original() const { return proxy_; }
    void diagnostic(int side);
    void setGamma(float gamma)
    {
        gamma_ = gamma;
        toned_.clear();
    }
    void setRaw(const img::RawCurve& curve) // la photo RAW qu'on ouvre, et non le filtre
    {
        curve_ = curve;
        raw_ = true;
        toned_.clear();
    }
    int toneRuns() const { return toneRuns_; } // développements de la lumière et des tons, pour les essais
    double zoom() const;
    bool refined() const { return !detail_.rgb.isNull(); }
    int screenRuns() const { return screenRuns_; } // développements à la taille de l'écran, pour les essais
    int probes() const { return int(points_.size()); }

  protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    bool event(QEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

  private:
    friend class CameraRawHistogram;
    struct Frame {
        QImage rgb, clipping;
    };
    static Frame frame(const std::vector<float>& px, QSize size, const std::shared_ptr<const img::ColorTransform>& toScreen);
    void refine();
    void refresh();
    void readings();
    void setZoom(double value, QPointF anchor);
    void setCenter(QPointF center);
    QRectF target() const;
    QPointF source(QPointF pos) const;
    QPointF screen(QPointF pos) const;
    QString readout(QPointF pos) const;
    void toggleClip(int side);
    enum Tool { Loupe, Main, Pipette };
    enum Drag { Aucun, Pan, Zoom, Zone, Sonde };
    Tool tool_ = Loupe;
    Drag drag_ = Aucun;
    bool space_ = false, shadows_ = false, highlights_ = false, lab_ = false;
    int diagnostic_ = 0, moving_ = -1;
    QPointF start_, last_, center_, hover_{-1, -1};
    std::vector<QPointF> points_;
    double scale_ = 0, startScale_ = 0;
    CameraRawDialog* dialog_;
    CameraRawHistogram* histogram_;
    QComboBox* zooms_;
    QLabel* values_;
    img::Plane plane_;
    img::Mask selection_;
    img::Rect bounds_;
    QSize size_, proxySize_;
    std::vector<float> proxy_, developed_;
    std::vector<float> toned_; // l'aperçu après la lumière et les tons, tant que leurs réglages ne changent pas
    img::CameraRaw tonedFor_;
    int toneRuns_ = 0;
    std::shared_ptr<const img::ColorTransform> toScreen_, toLab_;
    Frame proxyImage_, screen_, detail_; // copie rapide, taille de l'écran, taille réelle
    const Frame& shown() const { return refined() ? detail_ : screen_.rgb.isNull() ? proxyImage_ : screen_; }
    int screenRuns_ = 0;
    QImage overlay_;
    bool floating_, failed_ = false;
    float gamma_ = 0;
    img::RawCurve curve_;
    bool raw_ = false;
    img::CameraRaw settings_;
    QFutureWatcher<Frame> watcher_;
    QTimer delay_;
    quint64 generation_ = 0, running_ = 0;
};
