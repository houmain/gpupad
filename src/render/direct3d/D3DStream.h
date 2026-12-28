#pragma once
#if defined(D3D_ENABLED)

#  include "D3DBuffer.h"

struct BlockLayout;

class D3DStream
{
public:
    struct D3DAttribute
    {
        QSet<ItemId> usedItems;
        QString name;
        bool normalize{};
        int divisor{};
        D3DBuffer *buffer{};
        Field::DataType type{};
        int count{};
        int stride{};
        int offset{};
    };

    explicit D3DStream(const Stream &stream);
    ItemId itemId() const { return mItemId; }
    void setAttribute(int attributeIndex, const Field &column,
        D3DBuffer *buffer, BlockLayout layout);
    bool usesBuffer(const D3DBuffer *buffer) const;
    const D3DAttribute *findAttribute(const QString &semanticName,
        int semanticIndex);
    void bind(D3DContext &context,
        const std::vector<const D3DAttribute *> &attributes);
    int maxElementCount() const { return mMaxElementCount; }

private:
    bool validateAttribute(const D3DAttribute &attribute) const;

    ItemId mItemId{};
    MessageList mMessages;
    QMap<int, D3DAttribute> mAttributes;
    std::vector<D3D12_INPUT_ELEMENT_DESC> mInputLayout;
    int mMaxElementCount{ -1 };
};

#endif // D3D_ENABLED
