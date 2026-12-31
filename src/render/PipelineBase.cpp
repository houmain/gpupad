
#include "PipelineBase.h"
#include "Inspector.h"
#include "message/MessageCapture.h"
#include "BufferBase.h"

namespace {
    struct ElementRange
    {
        int first;
        int count;
    };

    // Each index selects a contiguous slice of the remaining dimensions.
    std::optional<ElementRange> arrayRange(const UniformBlockMember &member,
        QStringView suffix)
    {
        auto range = ElementRange{ 0, member.arraySize };
        for (const auto size : member.dimensions) {
            if (suffix.isEmpty())
                break;
            const auto end = suffix.indexOf(']');
            if (!suffix.startsWith('[') || end < 2)
                return {};
            auto ok = false;
            const auto index = suffix.mid(1, end - 1).toUInt(&ok);
            if (!ok || index >= size)
                return {};
            range.count /= size;
            range.first += index * range.count;
            suffix = suffix.mid(end + 1);
        }
        if (!suffix.isEmpty())
            return {};
        return range;
    }

    void writeUniform(std::span<std::byte> buffer, const UniformBlockMember &member,
        const UniformBinding &binding, ElementRange range, ScriptEngine &engine)
    {
        const auto &values = binding.values;
        const auto count = range.count * member.columns * member.rows;
        checkValueCount(values.size(), 0, count, binding.bindingItemId,
            engine.messages());

        const auto write = [&]<typename T>() {
            auto index = 0;
            for (auto a = 0; a < range.count; ++a) {
                const auto offset =
                    member.offset + (range.first + a) * member.arrayStride;
                for (auto c = 0; c < member.columns; ++c) {
                    auto dest = buffer.data() + offset + c * member.columnStride;
                    for (auto r = 0; r < member.rows; ++r, ++index) {
                        const auto value = index < values.size()
                            ? static_cast<T>(values[index]) : T{};
                        std::memcpy(dest + r * member.rowStride, &value, sizeof(T));
                    }
                }
            }
        };
        switch (member.type) {
        case Field::DataType::Int32:  write.template operator()<int32_t>(); break;
        case Field::DataType::Uint32: write.template operator()<uint32_t>(); break;
        case Field::DataType::Int64:  write.template operator()<int64_t>(); break;
        case Field::DataType::Uint64: write.template operator()<uint64_t>(); break;
        case Field::DataType::Float:  write.template operator()<float>(); break;
        case Field::DataType::Double: write.template operator()<double>(); break;
        default:                      Q_UNREACHABLE();
        }
    }
} // namespace

std::vector<std::byte> packShaderRecordData(
    const ShaderRecordLayout &layout, const ScriptValueList &values)
{
    auto result = std::vector<std::byte>(layout.size);
    for (auto i = 0u; i < layout.elements.size(); ++i) {
        const auto &element = layout.elements[i];
        const auto value = (i < static_cast<uint32_t>(values.size())
                ? values[i]
                : 0.0);
        const auto write = [&]<typename T>() {
            const auto typedValue = static_cast<T>(value);
            if (element.offset + sizeof(T) <= result.size())
                std::memcpy(result.data() + element.offset, &typedValue,
                    sizeof(T));
        };
        switch (element.dataType) {
        case Field::DataType::Int32:  write.template operator()<int32_t>(); break;
        case Field::DataType::Uint32: write.template operator()<uint32_t>(); break;
        case Field::DataType::Int64:  write.template operator()<int64_t>(); break;
        case Field::DataType::Uint64: write.template operator()<uint64_t>(); break;
        case Field::DataType::Float:  write.template operator()<float>(); break;
        case Field::DataType::Double: write.template operator()<double>(); break;
        default:                      Q_UNREACHABLE();
        }
    }
    return result;
}

PipelineBase::PipelineBase(ItemId itemId) : mItemId(itemId) { }

