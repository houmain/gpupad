// Filter disjoint levels of one volume, as in the Sponza cone tracing pass.
const inspector = app.inspector
const volume = app.session.insert({
  type: "Texture", name: "Volume", target: "Target3D", format: "RGBA16F",
  width: "2 * 4", height: "4", depth: "4", levels: "0",
})
const unused = app.session.insert({ type: "Texture" })
const commands = app.session.insert({ type: "Buffer", items: [
  { offset: "16", items: [{ dataType: "Uint32", count: 3 }] },
] })
commands.items[0].setData(new Uint32Array([1, 1, 1]))
const params = app.session.insert({ type: "Buffer", items: [
  { offset: "256", items: [{ count: 4 }] },
] })
params.items[0].setData(new Float32Array([1, 1, 1, 1]))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler3D sourceLevel;
layout(rgba16f,binding=1) writeonly uniform image3D destLevel;
layout(std140,binding=2) uniform Params { vec4 scale; };
void main() {
    imageStore(destLevel, ivec3(0), texelFetch(sourceLevel, ivec3(0), 0) * scale);
}
`)
app.session.insert({ type: "Call", callType: "ClearTexture", textureId: volume.id })
app.session.insert({ type: "Binding", name: "sourceLevel", bindingType: "Texture", textureId: unused.id })
app.session.insert({ type: "Binding", name: "additional", bindingType: "Texture", textureId: unused.id })
// These point at real buffers, but one is shadowed and the other has no shader input.
app.session.insert({ type: "Binding", name: "Params", bindingType: "Buffer", bufferId: commands.id })
app.session.insert({ type: "Binding", name: "UnusedParams", bindingType: "Buffer", bufferId: params.id })
const loop = app.session.insert({
  type: "Group", iterations: '$("Volume").levels - 1', items: [{
    type: "Call", callType: "ComputeIndirect", programId: program.id,
    indirectBufferBlockId: commands.items[0].id, items: [
      { name: "sourceLevel", bindingType: "Texture", textureId: volume.id,
        baseLevel: "iteration", levelCount: "1" },
      { name: "destLevel", bindingType: "Image", textureId: volume.id, level: "iteration + 1" },
      { name: "Params", bindingType: "BufferBlock", blockId: params.items[0].id },
    ],
  }],
})
function check(value, message) {
  if (!value) throw new Error(message)
}
inspector.updated.connect(() => {
  try {
    const resources = inspector.resources
    check(resources.length === 3 && !resources.some(r => r.itemId === unused.id), "Unused bindings")
    const voxels = resources.find(r => r.itemId === volume.id)
    check(voxels.width === 8 && voxels.height === 4 && voxels.depth === 4 && voxels.levels === 4 &&
      voxels.byteSize === (128 + 16 + 2 + 1) * 8, "Volume layout " + JSON.stringify(voxels))
    const views = voxels.accesses
    const indirect = resources.find(r => r.itemId === commands.id).accesses
    const uniforms = resources.find(r => r.itemId === params.id).accesses
    const calls = inspector.findCalls(loop.items[0].id)
    check(calls.length === 3 && views.length === 7 && views[0].usage === "Clear", "Pass count")
    check(indirect.length === calls.length && uniforms.length === calls.length, "Unused buffer access")
    calls.forEach((call, i) => {
      const read = views[2 * i + 1], write = views[2 * i + 2]
      check(read.invocationId === call.id && read.sourceId === loop.items[0].items[0].id &&
        read.baseLevel === i && read.levelCount === 1 && read.access === "Read", "Source level")
      check(write.invocationId === call.id && write.sourceId === loop.items[0].items[1].id &&
        write.baseLevel === i + 1 && write.levelCount === 1 && write.usage === "Image", "Destination level")
      check(indirect[i].usage === "IndirectBuffer" && indirect[i].invocationId === call.id &&
        indirect[i].offset === 16 && indirect[i].size === 12, "Indirect arguments")
      check(uniforms[i].usage === "UniformBuffer" && uniforms[i].access === "Read" &&
        uniforms[i].sourceId === loop.items[0].items[2].id &&
        uniforms[i].offset === 256 && uniforms[i].size === 16, "Constant buffer range")
    })
    console.log("Resource accesses passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
