"use strict"

const { mat3, mat4, quat, vec3, vec4 } = app.loadLibrary("gl-matrix")

/** @typedef {number[]} vec3 */
/** @typedef {number[]} quat */
/** @typedef {number[]} mat3 */
/** @typedef {number[]} mat4 */

/**
 * Return the 4x4 identity matrix.
 * @returns {mat4}
 * @example identity()
 */
function identity() {
  return mat4.identity([])
}

/**
 * Translate along X, Y and Z.
 * @param {number} x
 * @param {number} y
 * @param {number} z
 * @returns {mat4}
 * @example translation(0, 0, 0)
 */
function translation(x, y, z) {
  return mat4.fromTranslation([], [x, y, z])
}

/**
 * Scale along X, Y and Z.
 * @param {number} x
 * @param {number} [y]
 * @param {number} [z]
 * @returns {mat4}
 * @example scaling(1, 1, 1)
 */
function scaling(x, y = x, z = x) {
  return mat4.fromScaling([], [x, y, z])
}

/**
 * Rotate around X by an angle in radians.
 * @param {number} angle
 * @returns {mat4}
 * @example rotationX(0)
 */
function rotationX(angle) {
  return mat4.fromXRotation([], angle)
}

/**
 * Rotate around Y by an angle in radians.
 * @param {number} angle
 * @returns {mat4}
 * @example rotationY(0)
 */
function rotationY(angle) {
  return mat4.fromYRotation([], angle)
}

/**
 * Rotate around Z by an angle in radians.
 * @param {number} angle
 * @returns {mat4}
 * @example rotationZ(0)
 */
function rotationZ(angle) {
  return mat4.fromZRotation([], angle)
}

/**
 * Rotate around an axis by an angle in radians.
 * @param {vec3} axis
 * @param {number} angle
 * @returns {mat4}
 * @example rotation([0, 1, 0], 0)
 */
function rotation(axis, angle) {
  const result = mat4.fromRotation([], angle, axis)
  if (!result)
    throw new Error("Rotation requires a nonzero axis")
  return result
}

function unitQuaternion(q) {
  if (q.length !== 4)
    throw new Error("A quaternion requires four components")
  const length = Math.hypot(q[0], q[1], q[2], q[3])
  if (!length || !Number.isFinite(length))
    throw new Error("A quaternion must be finite and nonzero")
  return quat.scale([], q, 1 / length)
}

/**
 * Build an XYZW quaternion from an axis and an angle in radians.
 * @param {vec3} axis
 * @param {number} angle
 * @returns {quat}
 * @example quaternion([0, 1, 0], 0)
 */
function quaternion(axis, angle) {
  const length = Math.hypot(axis[0], axis[1], axis[2])
  if (!length || !Number.isFinite(length))
    throw new Error("Rotation requires a nonzero axis")
  return quat.setAxisAngle([], vec3.scale([], axis, 1 / length), angle)
}

/**
 * Rotate around fixed X, Y and Z axes in order, in radians.
 * @param {number} x
 * @param {number} y
 * @param {number} z
 * @returns {quat}
 * @example quaternionFromEuler(0, 0, 0)
 */
function quaternionFromEuler(x, y, z) {
  // Fixed axes, X first. gl-matrix post-multiplies each rotation.
  const q = quat.identity([])
  quat.rotateZ(q, q, z)
  quat.rotateY(q, q, y)
  return quat.rotateX(q, q, x)
}

/**
 * Compose rotations in written order, applying the rightmost first.
 * @param {...quat} quaternions
 * @returns {quat}
 * @example multiplyQuaternions([0, 0, 0, 1], [0, 0, 0, 1])
 */
function multiplyQuaternions(...quaternions) {
  const result = quat.identity([])
  for (const q of quaternions)
    quat.multiply(result, result, unitQuaternion(q))
  return unitQuaternion(result)
}

/**
 * Interpolate rotations along the shortest arc from a to b.
 * @param {quat} a
 * @param {quat} b
 * @param {number} t
 * @returns {quat}
 * @example slerp([0, 0, 0, 1], [0, 1, 0, 0], 0.5)
 */
function slerp(a, b, t) {
  return unitQuaternion(quat.slerp([], unitQuaternion(a), unitQuaternion(b), t))
}

/**
 * Build a rotation matrix from an XYZW quaternion.
 * @param {quat} q
 * @returns {mat4}
 * @example rotationQuaternion([0, 0, 0, 1])
 */
function rotationQuaternion(q) {
  return mat4.fromQuat([], unitQuaternion(q))
}

/**
 * Scale, rotate and translate. Rotation takes XYZ angles in radians or an XYZW quaternion.
 * @param {vec3} [translation]
 * @param {(vec3|quat)} [rotation]
 * @param {(number|vec3)} [scale]
 * @returns {mat4}
 * @example compose([0, 0, 0], [0, 0, 0], [1, 1, 1])
 */
function compose(translation = [0, 0, 0], rotation = [0, 0, 0, 1], scale = 1) {
  if (typeof scale === "number")
    scale = [scale, scale, scale]
  if (translation.length !== 3 || scale.length !== 3)
    throw new Error("Translation and scale require three components")
  const q = rotation.length === 3 ? quaternionFromEuler(...rotation) : unitQuaternion(rotation)
  return mat4.fromRotationTranslationScale([], q, translation, scale)
}

