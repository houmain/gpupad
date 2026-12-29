#pragma once

#include <QMap>
#include <QStringList>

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

    static QMap<QString, FunctionDescription> fromSources(const QMap<QString, QString> &sources);
    static bool splitCall(const QString &source, QString &name, QStringList &arguments);
    static QStringList arrayComponents(const QString &expression);
};
