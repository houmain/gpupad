// Copy only the selected Block, including when it is shorter than the push constants.
const inspector = app.inspector
const params = app.session.insert({ type: "Buffer", items: [
  { offset: "0", items: [{ count: 4 }] },
  { offset: "256", items: [{ count: 2 }] },
  { offset: "264", items: [{ count: 2 }] },
] })
const data = new Float32Array(68)
data.fill(3)
data.set([7, 8], 64)
params.setData(data)
const output = app.session.insert({ type: "Buffer", items: [{ items: [{ count: 4 }] }] })
output.setData(new Float32Array(4))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(push_constant) uniform Params { vec4 scale; };
layout(std430,binding=1) buffer Result { vec4 result; };
void main() { result = scale; }
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, items: [
    { name: "Params", bindingType: "BufferBlock", blockId: params.items[1].id },
    { name: "Result", bindingType: "Buffer", bufferId: output.id },
  ],
})
inspector.updated.connect(() => {
  const values = new Float32Array(output.getData())
  if (values.join() !== "7,8,0,0")
    throw new Error("Unexpected push constants " + values)
  const [access] = inspector.resources.find(r => r.itemId === params.id).accesses
  if (access.offset !== 256 || access.size !== 8 || access.access !== "Read")
    throw new Error("Unexpected range " + JSON.stringify(access))
  console.log("Push constants passed")
})
