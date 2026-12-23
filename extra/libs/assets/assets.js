"use strict"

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

function catalogAssetFile(collection, id, name, relativePath) {
  if (!assetIdPattern.test(id))
    return undefined
  const expected = collection + "/" + id + "/" + name
  return relativePath === expected ? "catalog/" + expected : undefined
}

function findNamedFile(directory, name) {
  const foldedName = name.toLowerCase()
  return app.enumerateFiles(joinPath(directory, "*")).find(fileName =>
    baseName(fileName).toLowerCase() === foldedName)
}

function splitReadme(readme) {
  const lines = readme.split("\n")
  const heading = /^#\s+(.+)$/.exec(lines[0].trim())
  if (!heading)
    return undefined

  const fields = {}
  let i = 1
  for (; i < lines.length; ++i) {
    const field = /^`(tags|dependencies|when):\s*([^`]*)`$/i.exec(lines[i].trim())
    if (!field)
      break
    fields[field[1].toLowerCase()] = field[2]
  }
  return { name: heading[1].trim(), fields, body: lines.slice(i).join("\n").trim() }
}

function parseReadme(readme) {
  const parts = splitReadme(readme)
  if (!parts)
    return undefined

  const { name, fields, body } = parts
  if (!name || !body)
    return undefined
  const tags = fields.tags?.split(",").map(tag => tag.trim()).filter(Boolean) || []
  const dependencies = fields.dependencies?.split(",").map(key => key.trim()) || []
  return { name, tags, dependencies, description: body.replace(/\s+/g, " ") }
}

function isNative(asset) {
  return asset.collection === "libs" && asset.entry === "CMakeLists.txt"
}

function findNativeLibrary(directory, id) {
  return app.enumerateFiles(joinPath(directory, id + ".*"))
    .find(path => /\.(dll|so)$/i.test(path))
}

function findEntry(collection, directory) {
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

function localAssets() {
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
          const entry = findEntry(collection, directory)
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
            readmeFile,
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

function catalogCache() {
  const directory = joinPath(
    parentDirectory(app.userAssetDirectory("sessions")), "asset-catalog")
  return {
    directory,
    catalogFile: joinPath(directory, "catalog.json"),
    archiveFile: joinPath(directory, "catalog.zip"),
  }
}

function catalogBundle(catalog) {
  const bundle = catalog.bundle
  if (!bundle?.url || !sha256Pattern.test(bundle.sha256 || ""))
    throw new Error("Invalid catalog bundle descriptor")
  return bundle
}

let openedBundle

function cachedArchive(fileName, sha256) {
  if (openedBundle?.sha256 === sha256)
    return openedBundle.archive
  const bytes = app.readBinaryFile(fileName)
  if (bytes !== undefined)
    return app.openArchive(bytes, sha256)
}

function loadCatalog(refresh) {
  const cache = catalogCache()
  const text = refresh
    ? app.web.getText(catalogUrl) : app.readTextFile(cache.catalogFile)
  if (!refresh && text === undefined)
    return undefined
  const catalog = JSON.parse(text)
  const bundle = catalogBundle(catalog)
  const sha256 = bundle.sha256.toLowerCase()
  let archive
  try {
    archive = cachedArchive(cache.archiveFile, sha256)
  }
  catch (error) {
    // A refresh can replace an outdated or corrupt ZIP.
    if (!refresh)
      throw error
  }
  if (!archive) {
    if (!refresh)
      return undefined
    const bytes = app.web.getBinary(bundle.url)
    archive = app.openArchive(bytes, sha256)
    if (!app.makeDirectory(cache.directory)
        || !app.writeBinaryFile(cache.archiveFile, bytes))
      throw new Error("Caching the asset catalog archive failed")
  }
  if (refresh && !app.writeTextFile(cache.catalogFile, text))
    throw new Error("Caching the asset catalog failed")
  openedBundle = { sha256, archive }
  return { catalog, archive }
}

// Keep the catalog records private so callers can edit their own snapshots.
let index

function describe(asset) {
  return {
    key: asset.collection + "/" + asset.id,
    collection: asset.collection,
    id: asset.id,
    name: asset.name,
    description: asset.description,
    tags: (asset.tags || []).slice(),
    dependencies: (asset.dependencies || []).slice(),
    entry: asset.entry,
    native: isNative(asset),
    available: !!asset.archive,
    installed: !!asset.installed,
    userInstalled: !!asset.userInstalled,
    bundled: !!asset.bundled,
    localEntry: asset.localEntry,
    updateAvailable: !!asset.updateAvailable,
    needsBuild: !!asset.needsBuild,
    preview: asset.preview && { url: asset.preview.url },
  }
}

function scan({ catalog, archive } = {}) {
  const records = localAssets()
  for (const collection of collections) {
    for (const remote of catalog?.[collection] || []) {
      const key = collection + "/" + remote.id
      const local = records.get(key)
      const readmeFile = catalogAssetFile(collection,
        remote.id, "readme.md", remote.readme)
      if (!readmeFile)
        throw new Error("Invalid README path for " + key)
      let preview = local?.preview
      if (remote.preview !== undefined) {
        const path = catalogAssetFile(collection,
          remote.id, "preview.png", remote.preview)
        if (!path)
          throw new Error("Invalid preview path for " + key)
        if (!preview)
          preview = { url: archive.imageUrl(path) }
      }
      const sha256 = remote.archive?.sha256 || ""
      records.set(key, Object.assign({}, remote, {
        collection,
        readmeFile: local?.readmeFile || readmeFile,
        readmeArchive: local ? undefined : archive,
        preview,
        installed: !!local,
        userInstalled: !!local?.userInstalled,
        bundled: !!local?.bundled,
        localEntry: local?.localEntry,
        needsBuild: !!local?.needsBuild,
        updateAvailable: !!local && sha256Pattern.test(local.installedSha256)
          && sha256Pattern.test(sha256)
          && local.installedSha256 !== sha256.toLowerCase(),
      }))
    }
  }
  index = records
  return Array.from(records.values(), describe).sort((a, b) =>
    a.name.localeCompare(b.name) || a.key.localeCompare(b.key))
}

function list({ offline = false } = {}) {
  let catalog
  try {
    catalog = loadCatalog(false)
  }
  catch (error) {
    console.warn("Ignoring invalid cached asset catalog:", String(error))
  }
  return scan(catalog || (offline ? undefined : loadCatalog(true)))
}

function refresh() {
  return scan(loadCatalog(true))
}

function lookup(key) {
  if (!index)
    list()
  const asset = index.get(key)
  if (!asset)
    throw new Error("Unknown asset: " + key)
  return asset
}

function readme(key) {
  const { readmeFile, readmeArchive } = lookup(key)
  const text = (readmeArchive || app).readTextFile(readmeFile)
  if (text === undefined)
    throw new Error("README unavailable for " + key)
  return splitReadme(text)?.body ?? text.trim()
}

function installSteps(key, { update = true } = {}) {
  const result = []
  const visiting = new Set()
  const visited = new Set()
  function visit(current) {
    if (visited.has(current))
      return
    if (visiting.has(current))
      throw new Error("Circular dependency: " + current)
    const asset = lookup(current)
    visiting.add(current)
    for (const dependency of asset.dependencies || [])
      visit(dependency)
    visiting.delete(current)
    visited.add(current)
    const download = !asset.installed
      || (update && current === key && asset.updateAvailable)
    if (download || asset.needsBuild)
      result.push({ key: current, download })
  }
  visit(key)
  return result
}

function plan(key, options) {
  return installSteps(key, options).map(step => step.key)
}

function closeAssetSession(asset) {
  if (asset.collection === "sessions" && asset.localEntry
      && sameFile(app.sessionFileName, asset.localEntry))
    app.closeSession()
}

function download(asset) {
  if (!assetIdPattern.test(asset.id) || !asset.archive?.url
      || !sha256Pattern.test(asset.archive.sha256 || ""))
    throw new Error("Invalid asset archive")
  const sha256 = asset.archive.sha256.toLowerCase()
  const archive = app.openArchive(app.web.getBinary(asset.archive.url), sha256)
  if (asset.updateAvailable)
    closeAssetSession(asset)
  const directory = archive.extract(
    joinPath(app.userAssetDirectory(asset.collection), asset.id))
  if (!app.writeTextFile(joinPath(directory, revisionFileName), sha256 + "\n"))
    throw new Error("Writing the installed asset revision failed")
  Object.assign(asset, {
    installed: true,
    needsBuild: isNative(asset),
    userInstalled: true,
    bundled: false,
    localEntry: joinPath(directory, asset.entry),
    installedSha256: sha256,
    updateAvailable: false,
  })
}

function rebuild(key) {
  const asset = lookup(key)
  if (!asset.userInstalled || !isNative(asset))
    throw new Error("Not a user-installed native library: " + key)
  app.buildNativeLibrary(parentDirectory(asset.localEntry))
  asset.needsBuild = false
  return describe(asset)
}

function install(key, options = {}) {
  for (const step of installSteps(key, options)) {
    const asset = lookup(step.key)
    try {
      if (step.download) {
        options.onProgress?.("download", step.key)
        download(asset)
      }
      if (asset.needsBuild) {
        options.onProgress?.("build", step.key)
        rebuild(step.key)
      }
    }
    catch (error) {
      throw new Error(step.key + ": " + String(error.message || error))
    }
  }
  return describe(lookup(key))
}

function remove(key) {
  const asset = lookup(key)
  if (!asset.userInstalled)
    throw new Error("Not a user-installed asset: " + key)
  closeAssetSession(asset)
  const directory = joinPath(app.userAssetDirectory(asset.collection), asset.id)
  // Check for a locked DLL before deleting sources or installation metadata.
  const binary = isNative(asset) && findNativeLibrary(directory, asset.id)
  if (binary && !app.removeFile(binary))
    throw new Error("Cannot remove the library. Restart GPUpad and retry.")
  if (!app.removeDirectory(directory))
    throw new Error("Removing " + key + " failed")
  // A bundled copy may become visible again.
  list({ offline: true })
}

module.exports = { list, refresh, readme, plan, install, rebuild, remove }
