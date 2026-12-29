const inspector = app.inspector
if (!app.writeTextFile("helper.js", "exports.offset = math.translation(4, 5, 6)[12]"))
  throw new Error("Cannot create library")
if (!app.writeTextFile("local-tools.JS", "exports.offset = helper.offset + 1"))
  throw new Error("Cannot create mixed-case library")
app.session.libraries = ["transform as math", "helper.js", "gl-matrix", "local-tools.JS"]
if (app.session.libraries.join() !== "transform as math,helper.js,gl-matrix,local-tools.JS")
  throw new Error("Session library property")
app.saveSession("session-libraries.gpjs")
const saved = JSON.parse(app.readTextFile("session-libraries.gpjs"))
if (saved.libraries.join() !== app.session.libraries.join())
  throw new Error("Session library serialization")

app.session.insert({ type: "Script", executeOn: "ResetEvaluation" }).setSource(`
const imported = app.loadLibrary("transform")
if (typeof math !== "undefined") {
  const local = app.loadLibrary("local-tools.JS")
  if (local_tools !== local || local.offset !== 5)
    throw new Error("Mixed-case file extension and derived global name")
  if (math !== imported || helper.offset !== 4 || !gl_matrix.mat4)
    throw new Error("Library order, aliases or cache")
  this.count = 0
} else if (typeof helper !== "undefined" || typeof gl_matrix !== "undefined" || transform !== imported) {
  throw new Error("Stale library globals")
}
`)
app.session.insert({ type: "Binding", name: "Offset",
  values: ["typeof helper === 'undefined' ? transform.identity()[0] : helper.offset + count"] })
app.session.insert({ type: "Call", callType: "Evaluate", code: `
if (typeof helper !== "undefined")
  ++this.count
` })

const group = app.session.insert({ type: "CallGroup" })
const report = app.session.insert({ type: "Call", callType: "Invoke", callGroupId: group.id })
let frame = 0
inspector.updated.connect(() => {
  const offset = inspector.findCalls(report.id)[0].bindings.find(b => b.name === "Offset")
  if (offset?.values[0] !== [4, 5, 1][frame]) {
    console.error("Library state on frame " + frame + ": " + offset?.values[0])
    return
  }
  ++frame
  if (frame === 2)
    app.session.libraries = ["transform"]
  if (frame < 3)
    app.evaluate()
  else
    console.log("Session libraries passed")
})
