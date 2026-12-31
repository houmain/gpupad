#include "ItemScriptObject.h"
#include "AppScriptObject.h"
#include "FileCache.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "scripting/IScriptRenderSession.h"
#include "scripting/ScriptEngine.h"
#include "scripting/ScriptValue64.h"
#include "session/SessionModel.h"
#include <cstring>
#include <utility>

QJSValue FileItemScriptObject::openEditor()
{
    return mAppScriptObject.openItemEditor(mItemId);
}

QJSValue SourceScriptObject::getSource()
{
    const auto item = model().findItem<FileItem>(mItemId);
    if (!item || item->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(item->fileName))
        return { };
    auto source = QString();
    if (!Singletons::fileCache().getSource(item->fileName, &source))
        return { };
    return source;
}

void SourceScriptObject::setSource(QString source)
{
    const auto item = model().findItem<FileItem>(mItemId);
    if (!item)
        return mAppScriptObject.throwJsError("Invalid Shader or Script item");
    if (!item->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(item->fileName))
        return;
    mAppScriptObject.withSessionModel([id = mItemId, source,
                                          fileName = QString()](
                                          SessionModel &session) mutable {
        if (auto item = session.findItem<FileItem>(id)) {
            fileName = session.ensureFileName(*item, fileName);
            if (onMainThread())
                Singletons::fileCache().updateSource(item->fileName, source);
        }
    });
}

QJSValue ShaderScriptObject::processShader(QString processType)
{
    const auto shader = model().findItem<Shader>(mItemId);
    if (!shader || shader->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(shader->fileName))
        return { };
    const auto result = mAppScriptObject.processShader(shader->fileName,
        getSourceType(*shader), processType);
    return result.isValid()
        ? QJSValue(mAppScriptObject.jsEngine().toManagedValue(result))
        : QJSValue::UndefinedValue;
}

QJSValue BufferScriptObject::getDeviceHandle()
{
    const auto session = mAppScriptObject.mRenderSession;
    const auto handle = session && model().findItem<Buffer>(mItemId)
        ? session->getBufferHandle(mItemId)
        : 0;
    return makeScriptValue64(mAppScriptObject.jsEngine(), handle,
        ScriptValue64Type::Uint64);
}

QJSValue BufferScriptObject::getData()
{
    const auto buffer = model().findItem<Buffer>(mItemId);
    if (!buffer || buffer->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(buffer->fileName))
        return { };
    auto bytes = QByteArray{ };
    if (!Singletons::fileCache().getBinary(buffer->fileName, &bytes))
        return { };
    return mAppScriptObject.makeBinaryData(bytes);
}

void BufferScriptObject::setData(QJSValue data)
{
    const auto buffer = model().findItem<Buffer>(mItemId);
    if (!buffer)
        return mAppScriptObject.throwJsError("Invalid Buffer item");
    if (!buffer->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(buffer->fileName))
        return;

    auto bufferData = QByteArray();
    if (!mAppScriptObject.getBinaryData(data, &bufferData))
        return mAppScriptObject.throwJsError(
            "ArrayBuffer or typed array expected");

    auto rowCount = -1;
    if (buffer->items.size() == 1) {
        const auto block = castItem<Block>(buffer->items[0]);
        const auto stride = getBlockStride(*block);
        if (stride <= 0)
            return mAppScriptObject.throwJsError(
                "Buffer structure not defined");
        if (bufferData.size() % stride)
            return mAppScriptObject.throwJsError(
                "Data size is not a multiple of Buffer stride");
        rowCount = bufferData.size() / stride;
    }

    mAppScriptObject.withSessionModel(
        [bufferId = buffer->id, bufferData, rowCount, fileName = QString(),
            cacheUpdated = false](SessionModel &session) mutable {
            if (auto buffer = session.findItem<Buffer>(bufferId)) {
                if (rowCount >= 0 && buffer->items.size() == 1) {
                    const auto block = castItem<Block>(buffer->items[0]);
                    session.setField(block, SessionModel::BlockRowCount,
                        rowCount);
                }
                fileName = session.ensureFileName(*buffer, fileName);
                if (!std::exchange(cacheUpdated, true))
                    Singletons::fileCache().updateBinary(buffer->fileName,
                        bufferData);
            }
        });
}

