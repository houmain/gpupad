// The renderer and the action must see exactly the requested position.
const inspector = app.inspector
const group = app.session.insert({ type: "CallGroup" })
app.session.insert({
  type: "Call", callType: "Invoke", callGroupId: group.id, items: [
    { name: "Position", values: ["app.frame", "app.time"] },
  ],
})
function setPosition(frame, time) {
  app.frame = frame
  app.time = time
  app.evaluate()
}
const steps = [
  [0, 0, () => setPosition(48, 2)],
  [48, 2, () => setPosition(48, 2)],
  [48, 2, () => app.evaluate()],
  [49, 2 + 1 / 60, () => setPosition(3, 0.125)],
  [3, 0.125, () => {
    app.frame = 2
    app.evaluate()
  }],
  [2, 0.125, () => {
    app.time = 0.05
    app.evaluate()
  }],
  [2, 0.05, () => setPosition(0, 0)],
  [0, 0, () => app.evaluate()],
  [1, 1 / 60, () => app.evaluate(true)],
  [0, 0, () => console.log("Time control passed")],
]
let previousTime = 0
inspector.updated.connect(() => {
  try {
    const [frame, time, next] = steps.shift()
    const position = inspector.calls[0].bindings[0].values
    if (inspector.frame !== frame || app.frame !== frame ||
        Math.abs(inspector.time - time) > 1e-8 || Math.abs(app.time - time) > 1e-8 ||
        Math.abs(app.timeDelta - (time - previousTime)) > 1e-8 ||
        position[0] !== frame || Math.abs(position[1] - time) > 1e-6)
      throw new Error("Unexpected position " + [app.frame, app.time, app.timeDelta, position])
    previousTime = time
    next()
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
