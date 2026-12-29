// CTest gives each renderer its own writable working directory.
function check(value, message) {
  if (!value)
    throw new Error(message)
}

function expectMissing(name) {
  try {
    app.loadLibrary(name)
  } catch (e) {
    return
  }
  throw new Error("Unexpectedly loaded " + name)
}

const name = "gpupad-resolution-test"
const file = name + ".js"
check(app.makeDirectory("libs"), "Create library directory")
check(app.removeFile(file) && app.removeFile("libs/" + file), "Reset fixtures")
check(app.writeTextFile("libs/" + file, `
exports.origin = 'libs'
exports.itemType = typeof $
`), "Create library")
expectMissing(file)
expectMissing("libs/" + name)

check(app.writeTextFile(file, "exports.origin = 'session'"), "Create local library")
const localLibrary = app.loadLibrary(file)
const library = app.loadLibrary(name)
check(localLibrary.origin === "session" && library.origin === "libs", "Library name collision")
check(library.itemType === "undefined", "Scoped lookup leaked into library")
const alias = app.loadLibrary("libs/" + file)
check(alias === library, "Module aliases")

app.saveSession("libraries.gpjs")
check(app.resolveSessionPath("libraries.gpjs") === app.sessionFileName, "Saved session path")
const original = app.loadLibrary(name)
check(original === library, "Loaded module lost on session change")

// Save As changes the base directory of the existing engine.
check(app.makeDirectory("moved"), "Create new session directory")
const moved = app.resolveSessionPath("moved")
app.saveSession("moved/libraries.gpjs")
check(app.resolveSessionPath(".") === moved, "Save As directory")
check(app.writeTextFile(file, "exports.origin = 'moved'"), "Create moved helper")
const movedHelper = app.loadLibrary(file)
check(movedHelper.origin === "moved", "Stale file resolution after Save As")
check(app.makeDirectory("meshes/cube") && app.writeTextFile("meshes/cube/test.obj", "cube"),
      "Create relative mesh")
const files = app.enumerateFiles("meshes/**/*.obj")
check(files.length === 1 &&
      app.resolveSessionPath(files[0]) === app.resolveSessionPath("meshes/cube/test.obj"),
      "Relative and absolute mesh paths")

// Each action has its own files, even when called from another action.
for (const id of ["outer", "inner"]) {
  const path = "actions/" + id + "/"
  check(app.makeDirectory(path), "Create action")
  check(app.writeTextFile(path + "private.js", "exports.id = '" + id + "'"), "Create helper")
  check(app.writeTextFile(path + file, "exports.origin = 'action'"), "Create local shadow")
  check(app.writeTextFile(path + "marker.txt", id), "Create marker")
}
check(app.writeTextFile("actions/inner/script.js", `{
  if (app.readTextFile(app.resolveSessionPath("meshes/cube/test.obj")) !== "cube")
    throw new Error("Action could not read session file")
  const helper = app.loadLibrary("private.js")
  const library = app.loadLibrary("${name}")
  this.result = helper.id + "-" + library.origin
}`), "Create inner action")
check(app.writeTextFile("actions/outer/script.js", `{
  const before = app.loadLibrary("private.js")
  const nested = app.callAction("inner")
  const after = app.loadLibrary("private.js")
  this.result = [before.id, nested, after.id, app.readTextFile("marker.txt")].join()
}`), "Create outer action")
check(app.writeTextFile("private.js", "exports.id = 'session'"), "Create session helper")
expectMissing("private")
const sessionHelper = app.loadLibrary("private.js")
check(app.callAction("outer") === "outer,inner-libs,outer,outer", "Nested action directories")
const restored = app.loadLibrary("private.js")
check(restored === sessionHelper && restored.id === "session", "Restore session directory")

check(app.writeTextFile("nested.js", `
const local = $("Gain").values[0]
this.nestedGain = local
`), "Create Script helper")
app.session.insert({ type: "Binding", name: "Gain", values: ["6 * 7"] })
app.session.insert({ type: "Script" }).setSource(`
const imported = app.loadLibrary("${name}")
if (imported.itemType !== "undefined")
  throw new Error("Script lookup leaked into library")
app.evaluateScript("nested.js")
if (this.nestedGain !== 42 || typeof local !== "undefined")
  throw new Error("Nested Script scope")
console.log("Libraries passed")
`)
