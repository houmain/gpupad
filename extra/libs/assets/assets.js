"use strict"

const catalogUrl =
  "https://github.com/houmain/gpupad-assets/releases/latest/download/catalog.json"
const collections = ["sessions", "scenes", "actions", "libs"]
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

function findNativeLibrary(directory, id, files) {
  const candidates = files || app.enumerateFiles(joinPath(directory, id + ".*"))
  return candidates.find(path => {
    const name = baseName(path).toLowerCase()
    return name === id + ".dll" || name === id + ".so"
  })
}

function readLocalAsset(collection, id, files) {
  const findFile = name => files.find(file => baseName(file).toLowerCase() === name)
  const readmeFile = findFile("readme.md")
  if (!readmeFile)
    return undefined
  let entry
  if (collection === "sessions")
    entry = files.find(file => /\.gpjs$/i.test(file))
  else if (collection === "scenes") {
    const scenes = files.filter(file => /\.gltf$/i.test(file))
    if (scenes.length === 1)
      entry = scenes[0]
  }
  else if (collection === "actions")
    entry = findFile("script.js")
  else
    entry = findFile("cmakelists.txt") || files.find(file => /\.js$/i.test(file))
  if (!entry)
    return undefined

  const metadata = parseReadme(app.readTextFile(readmeFile))
  if (!metadata)
    return undefined
  const preview = findFile("preview.png")
  return Object.assign(metadata, {
    collection, id, entry: baseName(entry), readmeFile,
    previewUrl: preview ? fileUrl(preview) : "",
  })
}

function scanLocalAsset(records, collection, directory, userInstalled) {
  const id = baseName(directory)
  const key = collection + "/" + id
  let asset = records.get(key)
  if (asset?.local)
    return

  let files
  let entry
  if (asset) {
    entry = app.enumerateFiles(joinPath(directory, asset.entry))[0]
    if (!entry)
      return
  }
  else {
    files = app.enumerateFiles(joinPath(directory, "*"))
    asset = readLocalAsset(collection, id, files)
    if (!asset)
      return
    entry = joinPath(directory, asset.entry)
  }

  const revision = userInstalled && asset.archive
    ? app.readTextFile(joinPath(directory, revisionFileName))?.trim().toLowerCase()
    : undefined
  const sha256 = asset.archive?.sha256
  asset.local = {
    entry, userInstalled,
    needsBuild: isNative(asset) && !findNativeLibrary(directory, id, files),
    updateAvailable: sha256Pattern.test(revision) && sha256Pattern.test(sha256)
      && revision !== sha256.toLowerCase(),
  }
  records.set(key, asset)
}

function scanLocalAssets(records, only) {
  for (const collection of only ? [only.collection] : collections) {
    const userDirectory = normalizedPath(app.userAssetDirectory(collection))
    const roots = Array.from(app.assetDirectories(collection))
    const userIndex = roots.findIndex(root => sameFile(root, userDirectory))
    if (userIndex > 0)
      roots.unshift(roots.splice(userIndex, 1)[0])
    for (const root of roots) {
      const userInstalled = sameFile(root, userDirectory)
      const directories = only ? [joinPath(root, only.id)]
        : app.enumerateDirectories(joinPath(root, "*"))
      for (const directory of directories) {
        try {
          scanLocalAsset(records, collection, directory, userInstalled)
        }
        catch (error) {
          console.warn("Ignoring invalid local asset:", directory, String(error))
        }
      }
    }
  }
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
  const bundle = catalog.bundle
  if (!bundle?.url || !sha256Pattern.test(bundle.sha256 || ""))
    throw new Error("Invalid catalog bundle descriptor")
  const sha256 = bundle.sha256.toLowerCase()
  let archive
  let bytes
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
    bytes = app.web.getBinary(bundle.url)
    archive = app.openArchive(bytes, sha256)
  }

  // Validate all entries before replacing either file in the offline cache.
  const records = catalogRecords(catalog, archive)
  if (bytes && (!app.makeDirectory(cache.directory)
      || !app.writeBinaryFile(cache.archiveFile, bytes)))
    throw new Error("Caching the asset catalog archive failed")
  if (refresh && !app.writeTextFile(cache.catalogFile, text))
    throw new Error("Caching the asset catalog failed")
  openedBundle = { sha256, archive }
  return records
}

// Keep the catalog records private so callers can edit their own snapshots.
let index

function describe(asset) {
  const { local } = asset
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
    archiveUrl: asset.archive?.url,
    size: asset.archive?.size,
    updatedAt: asset.updatedAt,
    installed: !!local,
    userInstalled: !!local?.userInstalled,
    bundled: !!local && !local.userInstalled,
    entryFileName: local?.entry,
    updateAvailable: !!local?.updateAvailable,
    needsBuild: !!local?.needsBuild,
    previewUrl: asset.previewUrl,
  }
}