QJSValue TextureScriptObject::getDeviceHandle()
{
    const auto session = mAppScriptObject.mRenderSession;
    const auto handle = session && model().findItem<Texture>(mItemId)
        ? session->getTextureHandle(mItemId)
        : 0;
    return makeScriptValue64(mAppScriptObject.jsEngine(), handle,
        ScriptValue64Type::Uint64);
}

QJSValue TextureScriptObject::getData()
{
    const auto texture = model().findItem<Texture>(mItemId);
    if (!texture || texture->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(texture->fileName))
        return { };
    auto data = TextureData{ };
    const auto source = MediaSource{ texture->fileName, texture->sourceType,
        texture->target,
        QSize(texture->width.toInt(), texture->height.toInt()) };
    if (!Singletons::fileCache().getTexture(source, &data))
        return { };
    const auto dataSize = data.getLevelSize(0);
    const auto textureBytes = data.getData(0, 0, 0);
    if (!textureBytes || dataSize < 0)
        return { };
    return mAppScriptObject.makeBinaryData(
        QByteArray(reinterpret_cast<const char *>(textureBytes), dataSize));
}

void TextureScriptObject::setData(QJSValue data)
{
    const auto texture = model().findItem<Texture>(mItemId);
    if (!texture)
        return mAppScriptObject.throwJsError("Invalid Texture item");
    if (!texture->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(texture->fileName))
        return;

    auto bytes = QByteArray();
    if (!mAppScriptObject.getBinaryData(data, &bytes))
        return mAppScriptObject.throwJsError(
            "ArrayBuffer or typed array expected");

    auto textureData = TextureData();
    if (!textureData.create(texture->target, texture->format,
            texture->width.toInt(), texture->height.toInt(),
            texture->depth.toInt(), texture->layers.toInt()))
        return mAppScriptObject.throwJsError("Cannot create Texture data");

    const auto dataSize = textureData.getLevelSize(0);
    if (bytes.size() != dataSize)
        return mAppScriptObject.throwJsError(
            QString("Texture data size is %1 bytes; expected %2")
                .arg(bytes.size())
                .arg(dataSize));
    auto destination = textureData.getWriteonlyData(0, 0, 0);
    if (!destination)
        return mAppScriptObject.throwJsError("Cannot access Texture data");
    std::memcpy(destination, bytes.constData(), static_cast<size_t>(dataSize));

    mAppScriptObject.withSessionModel(
        [textureId = texture->id, textureData, fileName = QString(),
            cacheUpdated = false](SessionModel &session) mutable {
            if (auto texture = session.findItem<Texture>(textureId)) {
                fileName = session.ensureFileName(*texture, fileName);
                if (!std::exchange(cacheUpdated, true))
                    Singletons::fileCache().updateTexture(texture->fileName,
                        textureData);
            }
        });
}

void BlockScriptObject::setData(QJSValue data)
{
    auto bytes = QByteArray();
    if (!mAppScriptObject.getBinaryData(data, &bytes))
        return mAppScriptObject.throwJsError(
            "ArrayBuffer or typed array expected");
    writeData(bytes);
}

void BlockScriptObject::writeData(const QByteArray &bufferData)
{
    const auto block = model().findItem<Block>(mItemId);
    if (!block)
        return mAppScriptObject.throwJsError("Invalid Block item");
    const auto buffer = castItem<Buffer>(block->parent);
    if (buffer && !buffer->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(buffer->fileName))
        return;

    const auto stride = getBlockStride(*block);
    if (stride <= 0)
        return mAppScriptObject.throwJsError("Block structure not defined");
    if (bufferData.size() % stride)
        return mAppScriptObject.throwJsError(
            "Data size is not a multiple of Block stride");
    const auto rowCount = bufferData.size() / stride;

    // A Script writes at the current offset, before the next layout exists.
    const auto offset = onMainThread()
        ? Singletons::synchronizeLogic().evaluateBlockProperties(*block).offset
        : this->offset();
    mAppScriptObject.withSessionModel(
        [blockId = block->id, bufferData, rowCount, offset,
            fileName = QString(),
            cacheUpdated = false](SessionModel &session) mutable {
            if (auto block = session.findItem<Block>(blockId))
                if (auto buffer = castItem<Buffer>(block->parent)) {
                    session.setField(block, SessionModel::BlockRowCount,
                        rowCount);
                    fileName = session.ensureFileName(*buffer, fileName);
                    if (!std::exchange(cacheUpdated, true))
                        Singletons::fileCache().updateBinaryRange(
                            buffer->fileName, offset, bufferData);
                }
        });
}
