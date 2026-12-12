// earthview.cpp - OpenGL widget that draws the textured Earth in space.
#include "earthview.hpp"

#include "sphere.hpp"

#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLPixelTransferOptions>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {

const float kPi = 3.14159265358979f;
const float kCloudRadius = 1.006f;   // ~38 km above the surface
const float kAtmoRadius  = 1.02f;    // ~130 km, glow shell
const float kMinDistance = 1.04f;
const float kMaxDistance = 60.0f;
const double kSpinRate   = 2.0 * 3.14159265358979 / 30.0;   // demo: one turn in 30 s

}  // namespace

EarthView::EarthView(const QString& textureDir, QWidget* parent)
    : QOpenGLWidget(parent), textureDir_(textureDir)
{
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240);
    connect(&timer_, &QTimer::timeout, this, &EarthView::tick);
    timer_.start(16);
    clock_.start();
}

EarthView::~EarthView()
{
    makeCurrent();
    day_.reset(); night_.reset(); normal_.reset();
    specular_.reset(); clouds_.reset(); stars_.reset();
    vbo_.destroy();
    ibo_.destroy();
    vao_.destroy();
    doneCurrent();
}

void EarthView::setEarthRotationAngle(double eraRad)
{
    era_ = eraRad;
    update();
}

void EarthView::setSunDirection(const QVector3D& dirEci)
{
    if (dirEci.lengthSquared() > 0.0f) sunDir_ = dirEci.normalized();
    update();
}

bool EarthView::buildProgram(QOpenGLShaderProgram& p, const char* vert, const char* frag)
{
    if (!p.addShaderFromSourceFile(QOpenGLShader::Vertex, vert) ||
        !p.addShaderFromSourceFile(QOpenGLShader::Fragment, frag) || !p.link()) {
        error_ += QStringLiteral("Shader %1 / %2 failed:\n%3\n").arg(vert, frag, p.log());
        return false;
    }
    return true;
}

// Loads an equirectangular map as is (row 0 = North at v = 0), with mipmaps.
// Maps wider than maxWidth (or the GPU limit) are scaled down first.
std::unique_ptr<QOpenGLTexture> EarthView::loadTexture(const QString& file, bool gray, int maxWidth)
{
    const QString path = textureDir_ + QLatin1Char('/') + file;
    QImageReader reader(path);
    reader.setAllocationLimit(1024);   // MB; 8k maps need more than Qt's 256 MB default
    QImage img = reader.read();
    if (img.isNull()) {
        error_ += QStringLiteral("Cannot load %1: %2\n").arg(path, reader.errorString());
        return nullptr;
    }
    if (img.width() > maxWidth)
        img = img.scaled(maxWidth, maxWidth / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(gray ? QImage::Format_Grayscale8 : QImage::Format_RGB888);

    auto tex = std::make_unique<QOpenGLTexture>(QOpenGLTexture::Target2D);
    tex->setSize(img.width(), img.height());
    tex->setFormat(gray ? QOpenGLTexture::R8_UNorm : QOpenGLTexture::RGB8_UNorm);
    tex->setMipLevels(tex->maximumMipLevels());
    const auto pixFmt = gray ? QOpenGLTexture::Red : QOpenGLTexture::RGB;
    tex->allocateStorage(pixFmt, QOpenGLTexture::UInt8);

    QOpenGLPixelTransferOptions opts;
    opts.setAlignment(1);
    opts.setRowLength(static_cast<int>(img.bytesPerLine()) / (gray ? 1 : 3));
    tex->setData(0, pixFmt, QOpenGLTexture::UInt8, img.constBits(), &opts);
    tex->generateMipMaps();

    tex->setMinMagFilters(QOpenGLTexture::LinearMipMapLinear, QOpenGLTexture::Linear);
    tex->setWrapMode(QOpenGLTexture::DirectionS, QOpenGLTexture::Repeat);
    tex->setWrapMode(QOpenGLTexture::DirectionT, QOpenGLTexture::ClampToEdge);
    if (tex->hasFeature(QOpenGLTexture::AnisotropicFiltering))
        tex->setMaximumAnisotropy(8.0f);
    return tex;
}

void EarthView::initializeGL()
{
    initializeOpenGLFunctions();

    buildProgram(earthProg_, ":/shaders/earth.vert", ":/shaders/earth.frag");
    buildProgram(cloudProg_, ":/shaders/earth.vert", ":/shaders/clouds.frag");
    buildProgram(atmoProg_,  ":/shaders/earth.vert", ":/shaders/atmosphere.frag");
    buildProgram(starProg_,  ":/shaders/stars.vert", ":/shaders/stars.frag");

    const SphereMesh mesh = makeUvSphere(256, 128);
    vao_.create();
    vao_.bind();
    vbo_.create();
    vbo_.bind();
    vbo_.allocate(mesh.vertices.data(), static_cast<int>(mesh.vertices.size() * sizeof(float)));
    ibo_.create();
    ibo_.bind();
    ibo_.allocate(mesh.indices.data(), static_cast<int>(mesh.indices.size() * sizeof(std::uint32_t)));
    indexCount_ = static_cast<int>(mesh.indices.size());
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
                          reinterpret_cast<const void*>(3 * sizeof(float)));
    vao_.release();

    GLint maxTex = 4096;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTex);
    const int earthMax = std::min<int>(8192, maxTex);
    const int starMax  = std::min<int>(4096, maxTex);   // background only: save GPU memory

    day_      = loadTexture("8k_earth_daymap.jpg", false, earthMax);
    night_    = loadTexture("8k_earth_nightmap.jpg", false, earthMax);
    normal_   = loadTexture("8k_earth_normal_map.png", false, earthMax);
    specular_ = loadTexture("8k_earth_specular_map.png", true, earthMax);
    clouds_   = loadTexture("8k_earth_clouds.jpg", true, earthMax);
    stars_    = loadTexture("8k_stars_milky_way.jpg", false, starMax);
}

