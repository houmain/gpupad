// The last row is a separate Block. A third command would fit in the
// Buffer but is outside the selected Block.
const inspector = app.inspector
const program = app.session.insert({
  type: "Program", items: [{ shaderType: "Vertex" }, { shaderType: "Fragment" }],
})
program.items[0].setSource('#version 450\nvoid main() { gl_Position = vec4(0, 0, 0, 1); }')
program.items[1].setSource('#version 450\nlayout(location=0) out vec4 c; void main() { c = vec4(1); }')
const color = app.session.insert({ type: "Texture", format: "RGBA8_UNorm", width: "1", height: "1" })
const target = app.session.insert({ type: "Target", items: [{ textureId: color.id }] })
function block(offset, rowCount, count) {
  return { type: "Block", offset, rowCount, items: [{ dataType: "Uint32", count }] }
}
const commands = app.session.insert({ type: "Buffer", items: [
  block("4", "2", 4), block("36", "1", 4), block("2", "1", 4), block("0", "1", 5),
] })
commands.setData(new Uint32Array(13))
function draw(index, drawCount) {
  app.session.insert({
    type: "Call", callType: "DrawIndirect", programId: program.id, targetId: target.id,
    indirectBufferBlockId: commands.items[index].id, drawCount,
  })
}
draw(0, "0")
draw(0, "2")
draw(0, "3")
draw(2, "1")
draw(3, "1")

inspector.updated.connect(() => {
  const statuses = inspector.calls.map(c => c.status).join()
  if (statuses !== "Executed,Executed,Failed,Failed,Failed")
    return console.error("Unexpected indirect draw statuses", statuses)
  console.log("Indirect validation passed")
})
