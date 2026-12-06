#include "animation/PageCurlMaterials.h"

#include "animation/PageCurlEngine.h"

#include <QMatrix4x4>
#include <QSGMaterialShader>

#include <cstddef>
#include <cstring>

namespace flipx {

namespace {

// ---------------------------------------------------------------------------
// Uniform buffer layouts (std140), mirrored from the GLSL blocks.
// ---------------------------------------------------------------------------
namespace curlub {
constexpr int kMatrix = 0;          // mat4
constexpr int kOpacity = 64;        // float
constexpr int kBackWash = 68;       // float
constexpr int kShadowStrength = 72; // float
constexpr int kHighlight = 76;      // float
constexpr int kPaperColor = 80;     // vec4
constexpr int kLightDir = 96;       // vec4
constexpr int kFlapOpacity = 112;   // float
constexpr int kSpineShadow = 116;   // float
constexpr int kSpineWidth = 120;    // float
constexpr int kFrontValid = 124;    // float
constexpr int kBackValid = 128;     // float
constexpr int kSize = 132;          // std140 block size as reflected by qsb (no tail padding)
} // namespace curlub

namespace shadowub {
constexpr int kMatrix = 0;   // mat4
constexpr int kOpacity = 64; // float
constexpr int kColor = 80;   // vec4
constexpr int kSize = 96;
} // namespace shadowub

inline void putFloat(QByteArray* buf, int offset, float value)
{
    std::memcpy(buf->data() + offset, &value, sizeof(float));
}

inline void putVec4(QByteArray* buf, int offset, float x, float y, float z, float w)
{
    const float v[4] = {x, y, z, w};
    std::memcpy(buf->data() + offset, v, sizeof(v));
}

inline void putMatrix(QByteArray* buf, int offset, const QMatrix4x4& m)
{
    std::memcpy(buf->data() + offset, m.constData(), 64);
}

// Premultiplied, opaque-blended pipeline shared by both materials.
void setPremultipliedPipeline(QSGMaterialShader::GraphicsPipelineState* ps)
{
    ps->blendEnable = true;
    ps->srcColor = QSGMaterialShader::GraphicsPipelineState::One;
    ps->dstColor = QSGMaterialShader::GraphicsPipelineState::OneMinusSrcAlpha;
    ps->separateBlendFactors = false;
    // The curl mesh shows both faces of the paper; never cull.
    ps->cullMode = QSGMaterialShader::GraphicsPipelineState::CullNone;
}

// ---------------------------------------------------------------------------
// Page curl shader
// ---------------------------------------------------------------------------
class PageCurlShader : public QSGMaterialShader {
public:
    PageCurlShader()
    {
        setShaderFileName(VertexStage, QStringLiteral(":/flipx/shaders/pagecurl.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/flipx/shaders/pagecurl.frag.qsb"));
        setFlag(UpdatesGraphicsPipelineState, true);
    }

    bool updateUniformData(RenderState& state, QSGMaterial* newMaterial, QSGMaterial* oldMaterial) override
    {
        Q_UNUSED(oldMaterial);
        QByteArray* buf = state.uniformData();
        Q_ASSERT(buf->size() >= curlub::kSize);
        const auto* mat = static_cast<PageCurlMaterial*>(newMaterial);
        const PageCurlMaterial::Params& p = mat->params();

        // The parameters change every frame during a turn and the block is
        // tiny, so it is always rewritten.
        putMatrix(buf, curlub::kMatrix, state.combinedMatrix());
        putFloat(buf, curlub::kOpacity, state.opacity());
        putFloat(buf, curlub::kBackWash, p.backWash);
        putFloat(buf, curlub::kShadowStrength, p.shadowStrength);
        putFloat(buf, curlub::kHighlight, p.highlightStrength);
        const QColor paper = p.paperColor.toRgb();
        putVec4(buf, curlub::kPaperColor, float(paper.redF()), float(paper.greenF()), float(paper.blueF()), 1.0f);
        putVec4(buf, curlub::kLightDir, p.lightDirection.x(), p.lightDirection.y(), p.lightDirection.z(), 0.0f);
        putFloat(buf, curlub::kFlapOpacity, p.flapOpacity);
        putFloat(buf, curlub::kSpineShadow, p.spineShadow);
        putFloat(buf, curlub::kSpineWidth, p.spineWidth);
        putFloat(buf, curlub::kFrontValid, p.frontValid ? 1.0f : 0.0f);
        putFloat(buf, curlub::kBackValid, p.backValid ? 1.0f : 0.0f);
        return true;
    }

    void updateSampledImage(RenderState& state, int binding, QSGTexture** texture, QSGMaterial* newMaterial,
                            QSGMaterial* oldMaterial) override
    {
        Q_UNUSED(oldMaterial);
        const auto* mat = static_cast<PageCurlMaterial*>(newMaterial);
        QSGTexture* t = binding == 1 ? mat->frontTexture() : (binding == 2 ? mat->backTexture() : nullptr);
        if (!t)
            return;
        // Linear + trilinear mipmaps: pages are often drawn smaller than the
        // rendered image (high-DPI rendering, mid-turn foreshortening).
        t->setFiltering(QSGTexture::Linear);
        t->setMipmapFiltering(QSGTexture::Linear);
        t->setHorizontalWrapMode(QSGTexture::ClampToEdge);
        t->setVerticalWrapMode(QSGTexture::ClampToEdge);
        t->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
        *texture = t;
    }

