#version 440

layout(location = 0) out vec4 fragment_color;

layout(std140, binding = 0) uniform Uniforms {
  vec4 rows[3];
  vec4 size;
};

layout(binding = 1) uniform sampler2D image;
layout(binding = 2) uniform sampler2D table;

const float TABLE_SIZE = 1024.0;

vec3 decode(vec3 value) {
  return mix(value / 12.92, pow((value + 0.055) / 1.055, vec3(2.4)),
    step(vec3(0.04045), value));
}

float look_up(float intensity) {
  return (pow(intensity, 1.0 / 3.0) * (TABLE_SIZE - 1.0) + 0.5) / TABLE_SIZE;
}

void main() {
  vec4 color = textureLod(image, gl_FragCoord.xy / size.xy, 0.0);
  vec3 intensity =
    decode(clamp(color.rgb / max(color.a, 1.0e-6), 0.0, 1.0));
  vec3 display = clamp(vec3(dot(rows[0].xyz, intensity),
    dot(rows[1].xyz, intensity), dot(rows[2].xyz, intensity)), 0.0, 1.0);
  vec3 encoded = vec3(
    textureLod(table, vec2(look_up(display.r), 0.5), 0.0).r,
    textureLod(table, vec2(look_up(display.g), 0.5), 0.0).g,
    textureLod(table, vec2(look_up(display.b), 0.5), 0.0).b);
  fragment_color = vec4(encoded * color.a, color.a);
}
