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

check(app.writeTextFile("libs/" + file, "exports.origin = 'libs'"), "Create library")
const library = app.loadLibrary(file)
check(library.origin === "libs" && app.loadLibrary(name) === library, "Module aliases")

// A higher-priority file becomes visible after changing the session.
check(app.writeTextFile(file, "exports.origin = 'base'"), "Create local library")
check(app.loadLibrary(name) === library, "Repeated lookup changed resolution")
app.saveSession("libraries.gpjs")
check(app.loadLibrary(name).origin === "base", "Stale resolution after session change")
check(app.loadLibrary("libs/" + file) === library, "Loaded module lost on session change")
console.log("Libraries passed")
