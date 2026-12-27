// gpupad --headless --strict --verbose tests/binding-sets.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const script = app.session.insert({ type: "Script", executeOn: "EveryEvaluation" })
script.setSource(`
this.step = (this.step || 0) + 1
this.order = []
this.mark = (digit, value) => { order.push(digit); return value }
`)
const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Float32Array(3))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(std140,binding=0) uniform Params { int slot; float amount; };
layout(std430,binding=1) buffer Result { float result[3]; };
void main() { result[slot] = amount; }
`)

function reference(set) {
  return { bindingType: "BindingSet", bindingSetId: set.id }
}
const texture = app.session.insert({ type: "Texture", width: "2", height: "2" })
const base = app.session.insert({
  type: "BindingSet", items: [{ name: "Params.amount", values: ["mark(1, step)"] }],
})
const material = app.session.insert({
  type: "BindingSet", items: [
    reference(base),
    { name: "Image", bindingType: "Image", textureId: texture.id, level: "mark(2, 0)" },
    { name: "After", values: ["mark(3, 0)"] },
    { name: "Params.amount", values: ["99"] },
    reference(base),
    { name: "Result", bindingType: "Buffer", bufferId: output.id },
  ],
})
const override = { name: "Params.amount", values: ["42"] }
function dispatch(slot, ...items) {
  return app.session.insert({
    type: "Call", callType: "Compute", programId: program.id,
    items: [...items, { name: "Params.slot", values: [String(slot)] }],
  })
}
// A local write must leave the shared set intact. An earlier local write loses.
dispatch(0, reference(material), override)
const second = dispatch(1, override, reference(material))
const third = dispatch(2, reference(material), { name: "Order", values: ['Number(order.join(""))'] })

let step = 0
inspector.updated.connect(() => {
  try {
    ++step
    const values = new Float32Array(output.getData())
    check(values.join() === [42, step, step].join(), "Unexpected result " + values.join())
    // Apply the nested Uniform, Image and Uniform in order. Only the Image
    // selector runs again on the second and third references.
    const order = inspector.findCalls(third.id)[0].bindings.find(b => b.name === "Order").values[0]
    check(order === 12322, "Expected BindingSet order 12322, got " + order)
    for (const [call, source] of [[second, second.items[1]], [third, third.items[0]]]) {
      const bindings = inspector.findCalls(call.id)[0].bindings
      const amount = bindings.find(b => b.name === "Params.amount")
      check(amount.values[0] === step && amount.status === "Bound", "Current uniform")
      check(amount.referenceIds.join() === [source.id, material.items[4].id].join(),
        "Reference path")
      check(bindings.find(b => b.name === "Result").status === "Bound", "Buffer binding")
    }
    if (step === 1) app.evaluate()
    else console.log("Binding sets passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
