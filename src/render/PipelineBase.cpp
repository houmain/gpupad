
#include "PipelineBase.h"
#include "Inspector.h"
#include "BufferBase.h"

namespace {
    uint32_t getScalarSize(Field::DataType dataType)
    {
        return (dataType == Field::DataType::Int64
                || dataType == Field::DataType::Uint64
                || dataType == Field::DataType::Double)
            ? 8u
            : 4u;
    }

    void addShaderRecordElements(const SpvReflectBlockVariable &member,
        uint32_t parentOffset, std::vector<ShaderRecordElement> *elements)
    {
        const auto memberOffset = parentOffset + member.offset;
        const auto arraySize = getBufferMemberArraySize(member);
        const auto arrayStride = getBufferMemberArrayStride(member);
        if (member.member_count) {
            for (auto a = 0; a < arraySize; ++a)
                for (auto i = 0u; i < member.member_count; ++i)
                    addShaderRecordElements(member.members[i],
                        memberOffset + a * arrayStride, elements);
            return;
        }

        const auto dataType = getBufferMemberDataType(member);
        const auto scalarSize = getScalarSize(dataType);
        const auto columns = getBufferMemberColumnCount(member);
        const auto rows = getBufferMemberRowCount(member);
        const auto columnStride = getBufferMemberColumnStride(member);
        const auto columnSize = scalarSize * rows;
        for (auto a = 0; a < arraySize; ++a) {
            const auto arrayOffset = memberOffset
                + (arrayStride ? a * arrayStride
                               : a * columns * columnSize);
            for (auto c = 0; c < columns; ++c)
                for (auto r = 0; r < rows; ++r)
                    elements->push_back({
                        .offset = arrayOffset
                            + c * (columnStride ? columnStride : columnSize)
                            + r * scalarSize,
                        .dataType = dataType,
                    });
        }
    }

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

ShaderRecordLayout getShaderRecordLayout(
    const SpvReflectBlockVariable &block)
{
    auto result = ShaderRecordLayout{ .size = block.padded_size };
    for (auto i = 0u; i < block.member_count; ++i)
        addShaderRecordElements(block.members[i], 0, &result.elements);
    for (const auto &element : result.elements)
        result.size = std::max(result.size,
            element.offset + getScalarSize(element.dataType));
    return result;
}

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

void PipelineBase::useBinding(ItemId id)
{
    mUsedItems += id;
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

std::pair<uint32_t, uint32_t> PipelineBase::getBufferBindingOffsetSize(
    const BufferBinding &binding, ScriptEngine &scriptEngine) const
{
    const auto &buffer = *binding.buffer;
    const auto offset =
        scriptEngine.evaluateUInt(binding.offset, buffer.itemId());
    const auto rowCount =
        scriptEngine.evaluateUInt(binding.rowCount, buffer.itemId());
    const auto size =
        (binding.stride ? rowCount * binding.stride : buffer.size() - offset);
    Q_ASSERT(size >= 0 && offset + size <= static_cast<size_t>(buffer.size()));
    return std::pair(offset, size);
};

bool PipelineBase::applyBufferMemberBindings(std::span<std::byte> bufferData,
    const SpvReflectBlockVariable &block, uint32_t arrayElement,
    const Reflection &reflection, ScriptEngine &scriptEngine)
{
    const auto members = reflection.uniformBlockMembers(block, arrayElement);
    const auto &uniforms = mBindings.uniforms;
    auto memberSet = false;
    for (const auto &member : members) {
        auto bound = false;
        const auto apply = [&](const UniformBinding &binding, ElementRange range) {
            writeUniform(bufferData, member, binding, range, scriptEngine);
            useBinding(binding.bindingItemId);
            bound = true;
        };

        if (const auto it = uniforms.find(member.name); it != uniforms.end())
            apply(*it, { 0, member.arraySize });

        // Apply indexed overrides after the whole array, in map order.
        if (!member.dimensions.empty()) {
            const auto prefix = member.name + '[';
            for (auto it = uniforms.lowerBound(prefix);
                it != uniforms.end() && it.key().startsWith(prefix); ++it) {
                const auto suffix = QStringView(it.key()).mid(member.name.size());
                if (const auto range = arrayRange(member, suffix))
                    apply(*it, *range);
            }
        }
        if (!bound)
            mMessages.insert(mItemId, MessageType::UniformNotSet, member.name);
        memberSet |= bound;
    }
    return members.empty() || memberSet
        || isGlobalUniformBlockName(block.type_description->type_name);
}

//-------------------------------------------------------------------------

void forEachArrayElementRec(SpvReflectDescriptorBinding desc, uint32_t arrayDim,
    uint32_t &arrayElement,
    const std::function<void(SpvReflectDescriptorBinding, uint32_t, bool *)> &f,
    bool *variableLengthArrayDonePtr)
{
    if (arrayDim >= desc.array.dims_count)
        return f(desc, arrayElement++, variableLengthArrayDonePtr);

    // update descriptor to contain array index in the names
    const auto baseName = desc.name;
    const auto baseTypeName = (desc.type_description->type_name
            ? desc.type_description->type_name
            : "");
    auto typeDesc = *desc.type_description;
    desc.type_description = &typeDesc;

    const auto count = desc.array.dims[arrayDim];
    const auto variableLengthArray = (count == 0);
    auto variableLengthArrayDone = false;

    for (auto i = 0u; variableLengthArray || i < count; ++i) {
        const auto formatArray = [](std::string baseName, uint32_t i) {
            return baseName + "[" + std::to_string(i) + "]";
        };
        const auto name = formatArray(baseName, i);
        const auto typeName = formatArray(baseTypeName, i);
        desc.name = name.c_str();
        typeDesc.type_name = typeName.c_str();
        forEachArrayElementRec(desc, arrayDim + 1, arrayElement, f,
            (variableLengthArray ? &variableLengthArrayDone : nullptr));
        if (variableLengthArrayDone)
            break;
    }
}
