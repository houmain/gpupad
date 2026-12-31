const inspector = app.inspector

function buffer(values) {
  const item = app.session.insert({
    type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
  })
  item.setData(new Uint32Array(values))
  return item
}

function copy(source, destination) {
  app.session.insert({
    type: "Call", callType: "Copy", fromResourceId: source.id, resourceId: destination.id,
  })
}

function check(item, expected) {
  const values = new Uint32Array(item.getData())
  if (values.join() !== expected.join())
    throw new Error("Expected " + expected.join() + ", got " + values.join())
}

// Neither buffer has been used by another GPU command before the first copy.
const source = buffer([11, 22, 33])
const same = buffer([0, 0, 0])
const smaller = buffer([0, 0])
const larger = buffer([1, 2, 3, 4])
copy(source, same)
copy(same, smaller)
copy(smaller, larger)
const scratch = buffer([0, 0, 0])
app.session.insert({ type: "Call", callType: "Clear", resourceId: scratch.id })
app.session.insert({ type: "Call", callType: "Swap", resourceId: scratch.id, fromResourceId: source.id })

// Swap must upload both initial values even when it is their first GPU use.
const a = buffer([11])
const b = buffer([22])
const outA = buffer([0])
const outB = buffer([0])
app.session.insert({ type: "Call", callType: "Swap", resourceId: a.id, fromResourceId: b.id })
copy(a, outA)
copy(b, outB)

inspector.updated.connect(() => {
  try {
    check(outA, [22])
    check(outB, [11])
    check(same, [11, 22, 33])
    check(smaller, [11, 22])
    check(larger, [11, 22, 3, 4])
    const clear = inspector.calls.find(c => c.callType === "Clear").properties
    const swap = inspector.calls.find(c => c.callType === "Swap").properties
    if (clear.resourceId.value !== scratch.id || clear.clearColor || clear.clearDepth || clear.clearStencil ||
        swap.resourceId.value !== scratch.id || swap.fromResourceId.value !== source.id)
      throw new Error("Unexpected buffer Call properties")
    const resources = inspector.resources
    const swapped = resources.find(r => r.itemId === scratch.id).accesses
    if (swapped.length !== 2 || swapped[0].usage !== "Clear" || swapped[0].size !== 12 ||
        swapped[1].access !== "Swap" || swapped[1].otherResourceId !== source.id)
      throw new Error("Unexpected buffer clear or swap")
    const from = resources.find(r => r.itemId === same.id).accesses
    const to = resources.find(r => r.itemId === smaller.id).accesses
    if (from.length !== 2 || from[1].usage !== "Copy" || from[1].access !== "Read" ||
        from[1].size !== 8 || from[1].otherResourceId !== smaller.id ||
        to[0].invocationId !== from[1].invocationId || to[0].access !== "Write" ||
        to[0].size !== 8 || to[0].otherResourceId !== same.id)
      throw new Error("Unexpected buffer copy ranges")
    console.log("Buffer copy passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
