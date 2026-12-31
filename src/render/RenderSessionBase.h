#pragma once

#include "AccelerationStructureBase.h"
#include "BufferBase.h"
#include "CallPlan.h"
#include "EvaluatedProperties.h"
#include "RenderTask.h"
#include "message/MessageList.h"
#include "TextureBase.h"
#include "ShareHandle.h"
#include "session/SessionModel.h"
#include "scripting/IScriptRenderSession.h"
#include "scripting/ScriptEngine.h"
#include "scripting/ScriptSession.h"
#include <map>
#include <functional>
#include <optional>
#include <utility>
#include <vector>
#include <QMap>
#include <QMutex>
#include <QStack>

struct InspectorSnapshot;
struct InspectedCall;
class MediaFrameWriter;
class SoundOutput;

struct UniformBinding
{
    ItemId bindingItemId;
    ScriptValueList values;
};

struct TextureBinding
{
    ItemId bindingItemId;
    TextureBase *texture;
    const Sampler *sampler;
    TextureView view;
};

struct SamplerBinding
{
    ItemId bindingItemId;
    const Sampler *sampler;
};

struct ImageBinding
{
    ItemId bindingItemId;
    QString name;
    TextureBase *texture;
    int level;
    int layer;
    Binding::ImageFormat format;
};

struct BufferBinding
{
    ItemId bindingItemId;
    QString name;
    BufferBase *buffer;
    ItemId blockItemId;
    uint32_t offset{};
    uint32_t size{};

    std::pair<uint32_t, uint32_t> range() const
    {
        const auto length = blockItemId ? size : static_cast<uint32_t>(buffer->size());
        Q_ASSERT(offset + length <= static_cast<size_t>(buffer->size()));
        return { offset, length };
    }
};

struct SubroutineBinding
{
    ItemId bindingItemId;
    QString name;
    QString subroutine;
};

struct AccelerationStructureBinding
{
    ItemId bindingItemId;
    QString name;
    AccelerationStructureBase *accelerationStructure;
};

struct Bindings
{
    QMap<QString, UniformBinding> uniforms;
    std::map<QString, TextureBinding> textures;
    std::map<QString, SamplerBinding> samplers;
    std::map<QString, ImageBinding> images;
    std::map<QString, BufferBinding> buffers;
    std::map<QString, SubroutineBinding> subroutines;
    std::map<QString, AccelerationStructureBinding> accelerationStructures;
    QList<ItemId> sources;
    bool invalidBindingSet{};
    QSet<ItemId> invalidBindings;

    ItemId findBindingId(const QString &name) const;
    void recordSource(ItemId id, InspectorSnapshot &inspector);

    struct Access
    {
        TextureBase *texture;
        TextureView view;
        bool writable;
        ItemId id;
    };
    std::vector<Access> accesses;
    bool useView(ItemId id, TextureBase &texture, TextureView &view,
        bool writable, MessageList &messages);

    template <typename Attachments>
    bool resolveAttachments(Attachments &attachments, ScriptEngine &engine,
        MessageList &messages)
    {
        for (auto &a : attachments) {
            if (!a.texture)
                continue;
            a.view = TextureView::image(engine.evaluateInt(a.level, a.id),
                engine.evaluateInt(a.layer, a.id));
            if (!useView(a.id, *a.texture, a.view, true, messages))
                return false;
        }
        return true;
    }
};

struct BindingState
{
    CallExecution execution;
    QStack<Bindings> scopes;
    int iteration{ -1 };
};
using Command = std::function<void(BindingState &)>;
using Commands = std::vector<Command>;
using SoundBufferKey = std::pair<ItemId, int>;
using AudioTextureKey = std::pair<ItemId, int>;

class RenderSessionBase : public RenderTask, public IScriptRenderSession
{
public:
    static std::unique_ptr<RenderSessionBase> create(RendererPtr renderer);

    RenderSessionBase(RendererPtr renderer, QObject *parent = nullptr);
    virtual ~RenderSessionBase();

    QThread *renderThread() override { return renderer().renderThread(); }
    void prepare(bool itemsChanged, EvaluationType evaluationType) override;
    void configure() override;
    void configured() override;
    void finish() override;
    void release() override;
    QSet<ItemId> usedItems() const override;
    SessionModel &sessionModelCopy() override { return mSessionModelCopy; }
    quint64 getTextureHandle(ItemId itemId) override { return 0; }
    quint64 getBufferHandle(ItemId itemId) override { return 0; }
    const Session &session() const;
    EvaluationType evaluationType() const { return mEvaluationType; }
    bool usesMouseState() const;
    bool usesKeyboardState() const;
    bool usesViewportSize(const QString &fileName) const;
    void setModifiedItems(QSet<ItemId> items) { mModifiedItems = std::move(items); }

    void setInspector(std::shared_ptr<InspectorSnapshot> inspector)
    {
        mInspector = std::move(inspector);
    }
    std::shared_ptr<InspectorSnapshot> takeInspector()
    {
        return std::move(mInspector);
    }

    void setSoundPlaying(bool playing);
    std::optional<double> soundTime() const;
    std::optional<double> soundGenerationTime() const;
    void synchronizeSoundToAppTime();
    MediaFrameWriter &mediaFrameWriter() { return *mMediaFrameWriter; }

