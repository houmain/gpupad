#pragma once

#include <QTableView>

class ExpressionMatrix final : public QTableView
{
    Q_OBJECT
public:
    static constexpr int MaxDimension = 128;

    explicit ExpressionMatrix(QWidget *parent = nullptr);

    void setGrid(int columns, const QStringList &values);

Q_SIGNALS:
    void valuesEdited(const QStringList &values);

protected:
    void focusInEvent(QFocusEvent *event) override;

private:
    class Model;
    Model *mModel;
};
