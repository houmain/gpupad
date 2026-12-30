
#include "InputState.h"
#include <QDateTime>
#include <QSet>
#include <limits>

InputState::InputState()
{
    reset();
}

void InputState::update(EvaluationType evaluationType,
    std::optional<double> soundTime)
{
    mEditorSize = mNextEditorSize;
    mPrevMousePosition = mMousePosition;
    mMousePosition = mNextMousePosition;

    const auto updateButtonStates = [](ButtonStateQueue &nextStates,
                                        QMap<int, ButtonState> &states) {
        // Preserve Qt values and apply at most one transition per button/frame.
        auto updated = QSet<int>();
        for (auto it = nextStates.begin(); it != nextStates.end();) {
            const auto [button, state] = *it;
            if (!updated.contains(button)) {
                states[button] = state;
                updated.insert(button);
                it = nextStates.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = states.begin(); it != states.end();) {
            if (!updated.contains(it.key())) {
                if (it.value() == ButtonState::Pressed)
                    it.value() = ButtonState::Down;
                else if (it.value() == ButtonState::Released)
                    it.value() = ButtonState::Up;
            }
            if (it.value() == ButtonState::Up)
                it = states.erase(it);
            else
                ++it;
        }
    };
    updateButtonStates(mNextMouseButtonStates, mMouseButtonStates);
    updateButtonStates(mNextKeyStates, mKeyStates);

    const auto timeSeeked = std::exchange(mTimeSeeked, false);
    if (std::exchange(mHoldPosition, false) && evaluationType != EvaluationType::Reset) {
        mLastUpdateTime = {};
        // A time assignment already emitted the delta. A frame-only edit
        // or a pause leaves time unchanged for this evaluation.
        if (!timeSeeked)
            Q_EMIT timeChanged(mTime);
        return;
    }

    const auto now = Clock::now();
    if (mFrameIndex < std::numeric_limits<int>::max())
        ++mFrameIndex;
    switch (evaluationType) {
    case EvaluationType::Reset:
        mFrameIndex = 0;
        mTime = 0;
        break;

    case EvaluationType::Automatic:
        // do not advance time
        break;

    case EvaluationType::Manual: mTime += 1.0 / 60; break;

    case EvaluationType::Steady:
        if (soundTime.has_value()) {
            mTime = soundTime.value();
        } else if (mLastUpdateTime.time_since_epoch().count() > 0) {
            mTime +=
                std::chrono::duration<double>(now - mLastUpdateTime).count();
        }
        break;
    }

    // only measure elapsed time between two steady evaluations
    mLastUpdateTime =
        (evaluationType == EvaluationType::Steady ? now : Clock::time_point());

    Q_EMIT frameIndexChanged(mFrameIndex);
    Q_EMIT timeChanged(mTime);
}

void InputState::setFlipCoordY(bool flipCoordY)
{
    mFlipCoordY = flipCoordY;
}

void InputState::setFrameIndex(int frameIndex)
{
    holdPosition();
    if (std::exchange(mFrameIndex, frameIndex) != frameIndex)
        Q_EMIT frameIndexChanged(mFrameIndex);
}

void InputState::setTime(double time)
{
    holdPosition();
    mTimeSeeked = true;
    mTime = time;
    Q_EMIT timeChanged(mTime);
}

void InputState::reset()
{
    mHoldPosition = false;
    mTimeSeeked = false;
    mLastUpdateTime = {};
    mFrameIndex = 0;
    mTime = 0;
}

void InputState::restoreEditorSize(QSize size)
{
    mNextEditorSize = mEditorSize = size;
}

void InputState::setEditorSize(QSize size)
{
    if (std::exchange(mNextEditorSize, size) != size)
        Q_EMIT mouseChanged();
}

void InputState::restoreMousePosition(const QPoint &position)
{
    mNextMousePosition = mPrevMousePosition = mMousePosition = position;
}

void InputState::setMousePosition(const QPoint &position)
{
    if (std::exchange(mNextMousePosition, position) != position)
        Q_EMIT mouseChanged();
}

void InputState::setMouseButtonPressed(Qt::MouseButton button)
{
    mNextMouseButtonStates.emplace_back(button,
        ButtonState::Pressed);
    Q_EMIT mouseChanged();
}

void InputState::setMouseButtonReleased(Qt::MouseButton button)
{
    mNextMouseButtonStates.emplace_back(button,
        ButtonState::Released);
    Q_EMIT mouseChanged();
}

void InputState::setKeyPressed(Qt::Key key)
{
    mNextKeyStates.emplace_back(key, ButtonState::Pressed);
    Q_EMIT keysChanged();
}

void InputState::setKeyReleased(Qt::Key key)
{
    mNextKeyStates.emplace_back(key, ButtonState::Released);
    Q_EMIT keysChanged();
}
