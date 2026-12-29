#include "ItemPropertySelector.h"
#include "session/Item.h"
#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace {
    QString quote(const QString &name)
    {
        const auto array = QJsonDocument(QJsonArray{ name }).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(array.mid(1, array.size() - 2));
    }
}

ItemPropertySelector::Items ItemPropertySelector::inScope(const Item *origin)
{
    auto items = Items();
    auto seen = QSet<QString>();
    findItemInScope(origin, [&](const Item &item) {
        // Even an item without selectable properties can hide an earlier one.
        if (seen.contains(item.name))
            return false;
        seen.insert(item.name);

        const auto object = "$(" + quote(item.name) + ").";
        const auto add = [&](const QString &name, const QStringList &types = { "number" }) {
            items[item.name].append({ name, object + name, types });
        };
        const auto binding = castItem<Binding>(item);
        if (item.type == Item::Type::Texture
            || (binding && binding->bindingType == Binding::BindingType::Image)) {
            add("size", { "number[]", "vec2", "vec3" });
            add("width");
            add("height");
            add("depth");
            if (!binding) {
                add("layers");
                add("levels");
            }
        } else if (binding && binding->bindingType == Binding::BindingType::Uniform) {
            add("value");
            const auto result = binding->editor.value("result").toString();
            add("values", result.isEmpty() ? QStringList{} : QStringList{ result, "number[]" });
        } else if (item.type == Item::Type::Buffer) {
            add("size");
            for (const auto block : item.items) {
                const auto path = item.name + "/" + block->name;
                const auto prefix = object + "getItem(" + quote(block->name) + ").$";
                for (const auto &name : { "offset", "rowCount", "stride", "size" })
                    items[path].append({ name, prefix + name, { "number" } });
            }
        } else if (item.type == Item::Type::Block) {
            add("offset");
            add("rowCount");
            add("stride");
            add("size");
        } else if (item.type == Item::Type::Group) {
            add("iterations");
        }
        return false;
    });
    return items;
}

ItemPropertySelector::Items ItemPropertySelector::compatible(
    const Items &items, const QStringList &types)
{
    if (types.isEmpty())
        return items;
    auto result = Items();
    for (auto it = items.cbegin(); it != items.cend(); ++it) {
        for (const auto &property : it.value()) {
            for (const auto &type : types) {
                // A plain Uniform expression can produce an array of unknown shape.
                if (property.types.contains(type) || (property.types.isEmpty()
                        && type != "number" && type != "boolean" && type != "string")) {
                    result[it.key()].append(property);
                    break;
                }
            }
        }
    }
    return result;
}

ItemPropertySelector::ItemPropertySelector(const Items &items, QWidget *parent)
    : QWidget(parent)
    , mItem(new QComboBox(this))
    , mProperty(new QComboBox(this))
{
    auto layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    layout->addWidget(mItem, 3);
    layout->addWidget(mProperty, 2);
    setFocusProxy(mItem);
    for (auto combo : { mItem, mProperty })
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    mItem->setAccessibleName(tr("Item"));
    mProperty->setAccessibleName(tr("Property"));
    setItems(items);
    connect(mItem, &QComboBox::activated, this, [this] {
        selectItem(mProperty->currentText());
        Q_EMIT expressionChanged(mProperty->currentData().toString());
    });
    connect(mProperty, &QComboBox::activated, this, [this] {
        Q_EMIT expressionChanged(mProperty->currentData().toString());
    });
}

void ItemPropertySelector::setItems(const Items &items)
{
    if (mItems == items && !items.isEmpty())
        return;
    mItems = items;
    mItem->clear();
    mItem->setPlaceholderText(items.isEmpty() ? tr("No items in scope") : tr("Select an item"));
    mItem->setEnabled(!items.isEmpty());
    mItem->addItems(items.keys());
    clearSelection();
}

void ItemPropertySelector::selectItem(const QString &property)
{
    mProperty->clear();
    const auto properties = mItems.value(mItem->currentText());
    for (const auto &entry : properties)
        mProperty->addItem(entry.name, entry.expression);
    mProperty->setCurrentText(property);
    mProperty->setEnabled(true);
}

bool ItemPropertySelector::setExpression(const QString &expression)
{
    // Match direct references only. Never evaluate arbitrary JavaScript here.
    static const auto singleQuoted = QRegularExpression(R"(\(\s*'([^'\\]*)'\s*\))");
    auto text = expression.trimmed();
    if (text.startsWith("$('"))
        text.replace(singleQuoted, "(\"\\1\")");
    if (mProperty->currentIndex() >= 0 && mProperty->currentData() == text)
        return true;
    for (auto it = mItems.cbegin(); it != mItems.cend(); ++it) {
        for (const auto &entry : it.value()) {
            if (entry.expression == text) {
                mItem->setCurrentText(it.key());
                selectItem(entry.name);
                return true;
            }
        }
    }
    clearSelection();
    return false;
}

void ItemPropertySelector::clearSelection()
{
    mItem->setCurrentIndex(-1);
    mProperty->clear();
    mProperty->setEnabled(false);
}
