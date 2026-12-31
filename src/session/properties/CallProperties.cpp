#include "CallProperties.h"
#include "../SessionModel.h"
#include "PropertiesEditor.h"
#include "Settings.h"
#include "Singletons.h"
#include "Theme.h"
#include "editors/source/SyntaxHighlighter.h"
#include "ui_CallProperties.h"
#include <QDataWidgetMapper>

CallProperties::CallProperties(PropertiesEditor *propertiesEditor, bool group)
    : QWidget(propertiesEditor)
    , mPropertiesEditor(*propertiesEditor)
    , mUi(new Ui::CallProperties)
    , mGroup(group)
{
    mUi->setupUi(this);

    if (!mGroup) {
        auto &settings = Singletons::settings();
        auto code = mUi->code;
        code->setFont(settings.font());
        connect(&settings, &Settings::fontChanged, code, &QPlainTextEdit::setFont);
        const auto applyTheme = [code](const Theme &theme) {
            code->setPalette(theme.palette());
            delete code->findChild<SyntaxHighlighter *>();
            auto highlighter = new SyntaxHighlighter(SourceType::JavaScript,
                theme, false, code);
            highlighter->setDocument(code->document());
        };
        applyTheme(settings.editorTheme());
        connect(&settings, &Settings::editorThemeChanged, code, applyTheme);
    }

    fillComboBox<Call::CallType>(mUi->type);
    fillComboBox<Call::PrimitiveType>(mUi->primitiveType);
    fillComboBox<Call::ExecuteOn>(mUi->executeOn);

    connect(mUi->type, &DataComboBox::currentDataChanged, this,
        &CallProperties::updateWidgets);
    connect(mUi->resource, &ReferenceComboBox::currentDataChanged, this,
        &CallProperties::updateWidgets);
    connect(mUi->indexBufferBlock, &ReferenceComboBox::currentDataChanged, this,
        &CallProperties::updateWidgets);
    connect(mUi->primitiveType, &DataComboBox::currentDataChanged, this,
        &CallProperties::updateWidgets);

    for (auto *box : findChildren<ReferenceComboBox *>())
        connect(box, &ReferenceComboBox::textRequired, [this](QVariant data) {
            return mPropertiesEditor.getItemName(data.toInt());
        });
    const auto reference = [this](ReferenceComboBox *box, Item::Type type,
                                  bool addNull = false) {
        connect(box, &ReferenceComboBox::listRequired, [this, type, addNull]() {
            return mPropertiesEditor.getItemIds(type, addNull);
        });
    };
    reference(mUi->program, Item::Type::Program, true);
    reference(mUi->vertexStream, Item::Type::Stream, true);
    reference(mUi->target, Item::Type::Target, true);
    reference(mUi->indexBufferBlock, Item::Type::Block, true);
    reference(mUi->callGroup, Item::Type::CallGroup);
    reference(mUi->shaderTable, Item::Type::ShaderTable);
    reference(mUi->indirectBufferBlock, Item::Type::Block);
    const auto resources = [this]() {
        return mPropertiesEditor.getItemIds(Item::Type::Texture)
            + mPropertiesEditor.getItemIds(Item::Type::Buffer);
    };
    connect(mUi->resource, &ReferenceComboBox::listRequired, [this, resources]() {
        return currentType() == Call::CallType::GenerateMipmaps
            ? mPropertiesEditor.getItemIds(Item::Type::Texture) : resources();
    });
    connect(mUi->fromResource, &ReferenceComboBox::listRequired, [this, resources]() {
        const auto id = mUi->resource->currentData().toInt();
        const auto item = mPropertiesEditor.model().findItem(id);
        if (!item)
            return resources();
        auto ids = mPropertiesEditor.getItemIds(item->type);
        ids.removeAll(id);
        return ids;
    });
    connect(mUi->resource, &QComboBox::activated, mUi->fromResource,
        &ReferenceComboBox::validate);
    connect(mUi->type, &QComboBox::activated, this, [this]() {
        if (currentType() == Call::CallType::GenerateMipmaps)
            mUi->resource->validate();
    });

    updateWidgets();
}

CallProperties::~CallProperties()
{
    delete mUi;
}

