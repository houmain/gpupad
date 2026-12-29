#include "FunctionEditor.h"
#include "ExpressionLineEdit.h"
#include <QActionGroup>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QToolButton>

using FunctionMap = QMap<QString, FunctionDescription>;

static QStringList functionNames(const FunctionMap &functions, const QStringList &types)
{
    auto names = QStringList();
    for (auto it = functions.cbegin(); it != functions.cend(); ++it)
        if (types.contains(it->result))
            names.append(it.key());
    return names;
}

class FunctionParameterEditor;

class FunctionArguments final : public QWidget
{
    Q_OBJECT
public:
    FunctionArguments(const FunctionMap &functions, const ItemPropertySelector::Items &items,
        QWidget *parent, bool nested = false)
        : QWidget(parent)
        , mFunctions(functions)
        , mItems(items)
        , mLayout(new QFormLayout(this))
    {
        mLayout->setContentsMargins(nested ? 14 : 0, 0, 0, 0);
        mLayout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        mLayout->setSpacing(3);
        mLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        hide();
    }

    const QString &name() const { return mName; }
    void initSelector(QComboBox *selector);
    void showCall(QComboBox *selector, const QStringList &choices, const QString &name,
        const QStringList &arguments);
    void setCall(const QString &name, const QStringList &arguments);
    QString expression(const QString &lineBreak = {}) const;

Q_SIGNALS:
    void expressionChanged();

private:
    void paintEvent(QPaintEvent *) override
    {
        if (mLayout->contentsMargins().left()) {
            auto painter = QPainter(this);
            painter.setPen(palette().color(QPalette::Mid));
            painter.setOpacity(0.5);
            painter.drawLine(5, 0, 5, height());
        }
    }

    QString restDefault() const;
    void insertField(int index, const QString &value);
    void addArgument(int index);
    void removeArgument(int index);
    void numberArguments(int first);

    const FunctionMap &mFunctions;
    const ItemPropertySelector::Items &mItems;
    QFormLayout *mLayout;
    QString mName;
    FunctionDescription mFunction;
    QList<FunctionParameterEditor *> mFields;
    int mRestIndex = -1;
};

class FunctionParameterEditor final : public QWidget
{
    Q_OBJECT
public:
    FunctionParameterEditor(const FunctionMap &functions, const ItemPropertySelector::Items &items,
        const FunctionDescription::Parameter &parameter, const QString &example,
        const QString &expression, QWidget *parent)
        : QWidget(parent)
        , mExpression(expression)
        , mParts(FunctionDescription::arrayComponents(expression))
        , mOptional(parameter.optional)
        , mItems(ItemPropertySelector::compatible(items, parameter.types))
        , mChoices(functionNames(functions, parameter.types))
        , mLayout(new QHBoxLayout(this))
        , mButton(new QToolButton(parent))
    {
        const auto split = !mParts.isEmpty();
        if (!split)
            mParts = FunctionDescription::arrayComponents(example);

        mLayout->setContentsMargins(0, 0, 0, 0);
        mLayout->setSpacing(3);
        mButton->setText(parameter.name.isEmpty() ? QStringLiteral("...") : parameter.name);
        mButton->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        mButton->setToolTip(tr("Parameter editor"));
        mButton->setStyleSheet("QToolButton::menu-indicator { image: none; }");
        mButton->setPopupMode(QToolButton::InstantPopup);
        auto menu = new QMenu(mButton);
        mButton->setMenu(menu);
        auto modes = new QActionGroup(menu);
        const auto addMode = [&](const QString &name, auto select) {
            auto action = menu->addAction(name, this, select);
            action->setCheckable(true);
            modes->addAction(action);
            return action;
        };
        mValuesAction = addMode(tr("Values"), [this] {
            setFields(true);
            if (FunctionDescription::arrayComponents(mExpression).isEmpty())
                commitComponents();
        });
        mValuesAction->setVisible(!mParts.isEmpty());
        auto property = addMode(tr("Property"), [this] { showItem(); });
        property->setVisible(!mItems.isEmpty());
        auto function = addMode(tr("Function"), [this] { showFunction(); });
        function->setVisible(!mChoices.isEmpty());
        if (!mChoices.isEmpty()) {
            mNested = new FunctionArguments(functions, items, parent, true);
            connect(mNested, &FunctionArguments::expressionChanged, this,
                &FunctionParameterEditor::expressionChanged);
        }
        auto expressionAction = addMode(tr("Expression"), [this] { setFields(false); });
        mButton->setEnabled(parameter.variadic || mNested || !mParts.isEmpty()
            || !mItems.isEmpty());
        if (parameter.name.isEmpty() && !mButton->isEnabled())
            mButton->hide();
        if (mNested && showFunction(true)) {
            function->setChecked(true);
        } else if (!mItems.isEmpty() && expression.startsWith("$(") && showItem(true)) {
            property->setChecked(true);
        } else {
            (split ? mValuesAction : expressionAction)->setChecked(true);
            setFields(split);
        }
    }

