//! #version 330 core
// Desktop (#version 330 core) or WebGL 2 (#version 300 es) header is prepended by BlockCanvasRenderer.cpp
uniform vec4 uQuadRect;
uniform vec2 uDisplayPos;
uniform vec2 uDisplaySize;

out vec2 vPixelPos;

void main()
{
    vec2 corners[4] = vec2[4](
        vec2(uQuadRect.x, uQuadRect.y),
        vec2(uQuadRect.z, uQuadRect.y),
        vec2(uQuadRect.x, uQuadRect.w),
        vec2(uQuadRect.z, uQuadRect.w)
    );
    vec2 pixelPos = corners[gl_VertexID];
    vPixelPos = pixelPos;

    vec2 normalizedDevicePos = ((pixelPos - uDisplayPos) / max(uDisplaySize, vec2(1.0))) * 2.0 - 1.0;
    normalizedDevicePos.y = -normalizedDevicePos.y; // Top-left UI coords -> OpenGL bottom-left NDC
    gl_Position = vec4(normalizedDevicePos, 0.0, 1.0);
}