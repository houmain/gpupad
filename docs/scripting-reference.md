# Scripting reference

Session Scripts and Binding Expressions share one JavaScript state. A reset evaluation creates a fresh state; later non-reset evaluations reuse it. Ordinary Scripts and Uniform Binding Expressions run in session-tree order before the GPU Call sequence, so an expression may only use globals created by ordinary tree items that precede it. Uniform Bindings inside active Calls, referenced BindingSets and active ShaderTable Records are evaluated afterward. They may use globals established by ordinary items but do not create or replace globals themselves. A CallGroup member is active when a scheduled invocation reaches it. Its local Uniform expressions run once per evaluation even when several Calls execute the group. Put pass-specific Bindings on the ExecuteCallGroup Call. The predefined globals include `app`, `console`, and the standard global-object alias `globalThis`.

Each Session Script runs in its own scope. Top-level `var`, `let`, `const`, and function declarations are local to that Script invocation, so separate Scripts can reuse names and a Script can run repeatedly without declaration conflicts. Assign shared state explicitly through `this.name` or `globalThis.name`. Strict mode is enabled implicitly, so assigning an undeclared name is an error. For example:

```js
const scratch = [] // local to this Script invocation
this.makeViewMatrix = function(time) {
  // available to later Scripts and Binding Expressions
}
```

Ordinary Binding Expressions still evaluate directly in the shared state and publish their named values there.

File paths returned by GPUpad are absolute native paths. Relative paths used by filesystem functions are resolved against the script engine's base directory; for a session Script this is normally the session directory. Scripts can only access paths within the current session directory and GPUpad's application directories.

GPUpad provides `Int64` and `Uint64` scalar values since ECMAScript `BigInt` types are not available. Construct one from two unsigned 32-bit words `(low, high)`; omitted words default to zero. The read-only `low` and `high` properties expose those words. `Int64Array` and `Uint64Array` are array views for those values. Construct one from an element count, an `ArrayBuffer` with optional `byteOffset` and `length`, or an array-like collection of matching scalar values. Each element occupies eight bytes in native byte order. The views expose their `ArrayBuffer` as `buffer`, along with `byteOffset`, `byteLength`, `length`, and `BYTES_PER_ELEMENT`, and provide `get(index)`, `set(index, value)`, `subarray(begin, end)`, and `toArray()`. They are not native ECMAScript typed arrays, so elements are accessed with `get` and `set`, not bracket indexing.

`console.log`, `console.warn`, and `console.error` join their arguments with spaces and create GPUpad info, warning, and error messages. Plain JavaScript objects are formatted as JSON.

## App

`app` exposes the current Session, evaluation state, editors, files and actions.

### Session

- `session: Item` - Root Session Item.
- `loadSession(fileName: String): void` - Pauses evaluation, closes editors, clears the current Session, and loads `fileName`. Unless running in headless mode, this executes asynchronously.
- `sessionFileName: String` - Absolute filename of the active Session, or an empty string when no Session file is active.
- `saveSession(fileName: String): void` - Saves the current Session to `fileName` and makes it the active Session file.
- `closeSession(): void` - Clears the current Session and invalidates existing Item trackers and wrappers.
- `messages: [Message]` - Current snapshot of application diagnostics, not an append-only log. Each Message has a process-wide monotonically increasing `id: Number`, `severity: "INFO|WARNING|ERROR"`, and `text: String`, with optional `fileName: String`, `line: Number`, and `itemId: Number`. A message remains while its evaluator, compiler, or resource retains it and may disappear when that producer is reset, recompiled, replaced, or removed. IDs are not reused during the process lifetime, so clients can compare snapshots without mistaking an older diagnostic for a new one.
- `currentItem: Item?` - Current session-tree Item, or `undefined` when there is none. Follow changes with `app.currentItemChanged.connect(callback)`.
- `selection: [Item]` - Live session-tree selection. Follow changes with `app.selectionChanged.connect(callback)`.
- `inspector: Inspector` - Read-only access to the results of ordinary session evaluations.

### Inspector

