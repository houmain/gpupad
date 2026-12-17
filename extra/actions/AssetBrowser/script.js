"use strict"

const manifest = {
  name: "&Asset Browser..."
}

const assets = app.loadLibrary("assets")

class AssetBrowser {
  initializeUi(ui) {
    this.ui = ui
    this.ui.busy = true
    this.ui.statusText = "Loading cached asset catalog..."
  }

  loadCachedCatalog() {
    this.showCatalog(() => assets.list({ offline: true }))
  }

  refreshCatalog() {
    this.ui.statusText = "Checking for asset catalog updates..."
    this.showCatalog(() => assets.refresh())
  }

  showCatalog(load) {
    this.ui.busy = true
    try {
      const entries = load()
      this.ui.setCatalog(entries)
      this.ui.statusText = entries.length + " assets"
    }
    catch (error) {
      this.ui.statusText = "Asset catalog unavailable: " + String(error.message || error)
    }
    this.ui.busy = false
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
      // Include dependencies and any sources left installed after a build failure.
      this.ui.busy = false
      this.ui.setCatalog(assets.list({ offline: true }))
    }
  }

  install(asset, loadAfter = false) {
    let installed
    this.run(() => {
      installed = assets.install(asset.key, {
        update: !loadAfter,
        onProgress: (step, key) => {
          this.ui.statusText = (step === "build" ? "Building " : "Downloading ")
            + key + "..."
        },
      })
      return (loadAfter ? "Opening " : "Installed ") + asset.name
    })
    if (loadAfter && installed)
      app.loadSession(installed.localEntry)
  }

  open(asset) {
    if (asset?.collection === "sessions")
      this.install(asset, true)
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
  const uiFiles = app.enumerateFiles(directory + "/AssetBrowser/ui.qml")
  if (uiFiles.length) {
    const editor = app.openEditor(uiFiles[0])
    editor.title = manifest.name
    this.script.editor = editor
    break
  }
}
