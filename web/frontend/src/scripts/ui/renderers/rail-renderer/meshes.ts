import type { Vec3 } from "@wasm/supergame-web-sim.mjs";

type ParsedGlb = {
  json: GltfJson;
  bin: Uint8Array<ArrayBuffer>;
};

function parseGlb(buffer: ArrayBuffer): ParsedGlb {
  const view = new DataView(buffer);

  const MAGIC = 0x46546c67;
  const JSON_CHUNK_TYPE = 0x4e4f534a;
  const BIN_CHUNK_TYPE = 0x004e4942;

  if (buffer.byteLength < 20) {
    throw Error("Invalid GLB file: too short");
  }

  const magic = view.getUint32(0, true);
  const version = view.getUint32(4, true);
  const length = view.getUint32(8, true);

  if (magic !== MAGIC) {
    throw Error("Invalid GLB file: incorrect magic number");
  }

  if (version !== 2) {
    throw Error("Invalid GLB file: unsupported version");
  }

  if (length !== buffer.byteLength) {
    throw Error("Invalid GLB file: length mismatch");
  }

  const jsonChunkLength = view.getUint32(12, true);
  const jsonChunkType = view.getUint32(16, true);

  if (jsonChunkType !== JSON_CHUNK_TYPE) {
    throw Error("Invalid GLB file: first chunk is not JSON");
  }

  const jsonChunkStart = 20;
  const jsonChunkEnd = jsonChunkStart + jsonChunkLength;

  if (jsonChunkEnd + 8 > buffer.byteLength) {
    throw Error("Invalid GLB file: JSON chunk length exceeds buffer size");
  }

  const jsonChunkData = new Uint8Array(buffer, jsonChunkStart, jsonChunkLength);
  const jsonText = new TextDecoder().decode(jsonChunkData);
  const json = JSON.parse(jsonText);

  const binChunkLength = view.getUint32(jsonChunkEnd, true);
  const binChunkType = view.getUint32(jsonChunkEnd + 4, true);

  if (binChunkType !== BIN_CHUNK_TYPE) {
    throw Error("Invalid GLB file: second chunk is not BIN");
  }

  const binChunkStart = jsonChunkEnd + 8;

  if (binChunkStart + binChunkLength !== buffer.byteLength) {
    throw Error("Invalid GLB file: BIN chunk length mismatch");
  }

  const bin = new Uint8Array(buffer, binChunkStart, binChunkLength);

  return { json, bin };
}

type GltfAccessor = {
  bufferView?: number;
  byteOffset?: number;
  componentType: number;
  type: string;
  count: number;
  normalized?: boolean;
  sparse?: unknown;
};

type GltfBufferView = {
  buffer: number;
  byteOffset?: number;
  byteLength: number;
  byteStride?: number;
};

type GltfMaterial = {
  name?: string;
  pbrMetallicRoughness?: {
    baseColorFactor?: number[];
  };
};

type GltfPrimitive = {
  attributes: {
    POSITION: number;
    NORMAL: number;
  };
  indices?: number;
  material?: number;
  mode?: number;
};

type GltfJson = {
  meshes: {
    primitives: GltfPrimitive[];
  }[];

  accessors: (GltfAccessor & {
    min?: number[];
    max?: number[];
  })[];

  bufferViews: GltfBufferView[];

  materials: GltfMaterial[];
};

type AccessorLayout = {
  Constructor: typeof Float32Array | typeof Uint16Array | typeof Uint32Array;
  components: number;
  bytesPerComponent: number;
};

