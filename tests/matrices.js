// Bind the same column-ordered values regardless of shader language or packing.
const inspector = app.inspector
app.session.shaderLanguage = matrixLanguage
app.session.shaderCompiler = matrixCompiler
const glsl = matrixLanguage === "GLSL"
const slang = matrixLanguage === "Slang"
const doubles = glsl && testRenderer === "OpenGL"
const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Float32Array(32))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(glsl ? `#version 450
layout(local_size_x=1) in;
layout(std140, binding=0) uniform Params {
    mat4 transform;
    layout(row_major) mat3x2 rows;
    layout(column_major) mat3x2 pair[2];
    ${doubles ? "dmat2" : "mat2"} square;
};
layout(std430, binding=1) buffer Result { vec4 result[8]; };
void main() {
    result[0] = transform * vec4(1, 2, 3, 1);
    for (int i = 0; i < 2; ++i) {
        result[1+i] = vec4(rows[0][i], rows[1][i], rows[2][i], 0);
        for (int j = 0; j < 2; ++j)
            result[3+2*j+i] = vec4(pair[j][0][i], pair[j][1][i], pair[j][2][i], 0);
    }
    result[7] = vec4(square[0], square[1]);
}
` : `
${slang ? "[[vk::binding(0)]]" : ""}
cbuffer Params : register(b0) {
    float4x4 transform;
    row_major float2x3 rows;
    column_major float2x3 pair[2];
    column_major float2x2 square;
};
${slang ? "[[vk::binding(1)]]" : ""}
RWStructuredBuffer<float4> Result : register(u1);
[numthreads(1,1,1)]
void main() {
    Result[0] = mul(transform, float4(1, 2, 3, 1));
    for (int i = 0; i < 2; ++i) {
        Result[1+i] = float4(rows[i][0], rows[i][1], rows[i][2], 0);
        for (int j = 0; j < 2; ++j)
            Result[3+2*j+i] = float4(pair[j][i][0], pair[j][i][1], pair[j][i][2], 0);
    }
    Result[7] = float4(square[0][0], square[1][0], square[0][1], square[1][1]);
}
`)
const items = [
  { name: "Result", bindingType: "Buffer", bufferId: output.id },
  { name: "Params.transform", values: ["[1,0,0,0, 0,1,0,0, 0,0,1,0, 4,5,6,1]"] },
  { name: "Params.rows", values: ["[1,2,3,4,5,6]"] },
  { name: "Params.pair", values: ["[7,8,9,10,11,12, 13,14,15,16,17,18]"] },
  { name: "Params.square", values: ["[19,20,21,22]"] },
]
app.session.insert({ type: "Call", callType: "Compute", programId: program.id, items })
inspector.updated.connect(() => {
  const values = new Float32Array(output.getData())
  const expected = [
    5, 7, 9, 1,
    1, 3, 5, 0, 2, 4, 6, 0,
    7, 9, 11, 0, 8, 10, 12, 0,
    13, 15, 17, 0, 14, 16, 18, 0,
    19, 20, 21, 22,
  ]
  const buffers = inspector.calls[0].interface.stages[0].buffers
  const { members } = buffers.find(b => (b.name || b.type) === "Params")
  const types = members.map(m => m.type).join()
  if (types !== "mat4,mat3x2,mat3x2," + (doubles ? "dmat2" : "mat2") ||
      members[2].array?.[0] !== 2)
    console.error("Unexpected matrix reflection " + JSON.stringify(members))
  else if (values.join() !== expected.join())
    console.error("Unexpected matrix values " + values.join())
  else
    console.log("Matrices passed")
})
