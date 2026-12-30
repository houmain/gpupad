function check(condition, message) {
  if (!condition)
    throw new Error(message)
}

const vector = app.session.insert({ type: "Binding", name: "Vector", values: ["1", "2", "3"] })
check(Object.keys(vector.editor).length === 0, "Default expression grid")
vector.editor = { type: "Expressions", columns: 1 }

const grid = app.session.insert({
  type: "Binding", name: "Grid", editor: { columns: 2 }, values: ["1", "2", "3", "4", "5", "2 * 3"]
})
check(grid.$values.join() === "1,2,3,4,5,6", "Rectangular grid component order")
grid.editor = { columns: 3 }
check(grid.values[5] === "2 * 3" && grid.$values.join() === "1,2,3,4,5,6", "Reshape preserves expressions")

const array = app.session.insert({ type: "Binding", name: "Array", values: ["[[1, 2], [3, 4]]"] })
check(array.values.length === 1 && array.$values.join() === "1,2,3,4", "One cell can supply a matrix")
const tint = app.session.insert({
  type: "Binding", name: "Tint", editor: { type: "Color" }, values: ["0.25", "0.5", "1", "0.4"]
})
tint.editor = { type: "Color", colorSpace: "Linear" }
check(tint.$values.join() === "0.25,0.5,1,0.4", "Assigning editor metadata preserves authored color values")

const call = "tr.compose([0, 0, 0], [0, app.time, 0], 1)"
app.session.libraries = ["transform as tr"]
const model = app.session.insert({
  type: "Binding", name: "Model", editor: { type: "Function", result: "mat4" }, values: [call]
})
const instanceCall = `tr.multiply(
  tr.translation(-0.65, 0, 0),
  tr.rotationY(app.time))`
app.session.insert({
  type: "AccelerationStructure", items: [{ type: "Instance", transform: instanceCall }],
})
const property = app.session.insert({
  type: "Binding", name: "FromVector", editor: { type: "Property" }, values: ['$("Vector").values']
})
check(property.$values.join() === "1,2,3", "Use an item property as the whole Uniform")
const offset = app.session.insert({
  type: "Binding", name: "Offset", editor: { type: "Range", min: -1, max: 2, step: 0.125 },
  values: ["-0.5000", "1e-4"]
})
const enabled = app.session.insert({
  type: "Binding", name: "Enabled", editor: { type: "Toggle" }, values: ["1"]
})
const mode = app.session.insert({
  type: "Binding", name: "Mode", editor: { type: "Choice", options: ["Shaded", "Reflections", "Confidence"] },
  values: ["2"]
})
check(offset.$values.join() === "-0.5,0.0001" && enabled.$value === 1 && mode.$value === 2,
      "Controls do not constrain Uniform evaluation")
app.saveSession("binding-editors.gpjs")
const saved = JSON.parse(app.readTextFile("binding-editors.gpjs")).items
check(saved[0].editor?.type === "Expressions" && saved[0].editor.columns === 1, "Preserve explicit editor settings")
check(!("editor" in saved[2]), "Omit empty editor map")
check(saved[1].editor.columns === 3 && saved[1].values[5] === "2 * 3", "Save typed grid properties")
check(saved[3].editor.type === "Color" && saved[3].editor.colorSpace === "Linear",
      "Save color editor settings")

check(saved[4].editor.type === "Function" && saved[4].editor.result === "mat4" &&
      saved[4].values.length === 1 &&
      saved[4].values[0] === call, "Save the entire function call")
const instance = saved[5].items[0]
check(instance.transform === instanceCall && !("editor" in instance),
      "Store an Instance transform as a single expression")
check(saved[6].editor.type === "Property" && saved[6].values[0] === '$("Vector").values',
      "Save a Property reference as an expression")
check(saved[7].editor.type === "Range" && saved[7].editor.min === -1 &&
      saved[7].editor.max === 2 && saved[7].editor.step === 0.125 &&
      saved[7].values.join() === "-0.5000,1e-4", "Save Range settings and exact expressions")
check(saved[8].editor.type === "Toggle" && saved[8].values[0] === "1", "Save Toggle")
check(saved[9].editor.type === "Choice" &&
      saved[9].editor.options.join() === "Shaded,Reflections,Confidence" && saved[9].values[0] === "2",
      "Save Choice labels and selection")
const restored = app.session.insert(Object.assign({}, saved[9], { id: 0, name: "Restored" }))
check(restored.editor.options[restored.$value] === "Confidence", "Restore Choice options")
restored.editor = { type: "Choice", options: ["Shaded"] }
check(restored.value === "2" && restored.$value === 2, "Removing a label preserves the stored index")
offset.editor = { type: "Range", min: 1, max: 3 }
check(offset.values.join() === "-0.5000,1e-4", "A new range does not clamp existing components")
offset.values = [...offset.values, "0", "0"]
check(offset.$values.join() === "-0.5,0.0001,0,0" && offset.editor.min === 1,
      "A Range uses the length of the component list")
for (const type of ["Range", "Toggle", "Choice"]) {
  property.editor = { type }
  check(property.value === '$("Vector").values', "Changing to " + type + " preserves formulas")
}
property.editor = {}
check(property.values[0] === '$("Vector").values', "Changing the editor preserves a reference")
model.editor = { type: "Function", result: "quat" }
check(model.values[0] === call, "Filtering functions preserves the expression")
model.editor = {}
check(model.values.length === 1 && model.values[0] === call, "Switch to Expressions")
model.editor = saved[4].editor
check(model.values[0] === call, "Switch back to Function")

const copy = app.session.insert(Object.assign({}, saved[1], { id: 0, name: "Copy" }))
check(copy.editor.columns === 3 && copy.$values.join() === "1,2,3,4,5,6", "Restore grid")
copy.editor = { columns: 7 }
check(copy.editor.columns === 7 && copy.values.length === 6,
      "Replace grid settings and keep incomplete grids intact")
console.log("Binding editors passed")
