#version 450
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec4 inLocalHalf;
layout(location = 4) in vec4 inParams;
layout(location = 5) in vec4 inColor2;

layout(push_constant) uniform Push { vec2 extent; } pc;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 color;
layout(location = 2) out vec2 local;
layout(location = 3) out vec2 halfSize;
layout(location = 4) out vec4 params;
layout(location = 5) out vec4 color2;

void main() {
  uv = inUv;
  color = inColor;
  local = inLocalHalf.xy;
  halfSize = inLocalHalf.zw;
  params = inParams;
  color2 = inColor2;
  vec2 ndc = vec2(inPos.x / pc.extent.x * 2.0 - 1.0, inPos.y / pc.extent.y * 2.0 - 1.0);
  gl_Position = vec4(ndc, 0.0, 1.0);
}
