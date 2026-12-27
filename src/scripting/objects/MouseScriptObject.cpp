#include "MouseScriptObject.h"
#include "scripting/ScriptEngine.h"
#include <QJsonObject>

namespace {
    std::atomic<int> gLastEditorWidth{ 2 };
    std::atomic<int> gLastEditorHeight{ 2 };
    std::atomic<int> gLastMousePositionX{ 1 };
    std::atomic<int> gLastMousePositionY{ 1 };
} // namespace

MouseScriptObject::MouseScriptObject(ScriptEngine &engine, QObject *parent)
    : QObject(parent)
    , mEngine(engine)
{
    auto inputState = InputState();
    inputState.restoreEditorSize({
        gLastEditorWidth.load(),
        gLastEditorHeight.load(),
    });
    inputState.restoreMousePosition({
        gLastMousePositionX.load(),
        gLastMousePositionY.load(),
    });
    update(inputState);
}

void MouseScriptObject::update(const InputState &state)
{
    gLastEditorWidth.store(state.editorSize().width());
    gLastEditorHeight.store(state.editorSize().height());
    gLastMousePositionX.store(state.mousePosition().x());
    gLastMousePositionY.store(state.mousePosition().y());

    mWasRead = false;
    mEditorSize = state.editorSize();
    mPosition = state.mousePosition();
    mPrevPosition = state.prevMousePosition();
    mButtons = state.mouseButtonStates();
    mFlipCoordY = state.flipCoordY();
    Q_EMIT changed();
}

QJSValue MouseScriptObject::editorSize() const
{
    return mEngine.makeVector(std::array{ mEditorSize.width(), mEditorSize.height() });
}

QJSValue MouseScriptObject::pos() const
{
    mWasRead = true;
    return toPos(mPosition);
}

QJSValue MouseScriptObject::coord() const
{
    mWasRead = true;
    return toCoord(mPosition);
}

QJSValue MouseScriptObject::fragCoord() const
{
    mWasRead = true;
    return toFragCoord(mPosition);
}

QJSValue MouseScriptObject::prevPos() const
{
    mWasRead = true;
    return toPos(mPrevPosition);
}

QJSValue MouseScriptObject::prevCoord() const
{
    mWasRead = true;
    return toCoord(mPrevPosition);
}

QJSValue MouseScriptObject::prevFragCoord() const
{
    mWasRead = true;
    return toFragCoord(mPrevPosition);
}

QJSValue MouseScriptObject::delta() const
{
    mWasRead = true;
    const auto delta = QPointF(mPosition - mPrevPosition);
    return mEngine.makeVector(
        std::array{ delta.x() / mEditorSize.width(), delta.y() / mEditorSize.height() });
}

QJsonValue MouseScriptObject::buttons() const
{
    mWasRead = true;
    auto buttons = QJsonObject();
    for (auto button : { Qt::LeftButton, Qt::RightButton, Qt::MiddleButton,
             Qt::BackButton, Qt::ForwardButton })
        buttons.insert(QString::number(button), static_cast<int>(ButtonState::Up));
    for (auto it = mButtons.cbegin(); it != mButtons.cend(); ++it)
        buttons.insert(QString::number(it.key()), static_cast<int>(it.value()));
    return buttons;
}

QJSValue MouseScriptObject::toPos(QPoint pos) const
{
    return mEngine.makeVector(std::array{ pos.x(), pos.y() });
}

QJSValue MouseScriptObject::toCoord(QPoint pos) const
{
    const auto x = (pos.x() + 0.5) / mEditorSize.width() * 2 - 1;
    auto y = (pos.y() + 0.5) / mEditorSize.height() * 2 - 1;
    if (mFlipCoordY)
        y = -y;
    return mEngine.makeVector(std::array{ x, y });
}

QJSValue MouseScriptObject::toFragCoord(QPoint pos) const
{
    const auto x = pos.x() + 0.5;
    auto y = pos.y() + 0.5;
    if (mFlipCoordY)
        y = mEditorSize.height() - y;
    return mEngine.makeVector(std::array{ x, y });
}
