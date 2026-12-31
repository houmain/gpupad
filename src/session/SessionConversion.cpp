#include "SessionConversion.h"
#include <QRegularExpression>

namespace {
    void renameProperty(JsonObject &item, const char *from, const char *to)
    {
        if (auto it = item.find(from); it != item.end()) {
            auto value = std::move(it->second);
            item.erase(it);
            item.emplace(to, std::move(value));
        }
    }

    void convertDispatch(JsonObject &call, const QString &type)
    {
        if (!call.count("workGroupsX") && !call.count("workGroupsY")
            && !call.count("workGroupsZ"))
            return;

        auto axes = QStringList();
        for (const auto key : { "workGroupsX", "workGroupsY", "workGroupsZ" }) {
            const auto value = findJsonValue(call, key);
            axes.append(value ? variantFromJson(*value).toString() : "1");
            call.erase(key);
        }
        // Some indirect Calls also stored axes, but use the command buffer.
        while (axes.size() > 1 && axes.last() == "1")
            axes.removeLast();
        const auto size = axes.size() == 1 ? axes.first() : "[" + axes.join(", ") + "]";
        if (type == "TraceRays")
            call.emplace("launchSize", size);
        else if (type == "Compute" || type == "DrawMeshTasks")
            call.emplace("workGroups", size);
    }

    void convertCall(JsonObject &call)
    {
        const auto type = jsonValue<QString>(call, "callType");
        if (type == "DrawIndexed") {
            call["callType"] = "Draw";
        } else if (type == "DrawIndexedIndirect") {
            call["callType"] = "DrawIndirect";
        } else if (type == "ClearTexture" || type == "CopyTexture"
            || type == "SwapTextures") {
            call["callType"] = type.section("Texture", 0, 0);
            renameProperty(call, "textureId", "resourceId");
            renameProperty(call, "fromTextureId", "fromResourceId");
        } else if (type == "ClearBuffer" || type == "CopyBuffer"
            || type == "SwapBuffers") {
            call["callType"] = type.section("Buffer", 0, 0);
            renameProperty(call, "bufferId", "resourceId");
            renameProperty(call, "fromBufferId", "fromResourceId");
        } else {
            convertDispatch(call, type);
        }
    }

    void convertEditor(JsonObject &binding)
    {
        const auto value = findJsonValue(binding, "editor");
        if (!value || !value->is_string())
            return;
        const auto editor = jsonString(*value);
        if (editor == "Color") {
            binding["editor"] = { { "type", "Color" } };
            return;
        }

        // The old grid filled rows first. Keep each row together as a column.
        static const auto grid = QRegularExpression("^Expression(?:([2-4])x[2-4]|[2-4])?$");
        const auto match = grid.match(editor);
        if (match.hasMatch()) {
            if (const auto columns = match.captured(1).toInt())
                binding["editor"] = { { "columns", columns } };
            else
                binding.erase("editor");
        }
    }
} // namespace

void convertItemTo5_0(JsonObject &item)
{
    const auto type = jsonValue<QString>(item, "type");
    if (type == "Session" && !item.count("reverseWinding")) {
        renameProperty(item, "reverseCulling", "reverseWinding");
        // Vulkan previously flipped relative to its native Y-down viewport.
        if (jsonValue<QString>(item, "renderer") == "Vulkan" && item.count("flipViewport"))
            item["flipViewport"] = !jsonValue<bool>(item, "flipViewport");
    } else if (type == "Call" || (type.isEmpty() && item.count("callType")))
        convertCall(item);
    else if ((type == "Binding" || type.isEmpty()) && item.count("editor")
        && jsonValue<QString>(item, "bindingType", "Uniform") == "Uniform")
        convertEditor(item);
}
