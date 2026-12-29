#include "FunctionDescription.h"
#include <QRegularExpression>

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
} // namespace

bool FunctionDescription::splitCall(const QString &source, QString &name, QStringList &arguments)
{
    const auto text = source.trimmed();
    const auto open = text.indexOf('(');
    if (open <= 0 || !text.endsWith(')'))
        return false;
    name = text.left(open).trimmed();
    return splitList(text, open + 1, arguments);
}

QStringList FunctionDescription::arrayComponents(const QString &expression)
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

using FunctionMap = QMap<QString, FunctionDescription>;

static void addFunctions(FunctionMap &result, const QString &library, const QString &source)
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
            || !FunctionDescription::splitCall(match.captured(1), name, function.defaults))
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
            if (FunctionDescription::splitCall(argument, name, parts) && functions.contains(name))
                argument.prepend(library + ".");
        }
        result.insert(library + "." + it.key(), it.value());
    }
}

FunctionMap FunctionDescription::fromSources(const QMap<QString, QString> &sources)
{
    auto result = FunctionMap();
    for (auto it = sources.cbegin(); it != sources.cend(); ++it)
        addFunctions(result, it.key(), it.value());
    return result;
}
