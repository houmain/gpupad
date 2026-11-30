
const handles = [
  app.session.getItem("colors.bin").getDeviceHandle()
]

app.session.getItem("BufferReferences").setData(new Uint64Array(handles))
