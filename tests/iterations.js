// Every pass reads the previous mip. The last result depends on every dispatch.
const inspector = app.inspector
// Only the requested dimension should be evaluated by a scalar read.
globalThis.heightReads = 0
const probe = app.session.insert({ type: "Texture", name: "Probe", width: "2 + 2", height: "++heightReads" })
const dependent = app.session.insert({ type: "Texture", width: '$("Probe").width' })
if (dependent.$width !== 4 || heightReads !== 0 || probe.$height !== 1)
  throw new Error("Unexpected property evaluation")
dependent.remove()
probe.remove()
const pyramid = app.session.insert({
  type: "Texture", name: "Pyramid", width: "4 * 2", height: "2 + 3",
  levels: "0", format: "R32F",
})
if (pyramid.width !== "4 * 2" || pyramid.levels !== "0" ||
    pyramid.$width !== 8 || pyramid.$height !== 5 ||
    pyramid.$size.join() !== "8,5,1" ||
    pyramid.getLevelSize(0).join() !== pyramid.$size.join())
  throw new Error("Unexpected evaluated texture size")
if (pyramid.$levels !== 4 || pyramid.getLevelSize(1).join() !== "4,2,1")
  throw new Error("Unexpected mip dimensions")
const volume = app.session.insert({
  type: "Texture", target: "Target3D", width: "4", height: "2", depth: "8 * 2 + 1", levels: "0",
})
const array = app.session.insert({
  type: "Texture", target: "Target2DArray", width: "4", height: "2", layers: "17", levels: "0",
})
if (volume.$depth !== 17 || volume.$layers !== 1 || array.$depth !== 1 || array.$layers !== 17 ||
    volume.$size.join() !== "4,2,17" || array.$size.join() !== "4,2,1" ||
    volume.$levels !== 5 || volume.getLevelSize(2).join() !== "1,1,4" ||
    array.$levels !== 3 || array.getLevelSize(2).join() !== "1,1,1")
  throw new Error("Depth contributes to the chain but array layers do not")
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Float32Array(4))
const p = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
p.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D previous;
layout(r32f,binding=1) writeonly uniform image2D dest;
layout(std140,binding=2) uniform Params { int passIndex; };
layout(std430,binding=3) buffer Result { float values[]; };
void main() {
    ivec2 xy = ivec2(gl_GlobalInvocationID.xy);
    float v = texelFetch(previous, xy * 2, 0).r + float(passIndex + 1);
    imageStore(dest, xy, vec4(v));
    if (all(equal(xy, ivec2(0))))
        values[passIndex] = v;
}
`)
const set = app.session.insert({
  type: "BindingSet", items: [{ name: "Params.passIndex", values: ["iteration"] }],
})
app.session.insert({
  type: "Call", callType: "ClearTexture", textureId: pyramid.id, clearColor: "#ff000000",
})
const group = app.session.insert({
  type: "Group", iterations: '$("Pyramid").levels - 1', items: [{
    type: "Call", callType: "Compute", programId: p.id,
    workGroups: '$("Params.passIndex").values[0] === iteration ? divLocalSize($("dest").size) : 0',
    items: [
      { name: "previous", bindingType: "Texture", textureId: pyramid.id,
        baseLevel: "iteration", levelCount: "1" },
      { name: "dest", bindingType: "Image", textureId: pyramid.id, level: "iteration + 1" },
      { name: "Params", bindingType: "BindingSet", bindingSetId: set.id },
      { name: "Result", bindingType: "Buffer", bufferId: result.id },
    ],
  }],
})
// Render into a different attachment mip on each invocation, sampling its predecessor.
const color = app.session.insert({
  type: "Texture", format: "RGBA8_UNorm", levels: "0", width: "4", height: "4",
})
const target = app.session.insert({
  type: "Target", items: [{ type: "Attachment", textureId: color.id, level: "iteration + 1" }],
})
const draw = app.session.insert({
  type: "Program", items: [{ shaderType: "Vertex" }, { shaderType: "Fragment" }],
})
draw.items[0].setSource(`#version 450
void main() {
#ifdef VULKAN
    int i = gl_VertexIndex;
#else
    int i = gl_VertexID;
#endif
    gl_Position = vec4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1);
}
`)
draw.items[1].setSource(`#version 450
layout(binding=0) uniform sampler2D previous;
layout(location=0) out vec4 color;
void main() { color = texelFetch(previous, ivec2(0), 0).gbra; }
`)
app.session.insert({
  type: "Call", callType: "ClearTexture", textureId: color.id, clearColor: "#ffff0000",
})
app.session.insert({
  type: "Group", iterations: "2", items: [{
    type: "Call", callType: "Draw", count: "3", programId: draw.id, targetId: target.id,
    items: [{ name: "previous", bindingType: "Texture", textureId: color.id,
              baseLevel: "iteration", levelCount: "1" }],
  }],
})
const read = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
read.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D last;
layout(std430,binding=1) buffer Result { float values[]; };
void main() { values[3] = texelFetch(last, ivec2(0), 0).g; }
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: read.id, items: [
    { name: "last", bindingType: "Texture", textureId: color.id, baseLevel: "2" },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})
let updates = 0
inspector.updated.connect(() => {
  try {
    const actual = new Float32Array(result.getData())
    if (actual.join() !== "1,3,6,1") throw new Error("Unexpected pyramid " + actual.join())
    const calls = inspector.findCalls(group.items[0].id)
    if (calls.length !== 3) throw new Error("Expected three passes")
    calls.forEach((call, i) => {
      const field = name => call.bindings.find(b => b.name === name)
      if (call.iterations[0].index !== i || field("Params.passIndex").values[0] !== i ||
          field("previous").baseLevel !== i || field("dest").baseLevel !== i + 1 ||
          call.properties.workGroups.value.join() !== [4 >> i, Math.max(1, 2 >> i), 1].join())
        throw new Error("Unexpected pass " + i + " " + JSON.stringify(call.properties))
    })
    if (++updates === 2) console.log("Iterations passed")
    else app.evaluate()
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