    bool hasCall() const { return mNested && !mNested->name().isEmpty(); }
    QString expression(const QString &lineBreak = {}) const
    {
        return hasCall() ? mNested->expression(lineBreak) : mExpression;
    }
    FunctionArguments *nested() const { return mNested; }
    QToolButton *button() const { return mButton; }

Q_SIGNALS:
    void expressionChanged();

private:
    void setExpression(const QString &text)
    {
        mExpression = text;
        Q_EMIT expressionChanged();
    }

    void clearFields()
    {
        if (hasCall()) {
            mExpression = expression();
            mNested->setCall({}, {});
        }
        mSelector = nullptr;
        mItem = nullptr;
        while (mLayout->count())
            delete mLayout->itemAt(0)->widget();
    }

    bool showItem(bool requireMatch = false)
    {
        if (mItem)
            return true;
        clearFields();
        auto selector = new ItemPropertySelector(mItems, this);
        if (!selector->setExpression(mExpression) && requireMatch) {
            delete selector;
            return false;
        }
        mItem = selector;
        mLayout->addWidget(selector, 1);
        setFocusProxy(selector);
        connect(selector, &ItemPropertySelector::expressionChanged, this,
            &FunctionParameterEditor::setExpression);
        return true;
    }

    bool showFunction(bool requireMatch = false)
    {
        if (mSelector)
            return true;
        auto name = QString();
        auto arguments = QStringList();
        const auto known = FunctionDescription::splitCall(mExpression, name, arguments)
            && mChoices.contains(name);
        if (!known && requireMatch)
            return false;

        clearFields();
        mSelector = new QComboBox(this);
        mNested->initSelector(mSelector);
        mNested->showCall(mSelector, mChoices, known ? name : QString(), arguments);
        mLayout->addWidget(mSelector, 1);
        setFocusProxy(mSelector);
        return true;
    }

    void commitComponents()
    {
        setExpression("[" + mParts.join(", ") + "]");
    }

    void setFields(bool split)
    {
        clearFields();
        const auto count = split ? mParts.size() : 1;
        for (auto i = 0; i < count; ++i) {
            auto field = new ExpressionLineEdit(this);
            field->setDecimal(true);
            field->QLineEdit::setText(split ? mParts[i] : mExpression);
            field->setCursorPosition(0);
            if (split)
                field->setPlaceholderText("0");
            else if (mOptional)
                field->setPlaceholderText(tr("Default"));
            mLayout->addWidget(field, 1);
            if (i == 0)
                setFocusProxy(field);
            connect(field, &QLineEdit::textChanged, this,
                [this, i, split](const QString &text) {
                    if (split) {
                        mParts[i] = text.trimmed().isEmpty() ? QStringLiteral("0") : text;
                        commitComponents();
                    } else {
                        if (auto parts = FunctionDescription::arrayComponents(text); !parts.isEmpty()) {
                            mParts = parts;
                            mValuesAction->setVisible(true);
                            mButton->setEnabled(true);
                            mButton->show();
                        }
                        setExpression(text);
                    }
                });
        }
    }

    QString mExpression;
    QStringList mParts;
    bool mOptional;
    ItemPropertySelector::Items mItems;
    QStringList mChoices;
    ItemPropertySelector *mItem{};
    QHBoxLayout *mLayout;
    QToolButton *mButton;
    QAction *mValuesAction;
    QComboBox *mSelector{};
    FunctionArguments *mNested{};
};

void FunctionArguments::initSelector(QComboBox *selector)
{
    selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    selector->setPlaceholderText(tr("Select a function"));
    connect(selector, &QComboBox::activated, this, [this, selector](int index) {
        const auto name = selector->itemText(index);
        if (name == mName)
            return;
        const auto function = mFunctions.value(name);
        selector->setToolTip(function.description);
        setCall(name, function.defaults);
        Q_EMIT expressionChanged();
    });
}