Reading `app.inspector` subscribes the scripting environment to inspection, including GPU timing. It never requests an evaluation. While paused, use Evaluate or call `app.evaluate()` explicitly to produce a snapshot. All subscribers share the latest completed snapshot. Closing the last QML view of an action releases its subscription when the action engine goes away. Collection stops when the last subscriber is gone.

```js
const inspector = app.inspector
function showCurrentCall() {
  const item = app.currentItem
  if (!inspector.available || item?.type !== "Call")
    return
  for (const call of inspector.findCalls(item.id)) {
    console.log(call.name, call.invocations, call.status)
    for (const binding of call.bindings)
      console.log(binding.name, binding.status, binding.bindingId)
  }
}
app.currentItemChanged.connect(showCurrentCall)
inspector.updated.connect(showCurrentCall)
showCurrentCall()
```

- `available: Boolean` - A completed snapshot exists.
- `outdated: Boolean` - The session has been edited since the snapshot. The old results remain readable until the next evaluation. Closing the session clears them.
- `frame: Number` and `time: Number` - Frame number and time in seconds at evaluation.
- `duration: Number` - Sum of GPU Call durations in seconds, counting each executed leaf once. This is zero if no Calls ran and `undefined` before the first snapshot or if any measurement is unavailable. GPU work can overlap, so the sum can differ from elapsed frame time.
- `updated()` - Signal emitted after publication of a new snapshot. `changed()` also covers invalidation and clearing.
- `calls: [InspectedCall]` - Invocations in execution order. Each ExecuteCallGroup precedes its children.
- `findCalls(itemId: Number): [InspectedCall]` - All invocations of the given Call item in the snapshot.

#### InspectedCall

- `id` identifies this invocation within its snapshot. `callId` identifies the authored Call. `item` provides the live Item when it still exists. Other properties retain their sampled values across updates.
- `name`, `callType` and `status` describe the invocation. Status is `"Executed"`, `"Skipped"` or `"Failed"`. An unchecked Call or an evaluation excluded by Execute On is skipped. An unchecked ExecuteCallGroup has no expanded children.
- `parentId` is the enclosing invocation ID, or zero. `children` contains direct child invocation IDs. `invocations` contains the enclosing ExecuteCallGroup **item** IDs from outermost to innermost. `iterations` contains `{groupId, index}` for repeating Groups, with zero-based indices.
- `duration` is the measured GPU duration in seconds, or `undefined` for skipped Calls and unavailable measurements. ExecuteCallGroup sums the durations of its executed children, or returns `undefined` if any measurement is missing.
- `properties` maps property names to entries containing `sourceId`, the contributing item ID, and `value` when resolved. Numeric expressions also include `expression`. For example, `call.properties.programId.sourceId` identifies the item that supplied the Program. Values are captured during evaluation. GPU-generated indirect arguments are not read back.
- `bindings` lists the bindings in scope. Entries have `name`, `bindingType`, `status` and, when present, `bindingId`. Uniforms include evaluated `values`. Resource bindings carry IDs such as `textureId` or `bufferId`. Texture and Sampler bindings include `samplerId` (zero for the default state). For effective bindings, `samplerUsed` records whether this invocation consumed that state. It is false for a standalone sampled texture even if the material supplies a sampler. Bindings applied through sets have parallel `bindingSetIds` and `referenceIds` arrays in outer-to-inner order. `overridden` lists earlier candidates. Repeating an inline Group updates each Binding's position without adding duplicate entries for the same source. The status identifies bindings matched by the backend (`"Bound"`), other in-scope bindings (`"Additional"`), unresolved resources (`"Invalid"`) and missing inputs reported by the backend (`"Missing"`).
- An invalid BindingSet reference has `bindingType: "BindingSet"`, `status: "Invalid"`, the reference's `bindingId` and the requested `bindingSetId`. For nested failures, `bindingSetIds` and `referenceIds` describe the valid path to the failed reference. The affected calls include the error in `messages`.
- `interface` contains Program reflection under `stages`, in the shader JSON reflection format. OpenGL reflects the linked Program and also exposes standalone `uniforms`. A Call without a reflected Program has an empty interface.
- `messages` contains diagnostics with `severity`, `text` and `itemId`.

