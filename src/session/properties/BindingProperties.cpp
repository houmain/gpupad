#include "BindingProperties.h"
#include "../SessionModel.h"
#include "PropertiesEditor.h"
#include "Singletons.h"
#include "scripting/ScriptEngine.h"
#include "widgets/FunctionEditor.h"
#include "widgets/ItemPropertySelector.h"
#include "TextureData.h"
#include "ui_BindingProperties.h"
#include <QColorSpace>
#include <QColorTransform>
#include <QDataWidgetMapper>
#include <QDoubleValidator>
#include <QSignalBlocker>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
    struct SliderRow
    {
        QLabel *label;
        QSlider *slider;
        QLineEdit *value;
    };

    auto sliderRows(Ui::BindingProperties *ui)
    {
        return std::array<SliderRow, 4>{ {
            { ui->labelX, ui->sliderX, ui->valueX },
            { ui->labelY, ui->sliderY, ui->valueY },
            { ui->labelZ, ui->sliderZ, ui->valueZ },
            { ui->labelW, ui->sliderW, ui->valueW },
        } };
    }

    QStringList options(const QLineEdit *edit)
    {
        auto result = edit->text().split(',');
        for (auto &option : result)
            option = option.trimmed();
        result.removeAll(QString());
        return result;
    }

    double sliderSpan(Ui::BindingProperties *ui)
    {
        const auto span = std::max(0.0,
            ui->maximum->text().toDouble() - ui->minimum->text().toDouble());
        const auto step = ui->step->text().toDouble();
        return step > 0 ? std::floor(span / step + 1e-10) * step : span;
    }

    QColor valuesToColor(const QStringList &values, bool linear)
    {
        auto clamp = [](const auto &value) {
            return std::min(std::max(0.0, value.toDouble()), 1.0);
        };

        auto rgba = QColor::fromRgbF(0, 0, 0, 1);
        if (values.size() > 0)
            rgba.setRedF(clamp(values[0]));
        if (values.size() > 1)
            rgba.setGreenF(clamp(values[1]));
        if (values.size() > 2)
            rgba.setBlueF(clamp(values[2]));
        if (values.size() > 3)
            rgba.setAlphaF(clamp(values[3]));
        if (linear) {
            static const auto toSrgb = QColorSpace(QColorSpace::SRgbLinear)
                .transformationToColorSpace(QColorSpace::SRgb);
            return toSrgb.map(rgba);
        }
        return rgba;
    }

    QStringList colorToValues(QColor color, bool linear)
    {
        if (linear) {
            static const auto toLinear = QColorSpace(QColorSpace::SRgb)
                .transformationToColorSpace(QColorSpace::SRgbLinear);
            color = toLinear.map(color);
        }
        return { QString::number(color.redF()), QString::number(color.greenF()),
            QString::number(color.blueF()), QString::number(color.alphaF()) };
    }
} // namespace

