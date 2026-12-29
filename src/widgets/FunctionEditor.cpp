#include "FunctionEditor.h"
#include "ExpressionLineEdit.h"
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QToolButton>

namespace {
    // Split only top-level commas. Leave unsupported or incomplete expressions
    // in the regular expression grid instead of guessing at argument boundaries.
    bool splitList(const QString &text, qsizetype start, QStringList &arguments)
    {
        const auto end = text.size() - 1;
        auto closing = QString();
        auto quote = QChar();
        for (auto i = start; i < end; ++i) {
            const auto c = text[i];
            if (!quote.isNull()) {
                if (c == '\\')
                    ++i;
                else if (c == quote)
                    quote = QChar();
                continue;
            }
            if (c == '"' || c == '\'' || c == '`') {
                quote = c;
            } else if (c == '/') {
                const auto next = text[i + 1];
                if (next == '/')
                    return false;
                if (next == '*') {
                    i = text.indexOf("*/", i + 2);
                    if (i < 0)
                        return false;
                    ++i;
                } else {
                    // Division is common in expressions. Do not split regex literals.
                    auto prev = i;
                    while (prev > start && text[prev - 1].isSpace())
                        --prev;
                    if (prev == start || (!text[prev - 1].isLetterOrNumber()
                            && !QStringLiteral(")]_$").contains(text[prev - 1])))
                        return false;
                }
            } else if (c == '(' || c == '[' || c == '{') {
                closing += c == '(' ? ')' : c == '[' ? ']' : '}';
            } else if (c == ')' || c == ']' || c == '}') {
                if (closing.isEmpty() || closing.back() != c)
                    return false;
                closing.chop(1);
            } else if (c == ',' && closing.isEmpty()) {
                arguments.append(text.mid(start, i - start).trimmed());
                start = i + 1;
            }
        }
        const auto last = text.mid(start, end - start).trimmed();
        if (!last.isEmpty())
            arguments.append(last);
        return closing.isEmpty() && quote.isNull();
    }

    bool splitCall(const QString &source, QString &name, QStringList &arguments)
    {
        const auto text = source.trimmed();
        const auto open = text.indexOf('(');
        if (open <= 0 || !text.endsWith(')'))
            return false;
        name = text.left(open).trimmed();
        return splitList(text, open + 1, arguments);
    }

    QStringList arrayComponents(const QString &expression)
    {
        const auto text = expression.trimmed();
        auto parts = QStringList();
        if (!text.startsWith('[') || !text.endsWith(']')
            || !splitList(text, 1, parts) || parts.size() < 2 || parts.size() > 4)
            return {};
        for (const auto &part : std::as_const(parts))
            if (part.isEmpty() || part.startsWith("...") || part.startsWith('['))
                return {};
        return parts;
    }
}

using FunctionMap = QMap<QString, FunctionDescription>;

class FunctionParameterEditor;

class FunctionArguments final : public QWidget
{
    Q_OBJECT
public:
    FunctionArguments(const FunctionMap &functions, QWidget *parent, bool nested = false)
        : QWidget(parent)
        , mFunctions(functions)
        , mLayout(new QFormLayout(this))
    {
        mLayout->setContentsMargins(nested ? 14 : 0, 0, 0, 0);
        mLayout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        mLayout->setHorizontalSpacing(8);
        mLayout->setVerticalSpacing(3);
        mLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        hide();
    }

