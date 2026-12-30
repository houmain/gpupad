#pragma once

#include "Evaluation.h"
#include <QObject>
#include <QPoint>
#include <QSize>
#include <QMap>
#include <vector>
#include <chrono>
#include <optional>

enum class ButtonState {
    Up = 0,
    Down = 1,
    Pressed = 2,
    Released = -1,
};

class InputState : public QObject
{
    Q_OBJECT
public:
    InputState();

    void reset();
    void restoreEditorSize(QSize size);
    void restoreMousePosition(const QPoint &position);

    void setFlipCoordY(bool flipCoordY);
    void setFrameIndex(int index);
    void setTime(double time);
    void setEditorSize(QSize size);
    void setMousePosition(const QPoint &position);
    void setMouseButtonPressed(Qt::MouseButton button);
    void setMouseButtonReleased(Qt::MouseButton button);
    void setKeyPressed(Qt::Key key);
    void setKeyReleased(Qt::Key key);
    void holdPosition() { mHoldPosition = true; }
    bool timeSeeked() const { return mTimeSeeked; }
    void update(EvaluationType evaluationType,
        std::optional<double> soundTime = std::nullopt);

    bool flipCoordY() const { return mFlipCoordY; }
    int frameIndex() const { return mFrameIndex; }
    double time() const { return mTime; }
    const QSize &editorSize() const { return mEditorSize; }
    const QPoint &mousePosition() const { return mMousePosition; }
    const QPoint &prevMousePosition() const { return mPrevMousePosition; }
    const QMap<int, ButtonState> &mouseButtonStates() const
    {
        return mMouseButtonStates;
    }
    const QMap<int, ButtonState> &keyStates() const { return mKeyStates; }

Q_SIGNALS:
    void frameIndexChanged(int frameIndex);
    void timeChanged(double time);
    void mouseChanged();
    void keysChanged();

private:
    using Clock = std::chrono::steady_clock;
    using ButtonStateQueue = std::vector<std::pair<int, ButtonState>>;

    QSize mNextEditorSize{ };
    QPoint mNextMousePosition{ };
    ButtonStateQueue mNextMouseButtonStates;
    ButtonStateQueue mNextKeyStates;

    bool mFlipCoordY{ };
    bool mHoldPosition{ };
    bool mTimeSeeked{ };
    int mFrameIndex{ };
    double mTime{ };
    QSize mEditorSize;
    QPoint mMousePosition;
    QPoint mPrevMousePosition;
    QMap<int, ButtonState> mMouseButtonStates;
    QMap<int, ButtonState> mKeyStates;
    Clock::time_point mLastUpdateTime{ };
};
