
const { mat4 } = app.loadLibrary("gl-matrix.js")

function rotateY(t) {
  const m = mat4.create()
  return mat4.rotateY(m, m, t)
}

function perspective(fovy, aspect, near, far) {
  const m = mat4.create()
  return mat4.perspective(m, fovy * Math.PI / 180, aspect, near, far)
}

this.rotateY = rotateY
this.perspective = perspective
