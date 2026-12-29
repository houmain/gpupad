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

app.saveSession("binding-editors.gpjs")
const saved = JSON.parse(app.readTextFile("binding-editors.gpjs")).items
check(saved[0].editor?.type === "Expressions" && saved[0].editor.columns === 1, "Preserve explicit editor settings")
check(!("editor" in saved[2]), "Omit empty editor map")
check(saved[1].editor.columns === 3 && saved[1].values[5] === "2 * 3", "Save typed grid properties")
check(saved[3].editor.type === "Color" && saved[3].editor.colorSpace === "Linear",
      "Save color editor settings")

const copy = app.session.insert(Object.assign({}, saved[1], { id: 0, name: "Copy" }))
check(copy.editor.columns === 3 && copy.$values.join() === "1,2,3,4,5,6", "Restore grid")
copy.editor = { columns: 7 }
check(copy.editor.columns === 7 && copy.values.length === 6,
      "Replace grid settings and keep incomplete grids intact")
console.log("Binding editors passed")
