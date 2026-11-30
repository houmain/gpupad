var firstValue = 1
var inputs = new Uint32Array(64)
for (var i = 0; i < 64; ++i)
    inputs[i] = firstValue + i
app.session.getItem("Inputs").setData(inputs)
