const t = app.loadLibrary("transform")
const { mat4 } = app.loadLibrary("gl-matrix")

function near(actual, expected, message) {
  if (!Array.isArray(actual) || actual.length !== expected.length ||
      !actual.every((v, i) => Math.abs(v - expected[i]) < 1e-6))
    throw new Error(message + ": " + actual)
}

function rejects(operation, message) {
  try {
    operation()
  } catch (error) {
    if (error.message.includes(message))
      return
    throw error
  }
  throw new Error("Expected " + message)
}

const translation = t.translation(4, 5, 6)
const scale = t.scaling(2, 3, 4)
const quarter = Math.PI / 2
const model = t.multiply(translation, t.rotationZ(quarter), scale)
near(t.transformPoint(model, [1, 0, 0]), [4, 7, 6], "Composition order")
near(t.transformDirection(model, [1, 0, 0]), [0, 2, 0], "Direction")
near(t.normalMatrix(model), [0, 0.5, 0, -1/3, 0, 0, 0, 0, 0.25], "Normal matrix")
near(t.multiply(t.inverse(model), model), mat4.create(), "Inverse")
near(t.transpose(translation), [1, 0, 0, 4, 0, 1, 0, 5, 0, 0, 1, 6, 0, 0, 0, 1], "Transpose")
near(translation, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 4, 5, 6, 1], "Input changed")
near(t.identity(), mat4.create(), "Identity")
near(t.rotation([2, 0, 0], quarter), t.rotationX(quarter), "Axis rotation")
near(t.transformDirection(t.rotationY(quarter), [0, 0, 1]), [1, 0, 0], "Y rotation")
near(t.transformPoint(t.scaling(2), [1, 2, 3]), [2, 4, 6], "Uniform scale")
near(t.multiply(t.lookAt([4, 5, 6], [4, 5, 5]), mat4.fromTranslation(mat4.create(), [4, 5, 6])),
  t.identity(), "View and gl-matrix interop")

near(t.compose(), t.identity(), "Default composition")
near(t.compose([4, 5, 6], [0, 0, quarter], [2, 3, 4]), model, "TRS order")
const angles = [0.2, -0.5, 1.1]
const xyz = t.multiply(t.rotationZ(angles[2]), t.rotationY(angles[1]), t.rotationX(angles[0]))
near(t.compose([0, 0, 0], angles), xyz, "Fixed Euler axes")
near(t.rotationQuaternion(t.quaternionFromEuler(...angles)), xyz, "Euler quaternion")
const qx = t.quaternion([2, 0, 0], quarter)
const qy = t.quaternion([0, 1, 0], quarter)
const qz = t.quaternion([0, 0, 1], quarter)
const h = Math.SQRT1_2
near(qx, [h, 0, 0, h], "Axis normalization and XYZW order")
near(t.rotationQuaternion(t.multiplyQuaternions(qy, qx)),
  t.multiply(t.rotationY(quarter), t.rotationX(quarter)), "Quaternion order")
near(t.multiplyQuaternions(), [0, 0, 0, 1], "Empty rotation product")
const gltf = new Float32Array([0, 0, 2, 2])
near(t.compose([4, 5, 6], gltf, [2, 3, 4]), model, "Scaled quaternion")
near(Array.from(gltf), [0, 0, 2, 2], "Quaternion input changed")
near(t.compose(undefined, undefined, -2), t.scaling(-2), "Uniform scale")
near(t.compose(undefined, undefined, 0), t.scaling(0), "Zero scale")
near(t.slerp([0, 0, 0, 2], [0, 0, -1, -1], 0.5),
  t.quaternion([0, 0, 1], quarter / 2), "Shortest arc")
near(t.slerp(qz, qz.map(v => -v), 0.25), qz, "Equivalent rotations")
rejects(() => t.quaternion([0, 0, 0], 1), "nonzero")
rejects(() => t.rotationQuaternion([0, 0, 0, 0]), "nonzero")
rejects(() => t.slerp(qz, [0, 0, 0, 0], 1), "nonzero")
rejects(() => t.compose([1, 2, 3], [0, 1]), "four components")

const renderer = app.session.renderer
// NDC Y at the first texture row with flipViewport off and on.
const firstRow = { OpenGL: [-1, -1], Vulkan: [-1, 1], Direct3D: [1, -1] }[renderer]
const depth = renderer === "OpenGL" ? -1 : 0
const projection = t.perspective(quarter, [800, 400, 1], 2, 10)
near(projection, t.perspective(quarter, 2, 2, 10, depth === 0), renderer + " aspect")
for (const matrix of [projection, t.ortho(-4, 4, -2, 2, 2, 10)]) {
  near(t.transformPoint(matrix, [4, 2, -2]), [1, 1, depth], renderer + " near")
  near(t.transformPoint(matrix, [0, 0, -10]), [0, 0, 1], renderer + " far")
}
for (const flip of [false, true]) {
  app.session.flipViewport = flip
  const label = renderer + " flipViewport=" + flip
  const y = firstRow[Number(flip)]
  near(t.transformPoint(t.clipToTexture(), [-1, y, depth]), [0, 0, 0], label + " near corner")
  near(t.transformPoint(t.textureToClip(), [1, 1, 1]), [1, -y, 1], label + " far corner")
  near(t.multiply(t.textureToClip(), t.clipToTexture()), t.identity(), label + " round trip")
  const project = t.multiply(t.clipToTexture(), t.perspective(quarter, 2, 2, 10))
  near(t.transformPoint(project, [4, y * 2, -4]), [0.75, 0.25, 0.625], label + " perspective")
}
near(t.perspective(quarter, 1, 2, 10, true), mat4.perspectiveZO([], quarter, 1, 2, 10), "ZO")
near(t.ortho(-1, 1, -1, 1, 2, 10, false), mat4.ortho([], -1, 1, -1, 1, 2, 10), "NO")
rejects(() => t.inverse(t.scaling(0)), "singular")
rejects(() => t.normalMatrix(t.scaling(0)), "singular")
rejects(() => t.rotation([0, 0, 0], 1), "nonzero")
rejects(() => t.transformPoint(t.perspective(quarter, 1, 2, 10), [0, 0, 0]), "zero w")
// Evaluate the documented calls under a Session alias, including sibling calls.
const assets = app.loadLibrary("assets")
const directory = assets.getDirectory("libs/transform")
const source = app.readTextFile(directory + "/transform.js")
const example = /@returns \{(\w+)\}\s+\* @example (.+)/g
for (let match; (match = example.exec(source));) {
  const [, result, call] = match
  const expression = call.replace(/\b(\w+)\(/g,
    (match, name) => name in t ? "tr." + match : match)
  app.session.insert({ type: "Binding", name: call.split("(")[0],
    editor: { type: "Function", result }, values: [expression] })
}
app.session.libraries = ["transform as tr"]
app.session.insert({ type: "Call", callType: "Evaluate", code: `
for (const name of Object.keys(tr)) {
  const binding = $(name)
  const result = binding.values
  const size = { mat4: 16, mat3: 9, quat: 4, vec3: 3 }[binding.editor.result]
  if (result.length !== size || !result.every(Number.isFinite))
    throw new Error("Invalid defaults for " + name)
}
console.log("Transform passed")
` })
