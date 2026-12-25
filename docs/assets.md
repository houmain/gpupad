# GPUpad assets

The Asset Browser lets you find and install sessions, actions and libraries.
Select an asset to see its ZIP size, last update date and any dependencies
that still need installing.

You can also [manage assets from JavaScript](#manage-assets-from-javascript)
or [create your own assets](#create-an-asset).

## Manage assets from JavaScript

The Asset Browser uses the bundled `assets` library. You can use the same
library in an action or through [MCP](mcp.md). MCP clients can read this
guide at `gpupad://assets` and run the snippets below in order with `eval`.

Start by listing the available and installed assets.

```js
app.loadLibrary("assets").list().map(a => ({
  key: a.key, description: a.description, installed: a.installed
}))
```

An asset's **key** combines its collection and its directory name. This lets
an action and a library share a name. Use the full key to look up or install
an asset. Use the directory name alone with `app.callAction` or `app.loadLibrary`.

Choose a key from the list to read the documentation.

```js
app.loadLibrary("assets").readme("actions/generate-mesh")
```

The `dependencies` field of each asset lists the direct dependencies
declared by its author. To find out what still needs to be downloaded or
built on your machine, preview the installation.

```js
app.loadLibrary("assets").plan("actions/generate-mesh")
```

The plan lists asset keys in installation order, following dependencies
recursively and skipping assets that are ready to use. The requested asset
comes last if it needs installing, updating or building. An empty list means
everything is ready.

Use `install` to carry out the plan.

```js
app.loadLibrary("assets").install("actions/generate-mesh")
```

GPUpad checks each download against the SHA-256 digest in the catalog and
extracts it into your asset directory. By default, `install` updates the
requested asset and reuses installed dependencies. Pass `{ update: false }`
to `plan` and `install` to keep the current version of the requested asset.

### Building native libraries

GPUpad builds native libraries from source during installation. Install
CMake on your `PATH` and a C++ toolchain, such as Visual Studio Build Tools
with Desktop development with C++ on Windows, or GCC and Make on Linux.

Build scripts run with your permissions. GPUpad asks for confirmation on
the main thread, including when you install through MCP. Only approve builds
from sources you trust.

If you cancel a build or it fails, GPUpad keeps the sources and any
dependencies already installed. Once you've fixed the problem, choose
**Rebuild** in the Asset Browser. If the library was a dependency, retry
the original installation to finish any remaining steps.

### Library reference

In a script, load the library once with `const assets = app.loadLibrary("assets")`.
All methods run synchronously and throw on failure.

| Method | Description |
| --- | --- |
| `list()` | Returns local assets and the cached catalog. Downloads the catalog if missing unless you call `list({ offline: true })`. |
| `refresh()` | Downloads the latest catalog and any changed documentation and previews. Returns the updated list. |
| `get(key)` | Returns the current record for one asset or `undefined` if it is unknown. After the first lookup it uses the in-memory catalog. |
| `readme(key)` | Returns the Markdown body without the heading or metadata. |
| `plan(key, options = {})` | Lists the keys to download or build, dependencies first. |
| `install(key, options = {})` | Runs the plan and returns the requested asset's record. |
| `rebuild(key)` | Builds a native library in its local asset directory and returns its updated record. |
| `remove(key)` | Removes a user-installed asset and leaves its dependencies in place. Other assets may still depend on it. |

To track installation progress, pass an `onProgress(step, key)` callback
in the options for `install`. The step is `"download"` or `"build"`.

GPUpad closes the current session before updating or removing it.

Each record describes the asset at the time of the call. Use `list()` again
to pick up changes made elsewhere.

| Fields | Meaning |
| --- | --- |
| `key`, `collection`, `id` | The full key and its two parts, `collection/id`. |
| `name`, `description`, `tags`, `dependencies` | Metadata from the asset's README. |
| `previewUrl` | URL for a QML `Image` in the same script engine, or `""` if the asset has no preview. |
| `archiveUrl` | Direct download URL for the asset ZIP on GitHub Releases. Undefined for local-only assets. |
| `size` | Size of the asset ZIP in bytes, excluding dependencies. Undefined for local-only assets. |
| `updatedAt` | ISO 8601 timestamp of the latest Git commit that changed the asset directory. Omitted from the catalog when history is unavailable. |
| `available`, `updateAvailable` | Whether an archive is available and whether it differs from the installed revision. |
| `installed`, `userInstalled`, `bundled` | Whether the files are present and where GPUpad found them. |
| `entry`, `localEntry` | The entry file name and its local path when installed. |
| `native`, `needsBuild` | Whether the asset is a native library and whether its binary is missing. |

GPUpad caches the catalog in `catalog.json` and `catalog.zip`. For catalog
assets, GPUpad uses the metadata and entry filename from `catalog.json`
and reads the README and optional preview from `catalog.zip`. If an asset
is missing from the catalog, GPUpad looks for `readme.md`, `preview.png`
and an entry file in the local asset directory.

## Create an asset

In [gpupad-assets](https://github.com/houmain/gpupad-assets), each asset has
its own directory. The directory name becomes the asset's id. Write ids and
tags in kebab-case. Use lowercase ASCII letters and digits, with a single
hyphen between words.

| Asset | Directory | Required files besides `readme.md` |
| --- | --- | --- |
| Session | `sessions/<id>/` | One top-level `.gpjs` file and any shaders, scripts or data it uses |
| Action | `actions/<id>/` | `script.js` |
| JavaScript library | `libs/<id>/` | One top-level JavaScript file named `<id>.js` |
| Native library | `libs/<id>/` | `CMakeLists.txt` and the C++ sources, typically `module.cpp` |

Each directory becomes a separate archive. Keep supporting files inside the
directory and refer to them by relative paths. The packager rejects symlinks
and file names that differ only in case. To show a preview in the Asset
Browser, add `preview.png` next to `readme.md`.

### README format and dependencies

Write `readme.md` in UTF-8. Only a level-one heading with the display name
and a Markdown body are required. The optional fields `tags`, `dependencies`
and `when` can appear in any order directly below the heading. Put each field
on its own line in backticks and leave a blank line before the body.

```markdown
# Generate Mesh
`tags: geometry, mesh, procedural`
`dependencies: libs/generate-mesh`

Generate a mesh and insert it into the current session.
```

Separate tags and dependencies with commas and list each only once.
Use the full key for each direct dependency. The installer follows indirect
dependencies automatically. Omit the `dependencies` line when there are none.
GPUpad looks for dependencies in the application directories as well as the
catalog. Dependencies must be free of cycles.

The Markdown body is required. Start with a short summary of what the asset
does. The catalog collapses whitespace and uses up to 240 characters for
the description. Use the rest of the README for instructions and examples.

### Actions

GPUpad uses the directory name as the action id and the heading in
`readme.md` as its menu label. Selecting the action runs `script.js`.
For a custom interface, include a `ui.qml` file and open it with
`app.openEditor("ui.qml")`. When another script calls
`app.callAction(id, args)`, the action reads `this.arguments` and assigns
its return value to `this.result`.

Use `when` to show an action only in certain editors.

```markdown
# Evaluate Script
`when: script-editor`

Run the JavaScript file in the active editor.
```

| Condition | The active editor must contain |
| --- | --- |
| `script-editor` | A JavaScript file |
| `glsl-fragment-shader` | A GLSL fragment shader |

GPUpad checks the active editor's source type when the Actions menu opens.
Omit `when` to always show the action. If you list several conditions separated
by commas, all must match. An unknown condition hides the action.
The menu filter does not affect `app.callAction()`.

### JavaScript libraries

In a JavaScript library, assign the functions and values you want to expose
to `module.exports`. For example, `module.exports = { scale }` makes the
function available as `app.loadLibrary(id).scale`. GPUpad loads a library
once per JavaScript state.

### Native libraries

Distribute the sources and a CMake project. Exclude build directories,
compiled binaries and top-level `.js` files. The packager uses `CMakeLists.txt`
as the entry point for a native library.

#### CMakeLists.txt

Name the module after the asset directory and clear the default `lib` prefix.
Choose the CMake and C++ versions your code requires. Here is a complete
`CMakeLists.txt` for a library in `libs/scale-values/`.

```cmake
cmake_minimum_required(VERSION 3.12)
project(scale-values LANGUAGES CXX)

add_library(${PROJECT_NAME} MODULE module.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE "${GPUPAD_INCLUDE_DIR}")
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_17)
set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "")
```

After extracting the sources, the installer calls
[`app.buildNativeLibrary(directory)`](scripting-reference.md#assets).
GPUpad sets `GPUPAD_INCLUDE_DIR` to the directory containing the installed
`dllreflect.h`. It also sets the output directories for a temporary Release
build, so leave those settings intact. No CMake `install` rule is needed.

GPUpad checks that the build produced `<id>.dll` on Windows or `<id>.so` on
Linux and copies it beside `CMakeLists.txt`. The binary loads when a script
calls `app.loadLibrary(id)`.

#### Exporting C++ functions with dllreflect.h

Define the functions in `module.cpp`. Add one export block per library and
list each function by its unquoted name. GPUpad exposes it under the same
name in JavaScript. Give overloaded functions distinct wrappers.

```cpp
#include "dllreflect.h"
#include <vector>

std::vector<float> scale(std::vector<float> values, float factor)
{
    for (auto &value : values)
        value *= factor;
    return values;
}

DLLREFLECT_BEGIN()
DLLREFLECT_FUNC(scale)
DLLREFLECT_END()
```

Call the exported function with the exact number of arguments in its C++
signature. The signature also determines how GPUpad converts the values.

```js
const { scale } = app.loadLibrary("scale-values")
scale(new Float32Array([1, 2, 3]), 2)  // Returns a new Float32Array containing 2, 4, 6.
```

| C++ type | JavaScript value |
| --- | --- |
| `bool` | Boolean |
| `int32_t`, `uint32_t`, `float`, `double` | Number |
| `std::string` | String, converted using UTF-8 |
| `std::vector<float>` | `Float32Array` |
| `std::vector<uint32_t>` | `Uint32Array` |

Pass numeric vectors by value. Callers can also supply a JavaScript array
of numbers. For read-only input in C++20, use `std::span<const T>` to borrow
the data for the duration of the call.

To share a C++ object across calls, return it by value from one function
and take it by reference in another. JavaScript receives an opaque handle
that it can pass back to the library.

### Testing and packaging

To test locally, place the asset in any directory listed by
`app.assetDirectories(collection)`. Run `assets.list({ offline: true })` to
pick it up. For a native library, choose **Rebuild** in the Asset Browser
or call `assets.rebuild(key)` before loading it. GPUpad writes the binary
beside `CMakeLists.txt`, so the directory must be writable. Only assets in
`app.userAssetDirectory(collection)` can be removed through the Asset Browser.
