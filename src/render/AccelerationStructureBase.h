#pragma once

#include "scripting/ScriptEngine.h"

class AccelerationStructureBase
{
public:
    virtual ~AccelerationStructureBase() = default;

protected:
    static bool evaluateTransform(ScriptEngine &scriptEngine,
        const auto &instance, auto &transform)
    {
        const auto values = instance.transform.isEmpty() ? ScriptValueList{}
            : scriptEngine.evaluateValues(instance.transform, instance.itemId);
        if (!values.empty() && values.size() != 16) {
            scriptEngine.messages().insert(instance.itemId, MessageType::ScriptError,
                QStringLiteral("Instance transform requires a 4x4 matrix (got %1 values)")
                    .arg(values.size()));
            return false;
        }

        // Both APIs store the first three rows of the column-major matrix.
        for (auto row = 0; row < 3; ++row)
            for (auto column = 0; column < 4; ++column)
                transform[row][column] = values.empty() ? float(row == column)
                    : static_cast<float>(values[column * 4 + row]);
        return true;
    }
};
