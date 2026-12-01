
const { vec3, mat4 } = app.loadLibrary("gl-matrix.js")

const fovy = 20 * 3.14 / 180
const aspect = 1280 / 720
const eye = vec3.fromValues(13, 2, 3)
const center = vec3.fromValues(0, 0, 0)
const up = vec3.fromValues(0, 1, 0)

const radius = 5
const angle = app.mouse.coord[0] * 3
eye[0] = Math.cos(angle) * radius
eye[2] = Math.sin(angle) * radius
center[1] = app.mouse.coord[1] * -1

const view = mat4.lookAt(mat4.create(), eye, center, up)
const projection = mat4.perspective(mat4.create(), fovy, aspect, 0.1, 10000.0)

const viewInverse = mat4.invert(mat4.create(), view)
const projectionInverse = mat4.invert(mat4.create(), projection)

// reset sample count when camera moved
let totalSamples = this.totalSamples || 0
if (!this.totalSamples || app.mouse.delta[0] != 0 || app.mouse.delta[1] != 0)
  totalSamples = 0

const samples = 8
totalSamples += samples

this.view = view
this.projection = projection
this.viewInverse = viewInverse
this.projectionInverse = projectionInverse
this.samples = samples
this.totalSamples = totalSamples