function catalogRecords(catalog, archive) {
  const records = new Map()
  for (const collection of collections) {
    // A cached catalog may predate the first published scene.
    if (collection === "scenes" && catalog.scenes === undefined)
      continue
    if (!Array.isArray(catalog[collection]))
      throw new Error("Invalid catalog collection: " + collection)
    for (const remote of catalog[collection]) {
      const key = collection + "/" + remote.id
      if (typeof remote.id !== "string" || !assetIdPattern.test(remote.id))
        throw new Error("Invalid asset id for " + key)
      if (typeof remote.name !== "string" || !remote.name
          || typeof remote.description !== "string")
        throw new Error("Invalid metadata for " + key)
      for (const field of ["tags", "dependencies"]) {
        const values = remote[field]
        if (values !== undefined && !(Array.isArray(values)
            && values.every(value => typeof value === "string")))
          throw new Error("Invalid " + field + " for " + key)
      }
      if (typeof remote.entry !== "string" || !remote.entry
          || (collection === "scenes" && !/\.gltf$/i.test(remote.entry))
          || /[\\/:*?\0]/.test(remote.entry)
          || remote.entry === "." || remote.entry === "..")
        throw new Error("Invalid entry filename for " + key)
      const directory = "catalog/" + key
      records.set(key, {
        collection, id: remote.id, entry: remote.entry, archive: remote.archive,
        name: remote.name, description: remote.description, tags: remote.tags,
        dependencies: remote.dependencies,
        updatedAt: remote.updatedAt,
        readmeArchive: archive,
        readmeFile: directory + "/readme.md",
        previewUrl: archive.imageUrl(directory + "/preview.png"),
      })
    }
  }
  return records
}

function scan(records = new Map()) {
  scanLocalAssets(records)
  index = records
  return Array.from(records.values(), describe).sort((a, b) =>
    a.name.localeCompare(b.name) || a.key.localeCompare(b.key))
}

function list({ offline = false } = {}) {
  let records
  try {
    records = loadCatalog(false)
  }
  catch (error) {
    console.warn("Ignoring invalid cached asset catalog:", String(error))
  }
  return scan(records || (offline ? undefined : loadCatalog(true)))
}

function refresh() {
  return scan(loadCatalog(true))
}

function get(key) {
  const asset = lookup(key, false)
  return asset && describe(asset)
}

// Reset Scripts only need the installed file, even without a cached catalog.
function getEntryFileName(key) {
  const [collection, id] = key.split("/")
  if (!collections.includes(collection) || !id || !assetIdPattern.test(id)
      || key !== collection + "/" + id)
    throw new Error("Invalid asset key: " + key)
  const records = new Map()
  scanLocalAssets(records, { collection, id })
  const asset = records.get(key)
  if (!asset)
    throw new Error("Asset is not installed: " + key)
  return asset.local.entry
}

function getDirectory(key) {
  return parentDirectory(getEntryFileName(key))
}

function lookup(key, required = true) {
  if (!index)
    list()
  const asset = index.get(key)
  if (!asset && required)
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
    const download = !asset.local
      || (update && current === key && asset.local.updateAvailable)
    if (download || asset.local.needsBuild)
      result.push({ key: current, download })
  }
  visit(key)
  return result
}

function plan(key, options) {
  return installSteps(key, options).map(step => step.key)
}

function closeAssetSession(asset) {
  if (asset.collection === "sessions" && asset.local
      && sameFile(app.sessionFileName, asset.local.entry))
    app.closeSession()
}

function download(asset) {
  if (!assetIdPattern.test(asset.id) || !asset.archive?.url
      || !sha256Pattern.test(asset.archive.sha256 || ""))
    throw new Error("Invalid asset archive")
  const sha256 = asset.archive.sha256.toLowerCase()
  const archive = app.openArchive(app.web.getBinary(asset.archive.url), sha256)
  if (asset.local?.updateAvailable)
    closeAssetSession(asset)
  const directory = archive.extract(
    joinPath(app.userAssetDirectory(asset.collection), asset.id))
  asset.local = {
    entry: joinPath(directory, asset.entry),
    userInstalled: true,
    needsBuild: isNative(asset),
    updateAvailable: false,
  }
  if (!app.writeTextFile(joinPath(directory, revisionFileName), sha256 + "\n"))
    throw new Error("Writing the installed asset revision failed")
}

function rebuild(key) {
  const asset = lookup(key)
  if (!asset.local || !isNative(asset))
    throw new Error("Not a local native library: " + key)
  app.buildNativeLibrary(parentDirectory(asset.local.entry))
  asset.local.needsBuild = false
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
      if (asset.local.needsBuild) {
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
  if (!asset.local?.userInstalled)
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
  delete asset.local
  if (!asset.archive)
    index.delete(key)
  scanLocalAssets(index, asset)
}

module.exports = {
  list, refresh, get, getEntryFileName, getDirectory, readme, plan, install, rebuild, remove,
}
