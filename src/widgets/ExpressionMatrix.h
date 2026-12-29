#pragma once

#include <QTableView>

class ExpressionMatrix final : public QTableView
{
    Q_OBJECT
    Q_PROPERTY(QStringList values READ values WRITE setValues USER true)
public:
    static constexpr int MaxDimension = 128;

    explicit ExpressionMatrix(QWidget *parent = nullptr);

    void setGrid(int columns, const QStringList &values);
    void setValues(const QStringList &values);
    const QStringList &values() const;

Q_SIGNALS:
    void gridChanged();

protected:
    void focusInEvent(QFocusEvent *event) override;

private:
    class Model;
    Model *mModel;
};
