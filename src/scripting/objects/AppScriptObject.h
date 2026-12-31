#pragma once

#include "JSON.h"
#include "message/MessageList.h"
#include "Evaluation.h"
#include "FileDialog.h"
#include <QJSValue>
#include <QJsonObject>
#include <QJsonArray>
#include <QModelIndex>
#include <QDir>
#include <optional>

struct Item;
struct Shader;
class SessionModel;
class MouseScriptObject;
class KeyboardScriptObject;
class WebScriptObject;
class EditorScriptObject;
class ItemScriptObject;
class InspectorScriptObject;
class IScriptRenderSession;
using ScriptEnginePtr = std::shared_ptr<class ScriptEngine>;
using WeakScriptEnginePtr = std::weak_ptr<class ScriptEngine>;

class AppScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString evaluation READ evaluation WRITE setEvaluation NOTIFY
            evaluationChanged)
    Q_PROPERTY(int frame READ frame WRITE setFrame NOTIFY frameChanged)
    Q_PROPERTY(double time READ time WRITE setTime NOTIFY timeChanged)
    Q_PROPERTY(double soundTime READ soundTime NOTIFY timeChanged)
    Q_PROPERTY(double timeDelta READ timeDelta NOTIFY timeDeltaChanged)
    Q_PROPERTY(QJSValue date READ date CONSTANT)
    Q_PROPERTY(QJSValue session READ session)
    Q_PROPERTY(QJSValue currentItem READ currentItem NOTIFY currentItemChanged)
    Q_PROPERTY(QJSValue selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QObject *inspector READ inspector CONSTANT)
    Q_PROPERTY(QString sessionFileName READ sessionFileName NOTIFY
            sessionFileNameChanged)
    Q_PROPERTY(QJSValue mouse READ mouse CONSTANT)
    Q_PROPERTY(QJSValue keyboard READ keyboard CONSTANT)
    Q_PROPERTY(QJSValue web READ web CONSTANT)
    Q_PROPERTY(
        QJSValue currentEditor READ currentEditor NOTIFY currentEditorChanged)
    Q_PROPERTY(QJsonObject palette READ palette NOTIFY paletteChanged)
    Q_PROPERTY(QJsonArray messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(
        QJsonObject mediaEncoderFormats READ mediaEncoderFormats CONSTANT)
public:
    explicit AppScriptObject(const ScriptEnginePtr &enginePtr);
    ~AppScriptObject();

    QJSValue currentItem();
    QJSValue selection();
    QObject *inspector();
    bool hasQmlView() const { return mHasQmlView; }
    void beginBackgroundUpdate(IScriptRenderSession *renderSession,
        const QSet<ItemId> &modifiedItems);
    void endBackgroundUpdate();
    void applyBackgroundUpdates();

    QString evaluation() const;
    void setEvaluation(QString mode);
    int frame() const { return mFrame; }
    void setFrame(int index);
    double time() const { return mTime; }
    void setTime(double time);
    double soundTime();
    double timeDelta() const { return mTimeDelta; }
    QJSValue date();
    QJSValue session();
    QString sessionFileName();
    QJSValue mouse() { return mMouseProperty; }
    QJSValue keyboard() { return mKeyboardProperty; }
    QJSValue web() { return mWebProperty; }
    QJSValue currentEditor();
    QJsonObject palette() const;
    QJsonArray messages() const;
    QJsonObject mediaEncoderFormats() const;

    Q_INVOKABLE bool isUntitled(QString fileName);
    Q_INVOKABLE QString getFileTitle(QString fileName);
    Q_INVOKABLE QString resolveSessionPath(const QString &path) const;
    Q_INVOKABLE QJSValue openFileDialog(QString pattern = "");
    Q_INVOKABLE QJSValue saveFileDialog(QString pattern = "");
    Q_INVOKABLE QJSValue openEditor(QString fileName);
    Q_INVOKABLE QJSValue loadLibrary(QString name);
    Q_INVOKABLE QJSValue callAction(QString id);
    Q_INVOKABLE QJSValue callAction(QString id, QJSValue arguments);
    Q_INVOKABLE void evaluateScript(QString fileName);
    Q_INVOKABLE QJSValue enumerateFiles(QString pattern);
    Q_INVOKABLE QJSValue enumerateDirectories(QString pattern);
    Q_INVOKABLE bool makeDirectory(QString path);
    Q_INVOKABLE bool removeDirectory(QString path);
    Q_INVOKABLE bool removeFile(QString fileName);
    Q_INVOKABLE QJSValue writeTextFile(QString fileName, QString string);
    Q_INVOKABLE QJSValue appendTextFile(QString fileName, QString string);
    Q_INVOKABLE QJSValue writeBinaryFile(QString fileName, QJSValue data);
    Q_INVOKABLE QJSValue appendBinaryFile(QString fileName, QJSValue data);
    Q_INVOKABLE QJSValue readTextFile(QString fileName);
    Q_INVOKABLE QJSValue readBinaryFile(QString fileName);
    Q_INVOKABLE QJSValue enumerateCameras();
    Q_INVOKABLE QStringList assetDirectories(QString collection);
    Q_INVOKABLE QString userAssetDirectory(QString collection);
    Q_INVOKABLE void buildNativeLibrary(QString directory);
    Q_INVOKABLE QJSValue openArchive(QJSValue archive, QString sha256 = {});
    Q_INVOKABLE QJSValue createSessionRenderer(QVariantMap options);
    Q_INVOKABLE QJSValue createMediaEncoder(QVariantMap options);
    Q_INVOKABLE void evaluate(bool reset = false);
    Q_INVOKABLE void loadSession(QString fileName, bool reset = false);
    Q_INVOKABLE void saveSession(QString fileName);
    Q_INVOKABLE void closeSession();
    Q_INVOKABLE QJSValue processShader(QString fileName, QString processType);

    QString getAbsolutePath(const QString &fileName) const;
    bool isPathAccessible(const QString &path);
    bool verifyPathAccess(const QString &path);
    void deregisterEditorScriptObject(EditorScriptObject *object);
    void update();
    bool usesMouseState() const;
    bool usesKeyboardState() const;
    bool usesViewportSize(const QString &fileName) const;
    void dispatchToMainThread(const std::function<void()> &function);

Q_SIGNALS:
    void evaluationChanged();
    void frameChanged();
    void timeChanged();
    void timeDeltaChanged();
    void sessionFileNameChanged();
    void currentEditorChanged();
    void currentItemChanged();
    void selectionChanged();
    void paletteChanged();
    void messagesChanged();

private:
    friend class ScriptEngine;
    friend class ArchiveScriptObject;
    friend class EditorScriptObject;
    friend class ItemScriptObject;
    friend class ResourceScriptObject;
    friend class TextureScriptObject;
    friend class BindingScriptObject;
    friend class InspectedCallScriptObject;
    friend class InspectedResourceScriptObject;
    friend class InspectorScriptObject;
    using UpdateSessionFunction = std::function<void(SessionModel &)>;

    struct ItemObject
    {
        ItemScriptObject *object;
        QJSValue jsValue;
    };

    struct ItemTracking
    {
        QJSValue itemIdent;
        QJSValue callback;
        ItemId originId;
        bool searchSubItems;
        QSet<ItemId> addedItemIds;
    };

    ScriptEngine &engine();
    QJSEngine &jsEngine();
    void throwJsError(const QString &message);
    void handleEvaluationModeChanged(EvaluationMode evaluationMode);
    void handleFrameChanged(int frame);
    void handleTimeChanged(double time);
    QString baseDirectory() const;
    QJSValue enumerate(QString pattern, bool directories);
    QJSValue tryGetEditorObject(const QString &fileName);
    QJSValue getEditorObject(const QString &fileName);
    QJSValue showFileDialog(QString pattern, FileDialog::Options options);
    std::optional<QString> resolveLibrary(const QString &name, const QList<QDir> &libDirs);
    QJSValue loadJsLibrary(const QString &fileName);
    QJSValue loadNativeLibrary(QString name, QList<QDir> libDirs);
    bool getBinaryData(const QJSValue &data, QByteArray *binary);
    QJSValue makeBinaryData(const QByteArray &binary);

    // session
    bool isSessionAvailable() const;
    SessionModel &threadSessionModel();
    std::shared_ptr<void> setCurrentItemId(ItemId itemId);
    JsonObject toJsonObject(const QJSValue &object);
    bool withSessionModel(UpdateSessionFunction &&updateFunction);
    QJSValue getItemProperties(QJSValue itemIdent);
    QJSValue getParentItem(QJSValue itemIdent);
    QJSValue findItem(QJSValue itemIdent, QJSValue originIdent,
        bool searchSubItems);
    QJSValue findItems(QJSValue itemIdent, QJSValue originIdent,
        bool searchSubItems);
    QJSValue trackItems(QJSValue itemIdent, QJSValue originIdent,
        bool searchSubItems, QJSValue callback);
    void untrackItems(int trackingIndex);
    QJSValue insertItem(QJSValue parentIdent, QJSValue object);
    QJSValue insertBeforeItem(QJSValue siblingIdent, QJSValue object);
    QJSValue insertAfterItem(QJSValue siblingIdent, QJSValue object);
    void replaceItems(QJSValue parentIdent, QJSValue array);
    void clearItems(QJSValue parentIdent);
    void deleteItem(QJSValue itemIdent);
    QJSValue openItemEditor(QJSValue itemIdent);
    void setBufferData(QJSValue itemIdent, QJSValue data);
    void setBlockData(QJSValue itemIdent, QJSValue data);
    void setTextureData(QJSValue itemIdent, QJSValue data);
    QJSValue getItemData(QJSValue itemIdent);
    void setScriptSource(QJSValue itemIdent, QJSValue data);
    void setShaderSource(QJSValue itemIdent, QJSValue data);
    QJSValue getItemSource(QJSValue itemIdent);
    quint64 getTextureHandle(QJSValue itemIdent);
    quint64 getBufferHandle(QJSValue itemIdent);
    QJSValue processItemShader(QJSValue itemIdent, QString processType);
    QModelIndex getOriginIndex(QJSValue originIdent);
    const Item *findSessionItem(QJSValue itemIdent,
        const QModelIndex &originIndex, bool searchSubItems);
    const Item *findSessionItem(QJSValue itemIdent);
    QList<const Item *> findSessionItems(QJSValue itemIdent,
        const QModelIndex &originIndex, bool searchSubItems);
    QJSValue makeItemObject(ItemId itemId);
    QJSValue makeItemArray(const QList<ItemId> &itemIds);
    QJSValue makeItemArray(const QList<const Item *> &items);
    QJSValue makeItemArray(const QList<Item *> &items);
    void handleItemAdded(const Item *item);
    void handleItemModified(const Item *item);
    void handleItemRemoved(const Item *item);
    bool itemMatchesFilter(const Item *item, const ItemTracking &tracking);
    void updateItemTracking(const Item *item, bool removed);
    void updateItemProperties(ItemId id);
    QJSValue insertItemAt(const Item *parent, int row, QJSValue object);
    QVariant processShader(const QString &fileName, SourceType sourceType,
        QString processType);
    void loadSessionNow(const QString &fileName, bool reset);

    template <typename... Args>
    QJSValue callFunction(const QJSValue &function, Args &&...args)
    {
        Q_ASSERT(function.isCallable());
        auto result = function.call({ std::forward<Args>(args)... });
        if (result.isError()) {
            throwJsError(result.toString());
            return QJSValue::UndefinedValue;
        }
        return result;
    }

    template <typename T>
    const T *findSessionItem(const QJSValue &itemObject)
    {
        return castItem<T>(findSessionItem(itemObject));
    }

    WeakScriptEnginePtr mEnginePtr;
    QJSEngine *mJsEngine{ };
    QString mActionDirectory;
    QStringList mApplicationDirectoryPaths;
    MouseScriptObject *mMouseScriptObject{ };
    KeyboardScriptObject *mKeyboardScriptObject{ };
    WebScriptObject *mWebScriptObject{ };
    std::map<EditorScriptObject *, QJSValue> mEditorScriptObjects;

    QJSValue mMouseProperty;
    QJSValue mKeyboardProperty;
    QJSValue mWebProperty;
    QJSValue mDateProperty;
    QString mLibraryBaseDirectory;
    QMap<QString, QString> mResolvedLibraries;
    QMap<QString, QJSValue> mLoadedLibraries;
    QObject *mMainThreadObject{ };
    EvaluationMode mEvaluationMode{ };
    int mFrame{ };
    double mTime{ };
    double mTimeDelta{ };

    // session
    bool mHasQmlView{ };
    InspectorScriptObject *mInspector{ };
    const struct EvaluatedProperties *mEvaluatedProperties{};
    SessionModel *mSessionModel{};
    IScriptRenderSession *mRenderSession{ };
    ItemId mCurrentItemId{ };
    std::vector<UpdateSessionFunction> mPendingSessionUpdates;
    std::map<ItemId, ItemObject> mItemObjects;
    std::map<int, ItemTracking> mItemTrackings;
    int mNextItemTrackingIndex{ };
};
