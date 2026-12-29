#include "BindingProperties.h"
#include "../SessionModel.h"
#include "PropertiesEditor.h"
#include "Singletons.h"
#include "scripting/ScriptEngine.h"
#include "widgets/FunctionEditor.h"
#include "TextureData.h"
#include "ui_BindingProperties.h"
#include <QColorSpace>
#include <QColorTransform>
#include <QDataWidgetMapper>
#include <QSignalBlocker>

namespace {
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
{
    mUi->setupUi(this);

    fillComboBox<Binding::BindingType>(mUi->type);
    mUi->editor->addItem(tr("Expressions"), "Expressions");
    mUi->editor->addItem(tr("Color"), "Color");
    mUi->editor->addItem(tr("Function"), "Function");
    mUi->colorSpace->addItem("sRGB", "sRGB");
    mUi->colorSpace->addItem(tr("Linear"), "Linear");

    for (auto spin : { mUi->rows, mUi->columns }) {
        spin->setRange(1, ExpressionMatrix::MaxDimension);
        spin->setKeyboardTracking(false);
        spin->setFixedWidth(spin->fontMetrics().horizontalAdvance("00") + 24);
        connect(spin, &QSpinBox::valueChanged, this, &BindingProperties::resizeGrid);
    }
    connect(mUi->expressions, &ExpressionMatrix::gridChanged,
        this, &BindingProperties::updateGridControls);
    connect(mUi->colorSpace, &DataComboBox::currentDataChanged, this,
        [this](const QVariant &space) {
            const auto rgb = colorToValues(mUi->color->color(), space == "Linear");
            auto values = mUi->expressions->values();
            for (auto i = 0; i < 3 && i < values.size(); ++i) {
                auto numeric = false;
                values[i].toDouble(&numeric);
                if (numeric)
                    values[i] = rgb[i];
            }
            const auto block = QSignalBlocker(mUi->expressions);
            mUi->expressions->setValues(values);
        });
    connect(mUi->color, &ColorPicker::colorChanged, this, [this](QColor color) {
        mUi->expressions->setValues(colorToValues(color,
            mUi->colorSpace->currentData() == "Linear"));
    });

    connect(mUi->type, &DataComboBox::currentDataChanged, this,
        &BindingProperties::updateWidgets);
    connect(mUi->editor, &DataComboBox::currentDataChanged, this,
        &BindingProperties::updateWidgets);
    connect(mFunction, &FunctionEditor::valuesChanged, mUi->expressions,
        &ExpressionMatrix::setValues);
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
    mapper.addMapping(mUi->baseLevel, SessionModel::BindingBaseLevel);
    mapper.addMapping(mUi->levelCount, SessionModel::BindingLevelCount);
    mapper.addMapping(mUi->baseLayer, SessionModel::BindingBaseLayer);
    mapper.addMapping(mUi->layerCount, SessionModel::BindingLayerCount);
    mapper.addMapping(mUi->level, SessionModel::BindingLevel);
    mapper.addMapping(mUi->layer, SessionModel::BindingLayer);
    mapper.addMapping(mUi->sampler, SessionModel::BindingSamplerId);
    mapper.addMapping(mUi->subroutine, SessionModel::BindingSubroutine);
    mapper.addMapping(this, SessionModel::BindingEditor);
    mapper.addMapping(mUi->expressions, SessionModel::BindingValues);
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
    if (mUi->editor->currentData() == "Function") {
        result["type"] = "Function";
        if (const auto type = mFunction->resultType(); !type.isEmpty())
            result["result"] = type;
        return result;
    }
    if (mUi->editor->currentData() == "Color") {
        result["type"] = "Color";
        if (mUi->colorSpace->currentData() == "Linear")
            result["colorSpace"] = "Linear";
        return result;
    }
    if (mUi->columns->value() != 1)
        result["columns"] = mUi->columns->value();
    return result;
}

void BindingProperties::setEditor(const QVariantMap &editor)
{
    const auto type = editor.value("type").toString();
    mFunction->setResultType(editor.value("result").toString());
    if (type == "Function" && mUi->editor->currentData() == type)
        updateWidgets();
    else
        mUi->editor->setCurrentData(mUi->editor->findData(type) < 0 ? "Expressions" : type);
    const auto blockSpace = QSignalBlocker(mUi->colorSpace);
    mUi->colorSpace->setCurrentData(
        editor.value("colorSpace") == "Linear" ? "Linear" : "sRGB");
    mUi->expressions->setGrid(editor.value("columns", 1).toInt(),
        mUi->expressions->values());
    updateGridControls();
}

void BindingProperties::updateGridControls()
{
    if (currentType() == Binding::BindingType::Uniform
        && mUi->editor->currentData() == "Function")
        mFunction->setValues(mUi->expressions->values());
    const auto blockRows = QSignalBlocker(mUi->rows);
    const auto blockColumns = QSignalBlocker(mUi->columns);
    const auto blockColor = QSignalBlocker(mUi->color);
    mUi->rows->setValue(mUi->expressions->model()->rowCount());
    mUi->columns->setValue(mUi->expressions->model()->columnCount());
    mUi->color->setColor(valuesToColor(mUi->expressions->values(),
        mUi->colorSpace->currentData() == "Linear"));
}

void BindingProperties::resizeGrid()
{
    const auto rows = mUi->rows->value();
    const auto columns = mUi->columns->value();
    auto values = mUi->expressions->values();
    values.resize(rows * columns, QStringLiteral("0"));
    mUi->expressions->setGrid(columns, values);
}

void BindingProperties::updateWidgets()
{
    const auto type = currentType();
    const auto uniform = (type == Binding::BindingType::Uniform);
    const auto texture = (type == Binding::BindingType::Texture);
    const auto sampler = (type == Binding::BindingType::Sampler);
    const auto image = (type == Binding::BindingType::Image);
    const auto textureBuffer = (type == Binding::BindingType::TextureBuffer);
    const auto buffer = (type == Binding::BindingType::Buffer);
    const auto block = (type == Binding::BindingType::BufferBlock);
    const auto color = uniform && mUi->editor->currentData() == "Color";
    const auto subroutine = (type == Binding::BindingType::Subroutine);
    const auto accelerationStructure =
        (type == Binding::BindingType::AccelerationStructure);

    setFormVisibility(mUi->formLayout, mUi->labelEditor, mUi->editorPanel, uniform);
    const auto function = uniform && mUi->editor->currentData() == "Function";
    mUi->rows->setVisible(!color && !function);
    mUi->times->setVisible(!color && !function);
    mUi->columns->setVisible(!color && !function);
    mUi->formLayout->removeWidget(mFunction);
    if (function) {
        const auto &libraries = mPropertiesEditor.model().sessionItem().libraries;
        mFunction->setSources(
            Singletons::defaultScriptEngine().sessionLibrarySources(libraries));
        mFunction->setValues(mUi->expressions->values());
        mUi->formLayout->addRow(mFunction);
    }
    mFunction->setVisible(function);
    setFormVisibility(mUi->formLayout, mUi->labelExpressions, mUi->expressions,
        uniform && !color && !function);
    setFormVisibility(mUi->formLayout, mUi->labelColorSpace, mUi->colorSpace,
        color);
    setFormVisibility(mUi->formLayout, mUi->labelColor, mUi->color, color);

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
