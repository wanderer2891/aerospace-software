// earthview.hpp - OpenGL widget that draws the textured Earth in space.
//
// World frame = ECI (inertial frame I), unit = 1 Earth radius (6378.137 km).
// The Earth is drawn in its Earth-fixed frame rotated about Z by the Earth
// rotation angle (ERA), so Greenwich sits at angle ERA from X_I.
#ifndef ORBIT3D_EARTHVIEW_HPP
#define ORBIT3D_EARTHVIEW_HPP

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

class EarthView : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    explicit EarthView(const QString& textureDir, QWidget* parent = nullptr);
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
    void drawOverlay();

    QString textureDir_;
    QString error_;          // shown on screen when set

    QOpenGLShaderProgram earthProg_, cloudProg_, atmoProg_, starProg_;
    QOpenGLVertexArrayObject vao_;
    QOpenGLBuffer vbo_{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer ibo_{QOpenGLBuffer::IndexBuffer};
    int indexCount_ = 0;

    std::unique_ptr<QOpenGLTexture> day_, night_, normal_, specular_, clouds_, stars_;

    // camera: orbits the Earth's centre, Z up
    float azimuthDeg_ = 40.0f;
    float elevationDeg_ = 20.0f;
    float distance_ = 3.5f;       // Earth radii from the centre
    float fovDeg_ = 45.0f;
    QPoint lastMouse_;

    double era_ = 0.0;            // rad
    QVector3D sunDir_ = QVector3D(0.94f, -0.34f, 0.12f).normalized();   // until telemetry provides it

    bool spin_ = false;           // demo: spin the Earth (space bar)
    QTimer timer_;
    QElapsedTimer clock_;
    qint64 lastTickMs_ = 0;
};

#endif  // ORBIT3D_EARTHVIEW_HPP
