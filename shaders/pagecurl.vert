#version 440
// FlipX page curl - vertex stage.
// Vertex layout = flipx::CurlVertex (stride 32 bytes): the position is
// already deformed on the CPU (PageCurlEngine), so this stage only projects
// it and forwards the attributes the fragment stage shades with.

layout(location = 0) in vec2 aPosition;  // item space, deformed
layout(location = 1) in vec2 aUv;        // flat page texture coordinate
layout(location = 2) in vec3 aNormal;    // cylinder normal (z < 0: back faces viewer)
layout(location = 3) in float aCurl;     // d / (pi r): <0 flat front, 0..1 cylinder, >1 flat back

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out float vCurl;

// Must be identical in pagecurl.frag (one std140 block shared by both stages).
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float backWash;
    float shadowStrength;
    float highlightStrength;
    vec4 paperColor;
    vec4 lightDir;
    float flapOpacity;
    float spineShadow;
    float spineWidth;
    float frontValid;
    float backValid;
} ubuf;

void main()
{
    vUv = aUv;
    vNormal = aNormal;
    vCurl = aCurl;
    gl_Position = ubuf.qt_Matrix * vec4(aPosition, 0.0, 1.0);
}
