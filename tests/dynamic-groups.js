function check(value, message) {
  if (!value)
    throw new Error(message)
}

const scene = app.session.insert({ type: "Group", name: "Scene", dynamic: true, inlineScope: true })
const mesh = { type: "Buffer", name: "Mesh", items: [
  { name: "Vertices", rowCount: "4", items: [
    { name: "Position", count: 3, padding: 4, custom: { old: true } },
    { name: "Unused" },
  ] },
] }
const material = { type: "BindingSet", name: "Material", items: [
  { name: "albedo", bindingType: "Texture", textureId: -1 },
] }
const color = { type: "Texture", name: "Color", id: -1, width: "4", height: "4" }
scene.replaceItems([material, color, mesh])
const field = scene.getItem("Mesh/Vertices/Position")
const vertices = scene.getItem("Mesh/Vertices")
const binding = scene.getItem("Material/albedo")
check(field.id === mesh.items[0].items[0].id, "Nested ID writeback")
check(color.id > 0 && binding.textureId === color.id && material.items[0].textureId === color.id,
      "Forward reference to a temporary ID")
app.session.insert({ type: "Stream", name: "Stream", items: [{ fieldId: field.id }] })
app.session.insert({ type: "Call", callType: "ClearTexture", textureId: color.id })
app.session.insert({ type: "Call", callType: "ClearBuffer", bufferId: mesh.id })

// Keep a live Item, reorder two siblings and remove a nested field.
scene.replaceItems([
  { type: "Buffer", name: "Mesh", items: [
    { name: "Vertices", items: [{ name: "Position", count: 2 }] },
  ] },
  scene.getItem("Material"),
  { type: "Texture", name: "Color", id: -2, width: "8", height: "8" },
])
check(scene.items.map(i => i.name).join() === "Mesh,Material,Color", "Sibling order")
check(scene.getItem("Mesh/Vertices/Position").id === field.id, "Nested field ID")
check(vertices.items.length === 1 && vertices.rowCount === "1", "Removed children and defaults")
check(field.count === 2 && !field.padding && !field.custom.old, "Refresh reused objects")
check(scene.getItem("Material/albedo").id === binding.id, "Live subtree")
check(scene.getItem("Color").id === color.id, "Texture ID")

for (const invalid of [
  [{ type: "Texture", id: -1 }, { type: "Group", id: -1 }],
  [{ type: "Binding", textureId: -7 }],
  [{ type: "Group", id: scene.id }],
]) {
  let failed = false
  try {
    scene.replaceItems(invalid)
  } catch (error) {
    failed = true
  }
  check(failed && scene.getItem("Color").id === color.id, "Reject invalid IDs before editing")
}

const defaults = scene.getItem("Mesh").insert({})
check(defaults.type === "Block" && defaults.insert({}).type === "Field", "Default child types")
defaults.remove()

const invalidMesh = { type: "Buffer", name: "Invalid", items: [
  { type: "Block", name: "Valid" }, { type: "Texture", name: "Misplaced" },
] }
for (const apply of [() => scene.insert(invalidMesh), () => scene.replaceItems([invalidMesh])]) {
  let failed = false
  try {
    apply()
  } catch (error) {
    failed = true
  }
  check(failed && scene.items.map(i => i.name).join() === "Mesh,Material,Color",
        "Reject invalid children before editing the tree")
}

// A script edits a snapshot first. The same IDs must reach the editor model.
const output = app.session.insert({ type: "Texture", name: "Output" })
app.session.insert({ type: "Call", callType: "ClearTexture", textureId: output.id })
check(app.writeTextFile("generate.js", `
  const output = app.session.getItem("Output")
  output.width = "13"
  output.height = "7"
  const scene = app.session.getItem("Scene")
  scene.replaceItems([
    { type: "Texture", name: "Color", width: "16", height: "16" },
    { type: "Buffer", name: "Mesh", items: [
      { name: "Vertices", items: [{ name: "Position", count: 3 }] },
    ] },
  ])
  if (scene.getItem("Color").id !== ${color.id} ||
      scene.getItem("Mesh/Vertices/Position").id !== ${field.id})
    throw new Error("Generated IDs changed")
  console.log("Generated IDs restored")
`), "Write generator")
app.session.insert({ type: "Script", executeOn: "ResetEvaluation", fileName: "generate.js" })
// Reopening must match saved identities even if fresh IDs now start elsewhere.
app.session.insert({ type: "Group", name: "Later", id: 10000 })
app.saveSession("generated.gpjs")
const saved = JSON.parse(app.readTextFile("generated.gpjs"))
const children = saved.items.find(item => item.name === "Scene").items
check(children.length === 2 && children[1].id === color.id && !children[1].width,
      "Ignore generated references and texture properties")
const position = children[0].items[0].items[0]
check(position.id === field.id && position.name === "Position" && position.type === "Field"
      && Object.keys(position).length === 3, "Only identity and ancestors")

const inspector = app.inspector
inspector.updated.connect(() => {
  check(inspector.calls.some(c => c.callType === "ClearTexture" && c.status === "Executed"),
        "Clear generated texture")
  check(scene.getItem("Color").id === color.id && scene.getItem("Color").width === "16",
        "Editor texture")
  check(scene.getItem("Mesh/Vertices/Position").id === field.id && !scene.findItem("Material"),
        "Editor subtree")
  console.log("Dynamic groups passed")
})