BindingProperties::BindingProperties(PropertiesEditor *propertiesEditor)
    : QWidget(propertiesEditor)
    , mPropertiesEditor(*propertiesEditor)
    , mUi(new Ui::BindingProperties)
    , mFunction(new FunctionEditor(this))
    , mProperty(new ItemPropertySelector({}, this))
{
    mUi->setupUi(this);

    fillComboBox<Binding::BindingType>(mUi->type);
    mUi->editor->addItem(tr("Expressions"), "Expressions");
    mUi->editor->addItem(tr("Property"), "Property");
    mUi->editor->addItem(tr("Function"), "Function");
    mUi->editor->addItem(tr("Range"), "Range");
    mUi->editor->addItem(tr("Toggle"), "Toggle");
    mUi->editor->addItem(tr("Choice"), "Choice");
    mUi->editor->addItem(tr("Color"), "Color");
    mUi->colorSpace->addItem("sRGB", "sRGB");
    mUi->colorSpace->addItem(tr("Linear"), "Linear");

    for (auto spin : { mUi->rows, mUi->columns }) {
        spin->setRange(1, ExpressionMatrix::MaxDimension);
        spin->setKeyboardTracking(false);
        spin->setFixedWidth(spin->fontMetrics().horizontalAdvance("00") + 24);
        connect(spin, &QSpinBox::valueChanged, this, &BindingProperties::resizeValues);
    }
    auto panel = mUi->editorPanel;
    connect(panel, &UniformEditor::valuesChanged, this, &BindingProperties::showValues);
    connect(mUi->expressions, &ExpressionMatrix::valuesEdited, panel,
        [panel](const QStringList &values) { panel->values = values; });
    connect(mProperty, &ItemPropertySelector::expressionChanged, panel,
        [panel](const QString &expression) { panel->values = { expression }; });
    connect(mFunction, &FunctionEditor::valuesChanged, panel,
        [panel](const QStringList &values) { panel->values = values; });
    auto validator = new QDoubleValidator(this);
    validator->setLocale(QLocale::c());
    for (auto field : { mUi->minimum, mUi->maximum, mUi->step }) {
        field->setValidator(validator);
        connect(field, &QLineEdit::textEdited, this, &BindingProperties::showValues);
    }
    const auto rows = sliderRows(mUi);
    for (int i = 0; i < 4; ++i) {
        const auto [label, slider, value] = rows[i];
        value->setValidator(validator);
        value->setFixedWidth(fontMetrics().horizontalAdvance("-0.000000") + 16);
        connect(slider, &QSlider::valueChanged, this, [this, i, slider](int tick) {
            if (slider->maximum())
                setSliderValue(i, mUi->minimum->text().toDouble()
                    + tick * sliderSpan(mUi) / slider->maximum());
        });
        connect(value, &QLineEdit::editingFinished, this, [this, i, value] {
            if (value->isModified())
                setSliderValue(i, value->text().toDouble());
        });
    }
    connect(mUi->options, &QLineEdit::textEdited, this, &BindingProperties::showValues);
    connect(mUi->choice, &QComboBox::activated, panel,
        [panel](int index) { panel->values = { QString::number(index) }; });
    connect(mUi->toggle, &QCheckBox::clicked, panel,
        [panel](bool checked) { panel->values = { checked ? "1" : "0" }; });
    connect(mUi->colorSpace, &DataComboBox::currentDataChanged, this,
        [this, panel](const QVariant &space) {
            const auto rgb = colorToValues(mUi->color->color(), space == "Linear");
            auto &values = panel->values;
            for (auto i = 0; i < 3 && i < values.size(); ++i) {
                auto numeric = false;
                values[i].toDouble(&numeric);
                if (numeric)
                    values[i] = rgb[i];
            }
        });
    connect(mUi->color, &ColorPicker::colorChanged, this, [this, panel](QColor color) {
        panel->values = colorToValues(color, mUi->colorSpace->currentData() == "Linear");
    });

    connect(mUi->type, &DataComboBox::currentDataChanged, this,
        &BindingProperties::updateWidgets);
    connect(mUi->editor, &DataComboBox::currentDataChanged, this,
        &BindingProperties::updateEditor);
    connect(mUi->texture, &ReferenceComboBox::listRequired, [this]() {
        return mPropertiesEditor.getItemIds(Item::Type::Texture, true);
    });
    connect(mUi->sampler, &ReferenceComboBox::listRequired, [this]() {
        return mPropertiesEditor.getItemIds(Item::Type::Sampler, true);
    });
    connect(mUi->sampler, &ReferenceComboBox::textRequired, [this](QVariant id) {
        return id.toInt() ? mPropertiesEditor.getItemName(id.toInt())
                          : tr("Default");
    });
    connect(mUi->buffer, &ReferenceComboBox::listRequired,
        [this]() { return mPropertiesEditor.getItemIds(Item::Type::Buffer); });
    connect(mUi->block, &ReferenceComboBox::listRequired,
        [this]() { return mPropertiesEditor.getItemIds(Item::Type::Block); });
    connect(mUi->bindingSet, &ReferenceComboBox::listRequired,
        [this]() {
            return mPropertiesEditor.getItemIds(Item::Type::BindingSet);
        });
    connect(mUi->accelerationStructure, &ReferenceComboBox::listRequired,
        [this]() {
            return mPropertiesEditor.getItemIds(
                Item::Type::AccelerationStructure);
        });
    connect(mUi->buffer, &ReferenceComboBox::currentDataChanged, this,
        &BindingProperties::updateWidgets);
    for (auto comboBox :
        { mUi->texture, mUi->buffer, mUi->block, mUi->accelerationStructure,
            mUi->bindingSet })
        connect(comboBox, &ReferenceComboBox::textRequired,
            [this](QVariant id) {
                return mPropertiesEditor.getItemName(id.toInt());
            });

    updateWidgets();
}

