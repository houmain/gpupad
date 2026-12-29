#include "SessionProperties.h"
#include "../SessionModel.h"
#include "PropertiesEditor.h"
#include "ui_SessionProperties.h"
#include "Singletons.h"
#if defined(OPENGL_ENABLED)
#  include "render/opengl/GLWindow.h"
#endif
#if defined(VULKAN_ENABLED)
#  include "render/vulkan/VKWindow.h"
#endif
#include <QDataWidgetMapper>
#include <QDir>
#include <QLibrary>
#include <QMenu>
#include <QSignalBlocker>
#include <algorithm>

namespace {
    bool isNull(const AdapterIdentity::UUID &uuid)
    {
        return std::ranges::all_of(uuid, [](auto byte) { return byte == 0; });
    }

    bool isNull(const AdapterIdentity::LUID &luid)
    {
        return std::ranges::all_of(luid, [](auto byte) { return byte == 0; });
    }

    bool isSameAdapter(const AdapterIdentity &a, const AdapterIdentity &b)
    {
        if (a == b)
            return true;

        if (!isNull(a.deviceLUID) && a.deviceLUID == b.deviceLUID)
            return true;

        if (!isNull(a.driverUUID) && a.driverUUID == b.driverUUID)
            for (const auto &aDeviceUUID : a.deviceUUIDs)
                if (!isNull(aDeviceUUID))
                    for (const auto &bDeviceUUID : b.deviceUUIDs)
                        if (aDeviceUUID == bDeviceUUID)
                            return true;

        return false;
    }

    QString getAdapterName(const AdapterIdentity &adapter, int index)
    {
        if (!adapter.name.isEmpty())
            return adapter.name;
        return QString("Adapter %1").arg(index + 1);
    }
} // namespace

VariantMapModel::VariantMapModel(QObject *parent) : QAbstractItemModel(parent)
{
}

QModelIndex VariantMapModel::index(int row, int column,
    const QModelIndex &parent) const
{
    return createIndex(row, column, nullptr);
}

QModelIndex VariantMapModel::parent(const QModelIndex &child) const
{
    return QModelIndex();
}

int VariantMapModel::rowCount(const QModelIndex &parent) const
{
    return 1;
}

QVariant VariantMapModel::data(const QModelIndex &index, int role) const
{
    if (index.row() != 0 || (role != Qt::EditRole && role != Qt::DisplayRole))
        return {};

    const auto it = mVariantMap.find(getColumnKey(index.column()));
    if (it == mVariantMap.end())
        return getColumnDefaultValue(index.column());

    return it.value();
}

bool VariantMapModel::setData(const QModelIndex &index, const QVariant &value,
    int role)
{
    if (index.row() != 0 || role != Qt::EditRole)
        return {};

    const auto key = getColumnKey(index.column());
    if (key.isEmpty())
        return false;

    mVariantMap[key] = value;
    return true;
}

//-------------------------------------------------------------------------

int ShaderCompilerSettingsModel::columnCount(const QModelIndex &parent) const
{
    return Session::ShaderCompilerSetting::COUNT;
}

QString ShaderCompilerSettingsModel::getColumnKey(int column) const
{
    const auto metaEnum = QMetaEnum::fromType<Session::ShaderCompilerSetting>();
    if (auto key = metaEnum.key(column))
        return key;
    return {};
}

QVariant ShaderCompilerSettingsModel::getColumnDefaultValue(int column) const
{
    using enum Session::ShaderCompilerSetting;
    auto setting = static_cast<Session::ShaderCompilerSetting>(column);
    switch (setting) {
    case autoSampledTextures: return false;
    case autoMapBindings:
    case autoMapLocations:
    case vulkanRulesRelaxed:  return true;
    case spirvVersion:        return {};
    case shaderModel:         return QString{};
    case COUNT:               break;
    }
    return {};
}

//-------------------------------------------------------------------------

