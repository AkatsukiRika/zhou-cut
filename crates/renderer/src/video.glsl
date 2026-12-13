// Vulkan 外部格式需要和 YCbCr 转换绑定的不可变组合采样器。
layout(binding = 0) uniform sampler2D source;
layout(push_constant) uniform Frame {
    vec2 grade;
    vec2 visible;
};
vec3 graded(vec2 uv) {
    vec3 rgb = textureLod(source, uv * visible, 0.0).rgb;
    return clamp(rgb * grade.x + grade.y, 0.0, 1.0);
}
