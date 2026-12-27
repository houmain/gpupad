#include "TextureProperties.h"
#include "FileCache.h"
#include "PropertiesEditor.h"
#include "Singletons.h"
#include "session/SessionModel.h"
#include "ui_TextureProperties.h"
#include <QDataWidgetMapper>

namespace {
    enum FormatType {
        R,
        RG,
        RGB,
        RGBA,
        R_Integer,
        RG_Integer,
        RGB_Integer,
        RGBA_Integer,
        DepthStencil,
    };

    enum FormatData {
        Normalized8,
        Normalized16,
        SignedNormalized8,
        SignedNormalized16,
        UnsignedInt8,
        SignedInt8,
        UnsignedInt16,
        SignedInt16,
        UnsignedInt32,
        SignedInt32,
        Float16,
        Float32,
        //        Normalized332,
        Normalized4,
        Normalized555_1,
        Normalized565,
        Normalized9_E5,
        Normalized10,
        sRGB8,
        Float11_11_10,
        UnsignedInt10_10_10_2,
        Normalized10_10_10_2,
        D16,
        D32,
        D32F,
        D24_S8,
        D32F_S8,
        S8,
        DXT1,
        DXT3,
        DXT5,
        DXT1_sRGB,
        DXT3_sRGB,
        DXT5_sRGB,
        RGTC_Normalized,
        RGTC_SignedNormalized,
        EAC_Normalized,
        EAC_SignedNormalized,
        ETC1,
        ETC2,
        ETC2_sRGB,
        ETC2_Alpha,
        ETC2_Alpha_sRGB,
        ETC2_Alpha1,
        ETC2_Alpha1_sRGB,
        BPTC_Float,
        BPTC_UnsignedFloat,
        BPTC_Normalized,
        BPTC_Normalized_sRGB,
    };

    std::map<Texture::Format, std::pair<FormatType, FormatData>>
        gTypeDataByFormat;
    std::map<std::pair<FormatType, FormatData>, Texture::Format>
        gFormatByTypeData;
    std::map<FormatType, std::vector<FormatData>> gDataByType;