BindingProperties::~BindingProperties()
{
    delete mUi;
}

void BindingProperties::addMappings(QDataWidgetMapper &mapper)
{
    mapper.addMapping(mUi->type, SessionModel::BindingType);
    mapper.addMapping(mUi->texture, SessionModel::BindingTextureId);
    mapper.addMapping(mUi->buffer, SessionModel::BindingBufferId);
    mapper.addMapping(mUi->block, SessionModel::BindingBlockId);
    mapper.addMapping(mUi->bindingSet, SessionModel::BindingBindingSetId);
    mapper.addMapping(mUi->accelerationStructure,
        SessionModel::BindingAccelerationStructureId);
    mapper.addMapping(mUi->historyIndex, SessionModel::BindingHistoryIndex);
    mapper.addMapping(mUi->baseLevel, SessionModel::BindingBaseLevel);
    mapper.addMapping(mUi->levelCount, SessionModel::BindingLevelCount);
    mapper.addMapping(mUi->baseLayer, SessionModel::BindingBaseLayer);
    mapper.addMapping(mUi->layerCount, SessionModel::BindingLayerCount);
    mapper.addMapping(mUi->level, SessionModel::BindingLevel);
    mapper.addMapping(mUi->layer, SessionModel::BindingLayer);
    mapper.addMapping(mUi->sampler, SessionModel::BindingSamplerId);
    mapper.addMapping(mUi->subroutine, SessionModel::BindingSubroutine);
    mapper.addMapping(this, SessionModel::BindingEditor);
    mapper.addMapping(mUi->editorPanel, SessionModel::BindingValues);
    mapper.addMapping(mUi->imageFormat, SessionModel::BindingImageFormat);
    mapper.addMapping(mUi->name, SessionModel::Name);
}

Binding::BindingType BindingProperties::currentType() const
{
    return static_cast<Binding::BindingType>(mUi->type->currentData().toInt());
}

TextureKind BindingProperties::currentTextureKind() const
{
    auto itemId = mUi->texture->currentData().toInt();
    if (auto texture = mPropertiesEditor.model().findItem<Texture>(itemId))
        return getKind(*texture);

    return { };
}

int BindingProperties::getTextureStride(QVariant textureId) const
{
    const auto itemId = textureId.toInt();
    if (auto texture = mPropertiesEditor.model().findItem<Texture>(itemId))
        return ::getTextureStride(texture->format);
    return 0;
}

int BindingProperties::getBufferStride(QVariant bufferId) const
{
    const auto itemId = bufferId.toInt();
    if (auto buffer = mPropertiesEditor.model().findItem<Buffer>(itemId))
        if (!buffer->items.empty())
            if (auto firstBlock = castItem<Block>(buffer->items.first()))
                return ::getBlockStride(*firstBlock);
    return 0;
}

QVariantMap BindingProperties::editor() const
{
    auto result = QVariantMap();
    const auto editor = mUi->editor->currentData();
    if (editor != "Expressions")
        result["type"] = editor;
    if (editor == "Function") {
        if (const auto type = mFunction->resultType(); !type.isEmpty())
            result["result"] = type;
    } else if (editor == "Range") {
        if (const auto min = mUi->minimum->text().toDouble(); min != 0)
            result["min"] = min;
        if (const auto max = mUi->maximum->text().toDouble(); max != 1)
            result["max"] = max;
        if (const auto step = mUi->step->text().toDouble(); step > 0)
            result["step"] = step;
    } else if (editor == "Choice") {
        if (const auto labels = options(mUi->options); !labels.empty())
            result["options"] = labels;
    } else if (editor == "Color" && mUi->colorSpace->currentData() == "Linear") {
        result["colorSpace"] = "Linear";
    } else if (editor == "Expressions" && mUi->columns->value() != 1) {
        result["columns"] = mUi->columns->value();
    }
    return result;
}

