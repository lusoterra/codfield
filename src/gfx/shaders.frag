#version 450
layout(set = 0, binding = 0) uniform sampler2D tex;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;
layout(location = 2) in vec2 local;
layout(location = 3) in vec2 halfSize;
layout(location = 4) in vec4 params;
layout(location = 5) in vec4 color2;

layout(location = 0) out vec4 outColor;

float sdRoundBox(vec2 p, vec2 b, float r) {
  r = min(r, min(b.x, b.y));
  vec2 q = abs(p) - b + r;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
  if (params.x < 0.5) {
    outColor = texture(tex, uv) * color;
  } else if (params.x < 1.5) {
    float d = sdRoundBox(local, halfSize, params.y);
    // Pixel coverage: a one-physical-pixel wide transition centred on the edge. An edge
    // that lies on a pixel boundary gets full coverage inside and none outside, so flat
    // edges and pixel-aligned text stay crisp, while fractional edges get exact AA.
    float aa = max(fwidth(d), 0.0001);
    float outer = clamp(0.5 - d / aa, 0.0, 1.0);
    vec3 rgb = color.rgb;
    float alpha = color.a * outer;
    if (params.z > 0.0) {
      float inner = clamp(0.5 - (d + params.z) / aa, 0.0, 1.0);
      float t = clamp(inner / max(outer, 0.0001), 0.0, 1.0);
      rgb = mix(color2.rgb, color.rgb, t);
      alpha = mix(color2.a, color.a, t) * outer;
    }
    outColor = vec4(rgb, alpha);
  } else if (params.x < 2.5) {
    float d = sdRoundBox(local, halfSize, params.y);
    float s = max(params.w, 0.5);
    float a = 1.0 - smoothstep(-s, s, d);
    outColor = vec4(color.rgb, color.a * a);
  } else if (params.x < 3.5) {
    // Text: glyph coverage is linear-light area coverage, but blending here
    // happens between sRGB-encoded colors. Gamma-lifting the coverage
    // approximates linear blending and keeps stems at browser weight
    // instead of looking thin and washed out. The contrast steepening
    // around 0.5 then narrows the ramp left by mip prefiltering plus
    // bilinear sampling back to about one pixel, without moving the
    // 0.5 crossing that sets stem weight.
    float c = texture(tex, uv).r;
    float a = pow(clamp(c, 0.0, 1.0), 0.5);
    a = clamp((a - 0.5) * 1.6 + 0.5, 0.0, 1.0);
    outColor = vec4(color.rgb, color.a * a);
  } else {
    // Text, 1:1 light-hinted comparison mode: raw coverage as alpha, no
    // mask gamma and no steepening (exactly what SDL_ttf-style rendering
    // would composite in sRGB space).
    float c = texture(tex, uv).r;
    outColor = vec4(color.rgb, color.a * c);
  }
}