    void buildFormatMappings()
    {
#define ADD(FORMAT, TYPE, DATA)                             \
    gTypeDataByFormat[FORMAT] = std::make_pair(TYPE, DATA); \
    gFormatByTypeData[std::make_pair(TYPE, DATA)] = FORMAT; \
    gDataByType[TYPE].push_back(DATA);

        ADD(Texture::Format::R8_UNorm, FormatType::R, FormatData::Normalized8)
        ADD(Texture::Format::R8_SNorm, FormatType::R,
            FormatData::SignedNormalized8)
        ADD(Texture::Format::R16_UNorm, FormatType::R, FormatData::Normalized16)
        ADD(Texture::Format::R16_SNorm, FormatType::R,
            FormatData::SignedNormalized16)
        ADD(Texture::Format::R16F, FormatType::R, FormatData::Float16)
        ADD(Texture::Format::R32F, FormatType::R, FormatData::Float32)
        ADD(Texture::Format::R_ATI1N_UNorm, FormatType::R,
            FormatData::RGTC_Normalized)
        ADD(Texture::Format::R_ATI1N_SNorm, FormatType::R,
            FormatData::RGTC_SignedNormalized)
        ADD(Texture::Format::R11_EAC_UNorm, FormatType::R,
            FormatData::EAC_Normalized)
        ADD(Texture::Format::R11_EAC_SNorm, FormatType::R,
            FormatData::EAC_SignedNormalized)

        ADD(Texture::Format::R8I, FormatType::R_Integer, FormatData::SignedInt8)
        ADD(Texture::Format::R8U, FormatType::R_Integer,
            FormatData::UnsignedInt8)
        ADD(Texture::Format::R16I, FormatType::R_Integer,
            FormatData::SignedInt16)
        ADD(Texture::Format::R16U, FormatType::R_Integer,
            FormatData::UnsignedInt16)
        ADD(Texture::Format::R32I, FormatType::R_Integer,
            FormatData::SignedInt32)
        ADD(Texture::Format::R32U, FormatType::R_Integer,
            FormatData::UnsignedInt32)

        ADD(Texture::Format::RG8_UNorm, FormatType::RG, FormatData::Normalized8)
        ADD(Texture::Format::RG8_SNorm, FormatType::RG,
            FormatData::SignedNormalized8)
        ADD(Texture::Format::RG16_UNorm, FormatType::RG,
            FormatData::Normalized16)
        ADD(Texture::Format::RG16_SNorm, FormatType::RG,
            FormatData::SignedNormalized16)
        ADD(Texture::Format::RG16F, FormatType::RG, FormatData::Float16)
        ADD(Texture::Format::RG32F, FormatType::RG, FormatData::Float32)
        ADD(Texture::Format::RG_ATI2N_UNorm, FormatType::RG,
            FormatData::RGTC_Normalized)
        ADD(Texture::Format::RG_ATI2N_SNorm, FormatType::RG,
            FormatData::RGTC_SignedNormalized)
        ADD(Texture::Format::RG11_EAC_UNorm, FormatType::RG,
            FormatData::EAC_Normalized)
        ADD(Texture::Format::RG11_EAC_SNorm, FormatType::RG,
            FormatData::EAC_SignedNormalized)

        ADD(Texture::Format::RG8I, FormatType::RG_Integer,
            FormatData::SignedInt8)
        ADD(Texture::Format::RG8U, FormatType::RG_Integer,
            FormatData::UnsignedInt8)
        ADD(Texture::Format::RG16I, FormatType::RG_Integer,
            FormatData::SignedInt16)
        ADD(Texture::Format::RG16U, FormatType::RG_Integer,
            FormatData::UnsignedInt16)
        ADD(Texture::Format::RG32I, FormatType::RG_Integer,
            FormatData::SignedInt32)
        ADD(Texture::Format::RG32U, FormatType::RG_Integer,
            FormatData::UnsignedInt32)

        //        ADD(Texture::Format::RG3B2, FormatType::RGB, FormatData::Normalized332)
        //        ADD(GL_RGB4, FormatType::RGB, FormatData::Normalized4)
        //        ADD(GL_RGB5, FormatType::RGB, FormatData::Normalized5)
        ADD(Texture::Format::R5G6B5, FormatType::RGB, FormatData::Normalized565)
        ADD(Texture::Format::RGB8_UNorm, FormatType::RGB,
            FormatData::Normalized8)
        ADD(Texture::Format::RGB8_SNorm, FormatType::RGB,
            FormatData::SignedNormalized8)
        //        ADD(GL_RGB10, FormatType::RGB, FormatData::Normalized10)
        //        ADD(GL_RGB12, FormatType::RGB, FormatData::Normalized12)
        ADD(Texture::Format::SRGB8, FormatType::RGB, FormatData::sRGB8)
        ADD(Texture::Format::RGB9E5, FormatType::RGB,
            FormatData::Normalized9_E5)
        ADD(Texture::Format::RG11B10F, FormatType::RGB,
            FormatData::Float11_11_10)
        ADD(Texture::Format::RGB16_UNorm, FormatType::RGB,
            FormatData::Normalized16)
        ADD(Texture::Format::RGB16_SNorm, FormatType::RGB,
            FormatData::SignedNormalized16)
        ADD(Texture::Format::RGB16F, FormatType::RGB, FormatData::Float16)
        ADD(Texture::Format::RGB32F, FormatType::RGB, FormatData::Float32)
        ADD(Texture::Format::RGB_DXT1, FormatType::RGB, FormatData::DXT1)
        ADD(Texture::Format::SRGB_DXT1, FormatType::RGB, FormatData::DXT1_sRGB)
        ADD(Texture::Format::RGB8_ETC1, FormatType::RGB, FormatData::ETC1)
        ADD(Texture::Format::RGB8_ETC2, FormatType::RGB, FormatData::ETC2)
        ADD(Texture::Format::SRGB8_ETC2, FormatType::RGB, FormatData::ETC2_sRGB)
        ADD(Texture::Format::RGB_BP_SIGNED_FLOAT, FormatType::RGB,
            FormatData::BPTC_Float)
        ADD(Texture::Format::RGB_BP_UNSIGNED_FLOAT, FormatType::RGB,
            FormatData::BPTC_UnsignedFloat)

        ADD(Texture::Format::RGB8I, FormatType::RGB_Integer,
            FormatData::SignedInt8)
        ADD(Texture::Format::RGB8U, FormatType::RGB_Integer,
            FormatData::UnsignedInt8)
        ADD(Texture::Format::RGB16I, FormatType::RGB_Integer,
            FormatData::SignedInt16)
        ADD(Texture::Format::RGB16U, FormatType::RGB_Integer,
            FormatData::UnsignedInt16)
        ADD(Texture::Format::RGB32I, FormatType::RGB_Integer,
            FormatData::SignedInt32)
        ADD(Texture::Format::RGB32U, FormatType::RGB_Integer,
            FormatData::UnsignedInt32)

        //        ADD(GL_RGBA2, FormatType::RGBA, FormatData::Normalized2)
        ADD(Texture::Format::RGBA4, FormatType::RGBA, FormatData::Normalized4)
        ADD(Texture::Format::RGB5A1, FormatType::RGBA,
            FormatData::Normalized555_1)
        ADD(Texture::Format::RGBA8_UNorm, FormatType::RGBA,
            FormatData::Normalized8)
        ADD(Texture::Format::RGBA8_SNorm, FormatType::RGBA,
            FormatData::SignedNormalized8)
        //        ADD(GL_RGB10_A2, FormatType::RGBA, FormatData::Normalized10_10_10_2)
        //        ADD(GL_RGBA12, FormatType::RGBA, FormatData::Normalized12)
        ADD(Texture::Format::RGBA16_UNorm, FormatType::RGBA,
            FormatData::Normalized16)
        ADD(Texture::Format::RGBA16_SNorm, FormatType::RGBA,
            FormatData::SignedNormalized16)
        ADD(Texture::Format::SRGB8_Alpha8, FormatType::RGBA, FormatData::sRGB8)
        ADD(Texture::Format::RGBA16F, FormatType::RGBA, FormatData::Float16)
        ADD(Texture::Format::RGBA32F, FormatType::RGBA, FormatData::Float32)
        ADD(Texture::Format::RGBA_DXT1, FormatType::RGBA, FormatData::DXT1)
        ADD(Texture::Format::SRGB_Alpha_DXT1, FormatType::RGBA,
            FormatData::DXT1_sRGB)
        ADD(Texture::Format::RGBA_DXT3, FormatType::RGBA, FormatData::DXT3)
        ADD(Texture::Format::SRGB_Alpha_DXT3, FormatType::RGBA,
            FormatData::DXT3_sRGB)
        ADD(Texture::Format::RGBA_DXT5, FormatType::RGBA, FormatData::DXT5)
        ADD(Texture::Format::SRGB_Alpha_DXT5, FormatType::RGBA,
            FormatData::DXT5_sRGB)
        ADD(Texture::Format::RGBA8_ETC2_EAC, FormatType::RGBA,
            FormatData::ETC2_Alpha)
        ADD(Texture::Format::SRGB8_Alpha8_ETC2_EAC, FormatType::RGBA,
            FormatData::ETC2_Alpha_sRGB)
        ADD(Texture::Format::RGB8_PunchThrough_Alpha1_ETC2, FormatType::RGBA,
            FormatData::ETC2_Alpha1)
        ADD(Texture::Format::SRGB8_PunchThrough_Alpha1_ETC2, FormatType::RGBA,
            FormatData::ETC2_Alpha1_sRGB)
        ADD(Texture::Format::RGB_BP_UNorm, FormatType::RGBA,
            FormatData::BPTC_Normalized)
        ADD(Texture::Format::SRGB_BP_UNorm, FormatType::RGBA,
            FormatData::BPTC_Normalized_sRGB)

        ADD(Texture::Format::RGBA8I, FormatType::RGBA_Integer,
            FormatData::SignedInt8)
        ADD(Texture::Format::RGBA8U, FormatType::RGBA_Integer,
            FormatData::UnsignedInt8)
        ADD(Texture::Format::RGB10A2, FormatType::RGBA_Integer,
            FormatData::UnsignedInt10_10_10_2)
        ADD(Texture::Format::RGBA16I, FormatType::RGBA_Integer,
            FormatData::SignedInt16)
        ADD(Texture::Format::RGBA16U, FormatType::RGBA_Integer,
            FormatData::UnsignedInt16)
        ADD(Texture::Format::RGBA32I, FormatType::RGBA_Integer,
            FormatData::SignedInt32)
        ADD(Texture::Format::RGBA32U, FormatType::RGBA_Integer,
            FormatData::UnsignedInt32)

        ADD(Texture::Format::D16, FormatType::DepthStencil, FormatData::D16)
        //        ADD(Texture::Format::D24, FormatType::DepthStencil, FormatData::D24)
        ADD(Texture::Format::D32, FormatType::DepthStencil, FormatData::D32)
        ADD(Texture::Format::D32F, FormatType::DepthStencil, FormatData::D32F)
        ADD(Texture::Format::D24S8, FormatType::DepthStencil,
            FormatData::D24_S8)
        ADD(Texture::Format::D32FS8X24, FormatType::DepthStencil,
            FormatData::D32F_S8)
        ADD(Texture::Format::S8, FormatType::DepthStencil, FormatData::S8)
#undef ADD
    }
} // namespace

