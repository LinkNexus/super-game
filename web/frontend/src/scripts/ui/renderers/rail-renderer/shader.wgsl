fn rotate_yaw(v: vec3<f32>, yaw: f32) -> vec3<f32> {
    let c = cos(yaw);
    let s = sin(yaw);

    let rotation = mat3x3<f32>(
        vec3<f32>(c, 0.0, s),
        vec3<f32>(0.0, 1.0, 0.0),
        vec3<f32>(-s, 0.0, c),
    );

    return rotation * v;
}

struct Camera {
    view_proj: mat4x4<f32>,
}

struct VertexIn {
    @location(0) corner: vec3<f32>, // per vertex: the unit cube
    @location(1) center: vec3<f32>, // per instance: the center of the cube
    @location(2) size: vec3<f32>,
    @location(3) color: vec4<f32>,
    @location(4) yaw: f32,
}

struct VertexOut {
    @builtin(position) position: vec4<f32>,
    @location(0) color: vec4<f32>,
}

@group(0) @binding(0) var<uniform> camera: Camera;

@vertex
fn vertex_main(
    in: VertexIn
) -> VertexOut {
    var out: VertexOut;
    let world = in.center + rotate_yaw(in.corner, in.yaw) * in.size;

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

struct MeshVertexIn {
    @location(0) position: vec3<f32>,
    @location(1) normal: vec3<f32>,
    @location(2) vertex_color: vec3<f32>,
    @location(3) accent: f32,
    @location(4) center: vec3<f32>,
    @location(5) size: vec3<f32>,
    @location(6) instance_color: vec4<f32>,
    @location(7) yaw: f32,
}

struct MeshVertexOut {
    @builtin(position) position: vec4<f32>,
    @location(0) normal: vec3<f32>,
    @location(1) color: vec3<f32>,
}

@vertex
fn mesh_vertex(in: MeshVertexIn) -> MeshVertexOut {
    var out: MeshVertexOut;

    let world = in.center + rotate_yaw(in.position, in.yaw) * in.size;

    out.position = camera.view_proj * vec4<f32>(world, 1.0);

    out.normal = rotate_yaw(in.normal, in.yaw);

    out.color = mix(
        in.vertex_color,
        in.instance_color.rgb,
        in.accent
    );

    return out;
}

const AMBIENT: f32 = 0.3;
const LIGHT_DIR = normalize(vec3<f32>(0.4, -1.0, 0.6));
@fragment
fn mesh_fragment(in: MeshVertexOut) -> @location(0) vec4<f32> {
    let diffuse = max(dot(normalize(in.normal), -LIGHT_DIR), 0.0);

    let light = AMBIENT + (1.0 - AMBIENT) * diffuse;

    return vec4<f32>(in.color * light, 1.0);
}
