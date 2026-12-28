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

struct EvaluatedProperties
{
    QHash<ItemId, BlockLayout> blocks;
    QHash<ItemId, TextureLayout> textures;
    QHash<ItemId, TargetLayout> targets;
    bool operator==(const EvaluatedProperties &) const = default;
};