void BindingProperties::setEditor(const QVariantMap &editor)
{
    const auto type = editor.value("type").toString();
    const auto blockType = QSignalBlocker(mUi->editor);
    const auto blockSpace = QSignalBlocker(mUi->colorSpace);
    const auto blockColumns = QSignalBlocker(mUi->columns);
    mUi->editor->setCurrentData(mUi->editor->findData(type) < 0 ? "Expressions" : type);
    mUi->colorSpace->setCurrentData(
        editor.value("colorSpace") == "Linear" ? "Linear" : "sRGB");
    mUi->columns->setValue(editor.value("columns", 1).toInt());
    mFunction->setResultType(editor.value("result").toString());
    const auto setNumber = [](QLineEdit *edit, double value) {
        if (edit->text().toDouble() != value || (!edit->hasFocus() && !edit->hasAcceptableInput()))
            edit->setText(QString::number(value, 'g', 15));
    };
    setNumber(mUi->minimum, editor.value("min", 0).toDouble());
    setNumber(mUi->maximum, editor.value("max", 1).toDouble());
    setNumber(mUi->step, editor.value("step", 0).toDouble());
    const auto labels = editor.value("options").toStringList();
    if (options(mUi->options) != labels)
        mUi->options->setText(labels.join(", "));
    updateEditor();
}

void BindingProperties::showValues()
{
    if (currentType() != Binding::BindingType::Uniform)
        return;
    const auto &values = mUi->editorPanel->values;
    const auto editor = mUi->editor->currentData();
    if (editor == "Function") {
        mFunction->setValues(values);
    } else if (editor == "Property") {
        mProperty->setExpression(values.size() == 1 ? values.first() : QString());
    } else if (editor == "Color") {
        const auto block = QSignalBlocker(mUi->color);
        mUi->color->setColor(valuesToColor(values, mUi->colorSpace->currentData() == "Linear"));
    } else if (editor == "Expressions") {
        const auto block = QSignalBlocker(mUi->rows);
        mUi->expressions->setGrid(mUi->columns->value(), values);
        mUi->rows->setValue(mUi->expressions->model()->rowCount());
    } else {
        showControls();
    }
}

void BindingProperties::setSliderValue(int index, double value)
{
    auto &values = mUi->editorPanel->values;
    if (index >= values.size() || mUi->editor->currentData() != "Range")
        return;
    const auto min = mUi->minimum->text().toDouble();
    value = std::clamp(value, min, min + sliderSpan(mUi));
    if (const auto step = mUi->step->text().toDouble(); step > 0)
        value = min + std::round((value - min) / step) * step;
    if (std::abs(value) < 1e-12)
        value = 0;
    values[index] = QString::number(value, 'g', 15);
    showValues();
}

