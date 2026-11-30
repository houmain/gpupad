var middleValue = 20
app.session.getItem("Value0").setData(new Uint32Array([10]))
app.session.getItem("Value1").setData(new Uint32Array([middleValue]))
app.session.getItem("Value2").setData(new Uint32Array([30]))
app.session.getItem("Value3").setData(new Uint32Array([50]))
app.session.getItem("Selection").setData(new Uint32Array([2, 0, 1]))
app.session.getItem("Results").setData(new Uint32Array([
    0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff]))
