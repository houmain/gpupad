// gpupad --headless --strict --verbose tests/uniform-blocks.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const output = app.session.insert({
  type: "Buffer", name: "Output", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Float32Array(40))
const program = app.session.insert({
  type: "Program", items: [{ shaderType: "Compute" }],
})
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
struct Settings { float scale; int mode; };
layout(std140,binding=0) uniform Params {
  int slot;
  float weights[3];
  float weightsExtra;
  mat3 transform;
  layout(row_major) mat3 other;
  Settings settings;
  float grid[2][3];
};
layout(std430,binding=1) buffer Result { vec4 result[10]; };
layout(std140,binding=2) uniform Part { float data[2]; } parts[2];
void main() {
  result[9] = vec4(parts[0].data[0], parts[0].data[1], parts[1].data[0], parts[1].data[1]);
  result[3*slot] = vec4(weights[0], weights[1], weights[2], weightsExtra);
  result[3*slot+1] = vec4(transform[1][2], other[2][1], settings.scale, settings.mode);
  result[3*slot+2] = vec4(grid[0][2], grid[1][0], grid[1][1], grid[1][2]);
}
`)
app.session.insert({ type: "Binding", name: "Result", bindingType: "Buffer", bufferId: output.id })
function uniform(name, ...values) {
  return { type: "Binding", name: "Params." + name, values: values.map(String) }
}
const part = app.session.renderer === "Direct3D" ? "parts" : "Part"
for (const binding of [
  { type: "Binding", name: part + "[0].data", values: ["31", "32"] },
  { type: "Binding", name: part + "[1].data", values: ["33", "34"] },
  uniform("weights", 1, 2, 3), uniform("weightsExtra", 4),
  uniform("weights[3]", 99), // outside the reflected array
  uniform("transform", 1, 2, 3, 4, 5, 6, 7, 8, 9),
  uniform("other", 1, 2, 3, 4, 5, 6, 7, 8, 9),
  uniform("settings.scale", 10), uniform("settings.mode", -11),
  uniform("grid", 12, 13, 14, 15, 16, 17), uniform("grid[1]", 18, 19, 20),
  uniform("slot", 1), uniform("weights[1]", 22), uniform("grid[1][2]", 24),
]) app.session.insert(binding)
function dispatch(...items) {
  app.session.insert({ type: "Call", callType: "Compute", programId: program.id, items })
}
dispatch(uniform("slot", 0), uniform("weights[1]", 21), uniform("grid[1][2]", 23))
// The next dispatch must still see the inherited values.
dispatch()
// Merge three scopes. The local row must be applied before the inherited
// grid[1][2] element, despite being in a more deeply nested scope.
app.session.insert({
  type: "Group", inlineScope: false, items: [
    uniform("weights[1]", 25),
    { type: "Call", callType: "Compute", programId: program.id, items: [
      uniform("slot", 2), uniform("weights[1]", 26), uniform("grid[1]", 27, 28, 29),
    ] },
  ],
})

inspector.updated.connect(() => {
  try {
    const calls = inspector.calls
    check(calls.length === 3, "Expected three dispatches")
    for (let i = 0; i < calls.length; ++i) {
      const call = calls[i]
      check(call.status === "Executed", "Dispatch failed")
      const bindings = call.bindings
      for (const binding of bindings) {
        const status = binding.name === "Params.weights[3]" ? "Additional" : "Bound"
        check(!!binding.variables === (status === "Bound"), "Reflection for " + binding.name)
        check(binding.status === status, "Unexpected binding status for " + binding.name)
      }
      const slots = [0, 1].map(j =>
        bindings.find(b => b.name === part + "[" + j + "].data").variables[0].binding)
      if (app.session.renderer === "Direct3D")
        check(slots.join() === "2,3", "Constant buffer registers " + slots)
      if (app.session.renderer === "Vulkan")
        check(slots.join() === "2,2", "Descriptor array binding " + slots)
      const weights = bindings.filter(b => b.name === "Params.weights[1]")
      check(weights.length === 1, "Duplicate effective weight")
      const weight = weights[0]
      const array = bindings.find(b => b.name === "Params.weights").variables[0]
      const element = weight.variables[0]
      check(array.arraySize === 3 && array.arrayStride === 16 &&
        element.offset === array.offset + array.arrayStride && element.type === "float",
        "Indexed uniform reflection")
      check(weight.values[0] === [21, 22, 26][i], "Wrong effective weight")
      if (i === 0)
        check(weight.overridden[0].values[0] === 22, "Wrong inherited weight")
      if (i === 2)
        check(weight.overridden.length === 2, "Missing override history")
    }
    const values = new Float32Array(output.getData())
    const expected = [
      1, 21, 3, 4, 6, 8, 10, -11, 14, 18, 19, 23,
      1, 22, 3, 4, 6, 8, 10, -11, 14, 18, 19, 24,
      1, 26, 3, 4, 6, 8, 10, -11, 14, 27, 28, 24,
      31, 32, 33, 34,
    ]
    check(values.join() === expected.join(), "Unexpected result " + values.join())
    console.log("Uniform blocks passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