void BindingProperties::showControls()
{
    const auto editor = mUi->editor->currentData();
    const auto &values = mUi->editorPanel->values;
    const auto slider = editor == "Range";
    if (slider) {
        const auto block = QSignalBlocker(mUi->rows);
        mUi->rows->setValue(values.size());
    }
    const auto valid = !values.empty() && values.size() <= (slider ? 4 : 1)
        && std::all_of(values.begin(), values.end(), [](const QString &text) {
            auto ok = false;
            const auto v = text.toDouble(&ok);
            return ok && std::isfinite(v);
        });
    mUi->toggle->setVisible(valid && editor == "Toggle");
    mUi->choice->setVisible(valid && editor == "Choice");
    mUi->invalidValue->setVisible(!valid);
    if (!valid)
        mUi->invalidValue->setText(tr("%1\nEdit in Expressions").arg(values.join(", ")));
    else if (editor == "Toggle")
        mUi->toggle->setChecked(values.first().toDouble() != 0);
    else if (editor == "Choice") {
        auto choice = mUi->choice;
        choice->clear();
        choice->addItems(options(mUi->options));
        const auto index = values.first().toDouble();
        const auto selected = index >= 0 && index < choice->count() && std::floor(index) == index;
        choice->setPlaceholderText(tr("Value %1").arg(values.first()));
        choice->setCurrentIndex(selected ? static_cast<int>(index) : -1);
        choice->setEnabled(choice->count() > 0);
    }

    const auto span = sliderSpan(mUi);
    const auto step = mUi->step->text().toDouble();
    const auto ticks = step > 0 ? qRound(std::min(span / step, 1000000.0)) : 1000000;
    const auto rows = sliderRows(mUi);
    for (int i = 0; i < 4; ++i) {
        const auto &row = rows[i];
        const auto visible = valid && slider && i < values.size();
        row.label->setVisible(visible && values.size() > 1);
        row.slider->setVisible(visible);
        row.value->setVisible(visible);
        if (!visible)
            continue;
        const auto block = QSignalBlocker(row.slider);
        row.slider->setEnabled(span > 0);
        row.value->setEnabled(span > 0);
        row.slider->setRange(0, ticks);
        row.slider->setSingleStep(step > 0 ? 1 : ticks / 100);
        row.slider->setPageStep(std::max(1, ticks / 10));
        const auto offset = values[i].toDouble() - mUi->minimum->text().toDouble();
        const auto position = span > 0 ? std::clamp(offset / span, 0.0, 1.0) : 0;
        row.slider->setValue(qRound(position * ticks));
        row.value->setText(values[i]);
    }
}

void BindingProperties::resizeValues()
{
    auto &values = mUi->editorPanel->values;
    if (mUi->editor->currentData() == "Range") {
        values.resize(mUi->rows->value(), QStringLiteral("0"));
        return showControls();
    }
    const auto columns = mUi->columns->value();
    values.resize(mUi->rows->value() * columns, QStringLiteral("0"));
    mUi->expressions->setGrid(columns, values);
}

void BindingProperties::updateEditor()
{
    const auto uniform = currentType() == Binding::BindingType::Uniform;
    const auto color = uniform && mUi->editor->currentData() == "Color";
    setFormVisibility(mUi->formLayout, mUi->labelEditor, mUi->editorPanel, uniform);
    const auto expressions = uniform && mUi->editor->currentData() == "Expressions";
    const auto property = uniform && mUi->editor->currentData() == "Property";
    const auto function = uniform && mUi->editor->currentData() == "Function";
    const auto slider = uniform && mUi->editor->currentData() == "Range";
    const auto block = QSignalBlocker(mUi->rows);
    mUi->rows->setMaximum(slider ? 4 : ExpressionMatrix::MaxDimension);
    mUi->rows->setToolTip(slider ? tr("Components") : tr("Rows"));
    mUi->rows->setAccessibleName(mUi->rows->toolTip());
    mUi->rows->setVisible(expressions || slider);
    mUi->times->setVisible(expressions);
    mUi->columns->setVisible(expressions);
    setFormVisibility(mUi->formLayout, nullptr, mFunction, function);
    setFormVisibility(mUi->formLayout, nullptr, mProperty, property);
    if (function || property) {
        const auto &model = mPropertiesEditor.model();
        const auto binding = model.item<Binding>(mPropertiesEditor.currentModelIndex());
        if (function) {
            const auto &libraries = model.sessionItem().libraries;
            mFunction->setSources(
                Singletons::defaultScriptEngine().sessionLibrarySources(libraries), binding);
        } else {
            mProperty->setItems(ItemPropertySelector::inScope(binding));
        }
    }
    setFormVisibility(mUi->formLayout, mUi->labelExpressions, mUi->expressions, expressions);
    setFormVisibility(mUi->formLayout, mUi->labelColorSpace, mUi->colorSpace,
        color);
    setFormVisibility(mUi->formLayout, mUi->labelColor, mUi->color, color);
    const auto choice = uniform && mUi->editor->currentData() == "Choice";
    const auto toggle = uniform && mUi->editor->currentData() == "Toggle";
    setFormVisibility(mUi->formLayout, mUi->labelMinimum, mUi->minimum, slider);
    setFormVisibility(mUi->formLayout, mUi->labelMaximum, mUi->maximum, slider);
    setFormVisibility(mUi->formLayout, mUi->labelStep, mUi->step, slider);
    setFormVisibility(mUi->formLayout, mUi->labelOptions, mUi->options, choice);
    setFormVisibility(mUi->formLayout, mUi->labelControl, mUi->controlPanel,
        slider || choice || toggle);
    showValues();
}

