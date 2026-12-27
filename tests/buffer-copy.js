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

inspector.updated.connect(() => {
  try {
    check(same, [11, 22, 33])
    check(smaller, [11, 22])
    check(larger, [11, 22, 3, 4])
    console.log("Buffer copy passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
