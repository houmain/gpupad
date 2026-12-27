// CTest gives each renderer its own writable working directory.
function check(value, message) {
  if (!value)
    throw new Error(message)
}

app.session.renderer = testRenderer
const name = "gpupad-resolution-test"
const file = name + ".js"
check(app.makeDirectory("libs"), "Create library directory")
check(app.removeFile(file) && app.removeFile("libs/" + file), "Reset fixtures")
let missing = false
try {
  app.loadLibrary(file)
} catch (e) {
  missing = true
}
check(missing, "Missing library did not throw")

check(app.writeTextFile("libs/" + file, `
exports.origin = 'libs'
exports.itemType = typeof $
`), "Create library")
const library = app.loadLibrary(file)
check(library.itemType === "undefined", "Scoped lookup leaked into library")
check(library.origin === "libs" && app.loadLibrary(name) === library, "Module aliases")

// A higher-priority file becomes visible after changing the session.
check(app.writeTextFile(file, "exports.origin = 'base'"), "Create local library")
check(app.loadLibrary(name) === library, "Repeated lookup changed resolution")
app.saveSession("libraries.gpjs")
check(app.loadLibrary(name).origin === "base", "Stale resolution after session change")
check(app.loadLibrary("libs/" + file) === library, "Loaded module lost on session change")
check(app.writeTextFile("nested.js", `
const local = $("Gain").values[0]
this.nestedGain = local
`), "Create Script helper")
app.session.insert({ type: "Binding", name: "Gain", values: ["6 * 7"] })
app.session.insert({ type: "Script" }).setSource(`
if (app.loadLibrary("libs/${file}").itemType !== "undefined")
  throw new Error("Script lookup leaked into library")
app.evaluateScript("nested.js")
if (this.nestedGain !== 42 || typeof local !== "undefined")
  throw new Error("Nested Script scope")
console.log("Libraries passed")
`)
