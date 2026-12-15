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
	vec2 pos = corners[gl_VertexID];
	vPixelPos = pos;

	vec2 ndc = ((pos - uDisplayPos) / max(uDisplaySize, vec2(1.0))) * 2.0 - 1.0;
	ndc.y = -ndc.y; // Top-left UI coords -> OpenGL bottom-left ndc
	gl_Position = vec4(ndc, 0.0, 1.0);
}