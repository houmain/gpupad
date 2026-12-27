// CTest supplies a private working directory for the backing files.
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D image;
layout(std430,binding=1) readonly buffer Source { float scale; };
layout(std430,binding=2) buffer Result { vec4 value; };
void main() { value = texelFetch(image, ivec2(0), 0) * scale; }
`)

function buffer(fileName = "") {
  return app.session.insert({
    type: "Buffer", fileName, items: [{ type: "Block", items: [{ type: "Field" }] }],
  })
}

const results = []
for (const edited of [false, true]) {
  const name = edited ? "edited" : "original"
  check(app.writeTextFile(name + ".ppm", "P3\n1 1\n255\n255 0 0\n"), "Write texture")
  check(app.writeBinaryFile(name + ".bin", new Float32Array([2])), "Write buffer")

  const texture = app.session.insert({
    type: "Texture", fileName: name + ".ppm", format: "RGBA8_UNorm", width: "1", height: "1",
  })
  const source = buffer(name + ".bin")
  if (edited) {
    texture.setData(new Uint8Array([0, 255, 0, 255]))
    source.setData(new Float32Array([3]))
  }
  const output = buffer()
  output.setData(new Float32Array(4))
  app.session.insert({
    type: "Call", callType: "Compute", programId: program.id, items: [
      { name: "image", bindingType: "Sampler", textureId: texture.id },
      { name: "Source", bindingType: "Buffer", bufferId: source.id },
      { name: "Result", bindingType: "Buffer", bufferId: output.id },
    ],
  })
  results.push({ name, output, expected: edited ? [0, 3, 0, 3] : [2, 0, 0, 2] })
}

inspector.updated.connect(() => {
  try {
    for (const { name, output, expected } of results) {
      const values = new Float32Array(output.getData())
      check(values.join() === expected.join(), name + " returned " + values.join())
    }
    console.log("Prefetch passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
