
let names = [
  "marble.png",
  "planks.jpg",
]

const handles = []
for (let name of names)
  handles.push(app.session.getItem(name).getDeviceHandle())

app.session.getItem("Buffer").setData(new Uint64Array(handles))
