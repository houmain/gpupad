#pragma once

#include <QFrame>
#include <QMap>

class QComboBox;
class FunctionArguments;

struct FunctionDescription {
    struct Parameter {
        QString name;
        QStringList types;
        bool variadic{};
        bool optional{};
    };

    QString result;
    QString description;
    QList<Parameter> parameters;
    QStringList defaults;
};

class FunctionEditor final : public QFrame
{
    Q_OBJECT
public:
    explicit FunctionEditor(QWidget *parent = nullptr);

    void setSources(const QMap<QString, QString> &sources);
    QString resultType() const;
    void setResultType(const QString &type);
    void setValues(const QStringList &values);
    bool hasCall() const;

Q_SIGNALS:
    void valuesChanged(const QStringList &values);

private:
    void addFunctions(const QString &library, const QString &source);
    void refresh();
    void showCall(const QString &name, const QStringList &arguments);
    void commit();

    QComboBox *mResult;
    QComboBox *mSelector;
    QMap<QString, QString> mSources;
    QMap<QString, FunctionDescription> mFunctions;
    FunctionArguments *mParameters;
    QStringList mValues;
    QString mResultType;
};
