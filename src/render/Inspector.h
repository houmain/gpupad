#pragma once

#include "session/Item.h"
#include "TextureBase.h"
#include "message/Message.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <QSet>
#include <memory>
#include <optional>
#include <utility>

class Reflection;
struct SpvReflectDescriptorBinding;
struct UniformBlockMember;
class SessionModel;
class ScriptEngine;
struct Bindings;
struct ResolvedBindingSet;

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
    QJsonArray invocations;
    QJsonArray children;
    QJsonArray iterations;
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
    ItemId textureId{}, fromTextureId{};
    ItemId bufferId{}, fromBufferId{};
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
    QJsonArray messages;
    bool linked{};
    QJsonObject programInterface;
    std::optional<double> duration;
    QSet<ItemId> usedBindings;
    QSet<ItemId> sampledBindings;
    QHash<ItemId, TextureView> textureViews;
    QSet<MessageId> messageIds;

    ItemId programId() const { return resources.values.programId; }
    QString callType() const;
    QJsonObject properties() const;
    QJsonArray bindings() const;
    void addMessage(const Message &message);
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
    struct BindingSource
    {
        QList<InspectedBinding> entries;
        QList<MessageId> errors;
    };

    int frame{};
    double time{};
    std::optional<double> duration;
    QList<InspectedCall> calls;
    QHash<ItemId, BindingSource> bindingSources;
    QHash<ItemId, QJsonObject> interfaces;
    QHash<ItemId, QSet<QString>> shaderFiles;
    QList<int> parents;
    QJsonArray iterations;
    QList<int> queries;

    InspectedCall &append(const SessionModel &model, const Call &call,
        const ResolvedCallResources &resources, const QString &path, bool scheduled);
    void captureBindings(InspectedCall &call, const SessionModel &model,
        const QList<Bindings> &scopes, const Bindings &merged,
        const QHash<ItemId, ResolvedBindingSet> &sets, const ScriptEngine &engine);
    void finish();
};
