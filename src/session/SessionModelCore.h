#pragma once

#include "Item.h"
#include <QAbstractItemModel>
#include <QUndoStack>

class SessionModelCore : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum ColumnType {
        Name = 0,
        Custom,
        FileName,

        SessionRenderer,
        SessionApiVersion,
        SessionShaderLanguage,
        SessionShaderCompiler,
        SessionShaderCompilerSettings,
        SessionShaderPreamble,
        SessionShaderIncludePaths,
        SessionLibraries,
        SessionReverseWinding,
        SessionFlipViewport,
        SessionAudioBufferSize,
        SessionAudioChunkSize,
        SessionAudioSampleRate,
        GroupInlineScope,
        GroupIterations,
        GroupCondition,
        GroupCacheKey,
        GroupDynamic,
        BlockOffset,
        BlockRowCount,
        FieldDataType,
        FieldCount,
        FieldPadding,
        TextureSourceType,
        TextureAudioVolume,
        TextureTarget,
        TextureFormat,
        TextureWidth,
        TextureHeight,
        TextureDepth,
        TextureLayers,
        TextureLevels,
        TextureSamples,
        TextureFlipVertically,
        ScriptExecuteOn,
        ShaderType,
        ShaderEntryPoint,
        ShaderPreamble,
        ShaderIncludePaths,
        ShaderTableProgramId,
        RecordType,
        RecordShaderId,
        RecordIntersectionShaderId,
        RecordAnyHitShaderId,
        RecordClosestHitShaderId,
        SamplerMinFilter,
        SamplerMagFilter,
        SamplerMipFilter,
        SamplerAnisotropy,
        SamplerWrapModeX,
        SamplerWrapModeY,
        SamplerWrapModeZ,
        SamplerBorderColor,
        SamplerComparisonFunc,
        SamplerLodBias,
        SamplerMinLod,
        SamplerMaxLod,
        BindingType,
        BindingEditor,
        BindingValues,
        BindingTextureId,
        BindingSamplerId,
        BindingBufferId,
        BindingBlockId,
        BindingAccelerationStructureId,
        BindingBindingSetId,
        BindingHistoryIndex,
        BindingBaseLevel,
        BindingLevelCount,
        BindingBaseLayer,
        BindingLayerCount,
        BindingLevel,
        BindingLayer,
        BindingImageFormat,
        BindingSubroutine,
        AttributeFieldId,
        AttributeNormalize,
        AttributeDivisor,
        AttachmentTextureId,
        AttachmentLevel,
        AttachmentLayer,
        AttachmentBlendColorEq,
        AttachmentBlendColorSource,
        AttachmentBlendColorDest,
        AttachmentBlendAlphaEq,
        AttachmentBlendAlphaSource,
        AttachmentBlendAlphaDest,
        AttachmentColorWriteMask,
        AttachmentDepthComparisonFunc,
        AttachmentDepthOffsetSlope,
        AttachmentDepthOffsetConstant,
        AttachmentDepthClamp,
        AttachmentDepthWrite,
        AttachmentStencilFrontComparisonFunc,
        AttachmentStencilFrontReference,
        AttachmentStencilFrontReadMask,
        AttachmentStencilFrontFailOp,
        AttachmentStencilFrontDepthFailOp,
        AttachmentStencilFrontDepthPassOp,
        AttachmentStencilFrontWriteMask,
        AttachmentStencilBackComparisonFunc,
        AttachmentStencilBackReference,
        AttachmentStencilBackReadMask,
        AttachmentStencilBackFailOp,
        AttachmentStencilBackDepthFailOp,
        AttachmentStencilBackDepthPassOp,
        AttachmentStencilBackWriteMask,
        TargetFrontFace,
        TargetCullMode,
        TargetPolygonMode,
        TargetLogicOperation,
        TargetBlendConstant,
        TargetDefaultWidth,
        TargetDefaultHeight,
        TargetDefaultLayers,
        TargetDefaultSamples,
        CallGroupProgramId,
        CallGroupTargetId,
        CallGroupVertexStreamId,
        CallGroupIndexBufferBlockId,
        CallGroupId,
        CallChecked,
        CallType,
        CallExecuteOn,
        CallCondition,
        CallCode,
        CallProgramId,
        CallShaderTableId,
        CallTargetId,
        CallVertexStreamId,
        CallPrimitiveType,
        CallPatchVertices,
        CallCount,
        CallFirst,
        CallIndexBufferBlockId,
        CallBaseVertex,
        CallInstanceCount,
        CallBaseInstance,
        CallIndirectBufferBlockId,
        CallDrawCount,
        CallWorkGroups,
        CallLaunchSize,
        CallResourceId,
        CallFromResourceId,
        CallHistoryLength,
        CallClearColor,
        CallClearDepth,
        CallClearStencil,
        InstanceGeometrySetId,
        InstanceTransform,
        InstanceShaderInstanceId,
        InstanceVisibilityMask,
        InstanceHitGroupRecordOffset,
        InstanceTriangleCulling,
        InstanceFrontFace,
        InstanceOpacityMode,
        GeometryType,
        GeometryVertexBufferBlockId,
        GeometryIndexBufferBlockId,
        GeometryTransformBufferBlockId,
        GeometryCount,
        GeometryOffset,
        GeometryOpaque,
        GeometryNoDuplicateAnyHitInvocation,
    };

    explicit SessionModelCore(QObject *parent = nullptr);
    SessionModelCore(const SessionModelCore &rhs) = delete;
    SessionModelCore &operator=(const SessionModelCore &rhs);
    ~SessionModelCore() override;

    void clear();
    QModelIndex index(int row, int column,
        const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &child) const override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index,
        int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value,
        int role = Qt::EditRole) override;
    bool removeRows(int row, int count, const QModelIndex &parent) override;
    void beginUndoMacro(const QString &text);
    void endUndoMacro();

    bool canContainType(const QModelIndex &index, Item::Type type) const;
    static bool canContainType(Item::Type parent, Item::Type type);
    static Item::Type getDefaultChildType(Item::Type parentType);
    QModelIndex insertItem(Item::Type type, QModelIndex parent, int row = -1,
        ItemId id = 0, bool isDynamicGroup = false);
    void deleteItem(const QModelIndex &index);
    QModelIndex getIndex(const Item *item,
        ColumnType column = ColumnType::Name) const;
    QModelIndex getIndex(const QModelIndex &index, ColumnType column) const;
    QModelIndex findChildByName(const QModelIndex &parent,
        const QString &name) const;
    const Item *findItem(ItemId id) const;
    const Item &getItem(const QModelIndex &index) const;
    ItemId getItemId(const QModelIndex &index) const;
    Item::Type getItemType(const QModelIndex &index) const;
    ItemId getNextItemId();
    QModelIndex sessionItemIndex(ColumnType column = ColumnType::Name) const;
    const Session &sessionItem() const;

    template <typename T>
    const T *item(const QModelIndex &index) const
    {
        return castItem<T>(&getItem(index));
    }

    template <typename T>
    const T *findItem(ItemId id) const
    {
        return castItem<T>(SessionModelCore::findItem(id));
    }

