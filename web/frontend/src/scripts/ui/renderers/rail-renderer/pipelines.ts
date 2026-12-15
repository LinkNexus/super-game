import { Instances } from "./instances";
import shaderSource from "./shader.wgsl?raw";

const ALPHA_BLEND: GPUBlendState = {
  color: {
    srcFactor: "src-alpha",
    dstFactor: "one-minus-src-alpha",
  },
  alpha: {
    srcFactor: "one",
    dstFactor: "one-minus-src-alpha",
  },
};

const DEPTH_FORMAT: GPUTextureFormat = "depth24plus";

function unitCubeVertices(): Array<number> {
  const h = {
    x: 0.5,
    y: 0.5,
    z: 0.5,
  };

  const faces = [
    [0, 4, 6, 2], // -x
    [1, 3, 7, 5], // +x
    [0, 1, 5, 4], // -y
    [2, 6, 7, 3], // +y
    [0, 2, 3, 1], // -z
    [4, 5, 7, 6], // +z
  ];
  const corners = [0, 1, 2, 0, 2, 3];

  return faces.flatMap((face) =>
    corners.flatMap((c) => {
      const idx = face[c]!;
      return [idx & 1 ? h.x : -h.x, idx & 2 ? h.y : -h.y, idx & 4 ? h.z : -h.z];
    }),
  );
}

const UNIT_CUBE_VERTICES = unitCubeVertices();

/// The shader, its layout and the three pipelines: opaque cubes (bullets,
/// stars), blended cubes without depth writes (aim lines, impact markers),
/// and the lit models.
export class Pipelines {
  static readonly UNIT_CUBE_VERTEX_COUNT = UNIT_CUBE_VERTICES.length / 3; // (3d space)
  static readonly DEPTH_FORMAT = DEPTH_FORMAT;

  readonly bindGroupLayout: GPUBindGroupLayout;
  readonly cube: GPURenderPipeline;
  readonly overlay: GPURenderPipeline;
  readonly mesh: GPURenderPipeline;
  readonly cubeVertexBuffer: GPUBuffer;

  private readonly layout: GPUPipelineLayout;
  private readonly shaderModule: GPUShaderModule;

  constructor(
    private readonly device: GPUDevice,
    private readonly format: GPUTextureFormat,
  ) {
    this.bindGroupLayout = device.createBindGroupLayout({
      entries: [
        {
          binding: 0,
          visibility: GPUShaderStage.VERTEX,
          buffer: { type: "uniform" },
        },
      ],
    });

    this.layout = device.createPipelineLayout({
      bindGroupLayouts: [this.bindGroupLayout],
    });

    this.shaderModule = device.createShaderModule({
      code: shaderSource,
    });

    this.cube = this.createCubePipeline(false);
    this.overlay = this.createCubePipeline(true);
    this.mesh = this.createMeshPipeline();

    const vertexData = new Float32Array(UNIT_CUBE_VERTICES);
    this.cubeVertexBuffer = device.createBuffer({
      size: vertexData.byteLength,
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    });
    device.queue.writeBuffer(this.cubeVertexBuffer, 0, vertexData);
  }

  private createCubePipeline(overlay: boolean) {
    return this.device.createRenderPipeline({
      layout: this.layout,
      vertex: {
        module: this.shaderModule,
        entryPoint: "vertex_main",
        buffers: [
          {
            arrayStride: 3 * 4,
            attributes: [
              {
                shaderLocation: 0,
                offset: 0,
                format: "float32x3",
              },
            ],
          },
          {
            arrayStride: Instances.FLOATS_PER_INSTANCE * 4,
            stepMode: "instance",
            attributes: [
              { shaderLocation: 1, offset: 0, format: "float32x3" }, // position
              { shaderLocation: 2, offset: 3 * 4, format: "float32x3" }, // size
              { shaderLocation: 3, offset: 6 * 4, format: "float32x4" }, // color
              { shaderLocation: 4, offset: 10 * 4, format: "float32" }, // yaw
            ],
          },
        ],
      },
      fragment: {
        module: this.shaderModule,
        entryPoint: "fragment_main",
        targets: [
          {
            format: this.format,
            blend: overlay ? ALPHA_BLEND : undefined,
          },
        ],
      },
      primitive: {
        topology: "triangle-list",
      },
      depthStencil: {
        format: DEPTH_FORMAT,
        depthWriteEnabled: !overlay,
        depthCompare: "less",
      },
    });
  }

  private createMeshPipeline() {
    return this.device.createRenderPipeline({
      layout: this.layout,

      vertex: {
        module: this.shaderModule,
        entryPoint: "mesh_vertex",
        buffers: [
          {
            arrayStride: 10 * 4,
            attributes: [
              { shaderLocation: 0, offset: 0, format: "float32x3" },
              { shaderLocation: 1, offset: 3 * 4, format: "float32x3" },
              { shaderLocation: 2, offset: 6 * 4, format: "float32x3" },
              { shaderLocation: 3, offset: 9 * 4, format: "float32" },
            ],
          },
          {
            arrayStride: Instances.FLOATS_PER_INSTANCE * 4,
            stepMode: "instance",
            attributes: [
              { shaderLocation: 4, offset: 0, format: "float32x3" },
              { shaderLocation: 5, offset: 3 * 4, format: "float32x3" },
              { shaderLocation: 6, offset: 6 * 4, format: "float32x4" },
              { shaderLocation: 7, offset: 10 * 4, format: "float32" },
            ],
          },
        ],
      },

      fragment: {
        module: this.shaderModule,
        entryPoint: "mesh_fragment",
        targets: [{ format: this.format }],
      },

      primitive: {
        topology: "triangle-list",
        frontFace: "ccw",
        cullMode: "back",
      },

      depthStencil: {
        format: DEPTH_FORMAT,
        depthWriteEnabled: true,
        depthCompare: "less",
      },
    });
  }
}
