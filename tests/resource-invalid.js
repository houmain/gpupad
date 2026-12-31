const texture = app.session.insert({ type: "Texture", width: "1", height: "1" })
const buffer = app.session.insert({ type: "Buffer", items: [{ items: [{ type: "Field" }] }] })
const invalid = [
  { callType: "Clear" },
  { callType: "GenerateMipmaps", resourceId: buffer.id },
  { callType: "AdvanceHistory", resourceId: buffer.items[0].id },
  { callType: "Copy", resourceId: buffer.id, fromResourceId: texture.id },
  { callType: "Swap", resourceId: texture.id, fromResourceId: buffer.id },
  { callType: "Copy", resourceId: texture.id },
  { callType: "Swap", resourceId: buffer.id, fromResourceId: buffer.id },
]
for (const call of invalid)
  app.session.insert(Object.assign({ type: "Call" }, call))

const inspector = app.inspector
inspector.updated.connect(() => {
  const calls = inspector.calls
  if (calls.length === invalid.length && !inspector.resources.length &&
      calls.every((c, i) => c.status === "Failed" && c.callType === invalid[i].callType))
    console.log("Resource validation passed")
  else
    console.error("Unexpected resource operations", calls.map(c => c.callType + " " + c.status).join())
})
