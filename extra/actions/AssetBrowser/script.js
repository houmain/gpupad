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

const readmeHeader = /^\ufeff?#\s+(.+?)\s*\r?\n\s*`tags:\s*([^`\r\n]+)`[ \t]*(?:\r?\n|$)(?:[ \t]*`dependencies:[ \t]*([^`\r\n]*)`[ \t]*(?:\r?\n|$))?/i

function readmeBody(readme) {
  const match = readmeHeader.exec(readme)
  return (match ? readme.substring(match[0].length) : readme).trim()
}

function parseReadme(readme) {
  const match = readmeHeader.exec(readme)
  if (!match)
    return undefined

  const name = match[1].trim()
  const tags = match[2].split(",").map(tag => tag.trim()).filter(Boolean)
  const text = readmeBody(readme).replace(/\s+/g, " ")
  if (!name || !tags.length || !text)
    return undefined
  const dependencies = match[3] ? match[3].split(",").map(key => key.trim()) : []
  return { name, tags, dependencies, description: text }
}

function isNative(asset) {
  return asset.collection === "libs" && asset.entry === "CMakeLists.txt"
}

function findNativeLibrary(directory, id) {
  return app.enumerateFiles(joinPath(directory, id + ".*"))
    .find(path => /\.(dll|so)$/i.test(path))
}

function assetKey(asset) {
  return asset.collection + "/" + asset.id
}