### Evaluation and time

- `evaluation: String` - Read/write session evaluation mode. Can be `"Paused|Automatic|Steady"`.
- `evaluate(reset: Boolean = false): void` - Triggers a manual session evaluation, or resets evaluation when `reset` is `true`.
- `frame: Number` - Read/write input frame index.
- `time: Number` - Read/write input time in seconds.
- `soundTime: Number` - Audio-generation time in seconds when sound is being generated, otherwise `time`.
- `timeDelta: Number` - Difference between the current and previous `time` values.
- `date: [year, month, day, secondsSinceMidnight]` - Current local wall-clock date and time, refreshed when read.
- `evaluateScript(fileName: String): void` - Evaluates a JavaScript file in the current state.
- `callAction(id: String, arguments: any = {}): any` - Executes an action. Its global `arguments` receives the supplied value, and the action's global `result` becomes the return value. Failure to find or apply the action throws.
- `loadLibrary(name: String): Object` - Loads a named library once per JavaScript state. Search starts in the script base directory and application library directories. Loading or evaluation failure throws.

    For example, to consume the bundled `gl-matrix` exports explicitly:

    ```js
    const { mat4, vec3 } = app.loadLibrary("gl-matrix")
    ```

The bundled [assets library](assets.md) can be used to discover and install sessions, actions and libraries.

### Editors and input

- `currentEditor: Editor?` - Current editor, or `undefined` when none is active.
- `openEditor(fileName: String): Editor?` - Opens or retrieves an editor. The Item equivalent is `item.openEditor()`.
- `mouse: Mouse` - Mouse state associated with the active editor.
- `keyboard: Keyboard` - Keyboard state associated with the active editor.
- `palette: Palette` - Current application colors as `#rrggbb` strings: `alternateBase`, `base`, `brightText`, `button`, `buttonText`, `dark`, `highlight`, `highlightedText`, `light`, `link`, `linkVisited`, `mid`, `midlight`, `placeholderText`, `shadow`, `text`, `toolTipBase`, `toolTipText`, `window`, and `windowText`.

### Files and dialogs

- `isUntitled(fileName: String): Boolean` - Whether `fileName` identifies an untitled file.
- `getFileTitle(fileName: String): String` - Display title derived from a path.
- `makeDirectory(path: String): Boolean` - Creates the directory and any missing parents.
- `removeDirectory(path: String): Boolean` - Recursively removes a directory. Directory symlinks are removed without traversing them. Returns `true` when the path is already absent.
- `removeFile(fileName: String): Boolean` - Removes a file or symlink. Returns `true` when the path is already absent.
- `enumerateFiles(pattern: String): [String]` - Absolute files matching the name-filter pattern. A directory component named `**` enables recursive traversal, for example `"shaders/**/*.glsl"`.
- `enumerateDirectories(pattern: String): [String]` - Directory equivalent of `enumerateFiles`.
- `openFileDialog(pattern: String = ""): String?` - Opens a file picker and returns the selected absolute filename or `undefined` when canceled.
- `saveFileDialog(pattern: String = ""): String?` - Opens a save picker and returns the selected absolute filename or `undefined` when canceled.
- `readTextFile(fileName: String): String?` - UTF-8 text, or `undefined` when the file cannot be read.
- `readBinaryFile(fileName: String): ArrayBuffer?` - Cached binary contents, including unsaved editor or scripted changes, or `undefined` when the file cannot be read.
- `writeTextFile(fileName: String, text: String): Boolean` - Atomically writes UTF-8 text.
- `appendTextFile(fileName: String, text: String): Boolean` - Appends UTF-8 text.
- `writeBinaryFile(fileName: String, data: ArrayBuffer): Boolean` - Atomically writes bytes such as the result of `processShader(..., "spirvBinary")`. An ArrayBuffer view uses its `byteOffset` and `byteLength`.
- `appendBinaryFile(fileName: String, data: ArrayBuffer): Boolean` - Appends bytes. An ArrayBuffer view uses its `byteOffset` and `byteLength`.
- `processShader(fileName: String, processType: ShaderProcessType): String | ArrayBuffer | undefined` - Processes the source type associated with an open source editor. An unavailable operation or empty output returns `undefined`. A Shader Item also provides `shader.processShader(processType)` without requiring an open editor.

