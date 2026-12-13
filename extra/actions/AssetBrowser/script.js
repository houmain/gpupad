"use strict"

const manifest = {
  name: "&Asset Browser..."
}

const catalogUrl =
  "https://github.com/houmain/gpupad-assets/releases/latest/download/catalog.json"
const collections = ["sessions", "actions", "libs"]
const assetIdPattern = /^[a-z0-9]+(?:-[a-z0-9]+)*$/
const sha256Pattern = /^[a-f0-9]{64}$/i
const revisionFileName = ".gpupad-archive.sha256"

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

function baseName(path) {
  const value = normalizedPath(path)
  return value.substring(value.lastIndexOf("/") + 1)
}

function parentDirectory(path) {
  const value = normalizedPath(path)
  return value.substring(0, value.lastIndexOf("/"))
}

function sameFile(left, right) {
  left = normalizedPath(left)
  right = normalizedPath(right)
  if (/^[a-z]:\//i.test(left) && /^[a-z]:\//i.test(right))
    return left.toLowerCase() === right.toLowerCase()
  return left === right
}

function catalogAssetFile(directory, collection, id, name, relativePath) {
  if (!assetIdPattern.test(id))
    return undefined
  const expected = collection + "/" + id + "/" + name
  return relativePath === expected ? joinPath(directory, expected) : undefined
}

function findNamedFile(directory, name) {
  const foldedName = name.toLowerCase()
  return app.enumerateFiles(joinPath(directory, "*")).find(fileName =>
    baseName(fileName).toLowerCase() === foldedName)
}

function readmeBody(readme) {
  const match = /^\ufeff?#\s+(.+?)\s*\r?\n\s*`tags:\s*([^`\r\n]+)`\s*(?:\r?\n|$)/i
    .exec(readme)
  return (match ? readme.substring(match[0].length) : readme).trim()
}

function parseReadme(readme) {
  const match = /^\ufeff?#\s+(.+?)\s*\r?\n\s*`tags:\s*([^`\r\n]+)`\s*(?:\r?\n|$)/i
    .exec(readme)
  if (!match)
    return undefined

  const name = match[1].trim()
  const tags = match[2].split(",").map(tag => tag.trim()).filter(Boolean)
  const text = readmeBody(readme).replace(/\s+/g, " ")
  if (!name || !tags.length || !text)
    return undefined
  return { name, tags, description: text }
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
    this.loadCatalog()
  }

  readme(asset) {
    if (!asset)
      return ""
    if (asset.readmeText !== undefined)
      return asset.readmeText
    if (asset.readmeFile) {
      if (!this.readmeCache.has(asset.readmeFile)) {
        const readme = app.readTextFile(asset.readmeFile)
        this.readmeCache.set(asset.readmeFile,
          readme === undefined ? "" : readmeBody(readme))
      }
      return this.readmeCache.get(asset.readmeFile)
    }
    return ""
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
      const roots = Array.from(app.assetDirectories(collection))
      const userIndex = roots.findIndex(root => sameFile(root, userDirectory))
      if (userIndex > 0)
        roots.unshift(roots.splice(userIndex, 1)[0])
      for (const root of roots) {
        const normalizedRoot = normalizedPath(root)
        for (const directory of
          app.enumerateDirectories(joinPath(normalizedRoot, "*"))) {
          const readmeFile = findNamedFile(directory, "readme.md")
          if (!readmeFile)
            continue
          try {
            const id = baseName(directory)
            const key = collection + "/" + id
            if (result.has(key))
              continue

            const readmeText = app.readTextFile(readmeFile)
            const metadata = parseReadme(readmeText)
            const entry = this.findEntry(collection, directory)
            if (!entry || !metadata)
              continue

            const previewFile = findNamedFile(directory, "preview.png")
            const userInstalled = sameFile(normalizedRoot, userDirectory)
            const revision = userInstalled
              ? app.readTextFile(joinPath(directory, revisionFileName))
              : undefined
            const localAsset = Object.assign({}, metadata, {
              id,
              entry: baseName(entry),
              localEntry: entry,
              collection,
              installed: true,
              userInstalled,
              bundled: !userInstalled,
              installedSha256: revision === undefined
                ? "" : revision.trim().toLowerCase(),
              readmeText: readmeBody(readmeText),
            })
            if (previewFile)
              localAsset.preview = { url: fileUrl(previewFile) }
            result.set(key, localAsset)
          }
          catch (error) {
            console.warn("Ignoring invalid local asset README:", readmeFile,
              String(error))
          }
        }
      }
    }
    return result
  }

  withLocalState(asset, localAsset) {
    const installedSha256 = localAsset?.installedSha256 || ""
    const remoteSha256 = asset.archive?.sha256 || ""
    return Object.assign({}, asset, {
      installed: !!localAsset,
      userInstalled: !!localAsset?.userInstalled,
      bundled: !!localAsset?.bundled,
      localEntry: localAsset?.localEntry,
      installedSha256,
      updateAvailable: !!localAsset
        && sha256Pattern.test(installedSha256)
        && sha256Pattern.test(remoteSha256)
        && installedSha256.toLowerCase() !== remoteSha256.toLowerCase(),
      preview: localAsset?.preview || asset.catalogPreview,
      readmeText: localAsset?.readmeText,
    })
  }

  catalogBundleCached(catalog, directory) {
    const sha256 = catalog.bundle?.sha256 || ""
    if (!/^[a-f0-9]{64}$/i.test(sha256))
      return false
    const marker = app.readTextFile(joinPath(directory, "bundle.sha256"))
    return marker !== undefined
      && marker.trim().toLowerCase() === sha256.toLowerCase()
  }

  ensureCatalogBundle(catalog, directory) {
    const bundle = catalog.bundle
    if (!bundle?.url || !/^[a-f0-9]{64}$/i.test(bundle.sha256 || ""))
      throw new Error("Invalid catalog bundle descriptor")
    if (this.catalogBundleCached(catalog, directory))
      return

    const archive = app.web.getBinary(bundle.url)
    app.extractArchive(directory, archive, bundle.sha256)
    if (!app.writeTextFile(joinPath(directory, "bundle.sha256"),
        bundle.sha256 + "\n"))
      throw new Error("Writing the catalog bundle marker failed")
  }

  remoteCatalog() {
    const directory = joinPath(
      parentDirectory(app.userAssetDirectory("sessions")), "asset-catalog")
    const cachedCatalogFile = joinPath(directory, "catalog.json")
    const cachedText = app.readTextFile(cachedCatalogFile)
    let remoteText
    let warning = ""
    try {
      remoteText = app.web.getText(catalogUrl)
    }
    catch (error) {
      warning = String(error.message || error)
    }

    if (remoteText !== undefined) {
      try {
        const catalog = JSON.parse(remoteText)
        this.ensureCatalogBundle(catalog, directory)
        if (!app.writeTextFile(cachedCatalogFile, remoteText))
          throw new Error("Caching the asset catalog failed")
        return { catalog, directory, warning }
      }
      catch (error) {
        warning = String(error.message || error)
        if (cachedText === undefined)
          throw error
      }
    }

    if (cachedText === undefined)
      throw new Error(warning || "Asset catalog is unavailable")
    const catalog = JSON.parse(cachedText)
    this.ensureCatalogBundle(catalog, directory)
    return { catalog, directory, warning }
  }

  loadCatalog() {
    this.ui.busy = true
    this.ui.statusText = "Loading asset catalog..."
    this.readmeCache.clear()

    const local = this.localAssets()
    const assets = []
    let generatedAt = ""
    let networkError = ""
    try {
      const remote = this.remoteCatalog()
      const catalog = remote.catalog
      const catalogDirectory = remote.directory
      networkError = remote.warning
      generatedAt = catalog.generatedAt || ""
      for (const collection of collections) {
        for (const remoteAsset of (catalog[collection] || [])) {
          const key = collection + "/" + remoteAsset.id
          const localAsset = local.get(key)
          let asset = Object.assign({}, remoteAsset, {
            collection,
          })
          if (remoteAsset.preview !== undefined) {
            if (typeof remoteAsset.preview !== "string")
              throw new Error("Invalid preview path for " + key)
            const previewFile = catalogAssetFile(catalogDirectory, collection,
              remoteAsset.id, "preview.png", remoteAsset.preview)
            if (!previewFile)
              throw new Error("Invalid preview path for " + key)
            asset.catalogPreview = { url: fileUrl(previewFile) }
          }
          if (typeof remoteAsset.readme !== "string")
            throw new Error("Invalid README path for " + key)
          asset.readmeFile = catalogAssetFile(catalogDirectory, collection,
            remoteAsset.id, "readme.md", remoteAsset.readme)
          if (!asset.readmeFile)
            throw new Error("Invalid README path for " + key)
          asset = this.withLocalState(asset, localAsset)
          assets.push(asset)
          local.delete(key)
        }
      }
    }
    catch (error) {
      networkError = String(error.message || error)
    }

    for (const asset of local.values())
      assets.push(Object.assign({}, asset, {
        catalogPreview: asset.preview,
        updateAvailable: false,
      }))

    assets.sort((left, right) =>
      left.name.localeCompare(right.name)
      || left.collection.localeCompare(right.collection)
      || left.id.localeCompare(right.id))

    this.ui.setCatalog(assets)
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
      if (!assetIdPattern.test(asset.id))
        throw new Error("Invalid asset id: " + asset.id)
      if (!sha256Pattern.test(asset.archive.sha256 || ""))
        throw new Error("Invalid asset archive checksum")
      const archive = app.web.getBinary(asset.archive.url)
      if (asset.updateAvailable)
        this.closeAssetSession(asset)
      const directory = app.extractArchive(
        joinPath(app.userAssetDirectory(asset.collection), asset.id),
        archive, asset.archive.sha256)
      if (!app.writeTextFile(joinPath(directory, revisionFileName),
          asset.archive.sha256.toLowerCase() + "\n"))
        throw new Error("Writing the installed asset revision failed")
      const entry = joinPath(directory, asset.entry)
      const installedAsset = Object.assign({}, asset, {
        installed: true,
        userInstalled: true,
        bundled: false,
        localEntry: entry,
        installedSha256: asset.archive.sha256.toLowerCase(),
        updateAvailable: false,
      })
      this.ui.setAsset(installedAsset)
      this.ui.busy = false
      this.ui.statusText = (asset.updateAvailable ? "Updated " : "Installed ")
        + asset.name
      if (loadAfter && asset.collection === "sessions") {
        app.loadSession(entry)
        return
      }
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

  closeAssetSession(asset) {
    if (asset?.collection === "sessions" && asset.localEntry
        && sameFile(app.sessionFileName, asset.localEntry))
      app.closeSession()
  }

  remove(asset) {
    if (!asset?.userInstalled)
      return

    this.ui.busy = true
    this.ui.statusText = "Removing " + asset.name + "..."
    try {
      this.closeAssetSession(asset)
      const directory = joinPath(
        app.userAssetDirectory(asset.collection), asset.id)
      if (!app.removeDirectory(directory))
        throw new Error("Removing the asset failed")
      const localAsset = this.localAssets().get(
        asset.collection + "/" + asset.id)
      const updatedAsset = this.withLocalState(asset, localAsset)
      this.ui.setAsset(updatedAsset)
      this.ui.busy = false
      this.ui.statusText = "Removed " + asset.name
    }
    catch (error) {
      this.ui.busy = false
      this.ui.statusText = "Removing " + asset.name + " failed: "
        + String(error.message || error)
    }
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
