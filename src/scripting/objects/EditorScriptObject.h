#pragma once

#include <QObject>
#include <QSize>
#include <QJsonValue>

class AppScriptObject;

class EditorScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString fileName READ fileName NOTIFY fileNameChanged);
    Q_PROPERTY(QString type READ type NOTIFY typeChanged);
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY titleChanged);
    Q_PROPERTY(bool keepOpen READ keepOpen WRITE setKeepOpen NOTIFY
            keepOpenChanged);
    Q_PROPERTY(QJsonValue viewportSize READ viewportSize NOTIFY viewportResized)

public:
    EditorScriptObject(AppScriptObject *appScriptObject,
        const QString &fileName);
    ~EditorScriptObject();

    void resetAppScriptObject();
    void update();

    const QString &fileName() const { return mFileName; }
    const QString &type() const { return mEditorType; }
    const QString &title() const { return mTitle; }
    bool keepOpen() const { return mKeepOpen; }
    void setTitle(QString title);
    void setKeepOpen(bool keepOpen);
    QJsonValue viewportSize() const;
    bool viewportSizeWasRead() const { return mViewportSizeWasRead; }
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool exportTo(QString fileName);
    Q_INVOKABLE bool reload();
    Q_INVOKABLE bool close();

Q_SIGNALS:
    void fileNameChanged();
    void typeChanged();
    void titleChanged();
    void keepOpenChanged();
    void viewportResized();

private:
    void dispatchToMainThread(const std::function<void()> &function);

    AppScriptObject *mAppScriptObject{ };
    QString mFileName;
    QString mTitle;
    QString mEditorType;
    bool mKeepOpen{};
    QSize mViewportSize;
    mutable bool mViewportSizeWasRead{ };
};