    const QString &name() const { return mName; }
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
    FunctionParameterEditor(const FunctionMap &functions,
        const FunctionDescription::Parameter &parameter, const QString &example,
        const QString &expression, QWidget *parent)
        : QWidget(parent)
        , mExpression(expression)
        , mParts(arrayComponents(expression))
        , mOptional(parameter.optional)
        , mLayout(new QHBoxLayout(this))
        , mButton(new QToolButton(this))
    {
        const auto split = !mParts.isEmpty();
        if (!split)
            mParts = arrayComponents(example);

        mLayout->setContentsMargins(0, 0, 0, 0);
        mLayout->setSpacing(3);
        mLayout->addWidget(mButton);
        auto policy = mButton->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        mButton->setSizePolicy(policy);
        mButton->setText("...");
        mButton->setToolTip(tr("Parameter editor"));
        mButton->setStyleSheet("QToolButton::menu-indicator { image: none; }");
        mButton->setPopupMode(QToolButton::InstantPopup);
        auto menu = new QMenu(mButton);
        mButton->setMenu(menu);
        menu->addAction(tr("Expression"), this, [this] { setFields(false); });
        mComponents = menu->addAction(tr("Components"), this, [this] {
            setFields(true);
            if (arrayComponents(mExpression).isEmpty())
                commitComponents();
        });

        for (auto it = functions.cbegin(); it != functions.cend(); ++it) {
            if (!parameter.types.contains(it->result))
                continue;
            if (!mChoices)
                mChoices = menu->addMenu(tr("Function"));
            const auto name = it.key();
            auto action = mChoices->addAction(name, this,
                [this, name, defaults = it->defaults] {
                    if (mNested->name() == name)
                        return;
                    auto current = QString();
                    auto arguments = QStringList();
                    if (!mSelector && splitCall(mExpression, current, arguments)
                        && current == name) {
                        showFunction(name, arguments);
                    } else {
                        showFunction(name, defaults);
                        Q_EMIT expressionChanged();
                    }
                });
            action->setToolTip(it->description);
        }
        mComponents->setVisible(!mParts.isEmpty());
        mButton->setVisible(parameter.variadic || mChoices || !mParts.isEmpty());
        if (mChoices) {
            mNested = new FunctionArguments(functions, parent, true);
            connect(mNested, &FunctionArguments::expressionChanged, this,
                &FunctionParameterEditor::expressionChanged);
            auto name = QString();
            auto arguments = QStringList();
            if (splitCall(expression, name, arguments)
                && parameter.types.contains(functions.value(name).result)) {
                showFunction(name, arguments);
                return;
            }
        }
        setFields(split);
    }

