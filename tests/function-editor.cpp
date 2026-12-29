#include "widgets/ExpressionLineEdit.h"
#include "widgets/FunctionEditor.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QFile>
#include <QLabel>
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
    editor.setSources({ { "tr", QString::fromUtf8(file.readAll()) },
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

    const auto menuFor = [](ExpressionLineEdit *field) {
        return field->parentWidget()->findChild<QToolButton *>()->menu();
    };
    const auto choice = [](QMenu *menu, const QString &name) -> QAction * {
        for (auto action : menu->actions())
            if (auto functions = action->menu())
                for (auto function : functions->actions())
                    if (function->text() == name)
                        return function;
        return nullptr;
    };
    auto rotation = fields()[1]->parentWidget();
    auto menu = menuFor(fields()[1]);
    if (!choice(menu, "my.origin") || !choice(menu, "tr.quaternion")
        || choice(menu, "tr.rotationY") || choice(menuFor(fields()[0]), "tr.quaternion"))
        fail("Filter functions by union and single parameter types");
    menu->actions().first()->trigger();
    if (fields().size() != 3 || fields()[1]->text() != "[0, f({ a: 2, b: 3 }), 0]"
        || !changes.isEmpty())
        fail("Switch to a single expression without changing the call");
    menu->actions().at(1)->trigger();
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

    choice(menu, "tr.quaternion")->trigger();
    if (fields().size() != 6 || changes.last() != QStringList{
            "tr.compose(\n"
            "  $(\"a,b\").values,\n"
            "  tr.quaternion([0, 1, 0], 0),\n"
            "  factor(1, 2))" })
        fail("Initialize only the chosen parameter from the function example");
    auto selectorForRotation = rotation->findChild<QComboBox *>();
    if (!selectorForRotation || selectorForRotation->isEditable()
        || selectorForRotation->currentText() != "tr.quaternion"
        || selectorForRotation->findText("my.origin") < 0
        || selectorForRotation->findText("tr.rotationY") >= 0)
        fail("Missing or incorrectly filtered nested function selector");
    auto axis = choice(menuFor(fields()[1]), "my.origin");
    if (!axis)
        fail("Missing vec3 function for the nested axis");
    axis->trigger();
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
    menu->actions().first()->trigger();
    if (fields()[1]->text() != "tr.quaternion(my.origin(), app.time)")
        fail("Show the nested call as a single expression");
    choice(menu, "tr.quaternion")->trigger();
    if (fields()[1]->text() != "app.time" || !changes.isEmpty())
        fail("Restoring a nested editor should preserve its arguments");

    selectorForRotation = rotation->findChild<QComboBox *>();
    const auto euler = selectorForRotation->findText("tr.quaternionFromEuler");
    if (euler < 0)
        fail("Missing Euler rotation function");
    selectorForRotation->setCurrentIndex(euler);
    Q_EMIT selectorForRotation->activated(euler);
    if (!changes.last().first().contains("tr.quaternionFromEuler(0, 0, 0)"))
        fail("Changing the nested selector should replace just that call");
    if (!menu->actions().at(1)->isVisible())
        fail("Components must remain available for a vector parameter");
    menu->actions().at(1)->trigger();
    if (fields().size() != 5 || fields()[2]->text() != "Math.max(x, y)"
        || !changes.last().first().contains("[0, Math.max(x, y), 0]"))
        fail("Restore previously edited vector components");

    editor.setValues({ "tr.compose(my.origin(), [0, 0, 0], 1)" });
    auto translation = parameters->findChildren<QToolButton *>().first();
    translation->menu()->actions().at(1)->trigger();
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
    const auto argumentAction = [](QMenu *menu, const QString &name) {
        for (auto action : menu->actions()) {
            if (action->text() == name) {
                action->trigger();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
                return;
            }
        }
        fail("Missing argument action");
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
    choice(menuFor(fields().first()), "tr.compose")->trigger();
    choice(menuFor(second), "tr.lookAt")->trigger();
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
    argumentAction(matrix->parentWidget()->findChild<QToolButton *>()->menu(), "Remove");
    if (changes.last().first() != "tr.inverse(\n  tr.multiply())" || !fields().isEmpty())
        fail("Remove the last argument and its nested fields");
    addArgument();
    if (changes.last().first() != "tr.inverse(\n  tr.multiply(\n    tr.identity()))")
        fail("Add the first argument to an empty nested product");

    select("tr.compose");
    auto positionMenu = menuFor(fields().first());
    choice(positionMenu, "tr.transformDirection")->trigger();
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
        || fields().size() != 4 || parameters->findChildren<QLabel *>().last()->text() != "rgb")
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
    if (fields().size() != 2 || menuFor(fields()[0])->actions().at(1)->isVisible())
        fail("A vector type alone should not offer components");
    auto components = menuFor(fields()[1])->actions().at(1);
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
        || !fields().first()->parentWidget()->findChild<QToolButton *>()->isHidden())
        fail("Keep fixed parameters outside the variadic controls");
    addArgument();
    if (fields().size() != 2 || !fields().last()->text().isEmpty()
        || fields().last()->parentWidget()->findChild<QToolButton *>()->isHidden()
        || changes.last().first() != "my.join(2, undefined)")
        fail("Do not reuse the fixed parameter as a rest default");
    fields().last()->setText("3");
    if (changes.last().first() != "my.join(2, 3)")
        fail("Edit a new scalar argument");
    argumentAction(menuFor(fields().last()), "Remove");
    if (changes.last().first() != "my.join(2)")
        fail("Keep the fixed argument when removing the last rest argument");
}
