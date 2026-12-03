#version 450

in vec3 vNormal;
in vec3 vViewPosition;

out vec4 oColor;

void main() {
  vec3 normal = normalize(vNormal);
  vec3 lightDirection = normalize(vec3(-0.4, 0.8, 0.6));
  float diffuse = max(dot(normal, lightDirection), 0.0);
  float rim = pow(1.0 - abs(dot(normal, normalize(-vViewPosition))), 2.0);
  vec3 color = vec3(0.10, 0.48, 0.92) * (0.25 + 0.75 * diffuse) +
    vec3(0.20, 0.65, 1.0) * rim;
  oColor = vec4(color, 0.80);
}