void EarthView::resizeGL(int, int) {}

void EarthView::paintGL()
{
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!error_.isEmpty() || !day_ || !night_ || !normal_ || !specular_ || !clouds_ || !stars_) {
        drawOverlay();
        return;
    }

    const float aspect = height() > 0 ? float(width()) / float(height()) : 1.0f;
    const float az = azimuthDeg_ * kPi / 180.0f;
    const float el = elevationDeg_ * kPi / 180.0f;
    const QVector3D eye(distance_ * std::cos(el) * std::cos(az),
                        distance_ * std::cos(el) * std::sin(az),
                        distance_ * std::sin(el));
    QMatrix4x4 view;
    view.lookAt(eye, QVector3D(0, 0, 0), QVector3D(0, 0, 1));

    // Near plane follows the distance to the surface to keep depth precision.
    const float nearPlane = std::max(0.0005f, (distance_ - kAtmoRadius) * 0.5f);
    QMatrix4x4 proj;
    proj.perspective(fovDeg_, aspect, nearPlane, distance_ + 10.0f);

    QMatrix4x4 rot;   // ECI <- Earth-fixed
    rot.rotate(static_cast<float>(era_ * 180.0 / 3.14159265358979), 0.0f, 0.0f, 1.0f);
    const QMatrix3x3 rot3 = rot.toGenericMatrix<3, 3>();

    vao_.bind();

    // 1. Stars: rotation-only view, no depth.
    {
        QMatrix4x4 skyView = view;
        skyView.setColumn(3, QVector4D(0, 0, 0, 1));
        QMatrix4x4 skyProj;
        skyProj.perspective(fovDeg_, aspect, 0.1f, 10.0f);
        QMatrix4x4 skyModel;
        skyModel.scale(5.0f);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        starProg_.bind();
        starProg_.setUniformValue("uViewProj", skyProj * skyView * skyModel);
        starProg_.setUniformValue("uStars", 0);
        starProg_.setUniformValue("uBrightness", 0.55f);
        stars_->bind(0);
        glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    }

    const QMatrix4x4 viewProj = proj * view;

    // 2. Earth surface.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    earthProg_.bind();
    earthProg_.setUniformValue("uModel", rot);
    earthProg_.setUniformValue("uViewProj", viewProj);
    earthProg_.setUniformValue("uRot", rot3);
    earthProg_.setUniformValue("uSunDir", sunDir_);
    earthProg_.setUniformValue("uCamPos", eye);
    earthProg_.setUniformValue("uBump", 1.0f);
    earthProg_.setUniformValue("uDay", 0);
    earthProg_.setUniformValue("uNight", 1);
    earthProg_.setUniformValue("uNormal", 2);
    earthProg_.setUniformValue("uSpecular", 3);
    earthProg_.setUniformValue("uClouds", 4);
    day_->bind(0);
    night_->bind(1);
    normal_->bind(2);
    specular_->bind(3);
    clouds_->bind(4);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);

    // 3. Clouds: alpha-blended shell, no depth writes.
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDepthMask(GL_FALSE);
    {
        QMatrix4x4 model = rot;
        model.scale(kCloudRadius);
        cloudProg_.bind();
        cloudProg_.setUniformValue("uModel", model);
        cloudProg_.setUniformValue("uViewProj", viewProj);
        cloudProg_.setUniformValue("uRot", rot3);
        cloudProg_.setUniformValue("uSunDir", sunDir_);
        cloudProg_.setUniformValue("uOpacity", 0.9f);
        cloudProg_.setUniformValue("uClouds", 0);
        clouds_->bind(0);
        glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    }

    // 4. Atmosphere glow: additive.
    glBlendFunc(GL_ONE, GL_ONE);
    {
        QMatrix4x4 model = rot;
        model.scale(kAtmoRadius);
        atmoProg_.bind();
        atmoProg_.setUniformValue("uModel", model);
        atmoProg_.setUniformValue("uViewProj", viewProj);
        atmoProg_.setUniformValue("uRot", rot3);
        atmoProg_.setUniformValue("uSunDir", sunDir_);
        atmoProg_.setUniformValue("uCamPos", eye);
        atmoProg_.setUniformValue("uRadius", kAtmoRadius);
        glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    atmoProg_.release();
    vao_.release();

    drawOverlay();
}