uint32_t PipelineBase::runtimeArraySize(const SpvReflectDescriptorBinding &desc)
{
    const auto size = [&](const auto &bindings, const QString &name,
                          MessageType missing) -> uint32_t {
        const auto prefix = name + '[';
        auto count = 0u;
        auto highest = 0u;
        for (auto it = bindings.lower_bound(prefix);
            it != bindings.end() && it->first.startsWith(prefix); ++it) {
            const auto suffix = QStringView(it->first).mid(prefix.size());
            if (!suffix.endsWith(']'))
                continue;
            const auto text = suffix.chopped(1);
            auto ok = false;
            const auto index = text.toUInt(&ok);
            if (!ok || QString::number(index) != text)
                continue;
            highest = std::max(highest, index);
            ++count;
        }
        if (highest < count)
            return count;

        // A sparse index must never determine the descriptor allocation size.
        for (auto i = 0u; i <= count; ++i) {
            const auto key = prefix + QString::number(i) + ']';
            if (!bindings.contains(key)) {
                mMessages.insert(mItemId, missing, key);
                break;
            }
        }
        return 0;
    };

    const auto name = QString::fromUtf8(desc.name);
    if (desc.array.dims_count == 1) {
        switch (desc.descriptor_type) {
        case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
        case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
            return size(mBindings.textures, name, MessageType::TextureNotSet);
        case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER:
            return size(mBindings.samplers, name, MessageType::SamplerNotSet);
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE:
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            return size(mBindings.images, name, MessageType::ImageNotSet);
        case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER: {
            const auto block = QString::fromUtf8(desc.type_description->type_name);
            return size(mBindings.buffers,
                mBindings.buffers.contains(block + "[0]") ? block : name,
                MessageType::BufferNotSet);
        }
        case SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR:
            return size(mBindings.accelerationStructures, name,
                MessageType::AccelerationStructureNotAssigned);
        default: break;
        }
    }
    mMessages.insert(mItemId, MessageType::NotImplemented,
        "Unbounded resource array");
    return 0;
}

void PipelineBase::useBinding(ItemId id)
{
    mUsedItems += id;
    // The expression may have failed before this call or cached pass began.
    if (mBindings.invalidBindings.contains(id))
        MessageCapture::recordFailure(id);
    if (InspectedCall::current)
        InspectedCall::current->usedBindings.insert(id);
}

void PipelineBase::useSampler(ItemId bindingId, const Sampler &sampler)
{
    useBinding(bindingId);
    if (sampler.id)
        mUsedItems += sampler.id;
    if (InspectedCall::current)
        InspectedCall::current->sampledBindings.insert(bindingId);
}

void PipelineBase::setBindings(Bindings &&bindings)
{
    mBindings = std::move(bindings);
    mWritableBuffers.clear();
}

void PipelineBase::addWritableBuffer(BufferBase *buffer)
{
    if (buffer)
        mWritableBuffers.insert(buffer);
}

std::optional<DrawParameters> evaluateDrawParameters(const Call &call,
    const CallKind &kind, int maxElementCount, ScriptEngine &engine,
    MessageList &messages)
{
    auto args = DrawParameters{ };
    if (kind.indirect) {
        args.drawCount = inspectParameter(CallParameter::DrawCount,
            engine.evaluateUInt(call.drawCount, call.id));
        if (args.drawCount > static_cast<uint32_t>(maxElementCount)) {
            messages.insert(call.id, MessageType::CountExceeded,
                QStringLiteral("%1 > %2").arg(args.drawCount).arg(maxElementCount));
            return {};
        }
        if (!args.drawCount)
            return {};
        return args;
    }
    if (kind.mesh)
        return args;

    args.first = inspectParameter(CallParameter::First,
        engine.evaluateUInt(call.first, call.id));
    const auto available = static_cast<uint32_t>(std::max(0, maxElementCount));
    args.count = inspectParameter(CallParameter::Count, call.count.isEmpty()
            ? available - std::min(args.first, available)
            : engine.evaluateUInt(call.count, call.id));
    args.instanceCount = inspectParameter(CallParameter::InstanceCount,
        engine.evaluateUInt(call.instanceCount, call.id));
    if (kind.indexed)
        args.baseVertex = inspectParameter(CallParameter::BaseVertex,
            engine.evaluateInt(call.baseVertex, call.id));
    args.baseInstance = inspectParameter(CallParameter::BaseInstance,
        engine.evaluateUInt(call.baseInstance, call.id));

    if (!args.count)
        return {};
    if (maxElementCount >= 0 && uint64_t(args.first) + args.count > available) {
        messages.insert(call.id, MessageType::CountExceeded,
            args.first ? QStringLiteral("%1 + %2 > %3")
                             .arg(args.first)
                             .arg(args.count)
                             .arg(available)
                       : QStringLiteral("%1 > %2").arg(args.count).arg(available));
        return {};
    }
    return args;
}