SessionProperties::SessionProperties(PropertiesEditor *propertiesEditor)
    : QWidget(propertiesEditor)
    , mPropertiesEditor(*propertiesEditor)
    , mUi(new Ui::SessionProperties)
    , mShaderCompilerSettingsModel(new ShaderCompilerSettingsModel(this))
    , mShaderCompilerSettingsMapper(new QDataWidgetMapper(this))
{
    mUi->setupUi(this);

    auto menu = new QMenu(mUi->addLibrary);
    mUi->addLibrary->setMenu(menu);
    mUi->addLibrary->setStyleSheet("QToolButton::menu-indicator { image: none; }");
    mUi->addLibrary->setPopupMode(QToolButton::InstantPopup);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        auto names = QStringList();
        for (const auto &entry : enumerateApplicationPaths(LibrariesDir,
                 QDir::Dirs | QDir::Files)) {
            if (entry.isDir())
                names.append(entry.fileName());
            else if (entry.suffix() == "js" || QLibrary::isLibrary(entry.fileName()))
                names.append(entry.completeBaseName());
        }
        names.removeDuplicates();
        names.sort(Qt::CaseInsensitive);
        for (const auto &name : names)
            menu->addAction(name, this, [this, name] { addLibrary(name); });
    });

    fillComboBox<Session::Renderer>(mUi->renderer, true);

    for (auto milliseconds = 50; milliseconds <= 500; milliseconds += 50)
        mUi->audioBufferSize->addItem(
            QString("%1 ms").arg(milliseconds), milliseconds);

    for (auto i = 1; i <= 4; ++i) {
        auto version = QString("1.%1").arg(i);
        mUi->apiVersion->addItem(version, version);
    }

    fillComboBox<Session::ShaderLanguage>(mUi->shaderLanguage);
    removeComboBoxItem(mUi->shaderLanguage, "None");
#if !defined(SLANG_ENABLED)
    removeComboBoxItem(mUi->shaderLanguage, "Slang");
#endif

    mShaderCompilerSettingsMapper->setModel(mShaderCompilerSettingsModel);
    mShaderCompilerSettingsMapper->setCurrentModelIndex(
        mShaderCompilerSettingsModel->index(0, 0));

    mShaderCompilerSettingsMapper->addMapping(mUi->spirvVersion,
        Session::ShaderCompilerSetting::spirvVersion);
    mShaderCompilerSettingsMapper->addMapping(mUi->shaderModel,
        Session::ShaderCompilerSetting::shaderModel);
    mShaderCompilerSettingsMapper->addMapping(mUi->autoMapBindings,
        Session::ShaderCompilerSetting::autoMapBindings);
    mShaderCompilerSettingsMapper->addMapping(mUi->autoMapLocations,
        Session::ShaderCompilerSetting::autoMapLocations);
    mShaderCompilerSettingsMapper->addMapping(mUi->autoSampledTextures,
        Session::ShaderCompilerSetting::autoSampledTextures);
    mShaderCompilerSettingsMapper->addMapping(mUi->vulkanRulesRelaxed,
        Session::ShaderCompilerSetting::vulkanRulesRelaxed);

    for (auto i = 0; i <= 6; ++i) {
        auto version = QString("1.%1").arg(i);
        mUi->spirvVersion->addItem(version, version);
    }

    connect(mUi->renderer, &DataComboBox::currentDataChanged, this,
        &SessionProperties::updateShaderCompiler);
    connect(mUi->apiVersion, &DataComboBox::currentDataChanged, this,
        &SessionProperties::updateAdapters);
    connect(mUi->adapter, &DataComboBox::currentDataChanged, this,
        &SessionProperties::selectAdapter);
    connect(mUi->shaderLanguage, &DataComboBox::currentDataChanged, this,
        &SessionProperties::updateShaderCompiler);
    connect(mUi->shaderCompiler, &DataComboBox::currentDataChanged, this,
        &SessionProperties::updateShaderModels);
    connect(mUi->shaderCompiler, &DataComboBox::currentDataChanged, this,
        &SessionProperties::updateWidgets);

    updateShaderCompiler();
    updateWidgets();
}

SessionProperties::~SessionProperties()
{
    delete mUi;
}

void SessionProperties::addMappings(QDataWidgetMapper &mapper)
{
    mapper.addMapping(mUi->name, SessionModel::Name);
    mapper.addMapping(mUi->renderer, SessionModel::SessionRenderer);
    mapper.addMapping(this, SessionModel::SessionLibraries, "libraries");
    mapper.addMapping(mUi->audioBufferSize,
        SessionModel::SessionAudioBufferSize);
    mapper.addMapping(mUi->audioChunkSize,
        SessionModel::SessionAudioChunkSize);
    mapper.addMapping(mUi->audioSampleRate,
        SessionModel::SessionAudioSampleRate);
    mapper.addMapping(mUi->apiVersion, SessionModel::SessionApiVersion);
    mapper.addMapping(mUi->shaderLanguage, SessionModel::SessionShaderLanguage);
    mapper.addMapping(mUi->shaderCompiler, SessionModel::SessionShaderCompiler);
    mapper.addMapping(mUi->shaderPreamble, SessionModel::SessionShaderPreamble);
    mapper.addMapping(mUi->shaderIncludePaths,
        SessionModel::SessionShaderIncludePaths);

    mapper.addMapping(mUi->reverseCulling, SessionModel::SessionReverseCulling);
    mapper.addMapping(mUi->flipViewport, SessionModel::SessionFlipViewport);
}