    const QString &expression() const { return mExpression; }
    FunctionArguments *nested() const { return mNested; }
    QMenu *menu() const { return mButton->menu(); }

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
        while (mLayout->count() > 1)
            delete mLayout->itemAt(0)->widget();
    }

    void showFunction(const QString &name, const QStringList &arguments)
    {
        if (!mSelector) {
            clearFields();
            mSelector = new QComboBox(this);
            mSelector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            for (auto action : mChoices->actions()) {
                mSelector->addItem(action->text());
                mSelector->setItemData(mSelector->count() - 1, action->toolTip(), Qt::ToolTipRole);
            }
            connect(mSelector, &QComboBox::activated, this, [this](int index) {
                mChoices->actions().at(index)->trigger();
            });
            mLayout->insertWidget(0, mSelector, 1);
            setFocusProxy(mSelector);
        }
        mSelector->setCurrentText(name);
        mSelector->setToolTip(mSelector->currentData(Qt::ToolTipRole).toString());
        mNested->setCall(name, arguments);
    }

    void commitComponents()
    {
        setExpression("[" + mParts.join(", ") + "]");
    }

    void setFields(bool split)
    {
        if (mSelector) {
            mExpression = mNested->expression();
            mNested->setCall({}, {});
            mSelector = nullptr;
        }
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
            mLayout->insertWidget(i, field, 1);
            if (i == 0)
                setFocusProxy(field);
            connect(field, &QLineEdit::textChanged, this,
                [this, i, split](const QString &text) {
                    if (split) {
                        mParts[i] = text.trimmed().isEmpty() ? QStringLiteral("0") : text;
                        commitComponents();
                    } else {
                        if (auto parts = arrayComponents(text); !parts.isEmpty()) {
                            mParts = parts;
                            mComponents->setVisible(true);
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
    QHBoxLayout *mLayout;
    QToolButton *mButton;
    QAction *mComponents;
    QMenu *mChoices{};
    QComboBox *mSelector{};
    FunctionArguments *mNested{};
};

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
    const auto parameter = mFunction.parameters.value(rest ? mRestIndex : index);
    const auto example = mFunction.defaults.value(index, restDefault());
    auto field = new FunctionParameterEditor(mFunctions, parameter, example, value, this);
    mFields.insert(index, field);
    mLayout->insertRow(row, parameter.name.isEmpty() ? tr("Argument %1").arg(index + 1)
                                                   : parameter.name, field);
    if (auto nested = field->nested())
        mLayout->insertRow(row + 1, nested);
    connect(field, &FunctionParameterEditor::expressionChanged, this,
        &FunctionArguments::expressionChanged);

    if (rest) {
        numberArguments(index);
        auto menu = field->menu();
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
        auto label = static_cast<QLabel *>(mLayout->labelForField(mFields[i]));
        label->setText(QString("%1 %2").arg(mFunction.parameters.last().name)
            .arg(i - mRestIndex + 1));
    }
}

QString FunctionArguments::expression(const QString &lineBreak) const
{
    // An empty line break keeps the single-line parameter editor compact.
    auto arguments = QStringList();
    auto prefix = QString();
    for (auto field : mFields) {
        if (auto nested = field->nested(); nested && !nested->name().isEmpty()) {
            if (!lineBreak.isEmpty())
                prefix = lineBreak + "  ";
            arguments.append(nested->expression(prefix));
        } else {
            arguments.append(field->expression());
        }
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
    , mParameters(new FunctionArguments(mFunctions, this))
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
    mSelector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    mSelector->setPlaceholderText(tr("Select a function"));

    connect(mParameters, &FunctionArguments::expressionChanged, this, &FunctionEditor::commit);
    connect(mResult, &QComboBox::activated, this,
        [this] { setResultType(mResult->currentText()); });
    connect(mSelector, &QComboBox::activated, this, [this](int index) {
        const auto name = mSelector->itemText(index);
        if (name != mParameters->name() && mFunctions.contains(name)) {
            showCall(name, mFunctions.value(name).defaults);
            commit();
        }
    });
}

void FunctionEditor::addFunctions(const QString &library, const QString &source)
{
    // JSDoc examples provide editable arguments even for required parameters.
    static const auto comment = QRegularExpression(R"(/\*\*([\s\S]*?)\*/)");
    static const auto param = QRegularExpression(
        R"(@param\s+(?:\{([^}]*)\}\s*)?(\[?)([\w$]+))");
    static const auto returns = QRegularExpression(R"(@returns?\s+\{([^{}]+)\})");
    static const auto example = QRegularExpression(
        R"(@example\s+([\w$]+\(.*\))\s*;?)");
    auto functions = FunctionMap();
    for (auto it = comment.globalMatch(source); it.hasNext();) {
        const auto doc = it.next().captured(1);
        const auto match = example.match(doc);
        auto function = FunctionDescription();
        auto name = QString();
        function.result = returns.match(doc).captured(1).trimmed();
        if (function.result.isEmpty() || !match.hasMatch()
            || !splitCall(match.captured(1), name, function.defaults))
            continue;
        function.description = doc.trimmed().section('\n', 0, 0).trimmed();
        if (function.description.startsWith('*'))
            function.description = function.description.mid(1).trimmed();
        for (auto p = param.globalMatch(doc); p.hasNext();) {
            const auto tag = p.next();
            auto type = tag.captured(1).trimmed();
            const auto variadic = type.startsWith("...");
            if (variadic)
                type = type.mid(3).trimmed();
            if (type.startsWith('(') && type.endsWith(')'))
                type = type.mid(1, type.size() - 2);
            auto types = type.split('|', Qt::SkipEmptyParts);
            for (auto &part : types)
                part = part.trimmed();
            function.parameters.append(
                { tag.captured(3), types, variadic, !tag.captured(2).isEmpty() });
        }
        functions.insert(name, function);
    }

    // Examples use local names. Qualify sibling calls with the Session alias.
    for (auto it = functions.begin(); it != functions.end(); ++it) {
        for (auto &argument : it->defaults) {
            auto name = QString();
            auto parts = QStringList();
            if (splitCall(argument, name, parts) && functions.contains(name))
                argument.prepend(library + ".");
        }
        mFunctions.insert(library + "." + it.key(), it.value());
    }
}

void FunctionEditor::setSources(const QMap<QString, QString> &sources)
{
    if (mSources == sources && !mValues.isEmpty())
        return;
    mSources = sources;
    mFunctions.clear();
    for (auto it = sources.cbegin(); it != sources.cend(); ++it)
        addFunctions(it.key(), it.value());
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
        && splitCall(mValues.first(), name, arguments) && mFunctions.contains(name);
    const auto result = known ? mFunctions.value(name).result : QString();
    const auto filter = mResultType.isEmpty() ? result : mResultType;
    mResult->setCurrentIndex(mResult->findText(filter));

    mSelector->clear();
    for (auto it = mFunctions.cbegin(); it != mFunctions.cend(); ++it) {
        if (it->result != filter)
            continue;
        mSelector->addItem(it.key());
        mSelector->setItemData(mSelector->count() - 1, it->description, Qt::ToolTipRole);
    }
    mSelector->setEnabled(mSelector->count() > 0);
    if (known && result == filter)
        showCall(name, arguments);
    else
        showCall({}, {});
}

bool FunctionEditor::hasCall() const
{
    return !mParameters->name().isEmpty();
}

void FunctionEditor::showCall(const QString &name, const QStringList &arguments)
{
    mSelector->setCurrentIndex(mSelector->findText(name));
    mSelector->setToolTip(mFunctions.value(name).description);
    mParameters->setCall(name, arguments);
}

void FunctionEditor::commit()
{
    mValues = { mParameters->expression("\n") };
    Q_EMIT valuesChanged(mValues);
}

#include "FunctionEditor.moc"