void FunctionArguments::showCall(QComboBox *selector, const QStringList &choices,
    const QString &name, const QStringList &arguments)
{
    selector->clear();
    selector->addItems(choices);
    for (auto i = 0; i < choices.size(); ++i)
        selector->setItemData(i, mFunctions.value(choices[i]).description, Qt::ToolTipRole);
    selector->setEnabled(!choices.isEmpty());
    selector->setCurrentIndex(choices.indexOf(name));
    selector->setToolTip(selector->currentData(Qt::ToolTipRole).toString());
    if (selector->currentIndex() >= 0)
        setCall(name, arguments);
    else
        setCall({}, {});
}

void FunctionArguments::setCall(const QString &name, const QStringList &arguments)
{
    mName = name;
    mFunction = mFunctions.value(name);
    mFields.clear();
    while (mLayout->rowCount())
        mLayout->removeRow(0);

    const auto &parameters = mFunction.parameters;
    const auto variadic = !parameters.isEmpty() && parameters.last().variadic;
    mRestIndex = variadic ? parameters.size() - 1 : -1;
    if (variadic) {
        auto add = new QToolButton(this);
        add->setText("+");
        add->setToolTip(tr("Add argument"));
        add->setAccessibleName(add->toolTip());
        mLayout->addRow(add);
        mLayout->setAlignment(add, Qt::AlignRight);
        connect(add, &QToolButton::clicked, this, [this] { addArgument(mFields.size()); });
    }

    // Only the authored call determines how many rest arguments to show.
    const auto count = variadic ? std::max<qsizetype>(arguments.size(), mRestIndex)
        : std::max({ arguments.size(), mFunction.defaults.size(), parameters.size() });
    setVisible(count > 0 || variadic);
    for (auto i = 0; i < count; ++i)
        insertField(i, arguments.value(i));
}

QString FunctionArguments::restDefault() const
{
    const auto &defaults = mFunction.defaults;
    return mRestIndex >= 0 && defaults.size() > mRestIndex ? defaults.last() : QString();
}

void FunctionArguments::insertField(int index, const QString &value)
{
    auto row = mLayout->rowCount() - (mRestIndex >= 0 ? 1 : 0);
    if (index < mFields.size()) {
        auto role = QFormLayout::FieldRole;
        mLayout->getWidgetPosition(mFields[index], &row, &role);
    }
    const auto rest = mRestIndex >= 0 && index >= mRestIndex;
    auto parameter = mFunction.parameters.value(rest ? mRestIndex : index);
    if (parameter.name.isEmpty())
        parameter.name = tr("Argument %1").arg(index + 1);
    const auto example = mFunction.defaults.value(index, restDefault());
    auto field = new FunctionParameterEditor(mFunctions, mItems,
        parameter, example, value, this);
    mFields.insert(index, field);
    mLayout->insertRow(row, field->button(), field);
    if (auto nested = field->nested())
        mLayout->insertRow(row + 1, nested);
    connect(field, &FunctionParameterEditor::expressionChanged, this,
        &FunctionArguments::expressionChanged);

    if (rest) {
        numberArguments(index);
        auto menu = field->button()->menu();
        menu->addSeparator();
        menu->addAction(tr("Insert before"), field,
            [this, field] { addArgument(mFields.indexOf(field)); });
        // Let the menu close before deleting its owning editor.
        connect(menu->addAction(tr("Remove")), &QAction::triggered, field,
            [this, field] { removeArgument(mFields.indexOf(field)); }, Qt::QueuedConnection);
    }
}

void FunctionArguments::addArgument(int index)
{
    insertField(index, restDefault());
    Q_EMIT expressionChanged();
}

void FunctionArguments::removeArgument(int index)
{
    auto field = mFields.takeAt(index);
    if (auto nested = field->nested())
        mLayout->removeRow(nested);
    mLayout->removeRow(field);
    numberArguments(index);
    Q_EMIT expressionChanged();
}

void FunctionArguments::numberArguments(int first)
{
    for (auto i = first; i < mFields.size(); ++i) {
        mFields[i]->button()->setText(QString("%1 %2").arg(mFunction.parameters.last().name)
            .arg(i - mRestIndex + 1));
    }
}

QString FunctionArguments::expression(const QString &lineBreak) const
{
    // An empty line break keeps the single-line parameter editor compact.
    auto arguments = QStringList();
    auto prefix = QString();
    for (auto field : mFields) {
        if (field->hasCall() && !lineBreak.isEmpty())
            prefix = lineBreak + "  ";
        arguments.append(field->expression(prefix));
    }
    if (mRestIndex < 0 || arguments.size() <= mRestIndex) {
        while (!arguments.isEmpty() && arguments.last().trimmed().isEmpty())
            arguments.removeLast();
    }
    for (auto &argument : arguments)
        if (argument.trimmed().isEmpty())
            argument = "undefined";
    const auto separator = prefix.isEmpty() ? QStringLiteral(", ") : "," + prefix;
    return mName + "(" + prefix + arguments.join(separator) + ")";
}