Call::CallType CallProperties::currentType() const
{
    return static_cast<Call::CallType>(mUi->type->currentData().toInt());
}

Call::PrimitiveType CallProperties::currentPrimitiveType() const
{
    return static_cast<Call::PrimitiveType>(
        mUi->primitiveType->currentData().toInt());
}

CallKind CallProperties::currentCallKind() const
{
    if (QObject::sender() == mUi->type)
        mPropertiesEditor.updateModel();

    if (auto call = mPropertiesEditor.model().item<Call>(
            mPropertiesEditor.currentModelIndex()))
        return getKind(*call);
    return {};
}

TextureKind CallProperties::currentTextureKind() const
{
    if (auto texture = castItem<Texture>(mPropertiesEditor.model().findItem(
            mUi->resource->currentData().toInt())))
        return getKind(*texture);
    return {};
}

void CallProperties::addMappings(QDataWidgetMapper &mapper)
{
    mapper.addMapping(mUi->name, SessionModel::Name);
    if (mGroup) {
        mapper.addMapping(mUi->program, SessionModel::CallGroupProgramId);
        mapper.addMapping(mUi->target, SessionModel::CallGroupTargetId);
        mapper.addMapping(mUi->vertexStream, SessionModel::CallGroupVertexStreamId);
        mapper.addMapping(mUi->indexBufferBlock,
            SessionModel::CallGroupIndexBufferBlockId);
        return;
    }
    mapper.addMapping(mUi->type, SessionModel::CallType);
    mapper.addMapping(mUi->callGroup, SessionModel::CallGroupId);
    mapper.addMapping(mUi->executeOn, SessionModel::CallExecuteOn);
    mapper.addMapping(mUi->condition, SessionModel::CallCondition);
    mapper.addMapping(mUi->code, SessionModel::CallCode);

    mapper.addMapping(mUi->program, SessionModel::CallProgramId);
    mapper.addMapping(mUi->shaderTable, SessionModel::CallShaderTableId);
    mapper.addMapping(mUi->target, SessionModel::CallTargetId);
    mapper.addMapping(mUi->vertexStream, SessionModel::CallVertexStreamId);

    mapper.addMapping(mUi->primitiveType, SessionModel::CallPrimitiveType);
    mapper.addMapping(mUi->patchVertices, SessionModel::CallPatchVertices);
    mapper.addMapping(mUi->vertexCount, SessionModel::CallCount);
    mapper.addMapping(mUi->firstVertex, SessionModel::CallFirst);

    mapper.addMapping(mUi->indexBufferBlock,
        SessionModel::CallIndexBufferBlockId);
    mapper.addMapping(mUi->baseVertex, SessionModel::CallBaseVertex);

    mapper.addMapping(mUi->instanceCount, SessionModel::CallInstanceCount);
    mapper.addMapping(mUi->baseInstance, SessionModel::CallBaseInstance);

    mapper.addMapping(mUi->indirectBufferBlock,
        SessionModel::CallIndirectBufferBlockId);
    mapper.addMapping(mUi->drawCount, SessionModel::CallDrawCount);

    mapper.addMapping(mUi->workGroups, SessionModel::CallWorkGroups);
    mapper.addMapping(mUi->launchSize, SessionModel::CallLaunchSize);

    mapper.addMapping(mUi->resource, SessionModel::CallResourceId);
    mapper.addMapping(mUi->historyLength, SessionModel::CallHistoryLength);
    mapper.addMapping(mUi->fromResource, SessionModel::CallFromResourceId);
    mapper.addMapping(mUi->clearColor, SessionModel::CallClearColor);
    mapper.addMapping(mUi->clearDepth, SessionModel::CallClearDepth);
    mapper.addMapping(mUi->clearStencil, SessionModel::CallClearStencil);
}

