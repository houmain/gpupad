
const { mat4 } = app.loadLibrary('gl-matrix.js')
const session = app.session

this.viewMatrix = function(time) {
  const matrix = mat4.create()
  mat4.translate(matrix, matrix, [0, 0, -6])
  mat4.rotateY(matrix, matrix, time * 0.65)
  mat4.rotateX(matrix, matrix, time * 0.37)
  return matrix
}

this.projectionMatrix = function() {
  const matrix = mat4.create()
  return mat4.perspective(matrix, Math.PI / 4, 1, 0.1, 100)
}

app.callAction('GenerateMesh', {
  name: 'Knot Mesh',
  group: session.getItem('Knot Mesh'),
  type: 'Trefoil Knot',
  slices: 20,
  stacks: 150,
  radius: 1.5,
  width: 4,
  height: 4,
  depth: 4,
  indexed: true,
  interleaved: false,
  drawCall: false,
})
