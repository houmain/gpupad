function check(condition, message) {
  if (!condition)
    throw new Error(message)
}

function save(name) {
  const path = name + "-saved.gpjs"
  app.saveSession(path)
  const data = JSON.parse(app.readTextFile(path))
  check(data.version === sessionVersion, "Save the current session version")
  return data
}

function convert(name, document) {
  const path = name + ".gpjs"
  check(app.writeTextFile(path, JSON.stringify(document)), "Write fixture")
  app.loadSession(path)
  return save(name)
}

check(app.session.version === sessionVersion && app.session.properties().some(
  p => p.name === "version" && p.type === "string"), "Session version property")
app.session.version = "1.2"
check(app.session.version === sessionVersion, "Version is read-only")
const old = save("old")
const [copy, indirect, compute] = old.items[0].items
check(copy.callType === "Copy" && copy.resourceId === 10 && copy.fromResourceId === 11,
      "Convert before strict validation, including nested Calls")
check(indirect.indirectBufferBlockId === 15 && !("launchSize" in indirect), "Indirect ray dispatch")
check(compute.workGroups === "[Math.ceil(512 / 8), 2]", "Preserve dispatch expressions")
check(JSON.parse(app.readTextFile("old.gpjs")).version === "4.10", "Leave original file intact")
check(JSON.stringify(convert("roundtrip", old)) === JSON.stringify(old), "Round-trip a saved session")

for (const renderer of ["Vulkan", "Direct3D"]) {
  for (const flipViewport of [false, true]) {
    const name = renderer + "-" + flipViewport
    const saved = convert(name, {
      type: "Session", version: "4.11", renderer, flipViewport, reverseCulling: true,
    })
    check(saved.flipViewport === (renderer === "Vulkan" ? !flipViewport : flipViewport),
          renderer + " viewport conversion")
    check(saved.reverseWinding && !("reverseCulling" in saved), "Rename Reverse Culling")
    // Development builds can still derive a 4.x version from the latest tag.
    saved.version = "4.10"
    const again = convert(name + "-roundtrip", saved)
    check(again.flipViewport === saved.flipViewport && again.reverseWinding,
          renderer + " viewport round-trip")
  }
}
const gl = convert("opengl", { type: "Session", version: "5.0", renderer: "OpenGL",
  flipViewport: true, reverseWinding: true })
check(gl.reverseWinding && !("flipViewport" in gl), "OpenGL saves only Reverse Winding")

const call = (callType, fields) => Object.assign({ type: "Call", checked: false, callType }, fields)
const uniform = editor => ({ type: "Binding", editor, values: ["1", "2", "3", "4", "5", "6"] })
const custom = { items: [call("ClearBuffer", { bufferId: 7 })] }
const legacy = convert("legacy", { type: "Session", custom, items: [
  call("DrawIndexed", { indexBufferBlockId: 12, baseVertex: "-1" }),
  call("DrawIndexedIndirect", { indexBufferBlockId: 12, indirectBufferBlockId: 13 }),
  call("ClearTexture", { textureId: 3 }),
  call("SwapTextures", { textureId: 4, fromTextureId: 3 }),
  call("ClearBuffer", { bufferId: 7 }),
  call("CopyBuffer", { bufferId: 7, fromBufferId: 8 }),
  call("SwapBuffers", { bufferId: 8, fromBufferId: 7 }),
  call("Compute", { workGroupsX: "x", workGroupsY: "1", workGroupsZ: "1" }),
  call("DrawMeshTasks", { workGroupsY: "y", workGroupsZ: "z" }),
  call("TraceRays", { workGroupsX: "w", workGroupsY: "h" }),
  uniform("Expression"), uniform("Expression3"), uniform("Expression2x3"), uniform("Color"),
] })
const items = legacy.items
check(items[0].callType === "Draw" && items[0].indexBufferBlockId === 12 &&
      items[0].baseVertex === "-1" && items[1].callType === "DrawIndirect" &&
      items[1].indexBufferBlockId === 12 && items[1].indirectBufferBlockId === 13, "Indexed draws")
check(items.slice(2, 7).map(c => c.callType).join() === "Clear,Swap,Clear,Copy,Swap" &&
      items.slice(2, 7).map(c => c.resourceId).join() === "3,4,7,7,8" &&
      items.slice(2, 7).map(c => c.fromResourceId).join() === ",3,,8,7", "Resource Calls")
check(items[7].workGroups === "x" && items[8].workGroups === "[1, y, z]" &&
      items[9].launchSize === "[w, h]", "Dispatch dimensions")
check(!items[10].editor && !items[11].editor && items[12].editor.columns === 2 &&
      items[12].values.join() === "1,2,3,4,5,6" && items[13].editor.type === "Color", "Editors")
check(legacy.custom.items[0].callType === "ClearBuffer", "Ignore item-like custom data")
check(convert("array", [call("ClearBuffer", { bufferId: 21 })]).items[0].resourceId === 21,
      "Bare item array")

const current = convert("current", { type: "Session", items: [
  call("Draw", { indexBufferBlockId: 12 }),
  call("Compute", { workGroups: "[2, 4]" }),
  uniform({ type: "Range", min: -2, max: 3 }),
  { type: "Binding", bindingType: "Texture", textureId: 3 },
] }).items
check(current[0].indexBufferBlockId === 12 && current[1].workGroups === "[2, 4]" &&
      current[2].editor.min === -2 && current[3].textureId === 3, "Unversioned current session")
console.log("Session version passed")
