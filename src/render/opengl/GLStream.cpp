#include "GLStream.h"
#include "render/EvaluatedProperties.h"

GLStream::GLStream(const Stream &stream) : mItemId(stream.id)
{
    auto attributeIndex = 0;
    for (const auto &item : stream.items)
        if (auto attribute = castItem<Attribute>(item))
            mAttributes[attributeIndex++] = GLAttribute{
                { item->id },
                attribute->name,
                attribute->normalize,
                attribute->divisor,
            };
}

void GLStream::setAttribute(int attributeIndex, const Field &field,
    GLBuffer *buffer, BlockLayout layout)
{
    const auto &block = *castItem<Block>(field.parent);
    auto &attribute = mAttributes[attributeIndex];
    attribute.usedItems += field.id;
    attribute.usedItems += block.id;
    attribute.usedItems += block.parent->id;
    attribute.buffer = buffer;
    attribute.type = field.dataType;
    attribute.count = field.count;
    attribute.stride = getBlockStride(block);
    attribute.offset = layout.offset + getFieldRowOffset(field);

    if (attribute.divisor == 0
        && (mMaxElementCount < 0 || layout.rowCount < mMaxElementCount))
        mMaxElementCount = layout.rowCount;

    if (!validateAttribute(attribute)) {
        attribute.buffer = nullptr;
        mMessages.insert(field.id, MessageType::InvalidAttribute);
    }
}

bool GLStream::validateAttribute(const GLAttribute &attribute) const
{
    switch (attribute.count) {
    case 1:
    case 2:
    case 3:
    case 4:  return true;
    default: return false;
    }
}

const GLAttribute *GLStream::findAttribute(const QString &name) const
{
    for (auto &attribute : mAttributes)
        if (attribute.name == name)
            return &attribute;
    return nullptr;
}