function installationPlan(assets, target, update) {
  const catalog = new Map()
  for (const asset of assets)
    catalog.set(assetKey(asset), asset)
  const plan = []
  const visiting = new Set()
  const visited = new Set()
  function visit(key) {
    if (visited.has(key))
      return
    if (visiting.has(key))
      throw new Error("Circular dependency: " + key)
    const asset = catalog.get(key)
    if (!asset)
      throw new Error("Missing dependency: " + key)
    visiting.add(key)
    for (const dependency of asset.dependencies || [])
      visit(dependency)
    visiting.delete(key)
    visited.add(key)
    if (!asset.installed || asset.needsBuild
        || (update && key === assetKey(target) && asset.updateAvailable))
      plan.push(asset)
  }
  visit(assetKey(target))
  return plan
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
    this.catalogLoaded = false
    this.ui.busy = true
    this.ui.statusText = "Loading cached asset catalog..."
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
    else {
      const projects = app.enumerateFiles(joinPath(directory, "CMakeLists.txt"))
      if (projects.length)
        return projects[0]
      pattern = "*.js"
    }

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
            const needsBuild = collection === "libs" && baseName(entry) === "CMakeLists.txt"
              && !findNativeLibrary(directory, id)
            // A source checkout alone does not provide a loadable library.
            if (needsBuild && !userInstalled)
              continue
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
              needsBuild,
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
      needsBuild: !!localAsset?.needsBuild,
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

  catalogCache() {
    const directory = joinPath(
      parentDirectory(app.userAssetDirectory("sessions")), "asset-catalog")
    return {
      directory,
      catalogFile: joinPath(directory, "catalog.json"),
      contentsDirectory: directory,
    }
  }

  catalogBundle(catalog) {
    const bundle = catalog.bundle
    if (!bundle?.url || !/^[a-f0-9]{64}$/i.test(bundle.sha256 || ""))
      throw new Error("Invalid catalog bundle descriptor")
    return bundle
  }

  cachedCatalog() {
    const cache = this.catalogCache()
    const text = app.readTextFile(cache.catalogFile)
    if (text === undefined)
      return undefined
    const catalog = JSON.parse(text)
    this.catalogBundle(catalog)
    return { catalog, directory: cache.contentsDirectory, text }
  }

  remoteCatalog() {
    const cache = this.catalogCache()
    const cachedText = app.readTextFile(cache.catalogFile)
    const text = app.web.getText(catalogUrl)
    const catalog = JSON.parse(text)
    const bundle = this.catalogBundle(catalog)
    let cachedBundleSha256 = ""
    try {
      cachedBundleSha256 = JSON.parse(cachedText)?.bundle?.sha256 || ""
    }
    catch (_) {
    }
    if (cachedBundleSha256.toLowerCase() !== bundle.sha256.toLowerCase()) {
      const archive = app.web.getBinary(bundle.url)
      app.extractArchive(
        cache.contentsDirectory, archive, bundle.sha256)
    }
    if (!app.writeTextFile(cache.catalogFile, text))
      throw new Error("Caching the asset catalog failed")
    return { catalog, directory: cache.contentsDirectory, text,
      changed: text !== cachedText }
  }

  showCatalog(source, warning = "") {
    this.ui.busy = true
    this.readmeCache.clear()

    const local = this.localAssets()
    const assets = []
    try {
      const catalog = source?.catalog
      const catalogDirectory = source?.directory
      if (!catalog)
        throw new Error(warning || "Cached asset catalog is unavailable")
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
      warning = String(error.message || error)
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
    this.catalogLoaded = !!source
    if (warning)
      this.ui.statusText = "Asset catalog unavailable: " + warning
    else
      this.ui.statusText = assets.length + " assets"
  }

  loadCachedCatalog() {
    try {
      const source = this.cachedCatalog()
      this.showCatalog(source,
        source ? "" : "No cached catalog")
    }
    catch (error) {
      this.showCatalog(undefined, String(error.message || error))
    }
  }

  refreshCatalog() {
    this.ui.busy = true
    this.ui.statusText = "Checking for asset catalog updates..."
    try {
      const source = this.remoteCatalog()
      if (source.changed || !this.catalogLoaded)
        this.showCatalog(source)
      else {
        this.ui.busy = false
        this.ui.statusText = this.ui.allAssets.length + " assets"
      }
    }
    catch (error) {
      this.ui.busy = false
      this.ui.statusText = "Online catalog unavailable: "
        + String(error.message || error)
    }
  }

  install(asset, loadAfter = false) {
    if (!asset || this.ui.busy)
      return

    this.ui.busy = true
    let current = asset
    try {
      const plan = installationPlan(this.ui.allAssets, asset, !loadAfter)
      let entry = asset.localEntry
      for (const item of plan) {
        current = item
        if (!item.needsBuild || item.updateAvailable)
          current = this.installOne(item)
        if (current.needsBuild)
          this.rebuildLibrary(current)
        if (assetKey(current) === assetKey(asset))
          entry = current.localEntry
      }
      this.ui.busy = false
      if (plan.length)
        this.ui.statusText = "Installed " + plan.map(assetKey).join(", ")
      if (loadAfter && asset.collection === "sessions")
        app.loadSession(entry)
    }
    catch (error) {
      this.ui.busy = false
      const operation = current.needsBuild && !current.updateAvailable
        ? "Building " : "Installing "
      this.ui.statusText = operation + assetKey(current) + " failed: "
        + String(error.message || error)
    }
  }

  pendingInstalls(asset) {
    try {
      return installationPlan(this.ui.allAssets, asset, true)
        .filter(item => assetKey(item) !== assetKey(asset))
        .map(assetKey)
    }
    catch (error) {
      return []
    }
  }

  installOne(asset) {
    if (!assetIdPattern.test(asset.id) || !asset.archive?.url
        || !sha256Pattern.test(asset.archive.sha256 || ""))
      throw new Error("Invalid asset archive")
    this.ui.statusText = "Downloading " + assetKey(asset) + "..."
    const archive = app.web.getBinary(asset.archive.url)
    if (asset.updateAvailable)
      this.closeAssetSession(asset)
    const sha256 = asset.archive.sha256.toLowerCase()
    const directory = app.extractArchive(
      joinPath(app.userAssetDirectory(asset.collection), asset.id),
      archive, sha256)
    if (!app.writeTextFile(joinPath(directory, revisionFileName), sha256 + "\n"))
      throw new Error("Writing the installed asset revision failed")
    const installed = Object.assign({}, asset, {
      installed: true,
      needsBuild: isNative(asset),
      userInstalled: true,
      bundled: false,
      localEntry: joinPath(directory, asset.entry),
      installedSha256: sha256,
      updateAvailable: false,
    })
    this.ui.setAsset(installed)
    return installed
  }

  rebuildLibrary(asset) {
    this.ui.statusText = "Building " + asset.id + "..."
    app.buildNativeLibrary(parentDirectory(asset.localEntry))
    this.ui.setAsset(Object.assign({}, asset, { needsBuild: false }))
  }

  rebuild(asset) {
    this.ui.busy = true
    try {
      this.rebuildLibrary(asset)
      this.ui.statusText = "Rebuilt " + asset.id
    }
    catch (error) {
      this.ui.statusText = String(error.message || error)
    }
    this.ui.busy = false
  }

  open(asset) {
    if (asset?.collection === "sessions")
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
      // Check for a locked DLL before deleting sources or installation metadata.
      const binary = isNative(asset) && findNativeLibrary(directory, asset.id)
      if (binary && !app.removeFile(binary))
        throw new Error("Cannot remove the library. Restart GPUpad and retry.")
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
