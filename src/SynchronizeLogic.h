#pragma once

#include "SourceType.h"
#include "session/Item.h"
#include "render/ShareHandle.h"
#include "render/EvaluatedProperties.h"
#include <QObject>
#include <QJsonObject>
#include <QSet>
#include <QScopedValueRollback>
#include <optional>
#include <memory>

class QTimer;
class QItemSelectionModel;
struct InspectorSnapshot;

class InspectorState final : public QObject
{
    Q_OBJECT
public:
    std::shared_ptr<const InspectorSnapshot> snapshot;
    bool outdated{};
    void invalidate();
    void clear();
    void publish(std::shared_ptr<InspectorSnapshot> result, bool stale);

Q_SIGNALS:
    void changed(std::shared_ptr<const InspectorSnapshot> snapshot, bool outdated);
    void updated();
    void callRevealRequested(const QJsonObject &invocation);
};

class SessionModel;
class TextureEditor;
class BinaryEditor;
class RenderSessionBase;
class ScriptSession;
class ProcessSource;
class TextureData;

class SynchronizeLogic final : public QObject
{
    Q_OBJECT
public:
    explicit SynchronizeLogic(QObject *parent = nullptr);
    ~SynchronizeLogic() override;

    QItemSelectionModel &sessionSelection() const { return *mSessionSelection; }
    void selectItem(ItemId id, bool activate);
    std::shared_ptr<InspectorState> acquireInspector();
    auto applyingEvaluation()
    {
        return QScopedValueRollback(mApplyingEvaluation, true);
    }
    auto captureOutputs(QSet<ItemId> items)
    {
        return QScopedValueRollback(mOutputItems, std::move(items));
    }
    bool applySessionUpdates(ScriptSession &scripts, SessionModel &renderModel);

    void resetRenderSession();

    void setEvaluationMode(EvaluationMode mode);
    EvaluationMode evaluationMode() const { return mEvaluationMode; }
    void resetEvaluation();
    void manualEvaluation();
    void finishEvaluation();
    std::optional<double> soundGenerationTime() const;
    void invalidateRenderSession();
    void updateEditor(ItemId itemId, bool activated);

    void setValidateSource(bool validate);
    bool validatingSource() const { return mValidateSource; }
    void setProcessSourceType(QString type);
    const QString &processSourceType() const { return mProcessSourceType; }
    void setCurrentEditorFileName(QString fileName);
    void setCurrentEditorSourceType(SourceType sourceType);
    const QString &sessionFileName() const { return mSessionFileName; }
    bool loadSession(const QString &fileName, bool strictProperties = false,
        QString *errorMessage = nullptr);
    bool saveSession(const QString &fileName);

    void handleTextureDeviceDataChanged(ItemId itemId, const TextureData &data,
        const ShareHandle &shareHandle, int samples);
    void handleBufferDataChanged(ItemId itemId, const QByteArray &data);
    void handleSessionFileNameChanged(const QString &fileName);

    const EvaluatedProperties &evaluatedProperties() const { return mEvaluatedProperties; }
    BlockLayout evaluateBlockProperties(const Block &block);
    TextureLayout evaluateTextureProperties(const Texture &texture);

Q_SIGNALS:
    void itemSelected(ItemId id, bool activate);
    void currentItemChanged();
    void selectionChanged();
    void waitingForSync();
    void evaluationModeChanged(EvaluationMode mode);
    void outputChanged(QVariant output);
    void currentEditorChanged(QString fileName);
    void sessionFileNameChanged(QString fileName);
    void sessionLoaded(QString fileName);
    void itemAdded(const Item *item);
    void itemModified(const Item *item);
    void itemRemoved(const Item *item);

private:
    void triggerEvaluation(EvaluationType type, int delayMs = 0);
    void triggerAutomaticEvaluation();
    bool hasPendingChanges() const;
    bool initializeRenderSession();
    void handleItemRenamed(const QModelIndex &index, const QString &prevName);
    void handleItemModified(const QModelIndex &index);
    void handleItemsModified(const QModelIndex &topLeft,
        const QModelIndex &bottomRight, const QVector<int> &roles);
    void handleEditorFileRenamed(const QString &prevFileName,
        const QString &fileName);
    void handleMouseStateChanged();
    void handleKeyboardStateChanged();
    void handleViewportSizeChanged(const QString &fileName);
    void handleFileItemFileChanged(const FileItem &item);
    void handleFileItemRenamed(const FileItem &item, const QString &prevName);
    void handleFileChanged(const QString &fileName);
    void reloadSession();
    void handleItemAdded(const QModelIndex &parent, int first);
    void handleItemRemoved(const QModelIndex &parent, int first);
    void updateEditors();
    void updateTextureEditor(const Texture &texture, TextureEditor &editor);
    void updateBinaryEditor(const Buffer &buffer, BinaryEditor &editor);
    void handleEvaluateTimout();
    void evaluate(EvaluationType evaluationType);
    void waitForMediaSources(EvaluationType &evaluationType);
    void handlePreparingEvaluation(bool &itemsChanged, EvaluationType &type);
    void handleEvaluated();
    void processSource();

    SessionModel &mModel;
    QItemSelectionModel *mSessionSelection;
    std::weak_ptr<InspectorState> mInspector;
    std::weak_ptr<InspectorState> mPendingInspector;
    bool mApplyingEvaluation{};
    quint64 mRevision{};
    quint64 mPendingRevision{};
    QString mSessionFileName;
    QTimer *mSessionReloadTimer{};

    QTimer *mUpdateEditorsTimer{};
    QSet<ItemId> mEditorItemsModified;
    QSet<ItemId> mOutputItems;

    QTimer *mEvaluationTimer{};
    EvaluationType mPendingEvaluationType{};
    bool mWaitingForMediaSources{};
    EvaluationMode mEvaluationMode{};
    bool mRenderSessionInvalidated{};
    QSet<ItemId> mModifiedItems;
    EvaluationType mEvaluationType{};
    bool mValidateSource{};
    QString mCurrentEditorFileName{};
    SourceType mCurrentEditorSourceType{};
    QString mProcessSourceType{};
    QTimer *mProcessSourceTimer{};
    std::unique_ptr<ProcessSource> mProcessSource;
    std::unique_ptr<RenderSessionBase> mRenderSession;
    EvaluatedProperties mEvaluatedProperties;
};
