#pragma once

#include <QMap>
#include <QWidget>

class QComboBox;
struct Item;

struct ItemProperty {
    QString name;
    QString expression;
    QStringList types;

    bool operator==(const ItemProperty &) const = default;
};

class ItemPropertySelector final : public QWidget
{
    Q_OBJECT
public:
    using Items = QMap<QString, QList<ItemProperty>>;

    static Items inScope(const Item *origin);
    static Items compatible(const Items &items, const QStringList &types);

    explicit ItemPropertySelector(const Items &items, QWidget *parent = nullptr);
    void setItems(const Items &items);
    bool setExpression(const QString &expression);

Q_SIGNALS:
    void expressionChanged(const QString &expression);

private:
    void clearSelection();
    void selectItem(const QString &property);

    Items mItems;
    QComboBox *mItem;
    QComboBox *mProperty;
};