function readAccessor(
  json: GltfJson,
  bin: NonNullable<ParsedGlb["bin"]>,
  index: number,
) {
  const accessor = json.accessors[index];

  if (!accessor) {
    throw new Error(`Accessor at index ${index} not found`);
  }

  if (accessor.bufferView === undefined) {
    throw new Error(`Accessor at index ${index} has no bufferView`);
  }

  const bufferView = json.bufferViews[accessor.bufferView];

  if (!bufferView) {
    throw new Error(`BufferView at index ${accessor.bufferView} not found`);
  }

  if (bufferView.buffer !== 0) {
    throw new Error(
      `BufferView at index ${accessor.bufferView} does not reference the binary buffer`,
    );
  }

  if (accessor.normalized || accessor.sparse) {
    throw new Error(
      `Accessor at index ${index} is normalized or sparse, which is not supported`,
    );
  }

  let layout: AccessorLayout;

  if (accessor.componentType === 5126 && accessor.type === "VEC3") {
    layout = {
      Constructor: Float32Array,
      components: 3,
      bytesPerComponent: 4,
    };
  } else if (accessor.componentType === 5123 && accessor.type === "SCALAR") {
    layout = {
      Constructor: Uint16Array,
      components: 1,
      bytesPerComponent: 2,
    };
  } else if (accessor.componentType === 5125 && accessor.type === "SCALAR") {
    layout = {
      Constructor: Uint32Array,
      components: 1,
      bytesPerComponent: 4,
    };
  } else {
    throw new Error(
      `Unsupported accessor at index ${index}: componentType=${accessor.componentType}, type=${accessor.type}`,
    );
  }

  if (
    bufferView.byteStride !== undefined &&
    bufferView.byteStride !== layout.bytesPerComponent * layout.components
  )
    throw new Error(
      `BufferView at index ${accessor.bufferView} has unsupported byteStride ${bufferView.byteStride}`,
    );

  const offset = (bufferView.byteOffset || 0) + (accessor.byteOffset || 0);
  const elementCount = accessor.count * layout.components;
  const byteLength = elementCount * layout.bytesPerComponent;

  if (
    offset + byteLength >
    (bufferView.byteOffset || 0) + bufferView.byteLength
  )
    throw new Error("Accessor exceeds bufferView bounds");

  if (offset + byteLength > bin.byteLength)
    throw new Error("Accessor exceeds binary buffer bounds");

  const absoluteOffset = bin.byteOffset + offset;
  if (absoluteOffset % layout.bytesPerComponent !== 0)
    throw new Error("Accessor byte offset is not aligned to component size");

  return new layout.Constructor(bin.buffer, absoluteOffset, elementCount);
}

type Mesh = {
  vertices: Float32Array<ArrayBuffer>;
  indices: Uint32Array<ArrayBuffer>;
  colors: [number, number, number][];
  accent: number;
  min: [number, number, number];
  max: [number, number, number];
};

