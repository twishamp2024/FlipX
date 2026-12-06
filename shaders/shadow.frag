#version 440
// FlipX soft shadow - fragment stage. The alpha is interpolated linearly
// across each (clipped) polygon; the CPU side (PageCurlEngine) shapes the
// falloff with several bands. Output is premultiplied.

layout(location = 0) in float vAlpha;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 color;
} ubuf;

void main()
{
    float a = clamp(vAlpha, 0.0, 1.0) * ubuf.color.a * ubuf.qt_Opacity;
    fragColor = vec4(ubuf.color.rgb * a, a);
}
