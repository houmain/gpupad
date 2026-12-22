#pragma once

#include "message/MessageList.h"
#include <QModelIndex>
#include <QAction>

class QAction;
enum class SourceType;
using ScriptEnginePtr = std::shared_ptr<class ScriptEngine>;
using CustomActionPtr = std::shared_ptr<class CustomAction>;

class CustomAction final : public QAction
{
public:
    explicit CustomAction(const QString &filePath);

    bool isApplicable(SourceType sourceType) const;
    void openInEditor();
    MessageList apply(const QModelIndexList &selection);

    void applyInEngine(ScriptEngine &scriptEngine) const;

private:
    const QString mFilePath;
    QStringList mConditions;
    ScriptEnginePtr mScriptEngine;
};

class CustomActions final : public QObject
{
    Q_OBJECT
public:
    explicit CustomActions(QObject *parent = nullptr);
    ~CustomActions();

    // main thread
    void setSelection(const QModelIndexList &selection);
    bool applyAction(const QString &id);
    QList<CustomActionPtr> getActions();

    // any thread
    static bool applyActionInEngine(const QString &id,
        ScriptEngine &scriptEngine);

private:
    void actionTriggered();
    static CustomActionPtr getActionById(const QString &id);

    std::map<QString, CustomActionPtr> mActions;
    MessageList mMessages;
    QModelIndexList mSelection;
};
