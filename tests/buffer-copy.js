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
    type: "Call", callType: "CopyBuffer", fromBufferId: source.id, bufferId: destination.id,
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
app.session.insert({ type: "Call", callType: "ClearBuffer", bufferId: scratch.id })
app.session.insert({ type: "Call", callType: "SwapBuffers", bufferId: scratch.id, fromBufferId: source.id })

inspector.updated.connect(() => {
  try {
    check(same, [11, 22, 33])
    check(smaller, [11, 22])
    check(larger, [11, 22, 3, 4])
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
