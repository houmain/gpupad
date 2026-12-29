#pragma once

#include <QWidget>

// QDataWidgetMapper needs separate widgets for editor settings and values.
// The panel holds the authored expressions shared by all Uniform editors.
class UniformEditor final : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QStringList values MEMBER values NOTIFY valuesChanged USER true)
public:
    using QWidget::QWidget;
    QStringList values;

Q_SIGNALS:
    void valuesChanged();
};
