"use strict"

const manifest = {
  name: "&Asset Browser..."
}

const catalogUrl =
  "https://github.com/houmain/gpupad-assets/releases/latest/download/catalog.json"
const collections = ["sessions", "actions", "libs"]

function normalizedPath(path) {
  return String(path).replace(/\\/g, "/").replace(/\/$/, "")
}

function joinPath(directory, name) {
  return normalizedPath(directory) + "/" + name
}

function fileUrl(fileName) {
  const path = normalizedPath(fileName)
  return encodeURI("file://" + (path.startsWith("/") ? "" : "/") + path)
}

function parentDirectory(fileName) {
  const path = normalizedPath(fileName)
  return path.substring(0, path.lastIndexOf("/"))
}

function baseName(path) {
  const value = normalizedPath(path)
  return value.substring(value.lastIndexOf("/") + 1)
}

function titleForCollection(collection) {
  if (collection === "libs")
    return "Library"
  return collection.substring(0, collection.length - 1)
    .replace(/^./, letter => letter.toUpperCase())
}

class AssetBrowser {
  initializeUi(ui) {
    this.ui = ui
    this.readmeCache = new Map()
    this.refresh()
  }

  setKeepOpen(keepOpen) {
    this.editor.keepOpen = keepOpen
  }

  readme(asset) {
    if (!asset)
      return ""
    if (asset.readmeText !== undefined)
      return asset.readmeText
    if (!asset.readme?.url)
      return ""
    if (!this.readmeCache.has(asset.readme.url)) {
      try {
        this.readmeCache.set(asset.readme.url,
          app.web.getText(asset.readme.url))
      }
      catch (error) {
        console.warn("Loading asset README failed:", asset.readme.url,
          String(error))
        this.readmeCache.set(asset.readme.url, "")
      }
    }
    return this.readmeCache.get(asset.readme.url)
  }

  findEntry(collection, directory) {
    let pattern
    if (collection === "sessions")
      pattern = "*.gpjs"
    else if (collection === "actions")
      pattern = "script.js"
    else
      pattern = "*.js"

    const entries = app.enumerateFiles(joinPath(directory, pattern))
    return entries.length ? entries[0] : undefined
  }

  localAssets() {
    const result = new Map()
    for (const collection of collections) {
      const userDirectory = normalizedPath(app.userAssetDirectory(collection))
      for (const root of app.assetDirectories(collection)) {
        const normalizedRoot = normalizedPath(root)
        for (const metadataFile of
          app.enumerateFiles(joinPath(normalizedRoot, "**/asset.json"))) {
          try {
            const directory = parentDirectory(metadataFile)
            const id = baseName(directory)
            const key = collection + "/" + id
            if (result.has(key))
              continue

            const metadata = JSON.parse(app.readTextFile(metadataFile))
            const entry = this.findEntry(collection, directory)
            if (!entry || !metadata.name || !metadata.description
              || !Array.isArray(metadata.tags))
              continue

            const readmeFiles = app.enumerateFiles(
              joinPath(directory, "README.md"))
            const previewFiles = app.enumerateFiles(
              joinPath(directory, "preview.png"))
            const localAsset = Object.assign({}, metadata, {
              id,
              entry: baseName(entry),
              localEntry: entry,
              collection,
              installed: true,
              bundled: normalizedRoot !== userDirectory,
            })
            if (readmeFiles.length)
              localAsset.readmeText = app.readTextFile(readmeFiles[0])
            if (previewFiles.length)
              localAsset.preview = { url: fileUrl(previewFiles[0]) }
            result.set(key, localAsset)
          }
          catch (error) {
            console.warn("Ignoring invalid local asset metadata:", metadataFile,
              String(error))
          }
        }
      }
    }
    return result
  }

  refresh(selectedId = "") {
    this.ui.busy = true
    this.ui.statusText = "Loading asset catalog..."
    this.readmeCache.clear()

    const local = this.localAssets()
    const assets = []
    let generatedAt = ""
    let networkError = ""
    try {
      const catalog = JSON.parse(app.web.getText(catalogUrl))
      generatedAt = catalog.generatedAt || ""
      for (const collection of collections) {
        for (const remoteAsset of (catalog[collection] || [])) {
          const key = collection + "/" + remoteAsset.id
          const localAsset = local.get(key)
          const asset = Object.assign({}, remoteAsset, {
            collection,
            installed: !!localAsset,
            bundled: !!localAsset?.bundled,
            localEntry: localAsset?.localEntry,
          })
          if (localAsset?.preview)
            asset.preview = localAsset.preview
          if (localAsset?.readmeText !== undefined)
            asset.readmeText = localAsset.readmeText
          assets.push(asset)
          local.delete(key)
        }
      }
    }
    catch (error) {
      networkError = String(error.message || error)
    }

    for (const asset of local.values())
      assets.push(asset)

    assets.sort((left, right) =>
      left.name.localeCompare(right.name)
      || left.collection.localeCompare(right.collection)
      || left.id.localeCompare(right.id))

    const tagSet = new Set()
    for (const asset of assets)
      for (const tag of (asset.tags || []))
        tagSet.add(tag)
    const tags = Array.from(tagSet).sort()
    this.ui.setCatalog(assets, tags, selectedId)
    this.ui.busy = false
    if (networkError)
      this.ui.statusText = "Online catalog unavailable: " + networkError
    else
      this.ui.statusText = assets.length + " assets"
        + (generatedAt ? " · catalog " + generatedAt : "")
  }

  install(asset, loadAfter = false) {
    if (!asset?.archive?.url)
      return

    this.ui.busy = true
    this.ui.statusText = "Downloading " + asset.name + "..."
    try {
      if (!/^[a-z0-9]+(?:-[a-z0-9]+)*$/.test(asset.id))
        throw new Error("Invalid asset id: " + asset.id)
      const archive = app.web.getBinary(asset.archive.url)
      const directory = app.extractArchive(
        joinPath(app.userAssetDirectory(asset.collection), asset.id),
        archive, asset.archive.sha256 || "")
      const entry = joinPath(directory, asset.entry)
      if (loadAfter && asset.collection === "sessions") {
        app.loadSession(entry)
        return
      }
      this.refresh(asset.id)
      this.ui.statusText = "Installed " + asset.name
    }
    catch (error) {
      this.ui.busy = false
      this.ui.statusText = "Installing " + asset.name + " failed: "
        + String(error.message || error)
    }
  }

  open(asset) {
    if (!asset || asset.collection !== "sessions")
      return
    if (asset.installed && asset.localEntry) {
      app.loadSession(asset.localEntry)
      return
    }
    this.install(asset, true)
  }

  collectionTitle(asset) {
    return titleForCollection(asset.collection)
  }
}

this.script = new AssetBrowser()
for (const directory of app.assetDirectories("actions")) {
  const uiFiles = app.enumerateFiles(
    joinPath(directory, "AssetBrowser/ui.qml"))
  if (uiFiles.length) {
    const editor = app.openEditor(uiFiles[0])
    editor.title = manifest.name
    this.script.editor = editor
    break
  }
}
