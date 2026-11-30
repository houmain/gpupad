
const vertexData = new Float32Array(count * 2)
const vertices = new Array(count)
for (let i = 0; i < vertices.length; ++i) {
  let x, y
  do {
    x = Math.random() - 0.5
    y = Math.random() - 0.5
  } while (x * x + y * y > 0.25)
  const vertex = vertexData.subarray(i * 2, i * 2 + 2)
  vertex[0] = x + 0.5
  vertex[1] = y + 0.5
  vertices[i] = vertex
}
const indices = new Uint16Array(Delaunay.triangulate(vertices))

const Vertices = app.session.getItem('Buffer/Vertices')
Vertices.setData(vertexData)

const Indices = app.session.getItem('Buffer/Indices')
Indices.offset = vertexData.byteLength
Indices.setData(indices)

const Draw = app.session.getItem('Draw')
Draw.count = indices.length
