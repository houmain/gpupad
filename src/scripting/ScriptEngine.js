
(function() {
  var two32 = 0x100000000
  var nativeLittleEndian = (function() {
    var buffer = new ArrayBuffer(4)
    new Uint32Array(buffer)[0] = 0x01020304
    return new Uint8Array(buffer)[0] === 4
  })()

  function word(value, name) {
    if (typeof value !== 'number' || !isFinite(value)
        || Math.floor(value) !== value || value < 0 || value >= two32)
      throw new RangeError(name + ' must be an unsigned 32-bit integer')
    return value >>> 0
  }

  globalThis.divLocalSize = function(size) {
    var local = getLocalSize()
    var values = arguments.length === 1 && size && typeof size === 'object' ? size : arguments
    if (![1, 2, 3].includes(values.length))
      throw new RangeError('divLocalSize expects one to three dimensions')
    var result = [1, 1, 1]
    for (var i = 0; i < values.length; ++i)
      result[i] = Math.ceil(word(values[i], 'Dimension') / local[i])
    return Object.setPrototypeOf(result, vectorPrototype)
  }

  function scalarWords(value, typeName) {
    if (value && value._gpupad64Type === typeName)
      return { low: word(value.low, 'low'), high: word(value.high, 'high') }
    throw new TypeError(typeName + ' value expected')
  }

  function defineScalar(name) {
    function Scalar(low, high) {
      if (!(this instanceof Scalar))
        return new Scalar(low, high)
      Object.defineProperties(this, {
        low: { value: word(low === undefined ? 0 : low, 'low'),
          enumerable: true },
        high: { value: word(high === undefined ? 0 : high, 'high'),
          enumerable: true }
      })
    }
    Object.defineProperty(Scalar.prototype, '_gpupad64Type', {
      value: name
    })
    return Scalar
  }

  var Int64 = defineScalar('Int64')
  var Uint64 = defineScalar('Uint64')

  function arrayIndex(index, length) {
    if (typeof index !== 'number' || Math.floor(index) !== index
        || index < 0 || index >= length)
      throw new RangeError('array index out of range')
    return index
  }

  function defineArray(name, Scalar) {
    function Array64(source, byteOffset, length) {
      if (!(this instanceof Array64))
        return new Array64(source, byteOffset, length)

      var buffer
      var offset = byteOffset === undefined ? 0 : Number(byteOffset)
      var count
      var values = null
      if (typeof source === 'number' || source === undefined) {
        count = source === undefined ? 0 : Number(source)
        if (!isFinite(count) || Math.floor(count) !== count || count < 0)
          throw new RangeError('invalid ' + name + ' length')
        buffer = new ArrayBuffer(count * 8)
        offset = 0
      } else if (source instanceof ArrayBuffer) {
        buffer = source
        if (!isFinite(offset) || Math.floor(offset) !== offset
            || offset < 0 || offset % 8 !== 0)
          throw new RangeError('byteOffset must be a multiple of 8')
        var available = buffer.byteLength - offset
        if (available < 0)
          throw new RangeError('byteOffset is outside the buffer')
        if (length === undefined) {
          if (available % 8 !== 0)
            throw new RangeError('buffer range is not a multiple of 8')
          count = available / 8
        } else {
          count = Number(length)
          if (!isFinite(count) || Math.floor(count) !== count || count < 0
              || count * 8 > available)
            throw new RangeError('invalid ' + name + ' length')
        }
      } else if (source && typeof source.length === 'number') {
        count = Number(source.length)
        if (!isFinite(count) || Math.floor(count) !== count || count < 0)
          throw new RangeError('invalid ' + name + ' source length')
        buffer = new ArrayBuffer(count * 8)
        offset = 0
        values = source
      } else {
        throw new TypeError('length, ArrayBuffer, or array-like object expected')
      }

      Object.defineProperties(this, {
        buffer: { value: buffer, enumerable: true },
        byteOffset: { value: offset, enumerable: true },
        byteLength: { value: count * 8, enumerable: true },
        length: { value: count, enumerable: true },
        _view: { value: new DataView(buffer, offset, count * 8) }
      })
      if (values)
        for (var i = 0; i < count; ++i)
          this.set(i, typeof values.get === 'function'
            ? values.get(i) : values[i])
    }
    Object.defineProperty(Array64.prototype, '_gpupad64ArrayType', {
      value: name
    })
    Array64.prototype.get = function(index) {
      index = arrayIndex(index, this.length)
      var offset = index * 8
      var low = this._view.getUint32(offset, nativeLittleEndian)
      var high = this._view.getUint32(offset + 4, nativeLittleEndian)
      return new Scalar(low, high)
    }
    Array64.prototype.set = function(index, value) {
      index = arrayIndex(index, this.length)
      var words = scalarWords(value, Scalar === Int64 ? 'Int64' : 'Uint64')
      var offset = index * 8
      this._view.setUint32(offset, words.low, nativeLittleEndian)
      this._view.setUint32(offset + 4, words.high, nativeLittleEndian)
    }
    Array64.prototype.subarray = function(begin, end) {
      begin = begin === undefined ? 0 : Number(begin)
      end = end === undefined ? this.length : Number(end)
      if (begin < 0) begin = Math.max(this.length + begin, 0)
      else begin = Math.min(begin, this.length)
      if (end < 0) end = Math.max(this.length + end, 0)
      else end = Math.min(end, this.length)
      begin = Math.floor(begin)
      end = Math.max(begin, Math.floor(end))
      return new Array64(this.buffer, this.byteOffset + begin * 8, end - begin)
    }
    Array64.prototype.toArray = function() {
      var result = new Array(this.length)
      for (var i = 0; i < this.length; ++i)
        result[i] = this.get(i)
      return result
    }
    Object.defineProperty(Array64, 'BYTES_PER_ELEMENT', { value: 8 })
    Object.defineProperty(Array64.prototype, 'BYTES_PER_ELEMENT', { value: 8 })
    return Array64
  }

  this.Int64 = Int64
  this.Uint64 = Uint64
  this.Int64Array = defineArray('Int64Array', Int64)
  this.Uint64Array = defineArray('Uint64Array', Uint64)

  function output(level) {
    return function() {
       var text = ''
       for (var i = 0, n = arguments.length; i < n; i++) {
         text += (i == 0 ? '' : ' ')
         if (arguments[i] === Qt)
           text += "{}"
         else if (typeof arguments[i] === 'object')
           text += JSON.stringify(arguments[i], null, 2)
         else
           text += arguments[i]
       }
       console.output(text, level)
     }
  }
  console.log = output(0)
  console.warn = output(1)
  console.error = output(2)

  const vectorPrototype = Object.create(Array.prototype)
  for (let i = 0; i < 4; ++i) {
    const component = { get() { return this[i] } }
    Object.defineProperty(vectorPrototype, "xyzw"[i], component)
    Object.defineProperty(vectorPrototype, "rgba"[i], component)
  }

  // Session Scripts capture their origin. Expressions share one lookup and
  // use the item being evaluated, including the active dispatch bindings.
  function makeLookup(lookup) {
    const views = new WeakMap()
    function readOnly() {
      throw new TypeError("Cannot modify an item through $()")
    }
    return scriptId => function(name) {
      const item = lookup(name, scriptId)
      let view = views.get(item)
      if (!view) {
        // Probing a missing key on QQmlPropertyMap would create it.
        const evaluated = new Set(Object.getOwnPropertyNames(item)
          .filter(key => key.startsWith("$")))
        view = new Proxy(item, {
          get(target, key) {
            if (typeof key === "string" && evaluated.has("$" + key))
              return target["$" + key]
            return target[key]
          },
          set: readOnly,
          defineProperty: readOnly,
          deleteProperty: readOnly
        })
        views.set(item, view)
      }
      return view
    }
  }

  function loadSessionLibrary(entry) {
    const split = entry.lastIndexOf(" as ")
    const library = (split < 0 ? entry : entry.slice(0, split)).trim()
    const name = split < 0
      ? library.split(/[\\/]/).pop().replace(/\.js$/, "").replace(/-/g, "_")
      : entry.slice(split + 4).trim()
    if (!/^[a-zA-Z_$][a-zA-Z_$0-9]*$/.test(name) || name === "$")
      throw new Error("Invalid library name '" + name + "'. Specify an alias with 'as'.")
    if (name in globalThis)
      throw new Error("Library name '" + name + "' is already in use")
    globalThis[name] = app.loadLibrary(library)
  }

  return { makeLookup, vectorPrototype, loadSessionLibrary }
})();
