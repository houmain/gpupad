#pragma once

#include "FunctionDescription.h"
#include "ItemPropertySelector.h"
#include <QFrame>
#include <QMap>

class QComboBox;
class FunctionArguments;

class FunctionEditor final : public QFrame
{
    Q_OBJECT
public:
    explicit FunctionEditor(QWidget *parent = nullptr);

    void setSources(const QMap<QString, QString> &sources, const Item *origin = nullptr);
    QString resultType() const;
    void setResultType(const QString &type);
    void setValues(const QStringList &values);
    bool hasCall() const;

Q_SIGNALS:
    void valuesChanged(const QStringList &values);

private:
    void refresh();
    void commit();

    QComboBox *mResult;
    QComboBox *mSelector;
    QMap<QString, QString> mSources;
    QMap<QString, FunctionDescription> mFunctions;
    ItemPropertySelector::Items mItems;
    FunctionArguments *mParameters;
    QStringList mValues;
    QString mResultType;
};

// A single expression with a result type supplied by the owning property.
class TypedExpressionEditor final : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QString expression READ expression WRITE setExpression USER true)
public:
    explicit TypedExpressionEditor(QWidget *parent = nullptr);

    void setContext(const QString &type, const QMap<QString, QString> &sources,
        const Item &origin);
    QString expression() const { return mExpression; }
    void setExpression(const QString &expression);

private:
    void refresh();

    QString mType;
    QString mExpression;
    QMap<QString, FunctionDescription> mFunctions;
    ItemPropertySelector::Items mItems;
};
