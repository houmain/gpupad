#pragma once

#include "InputState.h"
#include <QJSValue>
#include <QJsonValue>
#include <QObject>

class ScriptEngine;

class MouseScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QJSValue editorSize READ editorSize NOTIFY changed)
    Q_PROPERTY(QJSValue coord READ coord NOTIFY changed)
    Q_PROPERTY(QJSValue fragCoord READ fragCoord NOTIFY changed)
    Q_PROPERTY(QJSValue prevCoord READ prevCoord NOTIFY changed)
    Q_PROPERTY(QJSValue prevFragCoord READ prevFragCoord NOTIFY changed)
    Q_PROPERTY(QJSValue pos READ pos NOTIFY changed)
    Q_PROPERTY(QJSValue prevPos READ prevPos NOTIFY changed)
    Q_PROPERTY(QJSValue delta READ delta NOTIFY changed)
    Q_PROPERTY(QJsonValue buttons READ buttons NOTIFY changed)

public:
    MouseScriptObject(ScriptEngine &engine, QObject *parent);

    void update(const InputState &state);

    QJSValue editorSize() const;
    QJSValue pos() const;
    QJSValue coord() const;
    QJSValue fragCoord() const;
    QJSValue prevPos() const;
    QJSValue prevCoord() const;
    QJSValue prevFragCoord() const;
    QJSValue delta() const;
    QJsonValue buttons() const;
    bool wasRead() const { return mWasRead; }

Q_SIGNALS:
    void changed();

private:
    QJSValue toPos(QPoint pos) const;
    QJSValue toCoord(QPoint pos) const;
    QJSValue toFragCoord(QPoint pos) const;

    ScriptEngine &mEngine;
    QSize mEditorSize{ };
    QPoint mPosition{ };
    QPoint mPrevPosition{ };
    QMap<int, ButtonState> mButtons;
    bool mFlipCoordY{ };
    mutable bool mWasRead{ };
};
