#pragma once

#include <QColor>
#include <QSGGeometry>
#include <QSGMaterial>
#include <QSGTexture>
#include <QVector3D>

namespace flipx {

// ===========================================================================
// Scene-graph materials for the page curl (RHI shaders, all backends except
// the software renderer). Shaders: :/flipx/shaders/pagecurl.{vert,frag}.qsb
// and :/flipx/shaders/shadow.{vert,frag}.qsb (compiled by qt_add_shaders).
// ===========================================================================

// The turning page. Vertex layout = CurlVertex (PageCurlEngine.h):
//   location 0: vec2 position, 1: vec2 uv, 2: vec3 normal, 3: float curl.
// Sampler bindings: 1 = front texture, 2 = back texture (sampled mirrored).
// Textures are not owned; the caller keeps them alive while the material uses them.
class PageCurlMaterial : public QSGMaterial {
public:
    struct Params {
        QColor paperColor = QColor(0xFB, 0xF8, 0xF1);
        QVector3D lightDirection = QVector3D(-0.25f, -0.35f, 1.0f); // toward the light, item space (y down)
        float backWash = 0.0f;         // 0 = real back page, 1 = plain paper
        float shadowStrength = 1.0f;   // scales ambient occlusion and crease darkening
        float highlightStrength = 0.35f;
        float flapOpacity = 1.0f;      // opacity of the lifted part (single-page fade)
        float spineShadow = 0.0f;      // gutter darkening at u = 0 (double-page mode)
        float spineWidth = 0.08f;      // gutter width as a fraction of the page width
        bool frontValid = true;        // false: draw paper instead of the front texture
        bool backValid = true;         // false: draw paper instead of the back texture

        friend bool operator==(const Params&, const Params&) = default;
    };

    PageCurlMaterial();

    QSGMaterialType* type() const override;
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode renderMode) const override;
    int compare(const QSGMaterial* other) const override;

    void setTextures(QSGTexture* front, QSGTexture* back);
    QSGTexture* frontTexture() const { return m_front; }
    QSGTexture* backTexture() const { return m_back; }

    void setParams(const Params& params) { m_params = params; }
    const Params& params() const { return m_params; }

    // Attribute set matching CurlVertex (stride 32).
    static const QSGGeometry::AttributeSet& attributes();

private:
    QSGTexture* m_front = nullptr;
    QSGTexture* m_back = nullptr;
    Params m_params;
};

// Soft shadows. Vertex layout = ShadowVertex: location 0 vec2 position,
// location 1 float alpha. Output = colour * alpha (premultiplied).
class ShadowMaterial : public QSGMaterial {
public:
    ShadowMaterial();

    QSGMaterialType* type() const override;
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode renderMode) const override;
    int compare(const QSGMaterial* other) const override;

    void setColor(const QColor& color) { m_color = color; }
    QColor color() const { return m_color; }

    // Attribute set matching ShadowVertex (stride 12).
    static const QSGGeometry::AttributeSet& attributes();

private:
    QColor m_color = QColor(20, 14, 8);
};

} // namespace flipx