TextureProperties::TextureProperties(PropertiesEditor *propertiesEditor)
    : QWidget(propertiesEditor)
    , mPropertiesEditor(*propertiesEditor)
    , mUi(new Ui::TextureProperties)
{
    mUi->setupUi(this);
    mUi->sourceType->setAllowNoSelection(true);

    buildFormatMappings();

    connect(mUi->fileNew, &QToolButton::clicked, [this]() {
        mPropertiesEditor.saveCurrentItemFileAs(FileDialog::TextureExtensions);
    });
    connect(mUi->fileBrowse, &QToolButton::clicked, [this]() {
        mPropertiesEditor.openCurrentItemFile(FileDialog::TextureExtensions);
        updateWidgets();
        applyFileFormat();
    });
    connect(mUi->file, qOverload<int>(&ReferenceComboBox::activated), this,
        &TextureProperties::applyFileFormat);
    connect(mUi->file, &ReferenceComboBox::textRequired,
        [](auto data) { return FileDialog::getFileTitle(data.toString()); });
    connect(mUi->file, &ReferenceComboBox::listRequired, [this]() {
        return mPropertiesEditor.getFileNames(Item::Type::Texture, true);
    });
    connect(mUi->file, &ReferenceComboBox::currentDataChanged, this,
        &TextureProperties::updateWidgets);

    connect(mUi->sourceType, &DataComboBox::currentDataChanged, this,
        &TextureProperties::updateWidgets);
    connect(mUi->sourceType, qOverload<int>(&QComboBox::activated), this,
        &TextureProperties::applyFileFormat);
    connect(mUi->target, &DataComboBox::currentDataChanged, this,
        &TextureProperties::updateWidgets);
    connect(mUi->formatType, &DataComboBox::currentDataChanged, this,
        &TextureProperties::updateFormatDataWidget);
    connect(mUi->formatData, &DataComboBox::currentDataChanged, this,
        &TextureProperties::updateFormat);

    fillComboBox<Texture::SourceType>(mUi->sourceType,
        {
            { "Video", Texture::SourceType::Video },
            { "Audio Spectrum", Texture::SourceType::AudioSpectrum },
            { "Audio Samples", Texture::SourceType::AudioSamples },
        });

    fillComboBox<Texture::Target>(mUi->target,
        {
            { "1D Texture", Texture::Target::Target1D },
            { "1D Texture Array", Texture::Target::Target1DArray },
            { "2D Texture", Texture::Target::Target2D },
            //{ "2D Texture Multisample", Texture::Target::Target2DMultisample },
            { "2D Texture Array", Texture::Target::Target2DArray },
            //{ "2D Texture Multisample Array", Texture::Target::Target2DMultisampleArray },
            { "3D Texture", Texture::Target::Target3D },
            { "CubeMap Texture", Texture::Target::TargetCubeMap },
            { "CubeMap Texture Array", Texture::Target::TargetCubeMapArray },
            //{ "Rectangle Texture", Texture::Target::TargetRectangle },
            //{ "Buffer Texture", Texture::Target::TargetBuffer },
        });

    fillComboBox<FormatType>(mUi->formatType,
        {
            { "R", FormatType::R },
            { "RG", FormatType::RG },
            { "RGB", FormatType::RGB },
            { "RGBA", FormatType::RGBA },
            { "R Integer", FormatType::R_Integer },
            { "RG Integer", FormatType::RG_Integer },
            { "RGB Integer", FormatType::RGB_Integer },
            { "RGBA Integer", FormatType::RGBA_Integer },
            { "Depth / Stencil", FormatType::DepthStencil },
        });

    updateWidgets();
}

