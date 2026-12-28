"use strict"

const assets = app.loadLibrary("assets")

class AssetBrowser {
  initializeUi(ui) {
    this.ui = ui
    this.ui.busy = true
    this.ui.statusText = "Loading cached asset catalog..."
  }

  loadCatalog(refresh) {
    this.ui.busy = true
    if (refresh)
      this.ui.statusText = "Checking for asset catalog updates..."
    try {
      const entries = refresh ? assets.refresh() : assets.list({ offline: true })
      this.ui.allAssets = entries
      this.ui.statusText = entries.length + " assets"
    }
    catch (error) {
      this.ui.statusText = "Asset catalog unavailable: " + String(error.message || error)
    }
    this.ui.busy = false
  }

  getAsset(key) {
    return assets.get(key)
  }

  readme(asset) {
    if (!asset)
      return ""
    try {
      return assets.readme(asset.key)
    }
    catch (error) {
      return ""
    }
  }

  pendingInstalls(asset) {
    try {
      return assets.plan(asset.key).filter(key => key !== asset.key)
    }
    catch (error) {
      return []
    }
  }

  run(operation) {
    if (this.ui.busy)
      return
    this.ui.busy = true
    try {
      this.ui.statusText = operation()
    }
    catch (error) {
      this.ui.statusText = String(error.message || error)
    }
    finally {
      this.ui.busy = false
      this.ui.updateDetails()
    }
  }

  install(asset, { open = false, group } = {}) {
    let sessionFile
    this.run(() => {
      const installed = assets.install(asset.key, {
        update: !open,
        onProgress: (step, key) => {
          this.ui.statusText = (step === "build" ? "Building " : "Downloading ")
            + key + "..."
        },
      })
      if (open && installed.collection === "sessions") {
        sessionFile = installed.entryFileName
        return "Opening " + asset.name
      }
      if (open && installed.collection === "scenes") {
        const scene = app.callAction("load-gltf", { fileName: installed.entryFileName, group })
        if (!scene)
          throw new Error("Loading " + asset.name + " failed. See Messages for details.")
        return "Loaded " + asset.name + " into " + scene.name
      }
      return "Installed " + asset.name
    })
    if (sessionFile)
      app.loadSession(sessionFile, true)
  }

  rebuild(asset) {
    this.run(() => {
      this.ui.statusText = "Building " + asset.name + "..."
      assets.rebuild(asset.key)
      return "Rebuilt " + asset.name
    })
  }

  remove(asset) {
    this.run(() => {
      this.ui.statusText = "Removing " + asset.name + "..."
      assets.remove(asset.key)
      return "Removed " + asset.name
    })
  }

  collectionTitle(asset) {
    const collection = asset.collection
    if (collection === "libs")
      return "Library"
    return collection.substring(0, collection.length - 1)
      .replace(/^./, letter => letter.toUpperCase())
  }
}

this.script = new AssetBrowser()
for (const directory of app.assetDirectories("actions")) {
  const uiFiles = app.enumerateFiles(directory + "/asset-browser/ui.qml")
  if (uiFiles.length) {
    const editor = app.openEditor(uiFiles[0])
    editor.title = "Asset Browser"
    this.script.editor = editor
    break
  }
}
