// A Script can change allocations without editing the session. Evaluate runs
// after allocation and can only affect the next evaluation's layout.
const inspector = app.inspector
const base = app.session.insert({
  type: "Texture", name: "Base", target: "Target1D", width: "readWidth()",
  height: "unusedHeight", depth: "unusedDepth", layers: "unusedLayers",
})
const pixels = app.session.insert({
  type: "Texture", name: "Pixels", width: '$("Base").width', height: "7", levels: "mips",
})
const input = app.session.insert({
  type: "Buffer", name: "Input", items: [{
    type: "Block", name: "Rows", offset: "start", rowCount: "rows", items: [{ type: "Field" }],
  }],
})
const contents = new Float32Array(80)
contents[0] = 3
contents[64] = 7
input.setData(contents)
input.items[0].rowCount = "rows"
app.session.insert({ type: "Texture", name: "Unused", width: "missingVariable" })
const script = app.session.insert({ type: "Script", executeOn: "EveryEvaluation" })
script.setSource(`
  globalThis.step = (globalThis.step || 0) + 1
  globalThis.reads = 0
  globalThis.readWidth = () => { ++reads; return w }
  globalThis.w = step >= 3 && step <= 6 ? 23 : 13
  globalThis.mips = step >= 4 && step <= 6 ? 2 : 1
  globalThis.start = step === 6 || step === 8 ? 256 : 0
  globalThis.rows = (step === 5 || start ? 80 : 13) - start / 4
  if (step === 8) {
    const input = app.session.getItem("Input")
    input.getItem("Rows").setData(new Float32Array(16).fill(9))
    const data = new Float32Array(input.getData())
    if (data[0] !== 3 || data[64] !== 9)
      throw new Error("Block write is not visible in the same Script")
  }
`)
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field", count: 4 }] }],
})
result.setData(new Int32Array(4))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
// Only advertise methods supported by the item's file or data type.
function checkMethods(item, expected) {
  const methods = ["openEditor", "getData", "setData", "getDeviceHandle",
                   "getRows", "setRows", "getSource", "setSource", "processShader"]
  const actual = methods.filter(name => typeof item[name] === "function").join()
  if (actual !== expected)
    throw new Error(item.type + " exposes " + actual)
}
checkMethods(input, "openEditor,getData,setData,getDeviceHandle")
checkMethods(pixels, "openEditor,getData,setData,getDeviceHandle")
checkMethods(input.items[0], "setData,getRows,setRows")
checkMethods(script, "openEditor,getSource,setSource")
checkMethods(program, "")
checkMethods(program.items[0], "openEditor,getSource,setSource,processShader")

program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D pixels;
layout(std430,binding=1) buffer Result { ivec4 observed; };
layout(std430,binding=2) readonly buffer InputData { float values[]; };
layout(std430,binding=3) readonly buffer Range { float rangeValues[]; };
void main() {
    if (gl_GlobalInvocationID.x == 0u)
        observed = ivec4(textureSize(pixels, 0).x, textureQueryLevels(pixels),
                         values.length() + int(values[0]),
                         rangeValues.length() + int(rangeValues[0]));
}
`)
app.session.insert({
  type: "Call", callType: "Evaluate", code: `
    if ($("Base").size.join() !== [w, 1, 1].join() || $("Base").layers !== 1)
      throw new Error("Unexpected 1D texture extent")
    const level = mips - 1
    const expected = [w, w, mips, w >> level, start, rows, start + rows * 4]
    globalThis.w = 5
    globalThis.mips = 1
    globalThis.start = 0
    globalThis.rows = 1
    const block = app.session.getItem("Input/Rows")
    const actual = [$("Base").width, $("Pixels").size.x, $("Pixels").levels,
                    $("Pixels").getLevelSize(level).x, block.$offset, block.$rowCount,
                    $("Input").size]
    if (actual.join() !== expected.join() || reads !== 1)
      throw new Error("Expected " + expected + ", got " + actual + " after " + reads + " reads")
  `,
})
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, workGroups: '$("Pixels").width',
  items: [
    { name: "pixels", bindingType: "Texture", textureId: pixels.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
    { name: "InputData", bindingType: "Buffer", bufferId: input.id },
    { name: "Range", bindingType: "BufferBlock", blockId: input.items[0].id },
  ],
})

// Build the dependent texture first so its nested read resolves Base.width.
app.session.insert({ type: "Call", callType: "Clear", resourceId: base.id })

const history = app.session.insert({ type: "Texture", width: "1", height: "1" })
app.session.insert({ type: "Call", callType: "AdvanceHistory", resourceId: history.id })

// The last two values include the first element so the shader also checks
// that the range starts at the right byte offset.
// Warm up before changing one property at a time. The sixth evaluation
// changes only the bound range, keeping the total buffer size unchanged.
const expected = [
  [13, 1, 16, 16], [13, 1, 16, 16], [23, 1, 16, 16], [23, 2, 16, 16],
  [23, 2, 83, 83], [23, 2, 83, 23], [13, 1, 16, 16], [13, 1, 83, 25],
]
let index = 0
inspector.updated.connect(() => {
  // Only the second evaluation reuses the original layouts.
  if (history.$historyUpdates !== (index === 1 ? 1 : 0)) {
    console.error("Unexpected history after layout check on evaluation " + index)
    return
  }
  const actual = new Int32Array(result.getData())
  const groups = inspector.calls[1].properties.workGroups.value[0]
  const resources = inspector.resources
  const texture = resources.find(r => r.itemId === pixels.id)
  const buffer = resources.find(r => r.itemId === input.id)
  const offset = index === 5 || index === 7 ? 256 : 0
  const size = expected[index][2] === 16 ? 52 : 320
  if (texture.width !== expected[index][0] || texture.levels !== expected[index][1] ||
      buffer.byteSize !== size || buffer.accesses.length !== 2 ||
      !buffer.accesses.every(a => a.access === (testRenderer === "OpenGL" ? "ReadWrite" : "Read")) ||
      !buffer.accesses.some(a => a.offset === offset && a.size === size - offset) ||
      !buffer.accesses.some(a => a.offset === 0 && a.size === size)) {
    console.error("Incorrect snapshot layout " + JSON.stringify(resources))
    return
  }
  if (actual.join() !== expected[index].join() || groups !== expected[index][0]) {
    console.error("Expected " + expected[index] + ", got " + actual + " with dispatch " + groups)
    return
  }
  if (++index < expected.length) {
    app.evaluate()
    return
  }

  // A main-thread write uses the published offset despite Evaluate changing
  // start to zero. Editing the Block then invalidates that preview.
  const block = input.items[0]
  block.setData(new Float32Array(16).fill(11))
  block.offset = "4"
  block.setData(new Float32Array([12]))
  const data = new Float32Array(input.getData())
  if (data[0] !== 3 || data[1] !== 12 || data[64] !== 11)
    console.error("Unexpected main-thread writes at offsets 0, 4 and 256",
                  data[0], data[1], data[64])
  else
    console.log("Resource layout passed")
})