/**
 * Multiply 4x4 matrices in written order, applying the rightmost first.
 * @param {...mat4} matrices
 * @returns {mat4}
 * @example multiply(identity(), identity())
 */
function multiply(...matrices) {
  const result = identity()
  for (const matrix of matrices)
    mat4.multiply(result, result, matrix)
  return result
}

/**
 * Invert a nonsingular 4x4 matrix.
 * @param {mat4} matrix
 * @returns {mat4}
 * @example inverse(identity())
 */
function inverse(matrix) {
  const result = mat4.invert([], matrix)
  if (!result)
    throw new Error("Cannot invert a singular transform")
  return result
}

/**
 * Exchange rows and columns of a 4x4 matrix.
 * @param {mat4} matrix
 * @returns {mat4}
 * @example transpose(identity())
 */
function transpose(matrix) {
  return mat4.transpose([], matrix)
}

/**
 * Return the 3x3 inverse transpose for transforming normals.
 * @param {mat4} matrix
 * @returns {mat3}
 * @example normalMatrix(identity())
 */
function normalMatrix(matrix) {
  const result = mat3.normalFromMat4([], matrix)
  if (!result)
    throw new Error("A singular transform has no normal matrix")
  return result
}

/**
 * Build a view matrix looking from eye towards center.
 * @param {vec3} eye
 * @param {vec3} center
 * @param {vec3} [up]
 * @returns {mat4}
 * @example lookAt([0, 0, 5], [0, 0, 0], [0, 1, 0])
 */
function lookAt(eye, center, up = [0, 1, 0]) {
  return mat4.lookAt([], eye, center, up)
}

/**
 * Use a vertical field of view in radians and an aspect ratio or texture size.
 * @param {number} fovY
 * @param {(number|number[])} aspectOrSize
 * @param {number} near
 * @param {number} far
 * @param {boolean} [zeroToOne] - Override the renderer depth range.
 * @returns {mat4}
 * @example perspective(Math.PI / 4, 1, 0.1, 100)
 */
function perspective(fovY, aspectOrSize, near, far, zeroToOne = app.session.renderer !== "OpenGL") {
  const aspect = typeof aspectOrSize === "number" ? aspectOrSize : aspectOrSize[0] / aspectOrSize[1]
  const project = zeroToOne ? mat4.perspectiveZO : mat4.perspective
  return project([], fovY, aspect, near, far)
}

/**
 * Project an axis-aligned box using the renderer depth range.
 * @param {number} left
 * @param {number} right
 * @param {number} bottom
 * @param {number} top
 * @param {number} near
 * @param {number} far
 * @param {boolean} [zeroToOne] - Override the renderer depth range.
 * @returns {mat4}
 * @example ortho(-1, 1, -1, 1, 0.1, 100)
 */
function ortho(left, right, bottom, top, near, far, zeroToOne = app.session.renderer !== "OpenGL") {
  const project = zeroToOne ? mat4.orthoZO : mat4.ortho
  return project([], left, right, bottom, top, near, far)
}

/**
 * Map clip coordinates to texture UV and depth after division by W.
 * @returns {mat4}
 * @example clipToTexture()
 */
function clipToTexture() {
  const { renderer, flipViewport } = app.session
  const gl = renderer === "OpenGL"
  const invertY = renderer === "Vulkan" ? flipViewport : renderer === "Direct3D" && !flipViewport
  return [
    0.5, 0, 0, 0,
    0, invertY ? -0.5 : 0.5, 0, 0,
    0, 0, gl ? 0.5 : 1, 0,
    0.5, 0.5, gl ? 0.5 : 0, 1,
  ]
}

/**
 * Map texture UV and depth back to homogeneous clip coordinates.
 * @returns {mat4}
 * @example textureToClip()
 */
function textureToClip() {
  return inverse(clipToTexture())
}

/**
 * Transform a 3D point and divide by W.
 * @param {mat4} matrix
 * @param {vec3} point
 * @returns {vec3}
 * @example transformPoint(identity(), [0, 0, 0])
 */
function transformPoint(matrix, point) {
  const [x, y, z, w] = vec4.transformMat4([], [point[0], point[1], point[2], 1], matrix)
  if (!w)
    throw new Error("Cannot project a point with zero w")
  return [x / w, y / w, z / w]
}

/**
 * Transform a 3D direction, ignoring translation.
 * @param {mat4} matrix
 * @param {vec3} direction
 * @returns {vec3}
 * @example transformDirection(identity(), [0, 0, -1])
 */
function transformDirection(matrix, direction) {
  const [x, y, z] = vec4.transformMat4([], [direction[0], direction[1], direction[2], 0], matrix)
  return [x, y, z]
}

module.exports = {
  identity, translation, scaling, rotationX, rotationY, rotationZ, rotation,
  compose, quaternion, quaternionFromEuler, multiplyQuaternions, slerp, rotationQuaternion,
  multiply, inverse, transpose, normalMatrix, lookAt, perspective, ortho,
  clipToTexture, textureToClip, transformPoint, transformDirection,
}
