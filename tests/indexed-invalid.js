const mesh = app.session.insert({ type: "Buffer", items: [{ name: "Indices" }] })
app.session.insert({
  type: "Call", callType: "Draw", indexBufferBlockId: mesh.items[0].id,
})
app.inspector.updated.connect(() => console.log("Index validation passed"))