QStringList SessionProperties::libraries() const
{
    auto names = mUi->libraries->text().split(',');
    for (auto &name : names)
        name = name.trimmed();
    names.removeAll(QString());
    return names;
}

void SessionProperties::setLibraries(const QStringList &names)
{
    if (names != libraries())
        mUi->libraries->setText(names.join(", "));
}

void SessionProperties::addLibrary(const QString &name)
{
    auto names = libraries();
    if (!names.contains(name)) {
        names.append(name);
        setLibraries(names);
        mPropertiesEditor.updateModel();
    }
}

void SessionProperties::submitShaderCompilerSettings()
{
    mShaderCompilerSettingsMapper->submit();

    mPropertiesEditor.model().setField(mPropertiesEditor.currentModelIndex(),
        SessionModel::SessionShaderCompilerSettings,
        mShaderCompilerSettingsModel->variantMap());
}

void SessionProperties::updateAdapters()
{
    const auto renderer =
        static_cast<Session::Renderer>(mUi->renderer->currentData().toInt());

    mAdapters.clear();
    switch (renderer) {
    case Session::Renderer::OpenGL:
#if defined(OPENGL_ENABLED)
        mAdapters.append(GLWindow::getAdapterIdentity());
#endif
        break;

    case Session::Renderer::Vulkan:
    case Session::Renderer::Direct3D:
#if defined(VULKAN_ENABLED)
        mAdapters = VKWindow::getAdapterIdentities();
#endif
        break;
    }
    if (mAdapters.isEmpty())
        mAdapters.push_back(AdapterIdentity{ "None" });

    {
        const auto signalBlocker = QSignalBlocker(mUi->adapter);
        mUi->adapter->clear();
        for (auto i = 0; i < mAdapters.size(); ++i)
            mUi->adapter->addItem(getAdapterName(mAdapters[i], i), i);

        for (auto i = 0; i < mAdapters.size(); ++i)
            if (isSameAdapter(mAdapters[i], Singletons::selectedAdapter())) {
                mUi->adapter->setCurrentIndex(i);
                break;
            }
    }
    selectAdapter(mUi->adapter->currentData());
}

void SessionProperties::selectAdapter(QVariant data)
{
    const auto apiVersion = mUi->apiVersion->currentData().toString();
    const auto adapterIndex = data.toInt();
    if (adapterIndex < mAdapters.size()) {
        const auto adapter = mAdapters[adapterIndex];
        Singletons::selectAdapter(adapter, apiVersion);
    }
}

void SessionProperties::updateShaderCompiler()
{
    const auto renderer =
        static_cast<Session::Renderer>(mUi->renderer->currentData().toInt());
    const auto language = static_cast<Session::ShaderLanguage>(
        mUi->shaderLanguage->currentData().toInt());
    const auto selectedCompiler = mUi->shaderCompiler->currentData();

    const auto getShaderCompilers =
        [&]() -> std::vector<std::pair<const char *, Session::ShaderCompiler>> {
        if (language == Session::ShaderLanguage::Slang)
            return {
                { "Slang", Session::ShaderCompiler::Slang },
            };

        switch (renderer) {
        case Session::Renderer::OpenGL:
            if (language == Session::ShaderLanguage::GLSL)
                return {
                    { "Driver", Session::ShaderCompiler::Driver },
                    { "glslang", Session::ShaderCompiler::glslang },
                };
            return {
                { "glslang", Session::ShaderCompiler::glslang },
            };

        case Session::Renderer::Vulkan:
            if (language == Session::ShaderLanguage::GLSL)
                return {
                    { "glslang", Session::ShaderCompiler::glslang },
                };
            return {
                { "glslang", Session::ShaderCompiler::glslang },
                { "DXC", Session::ShaderCompiler::DXC },
            };

        case Session::Renderer::Direct3D:
            if (language == Session::ShaderLanguage::GLSL)
                return {
                    { "glslang / SPIRV-Cross",
                        Session::ShaderCompiler::glslang },
                };
            return {
#if defined(DXC_ENABLED)
                { "DXC", Session::ShaderCompiler::DXC },
#endif
                { "D3DCompiler", Session::ShaderCompiler::D3DCompiler },
#if !defined(DXC_ENABLED)
                { "DXC", Session::ShaderCompiler::DXC },
#endif
            };
        }
        return {};
    };

    fillComboBox<Session::ShaderCompiler>(mUi->shaderCompiler,
        getShaderCompilers());
    if (const auto index = mUi->shaderCompiler->findData(selectedCompiler);
        index >= 0)
        mUi->shaderCompiler->setCurrentIndex(index);

    mShaderCompilerSettingsModel->setVariantMap(mPropertiesEditor.model()
            .data(mPropertiesEditor.currentModelIndex(),
                SessionModel::SessionShaderCompilerSettings)
            .toMap());
    mShaderCompilerSettingsMapper->revert();

    updateShaderModels();
    updateAdapters();
    updateWidgets();
}