export function loadMesh(buffer: ArrayBuffer): Mesh {
  const { json, bin } = parseGlb(buffer);

  const fisrtMesh = json.meshes[0];
  if (!fisrtMesh) throw new Error("No meshes found in the GLB file");

  const primitives = fisrtMesh.primitives;

  if (!primitives?.length)
    throw new Error("No primitives found in the GLB file");

  const colors = json.materials.map((material) => {
    const factor = material.pbrMetallicRoughness?.baseColorFactor ?? [
      1, 1, 1, 1,
    ];

    return [factor[0], factor[1], factor[2]] as [number, number, number];
  });

  const accent = json.materials.findIndex(
    (material) => material.name === "metalRed",
  );

  if (accent === -1) throw new Error("No material named 'metalRed' found");

  const vertices: number[] = [];
  const mergedIndices: number[] = [];

  let vertexCount = 0;

  const min = [Infinity, Infinity, Infinity] as [number, number, number];
  const max = [-Infinity, -Infinity, -Infinity] as [number, number, number];

  for (const primitive of primitives) {
    if ((primitive.mode ?? 4) !== 4)
      throw new Error("Only TRIANGLES mode is supported");

    if (primitive.indices === undefined || primitive.material === undefined)
      throw new Error("Primitive must have indices and material");

    const materialIndex = primitive.material;

    if (
      !Number.isInteger(materialIndex) ||
      materialIndex < 0 ||
      materialIndex >= colors.length
    )
      throw new Error("Primitive has invalid material index");

    const positions = readAccessor(json, bin, primitive.attributes.POSITION);
    const normals = readAccessor(json, bin, primitive.attributes.NORMAL);
    const indices = readAccessor(json, bin, primitive.indices);

    if (!(positions instanceof Float32Array))
      throw new Error("Positions accessor must be a Float32Array");

    if (!(normals instanceof Float32Array))
      throw new Error("Normals accessor must be a Float32Array");

    if (!(indices instanceof Uint16Array) && !(indices instanceof Uint32Array))
      throw new Error("Indices accessor must be a Uint16Array or Uint32Array");

    if (
      positions.length % 3 !== 0 ||
      normals.length !== positions.length ||
      indices.length % 3 !== 0
    )
      throw new Error(
        "Positions, normals, and indices must have valid lengths",
      );

    const primitiveVertexCount = positions.length / 3;

    const positionAccessor = json.accessors[primitive.attributes.POSITION];
    const { min: aMin, max: aMax } = positionAccessor ?? {};

    if (aMin?.length !== 3 || aMax?.length !== 3)
      throw new Error(
        "Position accessor must have min and max properties of length 3",
      );

    for (let axis = 0; axis < 3; ++axis) {
      min[axis] = Math.min(min[axis]!, aMin[axis]!);
      max[axis] = Math.max(max[axis]!, aMax[axis]!);
    }

    for (let i = 0; i < primitiveVertexCount; ++i) {
      const p = i * 3;

      vertices.push(
        positions[p]!,
        positions[p + 1]!,
        positions[p + 2]!,

        normals[p]!,
        normals[p + 1]!,
        normals[p + 2]!,

        materialIndex,
      );
    }

    const base = vertexCount;

    for (let i = 0; i < indices.length; ++i) {
      const idx = indices[i]!;

      if (idx >= primitiveVertexCount)
        throw new Error("Index out of bounds for primitive vertices");

      mergedIndices.push(base + idx);
    }

    vertexCount += primitiveVertexCount;
  }

  return {
    vertices: new Float32Array(vertices),
    indices: new Uint32Array(mergedIndices),
    colors,
    accent,
    min,
    max,
  };
}

type PreparedMesh = {
  vertices: Float32Array<ArrayBuffer>;
  indices: Uint32Array<ArrayBuffer>;
  scale: number;
};

export function prepareMeshForRendering(
  mesh: Mesh,
  targetSize: Vec3,
  rotate180: boolean = false,
): PreparedMesh {
  const vertexCount = mesh.vertices.length / 7;
  const vertices = new Float32Array(vertexCount * 10);

  const center = [
    (mesh.min[0] + mesh.max[0]) / 2,
    (mesh.min[1] + mesh.max[1]) / 2,
    (mesh.min[2] + mesh.max[2]) / 2,
  ];

  for (let i = 0; i < vertexCount; ++i) {
    const src = i * 7;
    const dst = i * 10;

    let px = mesh.vertices[src]! - center[0]!;
    const py = mesh.vertices[src + 1]! - center[1]!;
    let pz = mesh.vertices[src + 2]! - center[2]!;

    let nx = mesh.vertices[src + 3]!;
    const ny = mesh.vertices[src + 4]!;
    let nz = mesh.vertices[src + 5]!;

    const materialIndex = mesh.vertices[src + 6]!;

    if (rotate180) {
      px = -px;
      pz = -pz;
      nx = -nx;
      nz = -nz;
    }

    const color = mesh.colors[materialIndex];

    if (!color) throw new Error("Invalid material index");

    vertices[dst] = px;
    vertices[dst + 1] = py;
    vertices[dst + 2] = pz;

    vertices[dst + 3] = nx;
    vertices[dst + 4] = ny;
    vertices[dst + 5] = nz;

    vertices[dst + 6] = color[0];
    vertices[dst + 7] = color[1];
    vertices[dst + 8] = color[2];

    vertices[dst + 9] = materialIndex === mesh.accent ? 1 : 0;
  }

  const width = mesh.max[0] - mesh.min[0];
  const height = mesh.max[1] - mesh.min[1];

  if (width <= 0 || height <= 0)
    throw new Error("Mesh has invalid dimensions for scaling");

  const scale = Math.min(targetSize.x! / width, targetSize.y! / height);

  return {
    vertices,
    indices: mesh.indices,
    scale,
  };
}