FunctionEditor::FunctionEditor(QWidget *parent)
    : QFrame(parent)
    , mResult(new QComboBox(this))
    , mSelector(new QComboBox(this))
    , mParameters(new FunctionArguments(mFunctions, mItems, this))
{
    setFrameShape(QFrame::StyledPanel);
    auto form = new QFormLayout(this);
    form->setContentsMargins(6, 6, 6, 6);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(3);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(tr("Type"), mResult);
    form->addRow(tr("Function"), mSelector);
    form->addRow(mParameters);
    mParameters->initSelector(mSelector);

    connect(mParameters, &FunctionArguments::expressionChanged, this, &FunctionEditor::commit);
    connect(mResult, &QComboBox::activated, this,
        [this] { setResultType(mResult->currentText()); });
}

void FunctionEditor::setSources(const QMap<QString, QString> &sources, const Item *origin)
{
    const auto items = ItemPropertySelector::inScope(origin);
    if (mSources == sources && !mValues.isEmpty()) {
        if (mItems != items) {
            mItems = items;
            refresh();
        }
        return;
    }
    mItems = items;
    mSources = sources;
    mFunctions = FunctionDescription::fromSources(sources);
    auto types = QStringList();
    for (const auto &function : std::as_const(mFunctions))
        types.append(function.result);
    types.removeDuplicates();
    types.sort();
    mResult->clear();
    mResult->setPlaceholderText(types.isEmpty()
        ? tr("No documented functions") : tr("Select a result type"));
    mResult->addItems(types);
    mResult->setEnabled(!types.isEmpty());
    refresh();
}

QString FunctionEditor::resultType() const
{
    return mResultType.isEmpty() ? mResult->currentText() : mResultType;
}

void FunctionEditor::setResultType(const QString &type)
{
    if (mResultType == type)
        return;
    const auto inferred = mResultType.isEmpty() && hasCall()
        && type == mFunctions.value(mParameters->name()).result;
    mResultType = type;
    if (!inferred)
        refresh();
}

void FunctionEditor::setValues(const QStringList &values)
{
    if (values == mValues)
        return;
    mValues = values;
    refresh();
}

void FunctionEditor::refresh()
{
    auto name = QString();
    auto arguments = QStringList();
    const auto known = mValues.size() == 1
        && FunctionDescription::splitCall(mValues.first(), name, arguments)
        && mFunctions.contains(name);
    const auto result = known ? mFunctions.value(name).result : QString();
    const auto filter = mResultType.isEmpty() ? result : mResultType;
    mResult->setCurrentIndex(mResult->findText(filter));

    mParameters->showCall(mSelector, functionNames(mFunctions, { filter }),
        known ? name : QString(), arguments);
}

bool FunctionEditor::hasCall() const
{
    return !mParameters->name().isEmpty();
}

void FunctionEditor::commit()
{
    mValues = { mParameters->expression("\n") };
    Q_EMIT valuesChanged(mValues);
}

TypedExpressionEditor::TypedExpressionEditor(QWidget *parent)
    : QWidget(parent)
{
    auto layout = new QFormLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
}

void TypedExpressionEditor::setContext(const QString &type,
    const QMap<QString, QString> &sources, const Item &origin)
{
    mType = type;
    mFunctions = FunctionDescription::fromSources(sources);
    mItems = ItemPropertySelector::inScope(&origin);
    refresh();
}

void TypedExpressionEditor::setExpression(const QString &expression)
{
    if (mExpression == expression)
        return;
    mExpression = expression;
    refresh();
}

void TypedExpressionEditor::refresh()
{
    auto form = static_cast<QFormLayout *>(layout());
    while (form->rowCount())
        form->removeRow(0);

    auto parameter = FunctionDescription::Parameter();
    parameter.types = { mType };
    auto field = new FunctionParameterEditor(mFunctions, mItems, parameter, {}, mExpression, this);
    form->addRow(field->button(), field);
    setFocusProxy(field);
    if (auto nested = field->nested())
        form->addRow(nested);
    connect(field, &FunctionParameterEditor::expressionChanged, this, [this, field] {
        mExpression = field->expression("\n");
    });
}

#include "FunctionEditor.moc"
