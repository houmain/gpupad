const texture = app.session.insert({ type: "Texture", name: "History" })
for (const historyLength of [1, 2])
  app.session.insert({
    type: "Call", callType: "AdvanceHistory", resourceId: texture.id, historyLength,
  })
const state = app.session.insert({ type: "Buffer", items: [{ items: [{ type: "Field" }] }] })
app.session.insert({ type: "Call", callType: "AdvanceHistory", resourceId: state.id })
app.session.insert({ type: "Binding", bindingType: "Buffer", bufferId: state.id, historyIndex: "2" })

app.inspector.updated.connect(() => {
  if (texture.getHistoryAge(0) === -1 && state.getHistoryAge(0) === 0)
    console.log("History validation passed")
})
