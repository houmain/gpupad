#include "session/Item.h"
#include "widgets/ExpressionLineEdit.h"
#include "widgets/FunctionEditor.h"
#include "widgets/UniformEditor.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDataWidgetMapper>
#include <QEvent>
#include <QStandardItemModel>
#include <QFile>
#include <QFormLayout>
#include <QMenu>
#include <QToolButton>
#include <cstdio>
#include <cstdlib>

static void fail(const char *message)
{
    std::fprintf(stderr, "%s\n", message);
    std::exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!file.open(QFile::ReadOnly))
        fail("Missing transform library");

    auto editor = FunctionEditor();
    const auto combos = editor.findChildren<QComboBox *>();
    auto result = combos.at(0);
    auto selector = combos.at(1);
    if (selector->isEditable())
        fail("The function selector should only allow listed functions");
    const auto filter = [&](const QString &type) {
        const auto index = result->findText(type);
        if (index < 0)
            fail("Missing result type");
        result->setCurrentIndex(index);
        Q_EMIT result->activated(index);
    };
    auto changes = QList<QStringList>();
    QObject::connect(&editor, &FunctionEditor::valuesChanged,
        [&](const QStringList &values) {
            changes.append(values);
            // The model sends the new value back while an edit is in progress.
            editor.setValues(values);
        });
    const auto fields = [&] { return editor.findChildren<ExpressionLineEdit *>(); };
    const auto select = [&](const QString &name) {
        const auto index = selector->findText(name);
        if (index < 0)
            fail("Missing function");
        selector->setCurrentIndex(index);
        Q_EMIT selector->activated(index);
    };
    const auto transform = QString::fromUtf8(file.readAll());
    const auto functions = FunctionDescription::fromSources({ { "tr", transform } });
    const auto productDefaults = functions.value("tr.multiply");
    if (productDefaults.defaults != QStringList{ "tr.identity()", "tr.identity()" }
        || productDefaults.parameters.size() != 1 || !productDefaults.parameters.first().variadic)
        fail("Parse and qualify variadic examples independently of the editor");
    editor.setSources({ { "tr", transform },
        { "my", R"JS(
/**
 * Make a color.
 * @param {number} intensity
 * @param {number[]} [rgb]
 * @returns {color}
 * @example color(0.5, [1, 0, 0])
 */
/** @typedef {number[]} color */
/** @typedef {number[]} unused */
/** @example noResult() */
/** @returns {ignored} */
/** @returns {vec3} @example origin() */
function color(intensity, rgb) { throw new Error("never execute") }
)JS" } });
    if (result->count() != 5 || result->currentIndex() != -1
        || selector->isEnabled() || selector->count())
        fail("Select a documented result type first");
    filter("vec3");
    if (selector->count() != 3 || selector->findText("my.origin") < 0
        || selector->findText("tr.transformPoint") < 0
        || selector->findText("tr.identity") >= 0)
        fail("Filter functions across libraries");
    filter("quat");
    if (selector->count() != 4 || selector->findText("tr.slerp") < 0)
        fail("Quaternion functions");
    filter("mat3");
    if (selector->count() != 1 || selector->itemText(0) != "tr.normalMatrix")
        fail("Normal matrix");
    editor.setResultType({});

    const auto source = QStringLiteral(
        "tr.compose(\n  $(\"a,b\").values, [0, f({ a: 2, b: 3 }), 0], Math.PI / 4\n)");
    editor.setValues({ source });
    if (!changes.isEmpty() || selector->currentText() != "tr.compose"
        || fields().size() != 5 || fields()[2]->text() != "f({ a: 2, b: 3 })")
        fail("Failed to recover the authored arguments");
    if (editor.resultType() != "mat4" || selector->count() != 17)
        fail("Infer the result from an existing call");
    filter("color");
    if (editor.hasCall() || !fields().isEmpty() || !changes.isEmpty()
        || selector->count() != 1 || selector->currentIndex() != -1)
        fail("A different filter must preserve the expression");
    filter("mat4");
    if (!editor.hasCall() || fields().size() != 5 || !changes.isEmpty())
        fail("Recover the original call");
    auto parameters = fields().first()->parentWidget()->parentWidget();
    if (editor.frameShape() == QFrame::NoFrame || parameters->isHidden()
        || parameters->findChildren<ExpressionLineEdit *>().size() != 5)
        fail("Expected the parameters inside the function editor");

    const auto buttonFor = [](QWidget *input) {
        auto field = input->parentWidget();
        auto form = static_cast<QFormLayout *>(field->parentWidget()->layout());
        return qobject_cast<QToolButton *>(form->labelForField(field));
    };
    const auto menuFor = [&](QWidget *input) { return buttonFor(input)->menu(); };
    const auto mode = [](QMenu *menu, const QString &name) -> QAction * {
        for (auto action : menu->actions()) {
            if (action->text() == name) {
                if (action->menu())
                    fail("Parameter modes must not open a submenu");
                return action;
            }
        }
        fail("Missing argument action");
        return nullptr;
    };
    const auto checkMode = [](QMenu *menu, const QString &name) {
        auto checked = QStringList();
        for (auto action : menu->actions())
            if (action->isChecked())
                checked.append(action->text());
        if (checked != QStringList{ name })
            fail("Mark only the active argument source");
    };
    const auto argumentAction = [&](QMenu *menu, const QString &name) {
        auto action = mode(menu, name);
        if (!action->isVisible())
            fail("Hidden argument action");
        action->trigger();
        if (name != "Insert before" && name != "Remove")
            checkMode(menu, name);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    };
    const auto activate = [](QComboBox *combo, const QString &text) {
        const auto index = combo->findText(text);
        if (index < 0)
            fail("Missing dropdown entry");
        combo->setCurrentIndex(index);
        Q_EMIT combo->activated(index);
    };
    const auto functionSelector = [&](QMenu *menu) {
        argumentAction(menu, "Function");
        auto button = menu->parentWidget();
        auto form = static_cast<QFormLayout *>(button->parentWidget()->layout());
        int row;
        QFormLayout::ItemRole role;
        form->getWidgetPosition(button, &row, &role);
        auto field = form->itemAt(row, QFormLayout::FieldRole)->widget();
        auto combo = field->findChild<QComboBox *>(Qt::FindDirectChildrenOnly);
        if (!combo || combo->isEditable())
            fail("Expected a non-editable function dropdown");
        return combo;
    };
    auto translationMenu = menuFor(fields()[0]);
    checkMode(translationMenu, "Expression");
    auto translations = functionSelector(translationMenu);
    if (translations->currentIndex() != -1 || translations->findText("my.origin") < 0
        || translations->findText("tr.quaternion") >= 0 || !changes.isEmpty())
        fail("Offer only compatible functions without choosing one");
    argumentAction(translationMenu, "Expression");
    if (fields()[0]->text() != "$(\"a,b\").values" || !changes.isEmpty())
        fail("Cancelling function selection must preserve the expression");

    auto menu = menuFor(fields()[1]);
    argumentAction(menu, "Expression");
    if (fields().size() != 3 || fields()[1]->text() != "[0, f({ a: 2, b: 3 }), 0]"
        || !changes.isEmpty())
        fail("Switch to a single expression without changing the call");
    argumentAction(menu, "Values");
    if (fields().size() != 5 || !changes.isEmpty())
        fail("Restore the component fields without changing the call");
    auto scale = fields().last();
    scale->setText("factor(");
    if (fields().last() != scale)
        fail("Lost the active editor while typing");
    scale->setText("factor(1, 2)");
    if (changes.last() != QStringList{
            "tr.compose($(\"a,b\").values, [0, f({ a: 2, b: 3 }), 0], factor(1, 2))" })
        fail("Editing one argument changed another");

    auto middle = fields()[2];
    middle->setText("Math.max(");
    if (fields()[2] != middle)
        fail("Lost the component editor while typing");
    middle->setText("Math.max(x, y)");
    if (changes.last() != QStringList{
            "tr.compose($(\"a,b\").values, [0, Math.max(x, y), 0], factor(1, 2))" })
        fail("Editing a component changed another argument");

    changes.clear();
    auto selectorForRotation = functionSelector(menu);
    if (selectorForRotation->currentIndex() != -1 || !changes.isEmpty()
        || selectorForRotation->findText("my.origin") < 0
        || selectorForRotation->findText("tr.rotationY") >= 0)
        fail("Filter the dropdown by the parameter's union type");
    activate(selectorForRotation, "tr.quaternion");
    if (selectorForRotation->toolTip().isEmpty()
        || selectorForRotation->toolTip() != functions.value("tr.quaternion").description)
        fail("Use the documented description for a nested selection");
    if (fields().size() != 6 || changes.last() != QStringList{
            "tr.compose(\n"
            "  $(\"a,b\").values,\n"
            "  tr.quaternion([0, 1, 0], 0),\n"
            "  factor(1, 2))" })
        fail("Initialize only the chosen parameter from the function example");
    activate(functionSelector(menuFor(fields()[1])), "my.origin");
    if (fields().size() != 3)
        fail("A nested zero-argument call should have no fields");
    fields()[1]->setText("app.time");
    const auto nested = QStringLiteral(
        "tr.compose(\n"
        "  $(\"a,b\").values,\n"
        "  tr.quaternion(\n"
        "    my.origin(),\n"
        "    app.time),\n"
        "  factor(1, 2))");
    if (changes.last() != QStringList{ nested })
        fail("Propagate a nested edit to the binding");
    changes.clear();
    argumentAction(menu, "Expression");
    if (fields()[1]->text() != "tr.quaternion(my.origin(), app.time)")
        fail("Show the nested call as a single expression");
    selectorForRotation = functionSelector(menu);
    if (selectorForRotation->currentText() != "tr.quaternion"
        || fields()[1]->text() != "app.time" || !changes.isEmpty())
        fail("Restoring a nested editor should preserve its arguments");
    activate(selectorForRotation, "tr.quaternion");
    if (!changes.isEmpty() || fields()[1]->text() != "app.time")
        fail("Selecting the current function must preserve edited arguments");
    activate(selectorForRotation, "tr.quaternionFromEuler");
    if (!changes.last().first().contains("tr.quaternionFromEuler(0, 0, 0)"))
        fail("Changing the nested selector should replace just that call");
    if (!mode(menu, "Values")->isVisible())
        fail("Values must remain available for a vector parameter");
    argumentAction(menu, "Values");
    if (fields().size() != 5 || fields()[2]->text() != "Math.max(x, y)"
        || !changes.last().first().contains("[0, Math.max(x, y), 0]"))
        fail("Restore previously edited vector components");

    editor.setValues({ "tr.compose(my.origin(), [0, 0, 0], 1)" });
    auto translation = parameters->findChildren<QToolButton *>().first();
    checkMode(translation->menu(), "Function");
    argumentAction(translation->menu(), "Values");
    if (!changes.last().first().startsWith("tr.compose([0, 0, 0], "))
        fail("Use the example vector if no previous components exist");

    const auto addArgument = [&] {
        for (auto button : parameters->findChildren<QToolButton *>()) {
            if (button->text() == "+") {
                button->click();
                return;
            }
        }
        fail("Missing add argument button");
    };
    select("tr.multiply");
    if (!fields().isEmpty()
        || changes.last().first() != "tr.multiply(\n  tr.identity(),\n  tr.identity())")
        fail("Qualify matrix defaults with the library alias");
    addArgument();
    if (changes.last().first()
        != "tr.multiply(\n  tr.identity(),\n  tr.identity(),\n  tr.identity())")
        fail("Append a matrix using the example and library alias");

    editor.setValues({ "tr.multiply(a, b)" });
    auto second = fields().last();
    activate(functionSelector(menuFor(fields().first())), "tr.compose");
    activate(functionSelector(menuFor(second)), "tr.lookAt");
    const auto product = QStringLiteral(
        "tr.multiply(\n"
        "  tr.compose([0, 0, 0], [0, 0, 0], [1, 1, 1]),\n"
        "  tr.lookAt([0, 0, 5], [0, 0, 0], [0, 1, 0]))");
    if (changes.last().first() != product)
        fail("Indent nested calls and keep their array arguments inline");
    editor.setValues({ "tr.multiply()" });
    editor.setValues({ product });
    if (fields().size() != 18)
        fail("Recover the nested editors from the generated expression");
    fields().first()->setText("x");
    if (changes.last().first() != QString(product).replace("compose([0", "compose([x"))
        fail("Preserve indentation when editing a component");

    editor.setValues({ "tr.multiply(view, model)" });
    auto model = fields().last();
    argumentAction(menuFor(model), "Insert before");
    if (changes.last().first() != "tr.multiply(\n  view,\n  tr.identity(),\n  model)")
        fail("Insert a matrix at the requested position");
    if (buttonFor(model)->text() != "matrices 3")
        fail("Renumber the parameter buttons after inserting an argument");
    model->setText("world");
    if (changes.last().first() != "tr.multiply(\n  view,\n  tr.identity(),\n  world)")
        fail("Keep the following editor connected after insertion");
    argumentAction(menuFor(fields().first()), "Remove");
    if (changes.last().first() != "tr.multiply(\n  tr.identity(),\n  world)")
        fail("Remove only the selected matrix");
    argumentAction(menuFor(model), "Remove");
    if (changes.last().first() != "tr.multiply(\n  tr.identity())" || !fields().isEmpty())
        fail("Allow fewer arguments than in the example");

    changes.clear();
    editor.setValues({ "tr.inverse(tr.multiply(tr.rotationY(1)))" });
    if (fields().size() != 1 || !changes.isEmpty())
        fail("Opening a nested product must preserve its argument count");
    auto matrix = parameters->findChildren<QComboBox *>().last();
    argumentAction(menuFor(matrix), "Remove");
    if (changes.last().first() != "tr.inverse(\n  tr.multiply())" || !fields().isEmpty())
        fail("Remove the last argument and its nested fields");
    addArgument();
    if (changes.last().first() != "tr.inverse(\n  tr.multiply(\n    tr.identity()))")
        fail("Add the first argument to an empty nested product");

    select("tr.compose");
    auto positionMenu = menuFor(fields().first());
    activate(functionSelector(positionMenu), "tr.transformDirection");
    if (!changes.last().first().contains(
            "tr.transformDirection(\n    tr.identity(),\n    [0, 0, -1])"))
        fail("Qualify a nested matrix default");
    changes.clear();
    editor.setValues({ "tr.multiply(tr.identity(), tr.rotationY(1), tr.translation(1, 2, 3))" });
    if (fields().size() != 4 || fields().first()->text() != "1" || !changes.isEmpty())
        fail("Apply the rest parameter type to every existing argument");
    editor.setValues({ "tr.compose(tr.identity(), tr.rotationY(0), 1)" });
    if (fields().size() != 3 || fields()[1]->text() != "tr.rotationY(0)")
        fail("Incompatible calls should remain editable as expressions");

    editor.setValues({ "tr.compose([1, 2], [1, 2, 3, 4], 1)" });
    if (fields().size() != 7)
        fail("Two and four component literals");
    editor.setValues({ "tr.compose([1, 2, 3, 4, 5], [[1, 2], [3, 4]], [...v, 1])" });
    if (fields().size() != 3)
        fail("Long, nested and spread arrays should stay expressions");

    filter("color");
    select("my.color");
    if (changes.last() != QStringList{ "my.color(0.5, [1, 0, 0])" }
        || fields().size() != 4 || buttonFor(fields().last())->text() != "rgb")
        fail("Custom function defaults or parameter labels");
    editor.setValues({ "my.color(0.25)" });
    fields()[0]->setText("0.125");
    if (changes.last() != QStringList{ "my.color(0.125)" })
        fail("Unexpected optional argument");
    fields()[1]->setText("[0, 0, 1]");
    fields()[1]->clear();
    if (changes.last() != QStringList{ "my.color(0.125)" })
        fail("Clearing the optional argument");
    editor.setResultType("mat4");
    editor.setValues({ "tr.compose()" });
    fields()[1]->setText("[0, app.time, 0]");
    if (changes.last() != QStringList{ "tr.compose(undefined, [0, app.time, 0])" })
        fail("Omitting a leading argument");
    select("tr.identity");
    if (!parameters->isHidden() || !fields().isEmpty()
        || changes.last() != QStringList{ "tr.identity()" })
        fail("Call without arguments");

    editor.setSources({});
    if (editor.hasCall() || result->isEnabled() || selector->count()
        || editor.resultType() != "mat4")
        fail("Preserve the expected type if a library is unavailable");
    editor.setSources({ { "tr", "/** @returns {mat4} @example identity() */" } });
    if (!editor.hasCall() || selector->currentText() != "tr.identity")
        fail("Restore a previously unavailable function");

    changes.clear();
    for (const auto &value : { "unknown(1)", "tr.rotationY(1) + f(2)",
             "tr.compose([1, 2)", "tr.identity() * tr.identity()" }) {
        editor.setValues({ value });
        if (editor.hasCall())
            fail("Unrecognized expression matched a function");
    }
    editor.setValues({ "tr.identity()", "42" });
    if (editor.hasCall() || !changes.isEmpty())
        fail("Selection rewrote the expression grid");

    editor.setResultType({});
    editor.setSources({ { "my", R"JS(
/**
 * @param {vec3} position
 * @param {color} tint
 * @returns {color}
 * @example shade(origin(), [1, 0, 0, 1])
 */
/**
 * @param {number} first
 * @param {...number} rest
 * @returns {string}
 * @example join(1)
 */
)JS" } });
    editor.setValues({ "my.shade(position, tint)" });
    if (fields().size() != 2 || mode(menuFor(fields()[0]), "Values")->isVisible())
        fail("A vector type alone should not offer components");
    auto components = mode(menuFor(fields()[1]), "Values");
    if (!components->isVisible())
        fail("A custom type can offer components through its example");
    components->trigger();
    if (fields().size() != 5 || changes.last().first() != "my.shade(position, [1, 0, 0, 1])")
        fail("Restore the example array for a custom type");
    editor.setValues({ "my.shade([x, y], [r, g, b])" });
    if (fields().size() != 5 || fields()[2]->text() != "r")
        fail("Authored arrays determine component counts regardless of type or example");

    editor.setValues({ "my.join(2)" });
    if (fields().size() != 1
        || buttonFor(fields().first())->isEnabled())
        fail("Keep fixed parameters outside the variadic controls");
    addArgument();
    if (fields().size() != 2 || !fields().last()->text().isEmpty()
        || !buttonFor(fields().last())->isEnabled() || buttonFor(fields().last())->text() != "rest 1"
        || changes.last().first() != "my.join(2, undefined)")
        fail("Do not reuse the fixed parameter as a rest default");
    fields().last()->setText("3");
    if (changes.last().first() != "my.join(2, 3)")
        fail("Edit a new scalar argument");
    argumentAction(menuFor(fields().last()), "Remove");
    if (changes.last().first() != "my.join(2)")
        fail("Keep the fixed argument when removing the last rest argument");

    // Reproduce scoped $ lookup, including names hidden by non-selectable items.
    auto root = Session();
    const auto append = [](Item &parent, auto &child, const QString &name) {
        child.type = getItemType<std::decay_t<decltype(child)>>();
        child.name = name;
        child.parent = &parent;
        parent.items.append(&child);
    };
    auto color = Texture();
    auto old = Texture();
    auto group = Group();
    auto hidden = Texture();
    auto buffer = Buffer();
    auto block = Block();
    auto inlineGroup = Group();
    auto image = Binding();
    auto view = Binding();
    auto current = Binding();
    auto later = Texture();
    auto shadow = Sampler();
    auto inner = Group();
    auto unknown = Binding();
    append(root, color, "Color");
    append(root, old, "Old");
    append(root, group, "Pass");
    append(group, hidden, "Hidden");
    append(root, buffer, "Mesh");
    append(buffer, block, "Vertices");
    append(root, inlineGroup, "Shared");
    inlineGroup.inlineScope = true;
    append(inlineGroup, image, "Image");
    image.bindingType = Binding::BindingType::Image;
    append(root, inner, "Inner");
    append(inner, shadow, "Old");
    append(inner, view, "View");
    view.editor = { { "type", "Function" }, { "result", "mat4" } };
    append(inner, unknown, "Unknown");
    append(inner, current, "Current");
    append(inner, later, "Later");

    const auto items = ItemPropertySelector::inScope(&current);
    if (!items.contains("Image") || !items.contains("Color") || items.contains("Old")
        || items.contains("Current") || items.contains("Hidden") || items.contains("Later"))
        fail("Match the names reachable by $ from the edited binding");
    const auto scalar = ItemPropertySelector::compatible(items, { "number" });
    if (scalar.value("Color").size() != 5 || scalar.value("Image").size() != 3
        || scalar.value("Unknown").size() != 1 || scalar.value("Pass").first().name != "iterations"
        || scalar.value("Mesh/Vertices").size() != 4)
        fail("Filter scalar item properties");
    if (ItemPropertySelector::compatible(items, { "vec3" }).contains("View")
        || !ItemPropertySelector::compatible(items, { "vec2" }).contains("Color"))
        fail("Filter typed uniforms and texture sizes");

    auto panel = UniformEditor();
    auto modelValues = QStandardItemModel(2, 1);
    auto valuesMapper = QDataWidgetMapper();
    valuesMapper.setModel(&modelValues);
    valuesMapper.addMapping(&panel, 0);
    modelValues.setData(modelValues.index(0, 0), QStringList{ "1", "2 * 3" });
    modelValues.setData(modelValues.index(1, 0), QStringList{ "tr.identity()" });
    auto updates = 0;
    QObject::connect(&panel, &UniformEditor::valuesChanged, [&] { ++updates; });
    valuesMapper.toFirst();
    if (panel.values != QStringList{ "1", "2 * 3" } || updates != 1)
        fail("Read the entire authored list without a grid");
    panel.values = { "$(\"Color\").size" };
    if (!valuesMapper.submit() || modelValues.index(0, 0).data().toStringList() != panel.values
        || updates != 1)
        fail("Submitting a property must not refresh the active editor");
    valuesMapper.toNext();
    if (panel.values != QStringList{ "tr.identity()" } || updates != 2)
        fail("Refresh the active editor on selection change");

    auto picker = ItemPropertySelector(items);
    const auto controls = picker.findChildren<QComboBox *>();
    auto selected = QStringList();
    QObject::connect(&picker, &ItemPropertySelector::expressionChanged,
        [&](const QString &expression) { selected.append(expression); });
    if (!picker.setExpression("$('Color').size") || controls[1]->currentText() != "size"
        || picker.setExpression("1 + 2") || controls[0]->currentIndex() != -1
        || controls[1]->isEnabled() || !selected.isEmpty())
        fail("Clear a previous property selection without editing the binding");
    activate(controls[0], "Color");
    activate(controls[1], "height");
    if (selected != QStringList{ "$(\"Color\").size", "$(\"Color\").height" })
        fail("Use a standalone selector for the whole Uniform");
    picker.setItems(ItemPropertySelector::inScope(&color));
    if (controls[0]->count() || controls[1]->isEnabled() || selected.size() != 2)
        fail("Discard stale properties when switching to an empty scope");
    picker.setItems(items);
    if (!picker.setExpression(selected.last()) || controls[1]->currentText() != "height"
        || selected.size() != 2)
        fail("Restore a selected property without rewriting it");

    const auto reference = [&] {
        auto selectors = editor.findChildren<ItemPropertySelector *>();
        if (selectors.size() != 1)
            fail("Expected one item property selector");
        return selectors.first()->findChildren<QComboBox *>();
    };
    changes.clear();
    editor.setSources({ { "tr", transform } }, &current);
    editor.setValues({ "tr.compose([1, 2, 3], [0, 0, 0], 1)" });
    auto modes = menuFor(fields().first());
    checkMode(modes, "Values");
    auto labels = QStringList();
    for (auto action : modes->actions())
        if (action->isVisible())
            labels.append(action->text());
    if (labels != QStringList{ "Values", "Property", "Function", "Expression" })
        fail("Unexpected parameter mode order");
    if (buttonFor(fields().first())->text() != "translation")
        fail("Use the parameter name as the source button in the label column");
    editor.setValues({ "tr.perspective(1, $('Color').size, 0.1, 100)" });
    auto boxes = reference();
    checkMode(menuFor(boxes[0]->parentWidget()), "Property");
    if (boxes[0]->currentText() != "Color" || boxes[1]->currentText() != "size"
        || boxes[1]->count() != 6 || !changes.isEmpty())
        fail("Recover a reference using a union parameter without rewriting it");
    activate(boxes[0], "Image");
    if (changes.last().first() != "tr.perspective(1, $(\"Image\").size, 0.1, 100)"
        || boxes[1]->findText("levels") >= 0)
        fail("Preserve a compatible property across items");
    activate(boxes[1], "width");
    if (changes.last().first() != "tr.perspective(1, $(\"Image\").width, 0.1, 100)")
        fail("Change the property of an existing reference");

    editor.setValues({ "tr.multiply(tr.identity(), matrix)" });
    changes.clear();
    auto matrixMenu = menuFor(fields().first());
    argumentAction(matrixMenu, "Property");
    boxes = reference();
    if (!changes.isEmpty() || boxes[0]->currentIndex() != -1 || boxes[1]->isEnabled()
        || boxes[0]->findText("Color") >= 0 || boxes[0]->findText("Unknown") < 0)
        fail("Keep the authored expression until a compatible item is chosen");
    activate(boxes[0], "View");
    if (changes.last().first() != "tr.multiply(\n  tr.identity(),\n  $(\"View\").values)")
        fail("Select a matrix reference for a rest argument");
    changes.clear();
    if (functionSelector(matrixMenu)->currentIndex() != -1)
        fail("An item reference must not preselect a function");
    argumentAction(matrixMenu, "Property");
    if (reference()[0]->currentText() != "View" || !changes.isEmpty())
        fail("Restore the item when leaving Function without choosing a function");
    argumentAction(matrixMenu, "Expression");
    if (fields().first()->text() != "$(\"View\").values")
        fail("Recover the plain expression");
    activate(functionSelector(matrixMenu), "tr.rotationX");
    argumentAction(menuFor(fields().first()), "Property");
    activate(reference()[0], "Mesh/Vertices");
    activate(reference()[1], "rowCount");
    const auto withBlock = QStringLiteral(
        "tr.multiply(\n  tr.identity(),\n  tr.rotationX($(\"Mesh\").getItem(\"Vertices\").$rowCount))");
    if (changes.last().first() != withBlock)
        fail("Access a Block through its Buffer in a nested function");
    editor.setValues({ "tr.rotationX($(\"Later\").width + 1)" });
    if (fields().first()->text() != "$(\"Later\").width + 1")
        fail("Leave arbitrary expressions in the text editor");
    editor.setValues({ withBlock });
    if (reference()[1]->currentText() != "rowCount")
        fail("Reopen a nested Block reference");
    changes.clear();
    editor.setSources({ { "tr", transform } }, &old);
    if (!editor.findChildren<ItemPropertySelector *>().isEmpty() || !changes.isEmpty()
        || fields().first()->text() != "$(\"Mesh\").getItem(\"Vertices\").$rowCount")
        fail("Recheck scope when changing bindings without rewriting the expression");

    // Instance properties map a single string and supply mat4 as the expected type.
    auto scene = AccelerationStructure();
    auto instance = Instance();
    append(inner, scene, "Scene");
    append(scene, instance, "Triangle");
    auto transformEditor = TypedExpressionEditor();
    transformEditor.setContext("mat4", { { "tr", transform } }, instance);
    const auto singleFields = [&] {
        return transformEditor.findChildren<ExpressionLineEdit *>();
    };
    auto modelData = QStandardItemModel(2, 1);
    const auto firstRow = modelData.index(0, 0);
    const auto secondRow = modelData.index(1, 0);
    modelData.setData(firstRow, QString());
    const auto authored = QStringLiteral("tr.multiply( tr.translation(1, 2, 3), tr.identity() )");
    modelData.setData(secondRow, authored);
    auto mapper = QDataWidgetMapper();
    mapper.setModel(&modelData);
    mapper.addMapping(&transformEditor, 0);
    mapper.toFirst();
    if (singleFields().size() != 1 || !singleFields().first()->text().isEmpty()
        || !transformEditor.findChildren<QComboBox *>().isEmpty())
        fail("An empty transform must remain an empty expression");
    auto transformMenu = menuFor(singleFields().first());
    auto transforms = functionSelector(transformMenu);
    if (transforms->currentIndex() != -1 || transforms->findText("tr.quaternion") >= 0
        || transforms->findText("tr.normalMatrix") >= 0)
        fail("Only mat4 functions should be offered for Instance transforms");
    if (!mapper.submit() || !firstRow.data().toString().isEmpty())
        fail("Entering Function mode must leave an empty transform unchanged");
    activate(transforms, "tr.translation");
    if (singleFields().size() != 3 || transformEditor.findChildren<QComboBox *>().size() != 1)
        fail("Edit a translation without a separate result type selector");
    auto x = singleFields().first();
    x->setText("-0.65");
    if (!mapper.submit() || firstRow.data() != "tr.translation(-0.65, 0, 0)"
        || singleFields().first() != x)
        fail("Submit the transform without replacing the active editor");
    argumentAction(transformMenu, "Expression");
    singleFields().first()->clear();
    if (!mapper.submit() || !firstRow.data().toString().isEmpty())
        fail("Clear the transform to restore the identity");
    mapper.toNext();
    if (singleFields().size() != 3 || !mapper.submit() || secondRow.data() != authored)
        fail("Opening a nested transform must preserve the authored expression");
    singleFields().last()->setText("app.time");
    if (!mapper.submit() || secondRow.data() !=
        "tr.multiply(\n  tr.translation(1, 2, app.time),\n  tr.identity())")
        fail("Serialize nested Instance transforms with indentation");
    mapper.toFirst();
    argumentAction(menuFor(singleFields().first()), "Property");
    auto property = transformEditor.findChild<ItemPropertySelector *>();
    if (!property)
        fail("Missing item selector for Instance transforms");
    activate(property->findChild<QComboBox *>(), "View");
    if (!mapper.submit() || firstRow.data() != "$(\"View\").values")
        fail("Select a scoped matrix binding as the entire Instance transform");
    mapper.toNext();
    transformEditor.setContext("mat4", {}, instance);
    if (singleFields().size() != 1 || singleFields().first()->text() != secondRow.data().toString())
        fail("Keep the full transform editable when its library is unavailable");
}
