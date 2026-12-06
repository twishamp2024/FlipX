#version 440
// FlipX soft shadow - vertex stage. Vertex layout = flipx::ShadowVertex.

layout(location = 0) in vec2 aPosition; // item space
layout(location = 1) in float aAlpha;   // shadow opacity at this vertex

layout(location = 0) out float vAlpha;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 color;
} ubuf;

void main()
{
    vAlpha = aAlpha;
    gl_Position = ubuf.qt_Matrix * vec4(aPosition, 0.0, 1.0);
}