TextureProperties::~TextureProperties()
{
    delete mUi;
}

TextureKind TextureProperties::currentTextureKind() const
{
    if (QObject::sender() == mUi->target)
        mPropertiesEditor.updateModel();

    if (auto texture = mPropertiesEditor.model().item<Texture>(
            mPropertiesEditor.currentModelIndex()))
        return getKind(*texture);
    return { };
}

bool TextureProperties::hasFile() const
{
    if (QObject::sender() == mUi->file)
        mPropertiesEditor.updateModel();

    if (auto texture = mPropertiesEditor.model().item<Texture>(
            mPropertiesEditor.currentModelIndex()))
        return !texture->fileName.isEmpty();
    return false;
}

void TextureProperties::addMappings(QDataWidgetMapper &mapper)
{
    mapper.addMapping(mUi->file, SessionModel::FileName);
    mapper.addMapping(mUi->sourceType, SessionModel::TextureSourceType);
    mapper.addMapping(mUi->audioVolume, SessionModel::TextureAudioVolume);
    mapper.addMapping(mUi->target, SessionModel::TextureTarget);
    mapper.addMapping(this, SessionModel::TextureFormat);
    mapper.addMapping(mUi->width, SessionModel::TextureWidth);
    mapper.addMapping(mUi->height, SessionModel::TextureHeight);
    mapper.addMapping(mUi->depth, SessionModel::TextureDepth);
    mapper.addMapping(mUi->levels, SessionModel::TextureLevels);
    mapper.addMapping(mUi->layers, SessionModel::TextureLayers);
    mapper.addMapping(mUi->samples, SessionModel::TextureSamples);
    mapper.addMapping(mUi->flipVertically, SessionModel::TextureFlipVertically);
}