**ShaderProcessType:**

- `"preprocess"` - Preprocessed shader source without generated `#line` directives.
- `"glsl"` - Generated GLSL source.
- `"hlsl"` - Generated HLSL source.
- `"spirv"` - SPIR-V disassembly.
- `"spirvBinary"` - SPIR-V bytes as an `ArrayBuffer`.
- `"ast"` - glslang abstract syntax tree text.
- `"json"` - Reflection data as a JSON string.
- `"programBinary"` - OpenGL program binary representation; available only where an OpenGL program can be linked.

-----

<details>
<summary>Support functionality for advanced actions</summary>

### Assets

- `assetDirectories(collection: "sessions|actions|libs"): [String]` - Application directories searched for the selected asset collection, in precedence order.
- `userAssetDirectory(collection: "sessions|actions|libs"): String` - Writable user directory for the selected asset collection.
- `openArchive(data: ArrayBuffer, sha256: String = ""): Archive` - Opens a ZIP in memory and checks the SHA-256 digest if supplied.
- `buildNativeLibrary(directory: String)` - Prompts to build a [native library](assets.md#native-libraries) from the CMake project in `directory`.

### Archive

Use the object returned by `app.openArchive()` to read individual entries or extract the entire ZIP. Entry paths are case-sensitive and include the root folder. The 16 MiB per-entry limit applies to text and image reads.

- `readTextFile(path: String): String?` - Reads UTF-8 text. Returns `undefined` for missing or unreadable entries.
- `imageUrl(path: String): String` - Returns a URL for a QML `Image` in the same script engine, or an empty string if the file is missing or exceeds the size limit.
- `extract(directory: String): String` - Validates a single-root ZIP and replaces `directory` with the contents of its root folder. Returns the installed directory.

### Web

- `web: Web` - Synchronous HTTP(S) access for actions.

**Web:**

- `getText(url: String): String` - Downloads a resource and decodes it as UTF-8. Invalid URLs, network failures, and non-success HTTP responses throw.
- `getBinary(url: String): ArrayBuffer` - Downloads a resource as bytes. Invalid URLs, network failures, and non-success HTTP responses throw.

### Cameras

Camera input is provided by a Texture with `sourceType: "Video"` and a `.camera` file as its `fileName`. An empty `.camera` file selects the default camera and its first supported format. A JSON object can select a device and format using values returned by `app.enumerateCameras()`:

```json
{
  "id": "device ID",
  "pixelFormat": "pixel format",
  "resolutionX": 1920,
  "resolutionY": 1080
}
```

The device ID is matched first. If it is absent or unavailable, the `.camera` filename without its extension is matched against a device name, followed by the default device and then the first available device. The format fields are optional; the first supported format matching the supplied values is selected. If none matches, the device's default format remains active.

- `enumerateCameras(): [Camera]` - Available video inputs, or an empty array when multimedia support is absent.

**Camera:**

- `name: String` - Device description.
- `id: String` - Persistent device identifier where provided by the platform.
- `isDefault: Boolean?` - Present and true for the default device.
- `formats: [CameraFormat]` - Supported capture modes.

**CameraFormat:**

Each CameraFormat has `pixelFormat: String`, `resolutionX: Number`, `resolutionY: Number`, `minFrameRate: Number`, and `maxFrameRate: Number`.

### Offline rendering and encoding

`SessionRenderer` evaluates the Session for one requested time and frame, captures the selected Texture and/or generated audio, and emits the result as a `MediaFrame`. The frame is passed to `MediaEncoder.writeFrame()`. After `frameWritten`, the next frame can be requested. A final request with `isFinish: true` produces the final frame, after which the encoder finalizes the output and emits `finished`. Signals use `signal.connect(callback)`.

- `mediaEncoderFormats: EncoderFormats` - Media containers and codec combinations available on the current system. It is empty when media encoding is unavailable.
- `createSessionRenderer(options: SessionRendererOptions): SessionRenderer` - Creates an isolated renderer for deterministic video/audio frame production.
- `createMediaEncoder(options: MediaEncoderOptions): MediaEncoder` - Creates an asynchronous media encoder.

**SessionRenderer:**

`app.createSessionRenderer(options)` pauses ordinary evaluation while it owns the rendering state and restores the previous evaluation mode, time, and frame when closed. Invalid options or unavailable rendering are reported by the first `frameReady` as an error MediaFrame.

- `requestFrame(request: FrameRequest): void` - Starts one asynchronous request. A second request while one is pending emits an error MediaFrame. Completion emits `frameReady(frame)`.
- `close(): void` - Cancels pending work, releases the renderer, and restores ordinary evaluation state.
- `frameReady(MediaFrame)` - Signal emitted with a rendered frame, completion frame, or error frame.

**SessionRendererOptions:**

- `textureId: Texture-ID = 0` - Texture captured as video; `0` disables video.
- `audio: Boolean = true` - Whether rendered frames contain session audio.

At least one of video or audio must be enabled. `textureId` must identify an existing Texture.

**FrameRequest:**

- `time: Number` - Session time in seconds.
- `frameIndex: Number` - Session frame index.
- `soundSampleBase: Number` - Absolute first audio-frame index.
- `soundFrameCount: Number` - Number of stereo audio frames.
- `videoStartTime: Number` - Video presentation start in microseconds.
- `videoEndTime: Number` - Video presentation end in microseconds; it must not precede `videoStartTime`.
- `audioStartTime: Number` - Audio presentation start in microseconds.
- `isFinish: Boolean` - Marks the final frame.

**MediaFrame:**

- `image: Image` - Captured video image, or a null image for audio-only output.
- `audioSamples: ArrayBuffer` - Interleaved stereo `Float32` samples.
- `videoStartTime: Number`
- `videoEndTime: Number`
- `audioStartTime: Number`
- `audioSampleRate: Number`
- `errorString: String` - Nonempty on failure.
- `isFinish: Boolean`

**MediaEncoder:**

- `writeFrame(frame: MediaFrame): void` - Asynchronously writes one frame. The next frame can be submitted after `frameWritten`; a finish frame finalizes the file and eventually emits `finished`.
- `waitForFinished(timeout: Number): Boolean` - Processes events until encoding finishes or the millisecond timeout expires.
- `close(): void` - Stops and releases the encoder without completing pending output.
- `frameWritten()` - Signal emitted when another non-final frame can be accepted.
- `finished(errorString: String)` - Signal emitted after finalization; an empty string means success.

**MediaEncoderOptions:**

- `outputFile: String` - Destination filename.
- `fileFormat: String` - Container key from `app.mediaEncoderFormats`.
- `videoCodec: String` - Optional video codec key from the selected format.
- `audioCodec: String` - Optional audio codec key from the selected format or selected video codec.
- `videoFrameRate: Number = 60`
- `videoBitRate: Number = 12000000` - Bits per second.
- `audioBitRate: Number = 192000` - Bits per second.

At least one codec is required, and the selected combination must appear in `app.mediaEncoderFormats`. Invalid options or unavailable encoding are reported by `finished(errorString)` when the first frame is submitted.

**EncoderFormats:**

`EncoderFormats` is an object keyed by media-format enum names. Each format has `name`, `suffix`, optional `default`, and either `videoCodecs` or `audioCodecs`. Codec maps are keyed by codec enum names; each codec has `name`, optional `default`, and a video codec additionally has compatible `audioCodecs`.

</details>

## Item

An Item is a mutable live view of one session item. Its data properties match [session-reference.md](session-reference.md). Assigning a writable property updates the Session. `id` and `type` identify the existing Item rather than mutable session properties. Structural changes use the methods below.

Use `item.custom` for script-defined JSON data. Assign the whole object to
persist a change, including edits to nested values. For example, to add
metadata while keeping other custom properties, use

```js
const mesh = app.session.getItem("Mesh")
mesh.custom = Object.assign({}, mesh.custom, {
  bounds: { min: [-1, 0, -1], max: [1, 2, 1] },
  castsShadow: true,
})
```

### Lookup

- `properties(): [PropertyInfo]` - Metadata for every property supported by this Item type. Each PropertyInfo has `name: String` and `type: "boolean|integer|number|string|color|array|object|reference|enum"`. Integer and reference properties additionally have `unsigned: Boolean`; enum properties have `values: [String]`.
- `parent(): Item?` - Parent Item, or `undefined` for the Session root.
- `findItem(itemIdent: ItemIdent, searchSubItems: Boolean = false): Item?` - First matching Item relative to this Item, or `undefined`.
- `findItems(itemIdent: ItemIdent, searchSubItems: Boolean = false): [Item]` - All predicate matches. A path, ID, or Item identifies at most one result.
- `getItem(itemIdent: ItemIdent): Item` - Equivalent to `findItem` but throws if no Item matches.
- `trackItems(itemIdent: ItemIdent, searchSubItems: Boolean = false, callback: Function): TrackingIndex` - Registers `callback(item, action)` where action is `"added"`, `"modified"`, or `"removed"`. Existing matches immediately produce `"added"`. The returned index remains active until passed to `untrackItems`.
- `untrackItems(trackingIndex: TrackingIndex): void` - Stops a tracker.

`ItemIdent` accepts a `/`-separated path of Item `name` values relative to the origin, an Item object, a predicate `(item) => Boolean` or as last resort the Item ID. `searchSubItems: false` restricts predicate matching to direct children. Path segments match `name`, not `fileName`.

### Structure and files

- `insert(object: Object): Item` - Appends a child and returns it. A missing `id` is assigned and written back into `object`.
- `insertBefore(object: Object): Item` - Inserts a sibling before this Item and returns it.
- `insertAfter(object: Object): Item` - Inserts a sibling after this Item and returns it.
- `replaceItems(objects: [Object]): void` - Makes the child list match `objects`. Existing IDs are retained; entries without IDs may reuse an unused child of the same type when that child has no children. Assigned IDs are written back into the input objects.
- `clear(): void` - Removes this Item's children.
- `remove(): void` - Removes this Item from its parent.
- `select(): void` - Selects this Item and reveals it in the session tree.
- `activate(): void` - Selects and activates the Item. BindingSet and CallGroup references navigate to their definitions.
- `openEditor(): Editor?` - Opens the backing file of a Buffer, Texture, Shader, or Script. An untitled backing file is created when needed.
- `getSource(): String?` - Cached source of a Shader or Script, including unsaved editor or scripted changes, or `undefined` when it cannot be read.
- `setSource(source: String): void` - Replaces the cached source of a Shader or Script and creates an untitled backing file when needed.
- `processShader(processType: ShaderProcessType): String | ArrayBuffer | undefined` - Processes a Shader using its Session language, stage, compiler, and Program context.
- `getDeviceHandle(): Uint64` - Raw backend handle for a Buffer or Texture during rendered session evaluation, or `new Uint64(0, 0)` when unavailable.

### Data access and upload

- `getData(): ArrayBuffer?` - Reads the cached backing bytes of a Buffer or the base mip level of a Texture, including unsaved editor or scripted changes. It does not initiate GPU readback. Returns `undefined` when no backing data is available.
- `setData(data: ArrayBuffer): void` - Copies the supplied bytes into a Buffer, Block, or Texture. Typed-array and `DataView` inputs use the view's byte range.

For a Buffer, `getData` returns the complete backing file without converting Field values or removing padding. `setData` replaces the complete backing file. When the Buffer has exactly one Block, its byte length must be a multiple of that Block's stride and its `rowCount` is updated. For a Block, the byte length must be a multiple of its stride; `setData` updates `rowCount` and replaces the byte range beginning at the Block's evaluated `offset`.

For a Texture, the bytes are the complete base mip level in its native Texture format and storage layout, including row padding, array layers, cube faces, and depth slices. `setData` requires exactly that byte count. Values are not normalized or converted: for example, an `RGBA8_UNorm` Texture uses four raw bytes per texel, while an `RGBA32F` Texture uses a `Float32Array` view. Encoded source-file bytes such as PNG or DDS headers are not included; use `app.readBinaryFile(texture.fileName)` to read the encoded backing file.

Use typed views and Field offsets to access Buffer values. Mixed layouts can use several views over the same data or a `DataView`:

```js
const data = buffer.getData()
const position = new Float32Array(data, 0, 3)
const flags = new Uint32Array(data, 12, 1)
position[0] = 1.0
flags[0] = 2
buffer.setData(data)
```

## Editor

- `type: EditorType` - `"Text|Shader|Script|Binary|Texture|QmlView"`.
- `fileName: String` - Absolute backing filename.
- `title: String` - Display title. Assignment changes the window title only for a QML view.
- `viewportSize: [width, height]` - Current editor viewport size. Reading it marks the Script as dependent on viewport-size changes.
- `save(): Boolean` - Saves the editor to its `fileName`. Returns `false` for an untitled editor or when saving fails.
- `exportTo(fileName: String): Boolean` - Writes the editor contents to another file without changing its backing filename. The filename extension selects the output format.
- `reload(): Boolean` - Reloads the backing file, discarding unsaved editor contents. Returns whether reloading succeeded; untitled editors cannot be reloaded.
- `close(): Boolean` - Closes this editor without prompting.

## Mouse

Reading mouse state marks the Script as dependent on mouse changes.

- `buttons: {Qt.MouseButton: InputState}` - States indexed by [Qt.MouseButton](https://doc.qt.io/qt-6/qt.html#MouseButton-enum), for example `app.mouse.buttons[Qt.LeftButton]`.
- `pos: [x, y]` - Pixel position with the editor's top-left origin.
- `prevPos: [x, y]` - Previous pixel position.
- `delta: [dx, dy]` - Pixel movement divided by editor width and height.
- `coord: [x, y]` - Pixel-center position mapped to `[-1, 1]`; Y follows the renderer's coordinate orientation.
- `prevCoord: [x, y]` - Previous normalized position.
- `fragCoord: [x, y]` - Pixel-center fragment coordinate; Y follows the renderer's coordinate orientation.
- `prevFragCoord: [x, y]` - Previous fragment coordinate.
- `editorSize: [width, height]` - Active editor size in pixels.

**InputState:** `-1` released this update, `0` up, `1` down, `2` pressed this update.

## Keyboard

Reading keyboard state marks the Script as dependent on keyboard changes.

- `keys: {Qt.Key: InputState}` - Sparse states indexed by [Qt.Key](https://doc.qt.io/qt-6/qt.html#Key-enum), for example `app.keyboard.keys[Qt.Key_Left]`; absent keys are up.
- `keysByKeyCode: [InputState]` - Dense 256-element array using legacy browser key codes.

## Known defects

- `console.log(item)` and `console.log(app.session)` currently attempt JSON serialization of an Item and can produce a serialization error instead of an object dump.
- Assigning `Item.id` updates the wrapper value and can update another Item or insert a new Item with that ID instead of rejecting the assignment. Assigning `Item.type` can leave the wrapper showing the assigned type even though the Session retains the original type.
- A path string passed to `Item.trackItems` finds the initial Item but is not matched correctly on later changes; numeric IDs, Item objects, and predicates continue to track correctly.
- `Texture.setData` converts `width`, `height`, `depth`, and `layers` as literal integers rather than evaluating their Expressions. It writes only layer 0 / cube face 0, leaving other array layers or faces unpopulated.
- `Texture.setData` converts all 8-bit SNorm formats through an unsigned 8-bit path, so negative normalized values are incorrect.
