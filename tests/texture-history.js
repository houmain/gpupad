// Give the producer and swap the same condition so a skipped pass preserves history.
const inspector = app.inspector
const history = app.session.insert({
  type: "Texture", name: "History", format: "R32F", width: "9", height: "5",
})
function texture(name) {
  return app.session.insert({
    type: "Texture", name, format: "R32F",
    width: '$("History").width', height: '$("History").height',
  })
}
const next = texture("Next")
const scratch = texture("Scratch")
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Float32Array(1))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=8, local_size_y=4) in;
layout(binding=0) uniform sampler2D previous;
layout(r32f, binding=1) writeonly uniform image2D dest;
layout(std430, binding=2) buffer Result { float value; };
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = imageSize(dest);
    if (any(greaterThanEqual(p, size)))
        return;
    float current = texelFetch(previous, p, 0).r + 1.0;
    imageStore(dest, p, vec4(current));
    if (all(equal(p, size - 1)))
        value = current;
}
`)
app.session.insert({
  type: "Call", callType: "Clear", resourceId: history.id,
  executeOn: "ResetEvaluation", clearColor: "#ff000000",
})
const pass = app.session.insert({
  type: "Group", name: "Accumulate", iterations: "app.frame === 2 ? 0 : 1",
})
// A recycled Scratch slot is written as Next, then sampled as History.
// Vulkan must propagate both usages through the swap chain before allocation.
pass.insert({ type: "Call", callType: "AdvanceHistory", resourceId: scratch.id, historyLength: 2 })
pass.insert({ type: "Call", callType: "Swap", resourceId: next.id, fromResourceId: scratch.id })
pass.insert({
  type: "Call", callType: "Compute", programId: program.id,
  workGroups: 'divLocalSize($("dest").size)',
  items: [
    { name: "previous", bindingType: "Texture", textureId: history.id },
    { name: "dest", bindingType: "Image", textureId: next.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})
pass.insert({
  type: "Call", callType: "Swap", resourceId: history.id, fromResourceId: next.id,
})

const expected = [1, 2, 2, 3, 1, 2]
let index = 0
inspector.updated.connect(() => {
  const resources = inspector.resources
  const previous = resources.find(r => r.itemId === history.id)
  const current = resources.find(r => r.itemId === next.id)
  const reset = index === 0 || index === 4
  const expectedUses = index === 2 ? "" : reset ? "Clear,Texture,Swap" : "Texture,Swap"
  const uses = previous ? previous.accesses.map(a => a.usage).join() : ""
  if (uses !== expectedUses || (index === 2 && current) || (index !== 2 && (
      previous.accesses[previous.accesses.length - 1].otherResourceId !== next.id ||
      current.accesses.map(a => a.usage).join() !== "Swap,Image,Swap" ||
      current.accesses[0].access !== "Swap" || current.accesses[0].otherResourceId !== scratch.id ||
      current.accesses[2].access !== "Swap" || current.accesses[2].otherResourceId !== history.id))) {
    console.error("Unexpected swap history on evaluation " + index)
    return
  }
  const actual = new Float32Array(result.getData())[0]
  if (actual !== expected[index])
    console.error("Expected " + expected[index] + " on evaluation " + index + ", got " + actual)
  else if (++index === expected.length)
    console.log("Texture history passed")
  else
    app.evaluate(index === 4)
})