void BindingProperties::updateWidgets()
{
    const auto type = currentType();
    const auto texture = (type == Binding::BindingType::Texture);
    const auto sampler = (type == Binding::BindingType::Sampler);
    const auto image = (type == Binding::BindingType::Image);
    const auto textureBuffer = (type == Binding::BindingType::TextureBuffer);
    const auto buffer = (type == Binding::BindingType::Buffer);
    const auto block = (type == Binding::BindingType::BufferBlock);
    const auto subroutine = (type == Binding::BindingType::Subroutine);
    const auto accelerationStructure =
        (type == Binding::BindingType::AccelerationStructure);

    updateEditor();
    setFormVisibility(mUi->formLayout, mUi->labelTexture, mUi->texture,
        image || texture);
    setFormVisibility(mUi->formLayout, mUi->labelSampler, mUi->sampler,
        texture || sampler);
    setFormVisibility(mUi->formLayout, mUi->labelBuffer, mUi->buffer,
        buffer || textureBuffer);
    setFormVisibility(mUi->formLayout, mUi->labelBlock, mUi->block, block);
    setFormVisibility(mUi->formLayout, mUi->labelBindingSet, mUi->bindingSet,
        type == Binding::BindingType::BindingSet);
    setFormVisibility(mUi->formLayout, mUi->labelAccelerationStructure,
        mUi->accelerationStructure, accelerationStructure);

    const auto array = currentTextureKind().array;
    setFormVisibility(mUi->formLayout, mUi->labelHistoryIndex,
        mUi->historyIndex, texture || image || buffer || block || textureBuffer);
    setFormVisibility(mUi->formLayout, mUi->labelBaseLevel, mUi->baseLevel, texture);
    setFormVisibility(mUi->formLayout, mUi->labelLevelCount, mUi->levelCount, texture);
    setFormVisibility(mUi->formLayout, mUi->labelBaseLayer, mUi->baseLayer, texture && array);
    setFormVisibility(mUi->formLayout, mUi->labelLayerCount, mUi->layerCount, texture && array);
    setFormVisibility(mUi->formLayout, mUi->labelLevel, mUi->level, image);
    setFormVisibility(mUi->formLayout, mUi->labelLayer, mUi->layer, image && array);

    auto stride = 0;
    if (image)
        stride = getTextureStride(mUi->texture->currentData());
    else if (textureBuffer)
        stride = getBufferStride(mUi->buffer->currentData());
    filterImageFormats(stride);
    setFormVisibility(mUi->formLayout, mUi->labelImageFormat, mUi->imageFormat,
        stride);

    setFormVisibility(mUi->formLayout, mUi->labelSubroutine, mUi->subroutine,
        subroutine);
}

