app.session.renderer = testRenderer
if (testRenderer !== "OpenGL")
  app.session.shaderCompiler = "glslang"
if (app.session.renderer !== testRenderer)
  throw new Error("Could not select " + testRenderer)