void TextureProperties::setFormat(QVariant value)
{
    const auto format = static_cast<Texture::Format>(value.toInt());
    if (mFormat != format) {
        const auto it = gTypeDataByFormat.find(format);
        if (it != gTypeDataByFormat.end()) {
            mFormat = format;
            mUi->formatType->setCurrentData(it->second.first);
            mUi->formatData->setCurrentData(it->second.second);
            Q_EMIT formatChanged();
        } else {
            Q_ASSERT(!"not handled format");
        }
    }
}

void TextureProperties::updateWidgets()
{
    const auto fileName = mUi->file->currentData().toString();
    const auto sourceType = static_cast<Texture::SourceType>(
        mUi->sourceType->currentData().toInt());
    const auto hasSource = (sourceType != Texture::SourceType::NoSource);
    const auto hasAudioSource = isAudioSource(sourceType);
    const auto kind = currentTextureKind();
    setFormVisibility(mUi->formLayout, mUi->labelSourceType, mUi->sourceType,
        hasSource);
    setFormVisibility(mUi->formLayout, mUi->labelTarget, mUi->target, true);
    setFormVisibility(mUi->formLayout, mUi->labelFormat, mUi->formatType, true);
    setFormVisibility(mUi->formLayout, mUi->labelFormat, mUi->formatData, true);
    setFormVisibility(mUi->formLayout, mUi->labelWidth, mUi->width, true);
    setFormVisibility(mUi->formLayout, mUi->labelHeight, mUi->height,
        (kind.dimensions > 1 && !kind.cubeMap));
    setFormVisibility(mUi->formLayout, mUi->labelDepth, mUi->depth,
        kind.dimensions > 2);
    setFormVisibility(mUi->formLayout, mUi->labelLayers, mUi->layers,
        kind.array);
    setFormVisibility(mUi->formLayout, mUi->labelSamples, mUi->samples,
        !hasSource);
    setFormVisibility(mUi->formLayout, mUi->labelFlipVertically,
        mUi->flipVertically,
        !FileDialog::isEmptyOrUntitled(fileName)
            && (kind.dimensions == 2 || kind.cubeMap));
    setFormVisibility(mUi->formLayout, mUi->labelAudioVolume, mUi->audioVolume,
        hasAudioSource);
}

