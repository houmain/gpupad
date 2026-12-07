#pragma once

#include <QByteArray>
#include <QString>

bool extractZipArchive(const QByteArray &data,
    const QString &destinationDirectory, QString *rootDirectory,
    QString *error = nullptr);
