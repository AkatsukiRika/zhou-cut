#version 450
#include "video.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() {
    color = vec4(graded(uv), 1.0);
}
