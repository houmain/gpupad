"use strict"

const manifest = {
  name: "&Generate Mesh..."
}

const session = app.session
// Keep every generated block independently bindable on the supported APIs.
const bufferBlockAlignment = 256

function align(value, alignment) {
  return Math.ceil(value / alignment) * alignment
}

function makeVertexData(values, components, padding) {
  const source = values.toArray ? new Float32Array(values.toArray()) : values
  if (!padding)
    return source

  const rowCount = source.length / components
  const result = new Float32Array(rowCount * (components + padding))
  for (let row = 0; row < rowCount; ++row)
    result.set(source.subarray(row * components, (row + 1) * components),
      row * (components + padding))
  return result
}

function makeAttributeData(vertices, sourceOffset, components, padding = 0) {
  const sourceComponents = 8
  const rowCount = vertices.length / sourceComponents
  const result = new Float32Array(rowCount * (components + padding))
  for (let row = 0; row < rowCount; ++row) {
    const sourceRow = row * sourceComponents + sourceOffset
    result.set(vertices.subarray(sourceRow, sourceRow + components),
      row * (components + padding))
  }
  return result
}

class Script {
  constructor() {
    this.library = app.loadLibrary("GenerateMesh")
  }

  initializeUi(ui) {
    this.ui = ui

    const typeCount = this.library.getTypeCount()
    const typeNames = []
    for (let i = 0; i < typeCount; ++i)
      typeNames[i] = this.library.getTypeName(i)
    this.ui.typeNames = typeNames

    this.refresh()
  }

  refresh() {
    const lib = this.library
    const ui = this.ui

    this.settings = {
      type: ui.type,
      width: ui.width_,
      height: ui.height_,
      depth: ui.depth,
      facetted: ui.facetted,
      slices: ui.slices,
      stacks: ui.stacks,
      radius: ui.radius,
      subdivisions: ui.subdivisions,
      seed: ui.seed,
      insideOut: ui.insideOut,
      swapYZ: ui.swapYZ,
      scaleU: ui.scaleU,
      scaleV: ui.scaleV,
      drawCall: ui.drawCall,
      indexed: ui.indexed,
      interleaved: ui.interleaved,
      vertexPadding: ui.vertexPadding,
    }

    const typeIndex = this.ui.typeIndex
    ui.hasStacks = lib.hasSlicesStacks(typeIndex)
    ui.hasSlices = lib.hasSlicesStacks(typeIndex)
    ui.hasRadius = lib.hasRadius(typeIndex)
    ui.hasSubdivisions = lib.hasSubdivisions(typeIndex)
    ui.hasSeed = lib.hasSeed(typeIndex)

    if (session.findItem(this.buffer)) {
      this.updateStructure()
      this.generate()
    }
  }

  insert() {
    this.group = session.findItem(this.settings.group)

    if (!this.group)
      this.group =
        (this.settings.parent || session).insert({
          name: 'Mesh',
          type: 'Group',
          inlineScope: true,
        })

    if (this.settings.name)
      this.group.name = this.settings.name
    if (this.settings.dynamic)
      this.group.dynamic = true

    this.buffer =
      this.group.findItem(item => item.type == 'Buffer') ||
      this.group.insert({
        name: 'Buffer',
        type: 'Buffer',
        items: []
      })

    this.stream =
      this.group.findItem(item => item.type == 'Stream') ||
      this.group.insert({
        name: 'Stream',
        type: 'Stream',
        items: []
      })

    this.drawCall = this.group.findItem(item => item.type == 'Call')
    this.updateStructure()

    this.group.replaceItems([this.buffer, this.stream, this.drawCall])

    this.generate()
  }

