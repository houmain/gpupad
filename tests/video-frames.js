// Alternate dark and light 8x8 frames in an uncompressed YUV4MPEG2 stream.
const fileName = "frames.y4m"
const frame = y => "FRAME\n" + String.fromCharCode(y).repeat(64) + "\x80".repeat(32)
const stream = "YUV4MPEG2 W8 H8 F60:1 Ip A1:1 C420jpeg\n" + (frame(50) + frame(200)).repeat(60)
const bytes = new Uint8Array(stream.length)
for (let i = 0; i < bytes.length; ++i) bytes[i] = stream.charCodeAt(i)
if (!app.writeBinaryFile(fileName, bytes)) throw new Error("Write video")

const inspector = app.inspector
const video = app.session.insert({
  type: "Texture", fileName, sourceType: "Video", format: "RGBA8_UNorm",
  width: "16", height: "16", levels: "0",
})
// Both files must have finished conversion, even if one is referenced twice.
if (!app.writeBinaryFile("other.y4m", bytes)) throw new Error("Write second video")
const other = app.session.insert({ type: "Texture", fileName: "other.y4m", sourceType: "Video" })
app.session.insert({ type: "Texture", fileName, sourceType: "Video" })
let editor
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Float32Array(2))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D video;
layout(std430,binding=1) buffer Result { vec2 values; };
void main() {
    values = vec2(texelFetch(video, ivec2(0), 0).r, texelFetch(video, ivec2(0), 4).r);
}
`)
app.session.insert({ type: "Call", callType: "GenerateMipmaps", resourceId: video.id })
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, items: [
    { name: "video", bindingType: "Texture", textureId: video.id,
      samplerId: app.session.insert({ type: "Sampler", mipFilter: "Nearest" }).id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})
let edited = false
app.session.trackItems(video.id, false, (item, action) => {
  if (action === "modified") edited = true
})
inspector.updated.connect(() => {
  const [base, mip] = new Float32Array(result.getData())
  if (edited || inspector.outdated || Math.abs(base - mip) > 0.01) {
    console.error("Video changed during evaluation", base, mip)
    return
  }
  if (!editor) {
    const first = new Uint8Array(other.getData())
    if (inspector.frame !== 0 || !(base > 0 && base < 0.5) ||
        !(first[0] > 0 && first[0] < 128)) {
      console.error("Expected two dark frames on the first evaluation", inspector.frame, base, first[0])
      return
    }
    editor = video.openEditor()
    if (!editor.close()) {
      console.error("Could not close the video editor")
      return
    }
  }
  if (editor.close()) console.error("Generating mipmaps reopened the video editor")
  else if (base > 0.5) console.log("Video frames passed")
  else if (inspector.frame < 100) app.evaluate()
  else console.error("Video did not advance", base)
})