    bool updateGraphicsPipelineState(RenderState& state, GraphicsPipelineState* ps, QSGMaterial* newMaterial,
                                     QSGMaterial* oldMaterial) override
    {
        Q_UNUSED(state);
        Q_UNUSED(newMaterial);
        Q_UNUSED(oldMaterial);
        setPremultipliedPipeline(ps);
        return true;
    }
};

// ---------------------------------------------------------------------------
// Shadow shader
// ---------------------------------------------------------------------------
class ShadowShader : public QSGMaterialShader {
public:
    ShadowShader()
    {
        setShaderFileName(VertexStage, QStringLiteral(":/flipx/shaders/shadow.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/flipx/shaders/shadow.frag.qsb"));
        setFlag(UpdatesGraphicsPipelineState, true);
    }

    bool updateUniformData(RenderState& state, QSGMaterial* newMaterial, QSGMaterial* oldMaterial) override
    {
        Q_UNUSED(oldMaterial);
        QByteArray* buf = state.uniformData();
        Q_ASSERT(buf->size() >= shadowub::kSize);
        // 96 bytes: always rewritten, which is cheaper than tracking which
        // of the per-node values changed.
        putMatrix(buf, shadowub::kMatrix, state.combinedMatrix());
        putFloat(buf, shadowub::kOpacity, state.opacity());
        const QColor c = static_cast<ShadowMaterial*>(newMaterial)->color().toRgb();
        putVec4(buf, shadowub::kColor, float(c.redF()), float(c.greenF()), float(c.blueF()), float(c.alphaF()));
        return true;
    }

    bool updateGraphicsPipelineState(RenderState& state, GraphicsPipelineState* ps, QSGMaterial* newMaterial,
                                     QSGMaterial* oldMaterial) override
    {
        Q_UNUSED(state);
        Q_UNUSED(newMaterial);
        Q_UNUSED(oldMaterial);
        setPremultipliedPipeline(ps);
        return true;
    }
};

} // namespace

// ===========================================================================
// PageCurlMaterial
// ===========================================================================

PageCurlMaterial::PageCurlMaterial()
{
    // RequiresFullMatrix keeps the node out of the batch renderer's merged
    // batches, so the (only) non-batchable shader variant is used and the
    // vertex positions stay in item space.
    setFlag(Blending | RequiresFullMatrix, true);
}

QSGMaterialType* PageCurlMaterial::type() const
{
    static QSGMaterialType type;
    return &type;
}

QSGMaterialShader* PageCurlMaterial::createShader(QSGRendererInterface::RenderMode renderMode) const
{
    Q_UNUSED(renderMode);
    return new PageCurlShader;
}

int PageCurlMaterial::compare(const QSGMaterial* other) const
{
    const auto* o = static_cast<const PageCurlMaterial*>(other);
    if (m_front != o->m_front)
        return m_front < o->m_front ? -1 : 1;
    if (m_back != o->m_back)
        return m_back < o->m_back ? -1 : 1;
    if (!(m_params == o->m_params))
        return this < o ? -1 : 1;
    return 0;
}

void PageCurlMaterial::setTextures(QSGTexture* front, QSGTexture* back)
{
    m_front = front;
    m_back = back;
}

const QSGGeometry::AttributeSet& PageCurlMaterial::attributes()
{
    static_assert(sizeof(CurlVertex) == 32, "CurlVertex must be 8 tightly packed floats");
    static QSGGeometry::Attribute attrs[] = {
        QSGGeometry::Attribute::createWithAttributeType(0, 2, QSGGeometry::FloatType, QSGGeometry::PositionAttribute),
        QSGGeometry::Attribute::createWithAttributeType(1, 2, QSGGeometry::FloatType, QSGGeometry::TexCoordAttribute),
        QSGGeometry::Attribute::createWithAttributeType(2, 3, QSGGeometry::FloatType, QSGGeometry::TexCoord1Attribute),
        QSGGeometry::Attribute::createWithAttributeType(3, 1, QSGGeometry::FloatType, QSGGeometry::TexCoord2Attribute),
    };
    static QSGGeometry::AttributeSet set = {4, int(sizeof(CurlVertex)), attrs};
    return set;
}

// ===========================================================================
// ShadowMaterial
// ===========================================================================

ShadowMaterial::ShadowMaterial()
{
    setFlag(Blending | RequiresFullMatrix, true);
}

QSGMaterialType* ShadowMaterial::type() const
{
    static QSGMaterialType type;
    return &type;
}

QSGMaterialShader* ShadowMaterial::createShader(QSGRendererInterface::RenderMode renderMode) const
{
    Q_UNUSED(renderMode);
    return new ShadowShader;
}

int ShadowMaterial::compare(const QSGMaterial* other) const
{
    const auto* o = static_cast<const ShadowMaterial*>(other);
    if (m_color == o->m_color)
        return 0;
    return m_color.rgba() < o->m_color.rgba() ? -1 : 1;
}

const QSGGeometry::AttributeSet& ShadowMaterial::attributes()
{
    static_assert(sizeof(ShadowVertex) == 12, "ShadowVertex must be 3 tightly packed floats");
    static QSGGeometry::Attribute attrs[] = {
        QSGGeometry::Attribute::createWithAttributeType(0, 2, QSGGeometry::FloatType, QSGGeometry::PositionAttribute),
        QSGGeometry::Attribute::createWithAttributeType(1, 1, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
    };
    static QSGGeometry::AttributeSet set = {2, int(sizeof(ShadowVertex)), attrs};
    return set;
}

} // namespace flipx
