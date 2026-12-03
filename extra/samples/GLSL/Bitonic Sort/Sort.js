
const session = app.session
const mesh = session.getItem('Knot Mesh')
const sort = session.getItem('Sort')

const buffer = mesh.getItem('Buffer')
const stream = mesh.getItem('Stream')
const positionsBlock = buffer.getItem('Positions')
const indicesBlock = buffer.getItem('Indices')
const sortedIndices = sort.getItem('SortedIndices')
const sortedIndicesBlock = sortedIndices.getItem('Data')
const sortBuffer1 = sort.getItem('SortBuffer1')
const sortBuffer2 = sort.getItem('SortBuffer2')
const sortBuffer1Block = sortBuffer1.getItem('Data')
const sortBuffer2Block = sortBuffer2.getItem('Data')
const prepare = sort.getItem('Prepare')
const bitonicSort = sort.getItem('BitonicSort')
const matrixTranspose = sort.getItem('MatrixTranspose')
const gather = sort.getItem('Gather')
const draw = session.getItem('Draw')

draw.vertexStreamId = stream.id
draw.indexBufferBlockId = sortedIndicesBlock.id

let dynamic = sort.findItem('Dynamic')
if (!dynamic) {
  dynamic = sort.insert({
    type: 'Group',
    name: 'dynamic',
    dynamic: true,
  })
}
dynamic.clear()

// based on DirectX SDK's Direct3D 11 sample
// https://github.com/walbourn/directx-sdk-samples/tree/main/ComputeShaderSort11

// The number of elements to sort is limited to an even power of 2
// At minimum 8,192 elements - BITONIC_BLOCK_SIZE * TRANSPOSE_BLOCK_SIZE
// At maximum 262,144 elements - BITONIC_BLOCK_SIZE * BITONIC_BLOCK_SIZE
const BITONIC_BLOCK_SIZE = 512
const TRANSPOSE_BLOCK_SIZE = 16
const MIN_ELEMENTS = BITONIC_BLOCK_SIZE * TRANSPOSE_BLOCK_SIZE
const MAX_ELEMENTS = BITONIC_BLOCK_SIZE * BITONIC_BLOCK_SIZE

const indexCount = Number(indicesBlock.rowCount) *
  Number(indicesBlock.items[0].count)
if (!Number.isInteger(indexCount) || indexCount % 3 !== 0)
  throw new Error('index count must be a multiple of three')
const triangleCount = indexCount / 3

let numElements = 1
while (numElements < triangleCount)
  numElements *= 2
numElements = Math.max(numElements, MIN_ELEMENTS)
if (numElements > MAX_ELEMENTS)
  throw new Error('triangle count exceeds the bitonic sort capacity')

sortedIndicesBlock.rowCount = String(indexCount)
sortBuffer1Block.rowCount = String(numElements)
sortBuffer2Block.rowCount = String(numElements)
draw.count = String(indexCount)

function bindBuffer(name, value) {
  dynamic.insert({
    type: 'Binding',
    name,
    bindingType: 'Buffer',
    bufferId: value.id,
  })
}

function bindBlock(name, block) {
  dynamic.insert({
    type: 'Binding',
    name,
    bindingType: 'BufferBlock',
    blockId: block.id,
  })
}

function setConstants(level, levelMask, width, height) {
  dynamic.insert({
    type: 'Binding',
    name: 'uConstants',
    bindingType: 'Uniform',
    editor: 'Expression4',
    values: [level, levelMask, width, height],
  })
}

function dispatch(program, workGroupsX, workGroupsY = 1, workGroupsZ = 1) {
  dynamic.insert({
    type: 'Call',
    name: program.name,
    callType: 'Compute',
    executeOn: 'EveryEvaluation',
    programId: program.id,
    workGroupsX,
    workGroupsY,
    workGroupsZ,
  })
}

bindBlock('bIndices', indicesBlock)
bindBlock('bPositions', positionsBlock)
bindBuffer('bData', sortBuffer1)
dispatch(prepare, numElements / 32)

const matrixWidth = BITONIC_BLOCK_SIZE
const matrixHeight = numElements / BITONIC_BLOCK_SIZE

// Sort the row data
for (let level = 2; level <= BITONIC_BLOCK_SIZE; level *= 2) {
  setConstants(level, level, matrixHeight, matrixWidth)
  bindBuffer('bData', sortBuffer1)
  dispatch(bitonicSort, numElements / BITONIC_BLOCK_SIZE)
}

// Then sort the rows and columns for the levels > than the block size
// Transpose. Sort the Columns. Transpose. Sort the Rows.
for (let level = BITONIC_BLOCK_SIZE * 2; level <= numElements; level *= 2) {
  setConstants(
    level / BITONIC_BLOCK_SIZE,
    (level & ~numElements) / BITONIC_BLOCK_SIZE,
    matrixWidth,
    matrixHeight)

  // Transpose the data from buffer 1 into buffer 2
  bindBuffer('bData', sortBuffer2)
  bindBuffer('bInput', sortBuffer1)
  dispatch(
    matrixTranspose,
    matrixWidth / TRANSPOSE_BLOCK_SIZE,
    matrixHeight / TRANSPOSE_BLOCK_SIZE)

  // Sort the transposed column data
  dispatch(bitonicSort, numElements / BITONIC_BLOCK_SIZE)

  setConstants(BITONIC_BLOCK_SIZE, level, matrixHeight, matrixWidth)

  // Transpose the data from buffer 2 back into buffer 1
  bindBuffer('bData', sortBuffer1)
  bindBuffer('bInput', sortBuffer2)
  dispatch(
    matrixTranspose,
    matrixHeight / TRANSPOSE_BLOCK_SIZE,
    matrixWidth / TRANSPOSE_BLOCK_SIZE)

  // Sort the row data
  dispatch(bitonicSort, numElements / BITONIC_BLOCK_SIZE)
}

bindBlock('bIndices', indicesBlock)
bindBuffer('bData', sortBuffer1)
bindBuffer('bSortedIndices', sortedIndices)
dispatch(gather, Math.ceil(triangleCount / 32))
