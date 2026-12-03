#version 450

uniform mat4 uViewMatrix;
uniform mat4 uProjection;

in vec4 aPosition;
in vec4 aNormal;

out vec3 vNormal;
out vec3 vViewPosition;

void main() {
  vec4 viewPosition = uViewMatrix * aPosition;
  vViewPosition = viewPosition.xyz;
  vNormal = mat3(uViewMatrix) * aNormal.xyz;
  gl_Position = uProjection * viewPosition;
}
