// The first and second halves of this stereo PCM file have opposite signs.
const frames = 4800
const wave = new Uint32Array(11 + frames)
wave.set([
  0x46464952, wave.byteLength - 8, 0x45564157, // RIFF, WAVE
  0x20746d66, 16, 0x00020001, 48000, 192000, 0x00100004, // fmt
  0x61746164, frames * 4, // data
])
wave.fill(0x40004000, 11, 11 + frames / 2)
wave.fill(0xc000c000, 11 + frames / 2)
if (!app.writeBinaryFile("samples.wav", wave)) throw new Error("Write samples")

const inspector = app.inspector
app.session.audioSampleRate = 48000
const audio = app.session.insert({
  type: "Texture", fileName: "samples.wav", sourceType: "AudioSamples", audioVolume: 0,
  target: "Target1D", format: "RG32F", width: "800",
})

const expected = [0.5, -0.5]
inspector.updated.connect(() => {
  const value = new Float32Array(audio.getData())[0]
  if (inspector.outdated)
    console.error("Publishing audio marked the evaluation as edited")
  else if (!(Math.abs(value - expected.shift()) < 0.001))
    console.error("Unexpected audio sample", value)
  else if (expected.length) {
    app.time = 0.075
    app.evaluate()
  } else
    console.log("Audio frames passed")
})