Q_SIGNALS:
    void itemRenamed(const QModelIndex &index, const QString &prevName);

protected:
    const Root &root() const { return mRoot; }
    QUndoStack &undoStack() { return mUndoStack; }

    bool isDynamicGroup(const Item &item) const;
    bool inDynamicGroup(const QModelIndex &index) const;
    void moveChild(const QModelIndex &parent, int from, int to);

private:
    Item &getItemRef(const QModelIndex &index);
    void insertItem(Item *item, const QModelIndex &parent, int row = -1);
    void insertItem(QList<Item *> *list, Item *item, const QModelIndex &parent,
        int row);
    void removeItem(QList<Item *> *list, const QModelIndex &parent, int row);
    void pushUndoCommand(QUndoCommand *command);
    void undoableInsertItem(QList<Item *> *list, Item *item,
        const QModelIndex &parent, int row);
    void undoableRemoveItem(QList<Item *> *list, Item *item,
        const QModelIndex &index);
    template <typename T, typename S>
    void undoableAssignment(const QModelIndex &index, T *to, S &&value,
        int mergeId = -1);
    void undoableFileNameAssignment(const QModelIndex &index, FileItem &item,
        QString fileName);

    ItemId mNextItemId{ 1 };
    Root mRoot;
    QUndoStack mUndoStack;
    QMap<ItemId, const Item *> mItemsById;
    QString mBeginUndoMacro;
    int mInUndoMacro{ };
};
