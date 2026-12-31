#pragma once

#include "session/Item.h"
#include <QHash>
#include <algorithm>
#include <array>

class ScriptEngine;

struct BlockLayout
{
    int offset;
    int rowCount;
    bool operator==(const BlockLayout &) const = default;
};

template <typename GetLayout>
qint64 bufferSize(const Buffer &buffer, GetLayout layout)
{
    qint64 size = 1;
    for (const auto *item : buffer.items) {
        const auto &block = *static_cast<const Block *>(item);
        const auto [offset, rows] = layout(block);
        size = std::max(size, offset + qint64(rows) * getBlockStride(block));
    }
    return size;
}

struct TextureLayout
{
    static std::array<int, 3> evaluateSize(const Texture &texture,
        ScriptEngine &engine, int axis = -1);
    static int evaluateLevels(const Texture &texture, ScriptEngine &engine,
        int maximum);

    int width;
    int height;
    int depth;
    int layers;
    int levels;
    bool operator==(const TextureLayout &) const = default;
};

struct TargetLayout
{
    int width;
    int height;
    int layers;
    bool operator==(const TargetLayout &) const = default;
};

struct ResourceLayouts
{
    QHash<ItemId, BlockLayout> blocks;
    QHash<ItemId, TextureLayout> textures;
    QHash<ItemId, TargetLayout> targets;
    bool operator==(const ResourceLayouts &) const = default;
};

class ResourceHistory
{
public:
    explicit ResourceHistory(int length = 0)
        : mAges(length >= 1 && length <= 1000 ? length + 1 : 1, -1)
    {
    }

    int length() const { return static_cast<int>(mAges.size()) - 1; }
    qint64 age(int index) const { return mAges.value(index, -1); }
    qint64 updates() const { return std::max<qint64>(mUpdates, 0); }

    void beginEvaluation()
    {
        for (auto &age : mAges)
            if (age >= 0)
                ++age;
    }

    void advance()
    {
        mAges.removeLast();
        mAges.prepend(0);
        ++mUpdates;
    }

private:
    // Slot zero is the version currently being produced. Until the first
    // advance there is no producer, even if the resource has initial data.
    QList<qint64> mAges;
    qint64 mUpdates{ -1 };
};

struct EvaluatedProperties
{
    ResourceLayouts layouts;
    QHash<ItemId, ResourceHistory> histories;
};
