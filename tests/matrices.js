// Bind the same column-ordered values regardless of shader language or packing.
const inspector = app.inspector
app.session.shaderLanguage = matrixLanguage
app.session.shaderCompiler = matrixCompiler
const glsl = (matrixLanguage === "GLSL")
const slang = (matrixLanguage === "Slang")
const openGL = (testRenderer === "OpenGL")
const doubles = (glsl && openGL)
if (app.session.flipViewport || app.session.reverseWinding)
  throw new Error("Expected an upright viewport and the Target's winding by default")

// Sample the first texel to check both clip depth and viewport orientation.
// The vertex shader emits z/w = 0.25, regardless of source language.
const color = app.session.insert({ type: "Texture", format: "RGBA32F", width: "2", height: "2" })
const target = app.session.insert({ type: "Target", items: [{ textureId: color.id }] })
const mesh = app.session.insert({
  type: "Buffer", items: [{ rowCount: "3", items: [{ name: "pos", count: 2 }] }],
})
mesh.setData(new Float32Array([-1, -1, 3, -1, -1, 3]))
const stream = app.session.insert({
  type: "Stream", items: [{ name: "POSITION", fieldId: mesh.items[0].items[0].id }],
})
const draw = app.session.insert({
  type: "Program", items: [{ shaderType: "Vertex" }, { shaderType: "Fragment" }],
})
draw.items[0].setSource(glsl ? `#version 450
layout(location=0) in vec2 POSITION;
layout(location=0) out float y;
void main() {
    y = POSITION.y;
    gl_Position = vec4(POSITION, 0.25, 1);
}
` : `
struct Out { float4 position : SV_Position; float y : TEXCOORD0; };
// Use a different parameter name to exercise binding by semantic on OpenGL.
Out main(float2 pos : POSITION) {
    Out v;
    v.y = pos.y;
    v.position = float4(pos, 0.25, 1);
    return v;
}
`)
draw.items[1].setSource(glsl ? `#version 450
layout(location=0) in float y;
layout(location=0) out vec4 result;
void main() { result = vec4(gl_FragCoord.z, sign(y), gl_FrontFacing ? 1 : -1, 1); }
` : `
float4 main(float4 position : SV_Position, float y : TEXCOORD0, bool front : SV_IsFrontFace) : SV_Target {
    return float4(position.z, sign(y), front ? 1 : -1, 1);
}
`)
app.session.insert({
  type: "Call", callType: "Draw", programId: draw.id, targetId: target.id,
  vertexStreamId: stream.id, count: "3",
})

const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Float32Array(36))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(glsl ? `#version 450
layout(local_size_x=1) in;
layout(rgba32f, binding=2) readonly uniform image2D pixels;
layout(std140, binding=0) uniform Params {
    mat4 transform;
    layout(row_major) mat3x2 rows;
    layout(column_major) mat3x2 pair[2];
    ${doubles ? "dmat2" : "mat2"} square;
};
layout(std430, binding=1) buffer Result { vec4 result[9]; };
void main() {
    result[8] = imageLoad(pixels, ivec2(0));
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
${slang ? "[[vk::binding(2)]]" : ""}
RWTexture2D<float4> pixels : register(u2);
[numthreads(1,1,1)]
void main() {
    Result[8] = pixels[int2(0,0)];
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
  { name: "pixels", bindingType: "Image", textureId: color.id },
  { name: "Result", bindingType: "Buffer", bufferId: output.id },
  { name: "Params.transform", values: ["[1,0,0,0, 0,1,0,0, 0,0,1,0, 4,5,6,1]"] },
  { name: "Params.rows", values: ["[1,2,3,4,5,6]"] },
  { name: "Params.pair", values: ["[7,8,9,10,11,12, 13,14,15,16,17,18]"] },
  { name: "Params.square", values: ["[19,20,21,22]"] },
]
app.session.insert({ type: "Call", callType: "Compute", programId: program.id, items })
inspector.updated.connect(() => {
  const values = new Float32Array(output.getData())
  const firstRowPositive = (!openGL && !app.session.flipViewport)
  const expected = [
    5, 7, 9, 1,
    1, 3, 5, 0, 2, 4, 6, 0,
    7, 9, 11, 0, 8, 10, 12, 0,
    13, 15, 17, 0, 14, 16, 18, 0,
    19, 20, 21, 22,
    openGL ? 0.625 : 0.25, firstRowPositive ? 1 : -1, app.session.reverseWinding ? -1 : 1, 1,
  ]
  const buffers = inspector.calls[1].interface.stages[0].buffers
  const { members } = buffers.find(b => (b.name || b.type) === "Params")
  const bindings = inspector.calls[1].bindings
  const rows = bindings.find(b => b.name === "Params.rows").variables[0]
  const pair = bindings.find(b => b.name === "Params.pair").variables[0]
  if (rows.type !== "mat3x2" || rows.offset !== 64 || !rows.matrixStride ||
      pair.type !== "mat3x2" || pair.arraySize !== 2 || !pair.arrayStride ||
      !rows.rowMajor || pair.arrayStride !== (pair.rowMajor ? 2 : 3) * pair.matrixStride ||
      (glsl && pair.rowMajor))
    console.error("Unexpected binding layout " + JSON.stringify([rows, pair]))
  const types = members.map(m => m.type).join()
  if (types !== "mat4,mat3x2,mat3x2," + (doubles ? "dmat2" : "mat2") ||
      members[2].array?.[0] !== 2)
    console.error("Unexpected matrix reflection " + JSON.stringify(members))
  else if (values.join() !== expected.join())
    console.error("Unexpected matrix values " + values.join())
  else if (!app.session.reverseWinding) {
    app.session.reverseWinding = true
    app.evaluate()
  } else if (!openGL && !app.session.flipViewport) {
    app.session.flipViewport = true
    app.session.reverseWinding = false
    app.evaluate()
  } else {
    console.log("Matrices passed")
  }
})