void TextureProperties::updateFormatDataWidget(QVariant formatType)
{
    auto data = gDataByType[static_cast<FormatType>(formatType.toInt())];
    auto current = mUi->formatData->currentData();

    mSuspendUpdateFormat = true;

    mUi->formatData->clear();

    const auto formats =
        std::initializer_list<std::pair<const char *, FormatData>>{
            //        { "3/3/2 Bit", FormatData::Normalized332 },
            { "4 Bit", FormatData::Normalized4 },
            { "5/6/5 Bit", FormatData::Normalized565 },
            { "5/5/5/1 Bit", FormatData::Normalized555_1 },
            { "8 Bit", FormatData::Normalized8 },
            { "8 Bit sRGB", FormatData::sRGB8 },
            { "8 Bit Signed", FormatData::SignedNormalized8 },
            { "8 Bit Unsigned Int", FormatData::UnsignedInt8 },
            { "8 Bit Signed Int", FormatData::SignedInt8 },
            { "9 Bit, 5 Bit Exponent", FormatData::Normalized9_E5 },
            { "10 Bit", FormatData::Normalized10 },
            { "10/10/10/2 Bit", FormatData::Normalized10_10_10_2 },
            { "10/10/10/2 Bit Unsigned Int",
                FormatData::UnsignedInt10_10_10_2 },
            { "11/11/10 Bit Float", FormatData::Float11_11_10 },
            { "16 Bit", FormatData::Normalized16 },
            { "16 Bit Signed", FormatData::SignedNormalized16 },
            { "16 Bit Float", FormatData::Float16 },
            { "16 Bit Unsigned Int", FormatData::UnsignedInt16 },
            { "16 Bit Signed Int", FormatData::SignedInt16 },
            { "32 Bit Float", FormatData::Float32 },
            { "32 Bit Unsigned Int", FormatData::UnsignedInt32 },
            { "32 Bit Signed Int", FormatData::SignedInt32 },
            { "16 Bit Depth", FormatData::D16 },
            { "32 Bit Depth", FormatData::D32 },
            { "32 Bit Float Depth", FormatData::D32F },
            { "24 Bit Depth / 8 Bit Stencil", FormatData::D24_S8 },
            { "32 Bit Float Depth / 8 Bit Stencil", FormatData::D32F_S8 },
            { "8 Bit Stencil", FormatData::S8 },
            { "DXT1", FormatData::DXT1 },
            { "DXT1 sRGB", FormatData::DXT1_sRGB },
            { "DXT3", FormatData::DXT3 },
            { "DXT3 sRGB", FormatData::DXT3_sRGB },
            { "DXT5", FormatData::DXT5 },
            { "DXT5 sRGB", FormatData::DXT5_sRGB },
            { "RGTC", FormatData::RGTC_Normalized },
            { "RGTC Signed", FormatData::RGTC_SignedNormalized },
            { "EAC", FormatData::EAC_Normalized },
            { "EAC Signed", FormatData::EAC_SignedNormalized },
            { "ETC1", FormatData::ETC1 },
            { "ETC2", FormatData::ETC2 },
            { "ETC2 sRGB", FormatData::ETC2_sRGB },
            { "ETC2 Alpha", FormatData::ETC2_Alpha },
            { "ETC2 Alpha sRGB", FormatData::ETC2_Alpha_sRGB },
            { "ETC2 Alpha1", FormatData::ETC2_Alpha1 },
            { "ETC2 Alpha1 sRGB", FormatData::ETC2_Alpha1_sRGB },
            { "BPTC Float", FormatData::BPTC_Float },
            { "BPTC Unsigned Float", FormatData::BPTC_UnsignedFloat },
            { "BPTC Normalized", FormatData::BPTC_Normalized },
            { "BPTC Normalized sRGB", FormatData::BPTC_Normalized_sRGB },
        };
    for (auto kv : formats)
        if (std::find(data.cbegin(), data.cend(), kv.second) != data.cend())
            mUi->formatData->addItem(kv.first, kv.second);

    mUi->formatData->setCurrentIndex(-1);

    mSuspendUpdateFormat = false;

    auto index = mUi->formatData->findData(current);
    mUi->formatData->setCurrentIndex(index == -1 ? 0 : index);
}

