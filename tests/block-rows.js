function check(condition, message) {
  if (!condition)
    throw new Error(message)
}

function rejects(f, message) {
  try {
    f()
  } catch (e) {
    check(e.message.includes(message), e.message)
    return
  }
  throw new Error("Missing error for " + message)
}

function field(name, dataType, count = 1, padding = 0) {
  return { type: "Field", name, dataType, count, padding }
}

// The first byte of every multi-byte value is deliberately unaligned.
const buffer = app.session.insert({ type: "Buffer", items: [
  { type: "Block", offset: "1 + 2", items: [
    field("a", "Int8"), field("b", "Uint8"), field("c", "Uint16"), field("d", "Int16"),
    field("position", "Float", 3, 2), field("e", "Int32"), field("f", "Uint32"),
    field("g", "Double"), field("h", "Int64"), field("i", "Uint64"),
  ] },
  { type: "Block", offset: "107", items: [field("tail", "Uint8")] },
] })
const block = buffer.items[0]
check(block.getRows() === undefined, "No backing data")
block.setRows([{ a: 42 }])
check(new Uint8Array(buffer.getData()).slice(0, 4).join() === "0,0,0,42", "Zero prefix")
block.rowCount = "2"
rejects(() => block.getRows(), "exceed")
check(block.getRows(0, 1)[0].a === 42, "Read only the requested range")
buffer.setData(new Uint8Array(108).fill(255))
const row = { i: new Uint64(23, 0xeeffffff), h: new Int64(17, 0xffffffff), g: Math.PI,
  f: 0xffffffff, e: -2000000000, d: -32768, c: 65535, b: 255, a: -128, position: [1, 2, 3] }
block.setRows([row, { position: new Float32Array([4, 5, 6]) }])
check(block.$rowCount === 2 && block.$stride === 52, "Block dimensions")
const bytes = new Uint8Array(buffer.getData())
check(bytes[2] === 255 && bytes[3] === 128 && bytes[21] === 0 && bytes[22] === 0 &&
      bytes[55] === 0 && bytes[106] === 0 && bytes[107] === 255, "Offsets and padding")
const rows = block.getRows()
for (const key of ["a", "b", "c", "d", "e", "f", "g"])
  check(rows[0][key] === row[key] && rows[1][key] === 0, "Scalar " + key)
check(rows[0].h instanceof Int64 && rows[0].i instanceof Uint64 &&
      rows[0].h.high === 0xffffffff && rows[0].h.low === 17 &&
      rows[0].i.high === 0xeeffffff && rows[0].i.low === 23, "64-bit fields")
check(rows[0].position.y === 2 && block.getRows(1)[0].position.b === 6, "Vector aliases")
rows[0].position[0] = 9
check(block.getRows(0, 1)[0].position.x === 1 && !block.getRows(2).length, "Snapshot and range")
rejects(() => block.getRows(-1), "range")
rejects(() => block.getRows(1, 2), "range")
rejects(() => block.getRows(0.5), "range")
rejects(() => block.setRows([{ bad: 0 }]), "bad")
rejects(() => block.setRows([{}, { position: [1, 2] }]), "Float[3]")
rejects(() => block.setRows([{ a: 128 }]), "Int8")
rejects(() => block.setRows([{ h: new Uint64() }]), "Int64")
check(block.$rowCount === 2 && new Uint8Array(buffer.getData()).join() === bytes.join(),
      "Failed writes must leave data intact")
block.setRows(rows)
check(block.getRows(0, 1)[0].position.x === 9, "Write back an edited snapshot")
block.setRows([])
check(block.$rowCount === 0 && !block.getRows().length && buffer.items[1].getRows()[0].tail === 255,
      "Empty write")
const duplicate = app.session.insert({ type: "Buffer", items: [
  { type: "Block", items: [field("x", "Float"), field("x", "Float")] },
] }).items[0]
rejects(() => duplicate.setRows([{ x: 1 }]), "Duplicate")
rejects(() => duplicate.getRows(), "Duplicate")

// A property getter can change the layout while setRows is packing data.
const editable = app.session.insert({ type: "Buffer", items: [
  { type: "Block", items: [field("x", "Uint32")] },
] }).items[0]
editable.setRows([{ x: 17 }])
for (const type of ["Uint8", "Float"]) {
  rejects(() => editable.setRows([{ get x() {
    editable.items[0].dataType = type
    return 42
  } }]), "layout changed")
  editable.items[0].dataType = "Uint32"
  check(editable.$rowCount === 1 && editable.getRows()[0].x === 17, "Preserve rows on layout change")
}
rejects(() => editable.setRows([{ get x() {
  editable.offset = "4"
  return 42
} }]), "layout changed")
editable.offset = "0"
check(editable.getRows()[0].x === 17, "Preserve data when the offset changes")

// Write and read in the very same Script, then consume the rows on the GPU.
const inspector = app.inspector
function records(name) {
  return app.session.insert({ type: "Buffer", name, items: [
    { type: "Block", name: "Records", items: [field("v", "Float", 3), field("id", "Uint32")] },
  ] })
}
const input = records("Input")
const output = records("Output")
output.setData(new Float32Array(8))
app.session.insert({ type: "Script", executeOn: "ResetEvaluation" }).setSource(`
  const block = app.session.getItem("Input/Records")
  block.setRows([{ id: 7 }, { v: [3, 5, 7], id: 10 }])
  if (block.getRows(1, 1)[0].v.g !== 5)
    throw new Error("Missing rows in Script")
`)
app.session.insert({ type: "Call", callType: "Copy", fromResourceId: input.id, resourceId: output.id })
inspector.updated.connect(() => {
  const values = output.items[0].getRows()
  if (values.length === 2 && values[0].id === 7 && values[1].id === 10 && values[1].v.z === 7)
    console.log("Block rows passed")
  else
    console.error("Incorrect copied rows", values)
})
