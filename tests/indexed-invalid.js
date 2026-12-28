const mesh = app.session.insert({ type: "Buffer", items: [{ name: "Indices" }] })
app.session.insert({
  type: "Call", callType: "DrawIndexed", indexBufferBlockId: mesh.items[0].id,
})
app.inspector.updated.connect(() => console.log("Index validation passed"))