void EarthView::drawOverlay()
{
    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing);
    if (!error_.isEmpty()) {
        p.setPen(QColor(255, 120, 120));
        p.drawText(rect().adjusted(12, 12, -12, -12), Qt::AlignLeft | Qt::AlignTop, error_);
        return;
    }
    p.setPen(QColor(220, 220, 220));
    const double eraDeg = std::fmod(era_ * 180.0 / 3.14159265358979 + 360.0, 360.0);
    const QString text = QStringLiteral(
        "ERA %1 deg   altitude %2 km\n"
        "Left drag: rotate   Wheel: zoom   Space: spin Earth (demo)   R: reset view")
        .arg(eraDeg, 0, 'f', 1)
        .arg((distance_ - 1.0) * 6378.137, 0, 'f', 0);
    p.drawText(rect().adjusted(10, 8, -10, -8), Qt::AlignLeft | Qt::AlignTop, text);
}

void EarthView::tick()
{
    const qint64 now = clock_.elapsed();
    const double dt = (now - lastTickMs_) / 1000.0;
    lastTickMs_ = now;
    if (spin_) {
        era_ = std::fmod(era_ + kSpinRate * dt, 2.0 * 3.14159265358979);
        update();
    }
}

void EarthView::mousePressEvent(QMouseEvent* e)
{
    lastMouse_ = e->position().toPoint();
}

void EarthView::mouseMoveEvent(QMouseEvent* e)
{
    if (!(e->buttons() & Qt::LeftButton)) return;
    const QPoint pos = e->position().toPoint();
    const QPoint d = pos - lastMouse_;
    lastMouse_ = pos;
    // Slower near the surface so the ground does not race under the cursor.
    const float k = 0.25f * std::min(1.0f, (distance_ - 1.0f) / 1.5f + 0.1f);
    azimuthDeg_ -= d.x() * k;
    elevationDeg_ = std::clamp(elevationDeg_ + d.y() * k, -89.0f, 89.0f);
    update();
}

void EarthView::wheelEvent(QWheelEvent* e)
{
    // Zoom on the altitude, so it stays smooth close to the surface.
    const float alt = distance_ - 1.0f;
    const float factor = std::pow(0.999f, static_cast<float>(e->angleDelta().y()));
    distance_ = std::clamp(1.0f + alt * factor, kMinDistance, kMaxDistance);
    update();
}

void EarthView::keyPressEvent(QKeyEvent* e)
{
    switch (e->key()) {
    case Qt::Key_Space:
        spin_ = !spin_;
        break;
    case Qt::Key_R:
        azimuthDeg_ = 40.0f;
        elevationDeg_ = 20.0f;
        distance_ = 3.5f;
        break;
    default:
        QOpenGLWidget::keyPressEvent(e);
        return;
    }
    update();
}
