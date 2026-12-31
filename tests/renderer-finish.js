// Headless evaluation must follow work queued by the completion callback
// even when the chain exceeds the former ten-second timeout.
const inspector = app.inspector
let start
inspector.updated.connect(() => {
  const now = Date.now()
  if (start === undefined) start = now
  if (now - start < 10100)
    app.evaluate()
  else
    console.log("Renderer finish passed", inspector.frame)
})
