
const session = app.session
const scene = session.getItem("Scene")

let mesh = app.callAction("GenerateMesh", {
  name: "Mesh",
  type: "Trefoil Knot",
  group: app.session.findItem("Scene/Mesh"),
  parent: scene,
  slices: 50,
  stacks: 180,
  radius: 1.5,
  scaleU: 25,
  indexed: true,
  drawCall: false,
})

const vertices = mesh.items[0].items[0]
const indices = mesh.items[0].items[1]

const as = {
  type: "AccelerationStructure",
  items: [
    {
      type: "Instance",
      items: [
        {
          type: "Geometry",
          geometryType: "Triangles",
          vertexBufferBlockId: vertices.id,
          indexBufferBlockId: indices.id,
        }
      ]
    }
  ]
}

scene.replaceItems([
  mesh,
  as,
])

session.getItem("Bindings/Scene").accelerationStructureId = as.id

function Lambertian(diffuse, textureId = -1) {
  return [diffuse[0], diffuse[1], diffuse[2], 1, textureId, 0.0, 0.0, 0];
}

function Metallic(diffuse, fuzziness, textureId = -1) {
  return [diffuse[0], diffuse[1], diffuse[2], 1, textureId, fuzziness, 0.0, 1];
}

function Dielectric(refractionIndex, textureId = -1) {
  return [0.7, 0.7, 1.0, 1, textureId, 0.0, refractionIndex, 2];
}

function Isotropic(diffuse, textureId = -1) {
  return [diffuse[0], diffuse[1], diffuse[2], 1, textureId, 0.0, 0.0, 3];
}

function DiffuseLight(diffuse, textureId = -1) {
  return [diffuse[0], diffuse[1], diffuse[2], 1, textureId, 0.0, 0.0, 4];
}

function packMaterials(materials) {
  const data = new ArrayBuffer(materials.length * 32)
  const floats = new Float32Array(data)
  const ints = new Int32Array(data)
  const uints = new Uint32Array(data)
  for (let row = 0; row < materials.length; ++row) {
    const offset = row * 8
    const material = materials[row]
    floats.set(material.slice(0, 4), offset)
    ints[offset + 4] = material[4]
    floats[offset + 5] = material[5]
    floats[offset + 6] = material[6]
    uints[offset + 7] = material[7]
  }
  return data
}

let materials = [
  Lambertian([1.0, 1.0, 1.0], 0),
  Dielectric(1.5),
  Lambertian([0.4, 0.2, 0.1]),
  Metallic([0.7, 0.6, 0.5], 0.0),
];

const Materials = session.getItem("Materials/Material")

session.getItem("Materials").setData(packMaterials(materials))

session.getItem("Bindings/MaterialArray").blockId = Materials.id
session.getItem("Bindings/VertexArray").blockId = vertices.id
session.getItem("Bindings/IndexArray").blockId = indices.id
