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
const renderer = typeof renderAudio !== "undefined" ? app.createSessionRenderer({ audio: true }) : null
const audio = app.session.insert({
  type: "Texture", fileName: "samples.wav", sourceType: "AudioSamples", audioVolume: renderer ? 100 : 0,
  target: "Target1D", format: "RG32F", width: "800",
})

// Neither a corrupt video nor a container without a video track may
// prevent the valid audio source from becoming available.
if (!app.writeTextFile("broken.mp4", "invalid")) throw new Error("Write invalid video")
for (const fileName of ["broken.mp4", "samples.wav"])
  app.session.insert({ type: "Texture", fileName, sourceType: "Video" })

if (renderer) {
  // The sources were added after creating the renderer. Rejecting a second
  // request during startup must leave the first one intact.
  let rejected = 0, received = 0, updates = 0
  renderer.frameReady.connect(frame => {
    if (frame.errorString) {
      ++rejected
      return
    }
    const samples = new Float32Array(frame.audioSamples)
    if (samples.length !== 8 || !samples.every(value => Math.abs(value - 0.5) < 0.001))
      console.error("Missing audio on first request", samples)
    else
      ++received
  })
  renderer.requestFrame({ soundFrameCount: 4 })
  renderer.requestFrame({ soundFrameCount: 1 })
  if (rejected !== 1) throw new Error("Expected duplicate request rejection")

  // Headless mode delivers queued callbacks while processing evaluations.
  inspector.updated.connect(() => {
    if (!received && ++updates < 5) return app.evaluate()
    renderer.close()
    if (received === 1 && rejected === 1) console.log("Media startup passed")
    else console.error("Pending request lost", received, rejected)
  })
} else {
  // Closing a renderer during startup must not cancel ordinary evaluation
  // or deliver a frame to the closed renderer.
  const cancelled = app.createSessionRenderer({ audio: true })
  let delivered = false
  cancelled.frameReady.connect(() => { delivered = true })
  cancelled.requestFrame({ soundFrameCount: 4 })
  cancelled.close()

  const expected = [0.5, -0.5]
  inspector.updated.connect(() => {
    const value = new Float32Array(audio.getData())[0]
    if (delivered)
      console.error("Cancelled request delivered a frame")
    else if (inspector.outdated)
      console.error("Publishing audio marked the evaluation as edited")
    else if (!(Math.abs(value - expected.shift()) < 0.001))
      console.error("Unexpected audio sample", value)
    else if (expected.length) {
      audio.width = "400"
      app.time = 0.075
      app.evaluate()
    } else
      console.log("Audio frames passed")
  })
}