void SessionProperties::updateShaderModels()
{
    using SC = Session::ShaderCompiler;
    using SCS = Session::ShaderCompilerSetting;

    const auto compiler = static_cast<SC>(
        mUi->shaderCompiler->currentData().toInt());
    const auto modelIndex = mShaderCompilerSettingsModel->index(
        0, SCS::shaderModel);
    const auto selectedModel =
        mShaderCompilerSettingsModel->data(modelIndex, Qt::EditRole).toString();

    const auto signalBlocker = QSignalBlocker(mUi->shaderModel);
    mUi->shaderModel->clear();
    auto defaultModel = QString{};

    switch (compiler) {
    case SC::DXC:
        defaultModel = QStringLiteral("6.5");
        for (auto minor = 0; minor <= 9; ++minor) {
            const auto model = QStringLiteral("6.%1").arg(minor);
            mUi->shaderModel->addItem(model, model);
        }
        break;

    case SC::D3DCompiler:
        defaultModel = QStringLiteral("5.1");
        for (const auto &model : { "4.0", "4.1", "5.0", "5.1" })
            mUi->shaderModel->addItem(model, model);
        break;

    case SC::Driver:
    case SC::glslang:
    case SC::Slang: break;
    }

    auto comboIndex = mUi->shaderModel->findData(
        selectedModel.isEmpty() ? defaultModel : selectedModel);
    if (comboIndex < 0 && mUi->shaderModel->count())
        comboIndex = mUi->shaderModel->findData(defaultModel);
    mUi->shaderModel->setCurrentIndex(comboIndex);
    mShaderCompilerSettingsModel->setData(modelIndex,
        mUi->shaderModel->currentData(), Qt::EditRole);
}

void SessionProperties::updateWidgets()
{
    const auto renderer =
        static_cast<Session::Renderer>(mUi->renderer->currentData().toInt());
    const auto language = static_cast<Session::ShaderLanguage>(
        mUi->shaderLanguage->currentData().toInt());
    const auto shaderCompiler = static_cast<Session::ShaderCompiler>(
        mUi->shaderCompiler->currentData().toInt());

    const auto hasOpenGLRenderer = (renderer == Session::Renderer::OpenGL);
    setFormVisibility(mUi->formLayout, mUi->labelApiVersion, mUi->apiVersion,
        (renderer == Session::Renderer::Vulkan));
    setFormVisibility(mUi->formLayout, mUi->labelAdapter, mUi->adapter, true);
    setFormVisibility(mUi->formLayout, mUi->labelShaderLanguage,
        mUi->shaderLanguage, true);
    setFormVisibility(mUi->formLayout, mUi->labelShaderCompiler,
        mUi->shaderCompiler, (language != Session::ShaderLanguage::Slang));
    setFormVisibility(mUi->formLayout, mUi->labelLibraries,
        mUi->libraryPanel, true);

    using SCS = Session::ShaderCompilerSetting;
    const auto hasSetting = [&](SCS setting) {
        return shaderCompilerHasSetting(shaderCompiler, renderer, setting);
    };
    const auto hasShaderCompilerSettings =
        hasSetting(SCS::spirvVersion) || hasSetting(SCS::shaderModel)
        || hasSetting(SCS::autoMapBindings)
        || hasSetting(SCS::autoMapLocations)
        || hasSetting(SCS::autoSampledTextures)
        || hasSetting(SCS::vulkanRulesRelaxed);

    mUi->rendererOptions->setVisible(!hasOpenGLRenderer);
    mUi->shaderCompilerSettings->setVisible(hasShaderCompilerSettings);

    setFormVisibility(mUi->shaderCompilerSettingsLayout, mUi->labelSprivVersion,
        mUi->spirvVersion, hasSetting(SCS::spirvVersion));
    setFormVisibility(mUi->shaderCompilerSettingsLayout, mUi->labelShaderModel,
        mUi->shaderModel,
        language == Session::ShaderLanguage::HLSL
            && hasSetting(SCS::shaderModel));
    mUi->autoMapBindings->setVisible(hasSetting(SCS::autoMapBindings));
    mUi->autoMapLocations->setVisible(hasSetting(SCS::autoMapLocations));
    mUi->autoSampledTextures->setVisible(hasSetting(SCS::autoSampledTextures));
    mUi->vulkanRulesRelaxed->setVisible(hasSetting(SCS::vulkanRulesRelaxed));
}
