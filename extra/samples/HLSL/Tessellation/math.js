const { mat3, mat4 } = app.loadLibrary("gl-matrix.js")

function translation(x, y, z) {
  return mat4.fromTranslation(mat4.create(), [x, y, z])
}

function perspective(fovy, aspect, near, far) {
  return mat4.perspectiveZO(
    mat4.create(), fovy * Math.PI / 180, aspect, near, far)
}

function multiply(...matrices) {
  let result = matrices[0]
  for (let i = 1; i < matrices.length; ++i)
    result = mat4.multiply(mat4.create(), matrices[i], result)
  return result
}

function modelMatrix(time) {
  const rotationX = mat4.fromXRotation(mat4.create(), 0.5)
  const rotationY = mat4.fromYRotation(mat4.create(), time)
  return multiply(rotationX, rotationY)
}

function normalMatrix(time) {
  return mat3.normalFromMat4(mat3.create(), modelMatrix(time))
}

this.translation = translation
this.perspective = perspective
this.multiply = multiply
this.modelMatrix = modelMatrix
this.normalMatrix = normalMatrix
