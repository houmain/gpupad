// The headless view shares the action engine and never gets a window container.
const inspector = app.inspector
this.probe = {}
app.writeTextFile("InspectorView.qml", `import QtQuick
Item {
  Connections {
    target: app.inspector
    function onUpdated() {
      probe.id = app.inspector.calls[0].callId
    }
  }
  Component.onDestruction: probe.closed = true
}`)
const editor = app.openEditor("InspectorView.qml")
const texture = app.session.insert({ type: "Texture", width: "2", height: "2" })
const clear = app.session.insert({ type: "Call", callType: "ClearTexture", textureId: texture.id })
inspector.updated.connect(() => {
  if (probe.id !== clear.id)
    throw new Error("Missing QML update")
  if (!editor.close() || !probe.closed)
    throw new Error("QML view survived closing its editor")
  console.log("Inspector view passed")
})
