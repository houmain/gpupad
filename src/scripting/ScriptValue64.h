#pragma once

#include <QByteArray>
#include <QJSValue>

class QJSEngine;

enum class ScriptValue64Type
{
    Int64,
    Uint64,
};

QJSValue makeScriptValue64(
    QJSEngine &engine, quint64 bits, ScriptValue64Type type);
QJSValue makeScriptValue64Array(QJSEngine &engine, const QByteArray &bytes,
    ScriptValue64Type type);

bool getScriptValue64Bits(const QJSValue &value,
    ScriptValue64Type type, quint64 *bits);
bool getScriptValue64ArrayBytes(const QJSValue &value,
    ScriptValue64Type type, QByteArray *bytes);
