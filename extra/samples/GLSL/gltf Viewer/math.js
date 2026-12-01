

const { vec3, mat4 } = app.loadLibrary("gl-matrix.js")

function modelMatrix(time) {
  const m = mat4.create()
  mat4.fromXRotation(m, 3.141516 / 2)
  mat4.rotateZ(m, m, -time)
  return m
}

function normalMatrix(time) {
  return modelMatrix(time)
}

function viewProjectionMatrix(time) {
  const m = mat4.create()
  mat4.perspective(m, 40 * Math.PI / 180, 1.0, 0.1, 1000)
  mat4.translate(m, m, vec3.fromValues(0, 0, -3.5))
  return m
}

this.modelMatrix = modelMatrix
this.normalMatrix = normalMatrix
this.viewProjectionMatrix = viewProjectionMatrix
