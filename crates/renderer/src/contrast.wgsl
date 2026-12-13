@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var<uniform> contrast: f32;

@vertex
fn vertex(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
    let corners = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
    return vec4f(corners[index], 0, 1);
}

@fragment
fn fragment(@builtin(position) position: vec4f) -> @location(0) vec4f {
    let pixel = textureLoad(source, vec2i(position.xy), 0);
    let rgb = (pixel.rgb - 0.5) * contrast + 0.5;
    return vec4f(saturate(rgb), pixel.a);
}
