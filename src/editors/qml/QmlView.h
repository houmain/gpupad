#pragma once

#include "message/MessageList.h"
#include "editors/IEditor.h"
#include <QFrame>
#include <QSet>

class Theme;
class QQmlNetworkAccessManagerFactory;
using QScriptEnginePtr = std::shared_ptr<class ScriptEngine>;
class QQuickView;
class WindowWidget;

class QmlView : public QFrame, public IEditor
{
    Q_OBJECT

public:
    static bool supportsFileName(const QString &fileName);
    explicit QmlView(QString fileName, QScriptEnginePtr enginePtr = nullptr,
        QWidget *parent = nullptr);
    ~QmlView();

    QList<QMetaObject::Connection> connectEditActions(
        const EditActions &actions) override;
    QString fileName() const override;
    void setFileName(QString fileName) override;
    bool load() override;
    bool save() override;
    bool exportTo(const QString &fileName) override;
    void setModified() override;
    int tabifyGroup() const override { return 3; }
    QSize minimumSizeHint() const override { return mMinimumSizeHint; }

    const QScriptEnginePtr &enginePtr() const { return mEnginePtr; }
    QString actionId() const;
    void addDependency(const QString &fileName);
    bool dependsOn(const QString &fileName) const;
    void resetOnFocus();

private:
    void windowThemeChanged(const Theme &theme);
    QColor backgroundColor() const;
    void reset();

    const QString mFileName;
    const QString mSourceFileName;
    QScriptEnginePtr mEnginePtr;
    MessageList mMessages;
    QSet<QString> mDependencies;
    bool mResetOnFocus{};
    QSize mMinimumSizeHint{ 150, 150 };

#if defined(QMLVIEW_ENABLED)
    void releaseUnparentedView();
    void updateMinimumSizeHint();

    QQuickView *mQuickView{};
    WindowWidget *mQuickWidget{};
    std::unique_ptr<QQmlNetworkAccessManagerFactory>
        mNetworkAccessManagerFactory;
#endif // defined(QMLVIEW_ENABLED)
};
