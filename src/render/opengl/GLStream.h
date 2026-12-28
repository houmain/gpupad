#pragma once

#include "GLBuffer.h"
#include "GLProgram.h"

struct GLAttribute
{
    QSet<ItemId> usedItems;
    QString name;
    bool normalize{};
    int divisor{};
    GLBuffer *buffer{};
    Field::DataType type{};
    int count{};
    int stride{};
    int offset{};
};

struct BlockLayout;

class GLStream
{
public:
    explicit GLStream(const Stream &stream);
    void setAttribute(int attributeIndex, const Field &column, GLBuffer *buffer,
        BlockLayout layout);

    ItemId itemId() const { return mItemId; }
    const GLAttribute *findAttribute(const QString &name) const;
    int maxElementCount() const { return mMaxElementCount; }

private:
    bool validateAttribute(const GLAttribute &attribute) const;

    ItemId mItemId{};
    MessageList mMessages;
    QMap<int, GLAttribute> mAttributes;
    int mMaxElementCount{ -1 };
};
