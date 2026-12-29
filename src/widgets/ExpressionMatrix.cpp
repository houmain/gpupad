#include "ExpressionMatrix.h"
#include "ExpressionEditor.h"
#include <QHeaderView>
#include <QStyledItemDelegate>
#include <QToolTip>

namespace {
    class ExpressionItemDelegate final : public QStyledItemDelegate
    {
    public:
        ExpressionItemDelegate(QWidget *parent)
            : QStyledItemDelegate(parent) { }

    protected:
        QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &,
            const QModelIndex &) const override
        {
            auto editor = new ExpressionEditor(parent);
            editor->setFont(parent->font());
            editor->setFrameShape(QFrame::NoFrame);
            editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            editor->document()->setDocumentMargin(0);
            editor->setViewportMargins(3, 0, 0, 0);

            connect(editor, &ExpressionEditor::textChanged, this,
                &ExpressionItemDelegate::valueChanged);

            return editor;
        }

        void setEditorData(QWidget *editor_,
            const QModelIndex &index) const override
        {
            if (!mEditing) {
                mEditing = true;
                auto editor = static_cast<ExpressionEditor *>(editor_);
                auto text = index.model()->data(index, Qt::EditRole).toString();
                editor->setText(text);
                editor->selectAll();
                mEditing = false;
            }
        }

        void setModelData(QWidget *editor, QAbstractItemModel *model,
            const QModelIndex &index) const override
        {
            model->setData(index,
                static_cast<ExpressionEditor *>(editor)->text());
        }

        bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
            const QStyleOptionViewItem &option,
            const QModelIndex &index) override
        {
            if (event->type() == QEvent::ToolTip) {
                auto value = index.data(Qt::DisplayRole).toString();
                if (value.size() > 10) {
                    QToolTip::showText(event->globalPos(), value, view);
                    return true;
                }
            }
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        }

    private:
        void valueChanged()
        {
            if (!mEditing) {
                mEditing = true;
                auto editor = static_cast<ExpressionEditor *>(QObject::sender());
                Q_EMIT commitData(editor);
                mEditing = false;
            }
        }

        mutable bool mEditing{};
    };
} // namespace

// Store only the authored expressions. An incomplete last column can be
// displayed without adding expressions just by selecting the Binding.
class ExpressionMatrix::Model final : public QAbstractTableModel
{
public:
    using QAbstractTableModel::QAbstractTableModel;

    int rowCount(const QModelIndex & = {}) const override { return rows; }
    int columnCount(const QModelIndex & = {}) const override { return columns; }

    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        return QAbstractTableModel::flags(index) | Qt::ItemIsEditable;
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (role == Qt::TextAlignmentRole)
            return int(Qt::AlignLeft | Qt::AlignTop);
        if (role == Qt::DisplayRole || role == Qt::EditRole)
            return values.value(offset(index));
        return {};
    }

    bool setData(const QModelIndex &index, const QVariant &value, int role) override
    {
        if (role != Qt::EditRole)
            return false;
        const auto i = offset(index);
        auto text = value.toString().trimmed();
        if (text.isEmpty())
            text = "0";
        if (values.value(i) == text)
            return true;
        while (values.size() <= i)
            values.append("0");
        values[i] = text;
        Q_EMIT dataChanged(index, index);
        return true;
    }

    void setGrid(int newColumns, const QStringList &newValues)
    {
        if (columns == newColumns && values == newValues)
            return;
        beginResetModel();
        columns = std::clamp(newColumns, 1, MaxDimension);
        values = newValues;
        rows = std::clamp<int>(
            1 + (values.size() - 1) / columns, 1, MaxDimension);
        endResetModel();
    }

    int columns{ 1 };
    int rows{ 1 };
    QStringList values;

private:
    qsizetype offset(const QModelIndex &index) const
    {
        return index.column() * rows + index.row();
    }
};

ExpressionMatrix::ExpressionMatrix(QWidget *parent)
    : QTableView(parent)
    , mModel(new Model(this))
{
    setModel(mModel);
    setMinimumHeight(20 + frameWidth() * 2);
    setItemDelegate(new ExpressionItemDelegate(this));
    for (auto header : { horizontalHeader(), verticalHeader() }) {
        header->hide();
        header->setSectionResizeMode(QHeaderView::Stretch);
    }
    horizontalHeader()->setMinimumSectionSize(40);
    verticalHeader()->setMinimumSectionSize(20);
    setHorizontalScrollMode(ScrollPerPixel);
    setVerticalScrollMode(ScrollPerPixel);
    connect(mModel, &Model::modelReset, this, [this]() {
        setMinimumHeight(std::min(mModel->rowCount(), 4) * 20 + frameWidth() * 2);
        Q_EMIT gridChanged();
    });
    connect(mModel, &Model::dataChanged, this, &ExpressionMatrix::gridChanged);
}

void ExpressionMatrix::setGrid(int columns, const QStringList &values)
{
    mModel->setGrid(columns, values);
}

void ExpressionMatrix::setValues(const QStringList &values)
{
    setGrid(mModel->columns, values);
}

const QStringList &ExpressionMatrix::values() const
{
    return mModel->values;
}

void ExpressionMatrix::focusInEvent(QFocusEvent *event)
{
    QTableView::focusInEvent(event);
    if (currentIndex().isValid())
        edit(currentIndex());
}