  updateStructure() {
    const interleaved = this.settings.interleaved !== false
    const blockNames = this.buffer.items
      .filter(item => item.type == 'Block' && item.name != 'Indices')
      .map(item => item.name)
    const layoutMatches = (interleaved
      ? blockNames.length == 1 && blockNames[0] == 'Vertex'
      : blockNames.length == 3 &&
        blockNames[0] == 'Positions' &&
        blockNames[1] == 'Normals' &&
        blockNames[2] == 'Texcoords')

    if (!layoutMatches) {
      this.buffer.clear()
      if (interleaved) {
        this.buffer.insert({
          name: 'Vertex',
          type: 'Block',
          items: [
            { name: 'position', type: 'Field', dataType: 'Float', count: 3 },
            { name: 'normal', type: 'Field', dataType: 'Float', count: 3 },
            { name: 'texcoord', type: 'Field', dataType: 'Float', count: 2 },
          ]
        })
      }
      else {
        this.buffer.insert({
          name: 'Positions',
          type: 'Block',
          items: [{
            name: 'position', type: 'Field', dataType: 'Float', count: 3,
            padding: 4,
          }]
        })
        this.buffer.insert({
          name: 'Normals',
          type: 'Block',
          items: [{
            name: 'normal', type: 'Field', dataType: 'Float', count: 3,
            padding: 4,
          }]
        })
        this.buffer.insert({
          name: 'Texcoords',
          type: 'Block',
          items: [{
            name: 'texcoord', type: 'Field', dataType: 'Float', count: 2,
          }]
        })
      }
    }

    this.vertices = this.buffer.items[0]
    this.positions = this.vertices
    this.normals = interleaved ? this.vertices : this.buffer.items[1]
    this.texcoords = interleaved ? this.vertices : this.buffer.items[2]
    this.indices = this.buffer.findItem('Indices')

    this.stream.replaceItems([
      {
        name: 'aPosition',
        type: 'Attribute',
        fieldId: this.positions.items[0].id,
      },
      {
        name: 'aNormal',
        type: 'Attribute',
        fieldId: this.normals.items[interleaved ? 1 : 0].id,
      },
      {
        name: 'aTexCoords',
        type: 'Attribute',
        fieldId: this.texcoords.items[interleaved ? 2 : 0].id,
      }
    ])
  }

  updateBuffer() {
    const lib = this.library
    const geometry = lib.generate(JSON.stringify(this.settings))
    const interleaved = this.settings.interleaved !== false
    const padding = interleaved ? (this.settings.vertexPadding || 0) : 0
    const components = 8
    const values = (this.settings.indexed
      ? lib.getVertices(geometry)
      : lib.getVerticesUnweld(geometry))
    if (!values.length)
      throw new Error("Generating geometry failed")
    const vertices = new Float32Array(values.toArray())
    const vertexCount = vertices.length / components

    let vertexByteLength = 0
    if (interleaved) {
      this.vertices.items[2].padding = padding * 4
      this.vertices.rowCount = vertexCount
      this.vertices.setData(makeVertexData(vertices, components, padding))
      vertexByteLength = vertexCount * (components + padding) * 4
    }
    else {
      const positions = makeAttributeData(vertices, 0, 3, 1)
      const normals = makeAttributeData(vertices, 3, 3, 1)
      const texcoords = makeAttributeData(vertices, 6, 2)
      const normalsOffset = align(positions.byteLength, bufferBlockAlignment)
      const texcoordsOffset = align(
        normalsOffset + normals.byteLength, bufferBlockAlignment)

      this.positions.offset = '0'
      this.positions.rowCount = vertexCount
      this.positions.setData(positions)
      this.normals.offset = String(normalsOffset)
      this.normals.rowCount = vertexCount
      this.normals.setData(normals)
      this.texcoords.offset = String(texcoordsOffset)
      this.texcoords.rowCount = vertexCount
      this.texcoords.setData(texcoords)
      vertexByteLength = texcoordsOffset + texcoords.byteLength
    }

    if (this.settings.indexed) {
      if (!this.indices)
        this.indices = this.buffer.insert({
          name: 'Indices',
          type: 'Block',
          items: [
            {
              name: 'index',
              type: 'Field',
              dataType: 'Uint32',
              count: 3,
            }
          ]
        })

      const indices = lib.getIndices(geometry)
      this.indices.offset = String(align(vertexByteLength, bufferBlockAlignment))
      this.indices.rowCount = indices.length / 3
      this.indices.setData(new Uint32Array(indices.toArray()))
    }
    else {
      if (this.indices) {
        this.indices.remove()
        this.indices = undefined
      }
    }
  }

  updateDrawCall() {
    if (this.settings.drawCall === false) {
      if (this.drawCall)
        this.drawCall.remove()
      this.drawCall = undefined
      return
    }

    if (!this.drawCall) {
      const target = session.findItem(item => item.type == 'Target')

      const program = session.findItem(
        item => (item.type == 'Program' &&
          item.items[0]?.shaderType == "Vertex"))

      this.drawCall = this.group.insert({
        name: 'Draw',
        type: 'Call',
        targetId: target?.id,
        programId: program?.id,
      })
    }

    this.drawCall.count =
      (this.settings.indexed ?
        this.indices.rowCount * 3 : this.vertices.rowCount)
    this.drawCall.callType =
      (this.settings.indexed ? 'DrawIndexed' : 'Draw')
    this.drawCall.vertexStreamId = this.stream?.id
    this.drawCall.indexBufferBlockId = this.indices?.id
  }

  generate() {
    this.updateBuffer()
    this.updateDrawCall()
  }
} // Script

this.script = new Script()

if (this.arguments) {
  const settings = this.arguments
  this.script.settings = settings
  this.script.insert()
  this.result = this.script.group
}
else {
  app.openEditor("ui.qml").title = manifest.name
}