void TextureProperties::updateFormat(QVariant formatData)
{
    if (!mSuspendUpdateFormat) {
        auto type =
            static_cast<FormatType>(mUi->formatType->currentData().toInt());
        auto data = static_cast<FormatData>(formatData.toInt());
        setFormat(gFormatByTypeData[std::make_pair(type, data)]);
    }
}

void TextureProperties::applyFileFormat()
{
    const auto fileName = mUi->file->currentData().toString();
    auto sourceType = static_cast<Texture::SourceType>(
        mUi->sourceType->currentData().toInt());
    const auto sourceTypeSelected = QObject::sender() == mUi->sourceType;
    if (FileDialog::isAudioFileName(fileName) && !sourceTypeSelected) {
        sourceType = Texture::SourceType::AudioSpectrum;
        mUi->sourceType->setCurrentData(sourceType);
    } else if (FileDialog::isMediaFileName(fileName) && !sourceTypeSelected) {
        sourceType = Texture::SourceType::Video;
        mUi->sourceType->setCurrentData(sourceType);
    } else if (!FileDialog::isMediaFileName(fileName)
        && sourceType != Texture::SourceType::NoSource) {
        sourceType = Texture::SourceType::NoSource;
        mUi->sourceType->setCurrentData(sourceType);
    }

    auto item = Texture();
    item.sourceType = sourceType;
    item.height = mUi->height->text();
    if (initializeTextureSource(item)) {
        mUi->target->setCurrentData(item.target);
        setFormat(item.format);
        mUi->height->setText(item.height);
        mUi->depth->setText(item.depth);
        mUi->layers->setText(item.layers);
        mUi->samples->setCurrentText(QString::number(item.samples));
        if (isAudioSource(sourceType))
            return;
    }

    auto texture = TextureData();
    if (Singletons::fileCache().getTexture(MediaSource{ fileName, sourceType },
            &texture)
        && !texture.isNull()) {
        // automatically expand to 4 components
        // since 3 are usually not supported by device
        auto format = texture.format();
        if (format == Texture::Format::RGB8_UNorm)
            format = Texture::Format::RGBA8_UNorm;
        setFormat(format);

        mUi->target->setCurrentData(texture.getTarget());
        mUi->width->setText(QString::number(texture.width()));
        mUi->height->setText(QString::number(texture.height()));
        mUi->depth->setText(QString::number(texture.depth()));
        mUi->layers->setText(QString::number(texture.layers()));
    }
}
