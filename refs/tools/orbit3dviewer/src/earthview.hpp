// earthview.hpp - OpenGL widget: textured Earth in space, CubeSat orbit trail.
//
// World frame = ECI (inertial frame I), unit = 1 Earth radius (6378.137 km).
// The Earth is drawn in its Earth-fixed frame rotated about Z by the Earth
// rotation angle (ERA), so Greenwich sits at angle ERA from X_I.
// Telemetry packets (cse --udp) give r_eci, v_eci and era.
#ifndef ORBIT3D_EARTHVIEW_HPP
#define ORBIT3D_EARTHVIEW_HPP

#include "udpreceiver.hpp"

#include <QElapsedTimer>
#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPoint>
#include <QString>
#include <QTimer>
#include <QVector3D>

#include <memory>
#include <vector>

class EarthView : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    // receiver may be null (no telemetry); it must outlive the view.
    EarthView(const QString& textureDir, UdpReceiver* receiver, QWidget* parent = nullptr);
    ~EarthView() override;

    void setEarthRotationAngle(double eraRad);       // rad
    void setSunDirection(const QVector3D& dirEci);    // need not be unit

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    std::unique_ptr<QOpenGLTexture> loadTexture(const QString& file, bool gray, int maxWidth);
    bool buildProgram(QOpenGLShaderProgram& p, const char* vert, const char* frag);
    void tick();
    void processPackets();
    void clearTrail();
    void computeCamera(QVector3D& eye, QVector3D& target, QVector3D& up) const;
    void drawOverlay();

    QString textureDir_;
    QString error_;          // shown on screen when set

    QOpenGLShaderProgram earthProg_, cloudProg_, atmoProg_, starProg_, lineProg_, solidProg_;
    QOpenGLVertexArrayObject vao_;          // sphere
    QOpenGLBuffer vbo_{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer ibo_{QOpenGLBuffer::IndexBuffer};
    int indexCount_ = 0;
    QOpenGLVertexArrayObject trailVao_;
    QOpenGLBuffer trailVbo_{QOpenGLBuffer::VertexBuffer};
    int trailVboCapacity_ = 0;              // in points

    std::unique_ptr<QOpenGLTexture> day_, night_, normal_, specular_, clouds_, stars_;

    // camera, Earth mode: orbits the Earth's centre, Z up
    float azimuthDeg_ = 40.0f;
    float elevationDeg_ = 20.0f;
    float distance_ = 3.5f;       // Earth radii from the centre
    // camera, follow mode: orbits the CubeSat in its local frame
    // (azimuth 0 = behind along the velocity, elevation 90 = straight above)
    bool follow_ = false;
    float followAzDeg_ = 0.0f;
    float followElDeg_ = 25.0f;
    float followDist_ = 0.08f;    // Earth radii from the CubeSat (~500 km)
    float fovDeg_ = 45.0f;
    QPoint lastMouse_;

    double era_ = 0.0;            // rad
    QVector3D sunDir_ = QVector3D(0.94f, -0.34f, 0.12f).normalized();   // not in telemetry yet

    bool spin_ = false;           // demo: spin the Earth (space bar), until packets arrive
    QTimer timer_;
    QElapsedTimer clock_;
    qint64 lastTickMs_ = 0;

    // telemetry
    UdpReceiver* rx_ = nullptr;
    std::vector<telemetry::AttitudePacket> pending_;
    bool haveSat_ = false;
    telemetry::AttitudePacket last_{};
    QVector3D satPos_, satVel_;   // Earth radii, m/s
    unsigned long long packets_ = 0, lost_ = 0;
    std::uint32_t lastSeq_ = 0;
    double rateHz_ = 0.0;
    unsigned long long rateCount_ = 0;
    qint64 rateStartMs_ = 0;
    qint64 lastPacketMs_ = -1;
    std::vector<QVector3D> trail_;   // ECI, Earth radii, one point per ~13 km
    bool trailDirty_ = false;
};

#endif  // ORBIT3D_EARTHVIEW_HPP