    int getBufferSize(const Buffer &buffer);
    BlockLayout blockLayout(const Block &block);
    TextureLayout textureLayout(const Texture &texture);
    TargetLayout targetLayout(const Target &target);
    Target::FrontFace frontFace(const Target &target) const;
    const EvaluatedProperties &evaluatedProperties() const override { return mProperties; }
    BlockLayout previewBlock(const Block &block);
    TextureLayout previewTexture(const Texture &texture);

protected:
    bool prepareCommandQueue();
    void addMessage(MessagePtr message) { mMessages += message; }
    void addUsedItems(const QSet<ItemId> &itemIds) { mUsedItems += itemIds; }
    size_t timeQueryCount() const;
    void setTimeQueryResult(size_t index, double seconds);

    template <typename CommandQueue>
    void reuseUnmodifiedItems(CommandQueue &commandQueue,
        CommandQueue &prevCommandQueue) noexcept;

    template <typename RenderSession, typename CommandQueue>
    void buildCommandQueue(CommandQueue &commandQueue) noexcept;

    template <typename CommandQueue>
    void executeResourceCall(CommandQueue &queue, const Call &call);
    template <typename CommandQueue>
    void advanceHistory(CommandQueue &queue, const Call &call);
    void executeCommands(const Commands &commands) noexcept;

    template <typename CommandQueue>
    void beginDownloadModifiedResources(CommandQueue &commandQueue) noexcept;

    template <typename CommandQueue>
    void finishCommandQueue(CommandQueue &commandQueue) noexcept;

private:
    using LeafCall = std::function<void(const Call &, const BindingState &, InspectedCall *)>;

    struct Invocation
    {
        ItemId id;
        ResolvedCallResources resources;
        QString path;
        Commands bindings;
        Commands members;
        LeafCall executeLeaf;
    };

    struct CommandBuilder
    {
        struct CallContext;
        RenderSessionBase &session;
        std::function<void(Commands &, const Binding &, ItemId)> addBinding;
        std::function<LeafCall(const Call &, const Invocation &)> makeLeafCall;

        void configureHistories(const ScopeItem &scope) const;
        Commands buildScope(const ScopeItem &scope) const;
        void addBindingOrSet(Commands &commands, const Binding &binding) const;
        void addCall(Commands &commands, const Call &call,
            const CallContext &context) const;
    };

    CallExecution checkCondition(const QString &condition, ItemId id);
    void executeGroup(ItemId id, const Commands &body, QJsonValue &previous,
        BindingState &state);
    void executeCall(const Invocation &invocation, BindingState &state);
    void invokeCallGroup(const Invocation &invocation, BindingState &state,
        InspectedCall *inspected);
    template <typename RenderSession, typename CommandQueue>
    void executeLeafCall(CommandQueue &queue, const Call &call,
        typename CommandQueue::Call *shader, const BindingState &state, InspectedCall *inspected);
    UniformBinding uniformBinding(ItemId id);

    Bindings prepareBindings(const BindingState &state,
        InspectedCall *inspected) const;

    template <typename CommandQueue>
    void applyAudioTextures(CommandQueue &commandQueue, Bindings &bindings,
        int chunkIndex);
    template <typename CommandQueue>
    static BufferBase &getSoundBuffer(CommandQueue &commandQueue,
        ItemId callItemId, int chunkIndex, int size);
    template <typename CommandQueue>
    Bindings prepareSoundChunkBindings(CommandQueue &commandQueue,
        Bindings bindings, ItemId callItemId, int chunkIndex, int bufferSize);

    int getSoundBufferSize() const;
    int getSoundWorkGroupCount(int bufferSize) const;
    bool hasAudio() const;
    void prepareAudioGeneration();
    void prepareAudioTextureFrames();
    uint64_t advanceVisualAudioSampleBase();
    void prepareSoundBuffer(Bindings &bindings, ItemId callItemId,
        int chunkIndex, BufferBase &buffer) const;
    QByteArray getSoundBufferData(const BufferBase &buffer) const;
    void writeAudioBuffers(
        std::vector<std::pair<SoundBufferKey, QByteArray>> soundBuffers);
    bool recording() const;

    std::shared_ptr<InspectorSnapshot> mInspector;
    QSet<ItemId> mUsedItems;
    QSet<ItemId> mModifiedItems;
    bool mItemsChanged{ };
    EvaluationType mEvaluationType{ };
    SessionModel mSessionModelCopy;
    EvaluatedProperties mProperties;
    std::unique_ptr<ScriptSession> mScriptSession;
    MessageList mMessages;
    MessageList mLastResetMessages;
    mutable QMutex mUsedItemsCopyMutex;
    QSet<ItemId> mUsedItemsCopy;
    QHash<ItemId, const CallGroup *> mCallGroups;
    QHash<ItemId, ResolvedBindingSet> mBindingSets;
    std::unique_ptr<MediaFrameWriter> mMediaFrameWriter;
    std::unique_ptr<SoundOutput> mSoundOutput;
    std::vector<QMap<ItemId, TextureData>> mAudioTextureFrames;
    uint64_t mAudioSampleBase{ };
    uint64_t mVisualAudioSampleBase{ };
    int mAudioSampleRate{ };
    int mAudioChunkSize{ };
    int mAudioChunkCount{ };
    bool mVisualAudioSampleBaseInitialized{ };
};

template <typename T, typename Item, typename... Args>
T *addOnce(std::map<ItemId, T> &list, const Item *item, Args &&...args)
{
    if (!item)
        return nullptr;
    auto it = list.find(item->id);
    if (it != list.end())
        return &it->second;
    return &list.emplace(std::piecewise_construct,
                    std::forward_as_tuple(item->id),
                    std::forward_as_tuple(*item, std::forward<Args>(args)...))
                .first->second;
}

template <typename C, typename T>
auto find(C &container, const T &key)
{
    const auto it = container.find(key);
    return (it == container.end() ? nullptr : &it->second);
}
