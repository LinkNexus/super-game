struct VertexIn {
    @location(0) corner: vec3<f32>, // per vertex: the unit cube
    @location(1) center: vec3<f32>, // per instance: the center of the cube
    @location(2) size: vec3<f32>,
    @location(3) color: vec4<f32>,
}

struct VertexOut {
    @builtin(position) position: vec4<f32>,
    @location(0) color: vec4<f32>,
}

struct Camera {
    view_proj: mat4x4<f32>,
}

@group(0) @binding(0) var<uniform> camera: Camera;

@vertex
fn vertex_main(
    in: VertexIn
) -> VertexOut {
    var out: VertexOut;
    let world = in.center + in.corner * in.size;

    out.position = camera.view_proj * vec4<f32>(world, 1.0);
    out.color = in.color;
    return out;
}

@fragment
fn fragment_main(
    in: VertexOut
) -> @location(0) vec4<f32> {
    return in.color;
}