std::array<uint32_t, 3> PipelineBase::evaluateDispatch(const Call &call,
    ScriptEngine &engine, std::array<uint32_t, 3> localSize) const
{
    const auto &expression = getKind(call).usesLaunchSize() ? call.launchSize
                                                           : call.workGroups;
    const auto size = engine.evaluateDispatch(expression, call.id, mBindings,
        localSize);
    if (auto inspected = InspectedCall::current) {
        inspected->dispatchSize = size;
        inspected->localSize = localSize;
    }
    return size.value_or(std::array<uint32_t, 3>{});
}

void PipelineBase::markBufferWrites()
{
    for (auto buffer : mWritableBuffers)
        buffer->markDeviceWrite();
}

bool PipelineBase::applyBufferMemberBindings(std::span<std::byte> bufferData,
    const SpvReflectBlockVariable &block, uint32_t arrayElement,
    const Reflection &reflection, ScriptEngine &scriptEngine,
    int set, int slot)
{
    const auto members = reflection.uniformBlockMembers(block, arrayElement);
    const auto &uniforms = mBindings.uniforms;
    auto memberSet = false;
    for (const auto &member : members) {
        auto bound = false;
        const auto inspect = [&](const QString &key, ElementRange range) {
            if (auto call = InspectedCall::current)
                call->addMember(key, reflection, set, slot, member, range.first, range.count);
        };
        const auto apply = [&](const auto &it, ElementRange range) {
            const auto &binding = *it;
            inspect(it.key(), range);
            writeUniform(bufferData, member, binding, range, scriptEngine);
            useBinding(binding.bindingItemId);
            bound = true;
        };

        if (const auto it = uniforms.find(member.name); it != uniforms.end())
            apply(it, { 0, member.arraySize });

        // Apply indexed overrides after the whole array, in map order.
        if (!member.dimensions.empty()) {
            const auto prefix = member.name + '[';
            for (auto it = uniforms.lowerBound(prefix);
                it != uniforms.end() && it.key().startsWith(prefix); ++it) {
                const auto suffix = QStringView(it.key()).mid(member.name.size());
                if (const auto range = arrayRange(member, suffix))
                    apply(it, *range);
            }
        }
        if (!bound) {
            inspect(member.name, { 0, member.arraySize });
            mMessages.insert(mItemId, MessageType::UniformNotSet, member.name);
        }
        memberSet |= bound;
    }
    return members.empty() || memberSet
        || isGlobalUniformBlockName(block.type_description->type_name);
}

//-------------------------------------------------------------------------

void forEachArrayElementRec(SpvReflectDescriptorBinding desc, uint32_t arrayDim,
    uint32_t &arrayElement,
    const std::function<void(SpvReflectDescriptorBinding, uint32_t)> &f)
{
    if (arrayDim >= desc.array.dims_count)
        return f(desc, arrayElement++);

    // update descriptor to contain array index in the names
    const auto baseName = desc.name;
    const auto baseTypeName = (desc.type_description->type_name
            ? desc.type_description->type_name
            : "");
    auto typeDesc = *desc.type_description;
    desc.type_description = &typeDesc;

    const auto count = desc.array.dims[arrayDim];
    Q_ASSERT(count > 0);
    for (auto i = 0u; i < count; ++i) {
        const auto formatArray = [](std::string baseName, uint32_t i) {
            return baseName + "[" + std::to_string(i) + "]";
        };
        const auto name = formatArray(baseName, i);
        const auto typeName = formatArray(baseTypeName, i);
        desc.name = name.c_str();
        typeDesc.type_name = typeName.c_str();
        forEachArrayElementRec(desc, arrayDim + 1, arrayElement, f);
    }
}
