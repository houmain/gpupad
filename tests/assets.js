function check(value, message) {
  if (!value)
    throw new Error(message)
}

const scene = "scenes/gpupad-test-scene"
const session = "sessions/gpupad-test-session"
function fixture(key, entry, metadata = "") {
  check(app.makeDirectory(key), "Create " + key)
  check(app.writeTextFile(key + "/readme.md", "# Test\n" + metadata + "\nFixture."), "README")
  check(app.writeTextFile(key + "/" + entry, "{}"), entry)
}
fixture(scene, "Model.gltf")
fixture(session, "Example.gpjs", "`dependencies: " + scene + "`\n")

const assets = app.loadLibrary("assets")
const path = assets.getEntryFileName(scene)
check(path.endsWith("/" + scene + "/Model.gltf"), "Resolve the local entry without a catalog")
check(assets.getDirectory(scene) + "/Model.gltf" === path, "Resolve scene directory")
check(assets.getDirectory(session).endsWith("/" + session), "Resolve session directory")
check(app.readTextFile(path) === "{}", "Read scene")
check(app.assetDirectories("scenes").includes(app.userAssetDirectory("scenes")), "Scene roots")
assets.list({ offline: true })
check(assets.get(scene).entryFileName === path, "Discover scene")
check(assets.install(scene).entryFileName === path, "Reuse installed scene")
check(assets.get(session).dependencies[0] === scene, "Read scene dependency")
check(!assets.plan(session).length, "Reuse local scene")

for (const key of ["scenes/gpupad-missing-scene", "scenes/../sessions", scene + "/extra"]) {
  for (const lookup of [assets.getEntryFileName, assets.getDirectory]) {
    let failed = false
    try {
      lookup(key)
    } catch (error) {
      failed = true
    }
    check(failed, "Expected lookup failure for " + key)
  }
}
console.log("Scene assets passed")
