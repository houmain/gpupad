// Binding values are ordered by column regardless of constant buffer packing.
const inspector = app.inspector
app.session.shaderLanguage = "HLSL"
app.session.shaderCompiler = "DXC"
const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Float32Array(32))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`
uniform float2x3 globalMatrix;
struct Matrices { float2x3 pair[2]; };
cbuffer Params : register(b1) {
    row_major float2x3 packedRows;
    Matrices nested;
};
RWStructuredBuffer<float4> Result : register(u0);
[numthreads(1,1,1)]
void main() {
    Result[0] = float4(globalMatrix[0], 0);
    Result[1] = float4(globalMatrix[1], 0);
    Result[2] = float4(packedRows[0], 0);
    Result[3] = float4(packedRows[1], 0);
    for (uint i = 0; i < 2; ++i) {
        Result[4 + 2*i] = float4(nested.pair[i][0], 0);
        Result[5 + 2*i] = float4(nested.pair[i][1], 0);
    }
}
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, items: [
    { name: "globalMatrix", values: ["1", "2", "3", "4", "5", "6"] },
    { name: "Params.packedRows", values: ["7", "8", "9", "10", "11", "12"] },
    { name: "Params.nested.pair", values: [
      "13", "14", "15", "16", "17", "18", "19", "20", "21", "22", "23", "24",
    ] },
    { name: "Result", bindingType: "Buffer", bufferId: output.id },
  ],
})
inspector.updated.connect(() => {
  const values = new Float32Array(output.getData())
  const expected = [
    1, 3, 5, 0, 2, 4, 6, 0, 7, 9, 11, 0, 8, 10, 12, 0,
    13, 15, 17, 0, 14, 16, 18, 0, 19, 21, 23, 0, 20, 22, 24, 0,
  ]
  if (values.join() !== expected.join())
    console.error("Unexpected matrix rows " + values.join())
  else
    console.log("HLSL matrices passed")
})
