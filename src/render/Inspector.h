#pragma once

#include "CallPlan.h"
#include "TextureBase.h"
#include "message/Message.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <QSet>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>

class MessageCapture;
class Reflection;
struct SpvReflectDescriptorBinding;
struct UniformBlockMember;
class SessionModel;
class ScriptEngine;
struct Bindings;
struct EvaluatedProperties;
class BufferBase;

struct ResourceAccess
{
    enum Mode { Read, Write, ReadWrite, Swap };
    int invocationId;
    Mode access;
    const char *usage;
    ItemId sourceId;
    ItemId otherResourceId{};
    TextureView view{};
    qint64 offset{};
    qint64 size{};
    int historyIndex{};
};

struct InspectedResource
{
    ItemId itemId{};
    QString name;
    QString target, format;
    int width{}, height{}, depth{}, layers{}, levels{}, samples{};
    qint64 byteSize{};
    int historyLength{};
    QList<ResourceAccess> accesses;

    void capture(const TextureBase &texture);
    void capture(const BufferBase &buffer);
    QJsonArray accessList() const;
};

// Value data only. No pointers to the command queue or the mutable session
// may survive publication on the main thread.
struct InspectedBinding
{
    ItemId id{};
    Binding::BindingType type{};
    QString name;
    ItemId resourceId{};
    ItemId samplerId{};
    QString subroutine;
    QList<double> values;
    QList<ItemId> referenceIds;
    QList<ItemId> bindingSetIds;

    QJsonObject toJson() const;
};

enum class CallParameter {
    First, Count, InstanceCount, BaseVertex, BaseInstance, DrawCount,
    PatchVertices
};

struct InspectedCall
{
    struct Parameter
    {
        CallParameter id;
        const char *name;
        QString expression;
        std::optional<double> value;
    };

    struct Variable
    {
        QString stage;
        QString type;
        int binding{ -1 };
        int set{ -1 };
        int location{ -1 };
        int dataType{};
        int arraySize{};
        int offset{ -1 };
        int arrayStride{};
        int matrixStride{};
        bool rowMajor{};
        bool storage{};
        ResourceAccess::Mode access{ ResourceAccess::Read };

        bool operator==(const Variable &) const = default;
        QJsonObject toJson() const;
    };

    struct BindingUse
    {
        enum Status { Additional, Bound, Invalid };
        ItemId id;
        Status status{ Additional };
    };

    int id{};
    ItemId callId{};
    int parentId{};
    QString name;
    Call::CallType type{};
    CallKind kind{};
    QString path;
    QString status;
    CallExecution execution;
    QJsonArray invocations;
    QJsonArray children;
    QJsonArray iterations;
    QJsonObject cacheKey;
    ResolvedCallResources resources;
    ItemId callGroupId{};
    QString code;
    ItemId shaderTableId{};
    ItemId indirectBufferBlockId{};
    Call::PrimitiveType primitiveType{};
    QList<Parameter> parameters;
    QString dispatchExpression;
    std::optional<std::array<uint32_t, 3>> dispatchSize;
    std::array<uint32_t, 3> localSize{};
    int historyLength{};
    ItemId resourceId{}, fromResourceId{};
    QColor clearColor;
    double clearDepth{};
    int clearStencil{};

    // Each inner list shares one authored binding or expanded set reference.
    QList<QList<InspectedBinding>> bindingSources;
    QList<BindingUse> effectiveBindings;
    // Use the same namespace and exact lookup key as the pipeline, including
    // missing inputs that have no session item ID.
    using BindingKey = std::pair<Binding::BindingType, QString>;
    QHash<BindingKey, QList<Variable>> variables;
    QList<BindingKey> missingBindings;
    bool linked{};
    QJsonObject programInterface;
    std::optional<double> duration;
    QSet<ItemId> usedBindings;
    QSet<ItemId> sampledBindings;
    QHash<ItemId, TextureView> textureViews;
    QHash<ItemId, int> historyIndices;
    void finish(const MessageCapture &capture);

    ItemId programId() const { return resources.values.programId; }
    QString callType() const;
    QJsonObject properties() const;
    QJsonArray bindings() const;
    void captureProperties(const SessionModel &model, const Call &call,
        const ResolvedCallResources &resolved);
    void setParameter(CallParameter id, double value);
    void setDrawParameters(double first, double count, double instanceCount,
        double baseVertex, double baseInstance, double drawCount);
    void addReflection(const Reflection &reflection);
    void addVariable(Binding::BindingType type, const QString &key, Variable variable);
    void addDescriptor(Binding::BindingType type, const QString &key,
        const Reflection &reflection, const SpvReflectDescriptorBinding &descriptor,
        int element = 0);
    void addMember(const QString &key, const Reflection &reflection,
        int set, int slot, const UniformBlockMember &member,
        int first, int count);

    // Scoped to the backend execute() call, including pipeline binding.
    static thread_local InspectedCall *current;
};

template <typename T>
T inspectParameter(CallParameter id, T value)
{
    if (InspectedCall::current)
        InspectedCall::current->setParameter(id, value);
    return value;
}

struct InspectorSnapshot
{
    int frame{};
    double time{};
    std::optional<double> duration;
    QList<InspectedCall> calls;
    std::map<ItemId, InspectedResource> resources;
    QHash<ItemId, QList<InspectedBinding>> bindingSources;
    QHash<ItemId, QJsonObject> interfaces;
    QList<int> parents;
    QJsonArray iterations;
    QJsonObject cacheKey;
    QList<int> queries;

    InspectedCall &append(const SessionModel &model, const Call &call,
        const ResolvedCallResources &resources, const QString &path,
        const CallExecution &execution);
    void captureBindings(InspectedCall &call, const SessionModel &model,
        const QList<Bindings> &scopes, const Bindings &merged,
        const QHash<ItemId, ResolvedBindingSet> &sets, const ScriptEngine &engine);
    void captureAccesses(const InspectedCall &call, const SessionModel &model,
        const Bindings *bindings, const EvaluatedProperties &properties,
        const QSet<ItemId> &usedItems,
        const std::function<void(InspectedResource &)> &capture);
    void finish();
};