void BindingProperties::filterImageFormats(int stride)
{
    const auto type = currentType();
    const auto image = (type == Binding::BindingType::Image);
    const auto textureBuffer = (type == Binding::BindingType::TextureBuffer);
    mUi->imageFormat->clear();
    mUi->imageFormat->setEnabled(true);

    if (stride == 1) {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            {
                { (image ? "Internal" : nullptr),
                    Binding::ImageFormat::Internal },
                { "R 8 Bit", Binding::ImageFormat::r8 },
                { "R 8 Bit Unsigned Int", Binding::ImageFormat::r8ui },
                { "R 8 Bit Signed Int", Binding::ImageFormat::r8i },
            });
    } else if (stride == 2) {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            {
                { (image ? "Internal" : nullptr),
                    Binding::ImageFormat::Internal },
                { "R 16 Bit", Binding::ImageFormat::r16 },
                { (image ? "R 16 Bit Signed" : nullptr),
                    Binding::ImageFormat::r16_snorm },
                { "R 16 Bit Float", Binding::ImageFormat::r16f },
                { "R 16 Bit Unsigned Int", Binding::ImageFormat::r16ui },
                { "R 16 Bit Signed  Int", Binding::ImageFormat::r16i },
                { "RG 8 Bit", Binding::ImageFormat::rg8 },
                { (image ? "RG 8 Bit Signed" : nullptr),
                    Binding::ImageFormat::rg8_snorm },
                { "RG 8 Bit Unsigned Int", Binding::ImageFormat::rg8ui },
                { "RG 8 Bit Signed Int", Binding::ImageFormat::rg8i },
            });
    } else if (stride == 3 && textureBuffer) {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            {
                { "RGB 32 Bit Float", Binding::ImageFormat::rgb32f },
                { "RGB 32 Bit Unsigned Int", Binding::ImageFormat::rgb32ui },
                { "RGB 32 Bit Signed Int", Binding::ImageFormat::rgb32i },
            });
    } else if (stride == 4) {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            {
                { (image ? "Internal" : nullptr),
                    Binding::ImageFormat::Internal },
                { "R 32 Bit Float", Binding::ImageFormat::r32f },
                { "R 32 Bit Unsigned Int", Binding::ImageFormat::r32ui },
                { "R 32 Bit Signed Int", Binding::ImageFormat::r32i },
                { "RG 16 Bit", Binding::ImageFormat::rg16 },
                { (image ? "RG 16 Bit Signed" : nullptr),
                    Binding::ImageFormat::rg16_snorm },
                { "RG 16 Bit Unsigned Int", Binding::ImageFormat::rg16ui },
                { "RG 16 Bit Signed Int", Binding::ImageFormat::rg16i },
                { "RG 16 Bit Float", Binding::ImageFormat::rg16f },
                { "RGBA 8 Bit", Binding::ImageFormat::rgba8 },
                { (image ? "RGBA 8 Bit Signed" : nullptr),
                    Binding::ImageFormat::rgba8_snorm },
                { "RGBA 8 Bit Unsigned Int", Binding::ImageFormat::rgba8ui },
                { "RGBA 8 Bit Signed Int", Binding::ImageFormat::rgba8i },
                { (image ? "RGBA 10/10/10/2 Bit" : nullptr),
                    Binding::ImageFormat::rgb10_a2 },
                { (image ? "RGBA 10/10/10/2 Bit UInt" : nullptr),
                    Binding::ImageFormat::rgb10_a2ui },
                { (image ? "RGBA 11/11/10 Bit Float" : nullptr),
                    Binding::ImageFormat::r11f_g11f_b10f },
            });
    } else if (stride == 8) {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            {
                { (image ? "Internal" : nullptr),
                    Binding::ImageFormat::Internal },
                { "RG 32 Bit Float", Binding::ImageFormat::rg32f },
                { "RG 32 Bit Unsigned Int", Binding::ImageFormat::rg32ui },
                { "RG 32 Bit Signed Int", Binding::ImageFormat::rg32i },
                { "RGBA 16 Bit", Binding::ImageFormat::rgba16 },
                { (image ? "RGBA 16 Bit Signed" : nullptr),
                    Binding::ImageFormat::rgba16_snorm },
                { "RGBA 16 Bit Float", Binding::ImageFormat::rgba16f },
                { "RGBA 16 Bit Unsigned Int", Binding::ImageFormat::rgba16ui },
                { "RGBA 16 Bit Signed Int", Binding::ImageFormat::rgba16i },
            });
    } else if (stride == 16) {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            {
                { (image ? "Internal" : nullptr),
                    Binding::ImageFormat::Internal },
                { "RGBA 32 Bit Float", Binding::ImageFormat::rgba32f },
                { "RGBA 32 Bit Unsigned Int", Binding::ImageFormat::rgba32i },
                { "RGBA 32 Bit Signed Int", Binding::ImageFormat::rgba32ui },
            });
    } else {
        fillComboBox<Binding::ImageFormat>(mUi->imageFormat,
            { { "Invalid stride", Binding::ImageFormat::Internal } });
        mUi->imageFormat->setEnabled(false);
    }
}