void CallProperties::updateWidgets()
{
    const auto type = currentType();
    const auto kind = mGroup ? CallKind{ } : currentCallKind();
    const auto resources = mGroup || kind.invoke;
    const auto evaluate = !mGroup && type == Call::CallType::Evaluate;
    mUi->labelCode->setVisible(evaluate);
    mUi->code->setVisible(evaluate);
    if (mGroup)
        setFormVisibility(mUi->formLayout, mUi->labelType, mUi->type, false);
    setFormVisibility(mUi->formLayout, mUi->labelExecuteOn, mUi->executeOn,
        !mGroup && !kind.sound);
    setFormVisibility(mUi->formLayout, mUi->labelCondition, mUi->condition, !mGroup);
    setFormVisibility(mUi->formLayout, mUi->labelCallGroup, mUi->callGroup,
        kind.invoke);
    setFormVisibility(mUi->formLayout, mUi->labelProgram, mUi->program,
        resources || kind.draw || kind.compute);
    setFormVisibility(mUi->formLayout, mUi->labelShaderTable,
        mUi->shaderTable, kind.trace);
    setFormVisibility(mUi->formLayout, mUi->labelTarget, mUi->target,
        resources || kind.draw);
    setFormVisibility(mUi->formLayout, mUi->labelVertexStream,
        mUi->vertexStream, resources || (kind.draw && !kind.mesh));
    setFormVisibility(mUi->formLayout, mUi->labelIndexBufferBlock,
        mUi->indexBufferBlock, resources || (kind.draw && !kind.mesh));
    setFormVisibility(mUi->formLayout, mUi->labelPrimitiveType,
        mUi->primitiveType, kind.draw && !kind.mesh);
    setFormVisibility(mUi->formLayout, mUi->labelIndirectBufferBlock,
        mUi->indirectBufferBlock, kind.indirect);

    setFormVisibility(mUi->formLayout, mUi->labelPatchVertices,
        mUi->patchVertices,
        kind.draw && !kind.mesh && currentPrimitiveType() == Call::PrimitiveType::Patches);
    setFormVisibility(mUi->formLayout, mUi->labelVertexCount, mUi->vertexCount,
        kind.draw && !kind.mesh && !kind.indirect);
    setFormVisibility(mUi->formLayout, mUi->labelInstanceCount,
        mUi->instanceCount, kind.draw && !kind.mesh && !kind.indirect);
    setFormVisibility(mUi->formLayout, mUi->labelFirstVertex, mUi->firstVertex,
        kind.draw && !kind.mesh && !kind.indirect);
    const auto indexed = mUi->indexBufferBlock->currentData().toInt()
        || mPropertiesEditor.model().item<CallGroup>(
            mPropertiesEditor.currentModelIndex().parent());
    setFormVisibility(mUi->formLayout, mUi->labelBaseVertex, mUi->baseVertex,
        kind.draw && !kind.mesh && !kind.indirect && indexed);
    setFormVisibility(mUi->formLayout, mUi->labelBaseInstance,
        mUi->baseInstance, kind.draw && !kind.mesh && !kind.indirect);
    setFormVisibility(mUi->formLayout, mUi->labelDrawCount, mUi->drawCount,
        kind.draw && kind.indirect);

    setFormVisibility(mUi->formLayout, mUi->labelResource, mUi->resource,
        kind.resource);
    mUi->labelFromResource->setText(type == Call::CallType::Swap
            ? tr("With") : tr("From"));
    setFormVisibility(mUi->formLayout, mUi->labelFromResource,
        mUi->fromResource, kind.fromResource);
    setFormVisibility(mUi->formLayout, mUi->labelHistoryLength,
        mUi->historyLength, !mGroup && type == Call::CallType::AdvanceHistory);

    const auto clear = !mGroup && type == Call::CallType::Clear;
    const auto texture = currentTextureKind();
    setFormVisibility(mUi->formLayout, mUi->labelClearColor, mUi->clearColor,
        clear && texture.color);
    setFormVisibility(mUi->formLayout, mUi->labelClearDepth, mUi->clearDepth,
        clear && texture.depth);
    setFormVisibility(mUi->formLayout, mUi->labelClearStencil, mUi->clearStencil,
        clear && texture.stencil);
    setFormVisibility(mUi->formLayout, mUi->labelWorkGroups, mUi->workGroups,
        kind.usesWorkGroups());
    setFormVisibility(mUi->formLayout, mUi->labelLaunchSize, mUi->launchSize,
        kind.usesLaunchSize());
}
