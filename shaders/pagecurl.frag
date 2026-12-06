#version 440
// FlipX page curl - fragment stage.
//
// Shading model (art-directed, tuned so that a flat page renders exactly like
// the static page images it replaces, which keeps the start and the end of a
// turn seamless):
//   * front side (normal.z >= 0) samples the front texture; the back side
//     samples the back texture mirrored, (1 - u, v), mixed with the paper
//     colour by backWash (single-page mode: mostly paper with the print
//     faintly showing through; double-page mode: the real next page);
//   * Lambert diffuse from the cylinder normal, normalised so a flat page
//     has a factor of exactly 1;
//   * a specular sheen along the crest, measured relative to a flat page so
//     flat areas get none;
//   * ambient occlusion on the flat front part near the fold (curl ~ 0) and
//     crease darkening on the back near the fold (curl ~ 1);
//   * gutter shading at the hinge (u = 0) in double-page mode;
//   * analytic anti-aliasing of the free page edges via fwidth();
//   * premultiplied alpha output.

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in float vCurl;

layout(location = 0) out vec4 fragColor;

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

layout(binding = 1) uniform sampler2D frontTex;
layout(binding = 2) uniform sampler2D backTex;

void main()
{
    vec3 n = vNormal;
    float len = length(n);
    n = len > 1e-4 ? n / len : vec3(0.0, 0.0, 1.0);
    bool backSide = n.z < 0.0;
    vec3 nv = backSide ? -n : n; // normal of the side facing the viewer

    // Sample both textures unconditionally (implicit LOD needs uniform
    // control flow), then select.
    vec3 front = texture(frontTex, vUv).rgb;
    vec3 back = texture(backTex, vec2(1.0 - vUv.x, vUv.y)).rgb;
    vec3 paper = ubuf.paperColor.rgb;
    front = mix(paper, front, ubuf.frontValid);
    back = mix(paper, back, ubuf.backValid);
    back = mix(back, paper, ubuf.backWash);
    vec3 base = backSide ? back : front;

    // Diffuse: exactly 1.0 for a flat page facing the viewer.
    vec3 L = normalize(ubuf.lightDir.xyz);
    float lambert = clamp(dot(nv, L) / max(L.z, 0.05), 0.0, 1.0);
    float diffuse = mix(0.5, 1.0, lambert);

    // Specular sheen relative to a flat page, plus a soft rim at the crest
    // (curl ~ 0.5, where the paper turns over).
    vec3 H = normalize(L + vec3(0.0, 0.0, 1.0));
    float flatSpec = pow(H.z, 24.0);
    float spec = max(pow(max(dot(nv, H), 0.0), 24.0) - flatSpec, 0.0) * 2.0;
    float crest = exp(-pow((vCurl - 0.5) / 0.16, 2.0));
    float highlight = ubuf.highlightStrength * (spec + 0.45 * crest);

    // Ambient occlusion where the page leaves the table and crease shading
    // where the paper bends back over itself.
    float ao = backSide ? 0.0 : exp(-pow((vCurl - 0.02) / 0.10, 2.0)) * 0.22;
    float crease = backSide ? exp(-pow((vCurl - 1.0) / 0.14, 2.0)) * 0.28 : 0.0;
    float occlusion = 1.0 - ubuf.shadowStrength * max(ao, crease);

    // Gutter shading near the hinge, same profile as the static spine shading.
    float g = clamp(vUv.x / max(ubuf.spineWidth, 1e-4), 0.0, 1.0);
    float gutter = 1.0 - ubuf.spineShadow * pow(1.0 - g, 2.2);

    vec3 color = base * diffuse * occlusion * gutter + vec3(highlight);
    color = clamp(color, 0.0, 1.0);

    // Anti-alias the free edges (u = 1, v = 0, v = 1); the hinge edge u = 0
    // always abuts the spine and stays hard.
    vec2 fw = max(fwidth(vUv), vec2(1e-6));
    float edge = smoothstep(0.0, fw.x, 1.0 - vUv.x)
               * smoothstep(0.0, fw.y, vUv.y)
               * smoothstep(0.0, fw.y, 1.0 - vUv.y);

    // The lifted part (curl > 0) can fade (single-page mode end of turn).
    float lifted = smoothstep(-0.02, 0.02, vCurl);
    float alpha = edge * mix(1.0, ubuf.flapOpacity, lifted) * ubuf.qt_Opacity;
    fragColor = vec4(color * alpha, alpha);
}
