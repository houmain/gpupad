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
    connect(mUi->texture, &ReferenceComboBox::currentDataChanged, this,
        &CallProperties::updateWidgets);
    connect(mUi->primitiveType, &DataComboBox::currentDataChanged, this,
        &CallProperties::updateWidgets);

    const auto resource = [this](ReferenceComboBox *box, Item::Type type) {
        connect(box, &ReferenceComboBox::textRequired, [this](QVariant data) {
            if (!data.toInt() && canInherit())
                return tr("Inherit");
            return mPropertiesEditor.getItemName(data.toInt());
        });
        connect(box, &ReferenceComboBox::listRequired, [this, type]() {
            return mPropertiesEditor.getItemIds(type,
                canInherit() || type == Item::Type::Stream);
        });
    };
    resource(mUi->program, Item::Type::Program);
    resource(mUi->vertexStream, Item::Type::Stream);
    resource(mUi->target, Item::Type::Target);
    resource(mUi->indexBufferBlock, Item::Type::Block);

    for (auto combobox : { mUi->callGroup, mUi->shaderTable,
             mUi->indirectBufferBlock, mUi->texture, mUi->fromTexture,
             mUi->buffer, mUi->fromBuffer })
        connect(combobox, &ReferenceComboBox::textRequired,
            [this](QVariant data) {
                return mPropertiesEditor.getItemName(data.toInt());
            });

    connect(mUi->callGroup, &ReferenceComboBox::listRequired, [this]() {
        return mPropertiesEditor.getItemIds(Item::Type::CallGroup);
    });
    connect(mUi->shaderTable, &ReferenceComboBox::listRequired, [this]() {
        return mPropertiesEditor.getItemIds(Item::Type::ShaderTable);
    });
    connect(mUi->indirectBufferBlock, &ReferenceComboBox::listRequired,
        [this]() { return mPropertiesEditor.getItemIds(Item::Type::Block); });
    for (auto buffer : { mUi->buffer, mUi->fromBuffer })
        connect(buffer, &ReferenceComboBox::listRequired, [this]() {
            return mPropertiesEditor.getItemIds(Item::Type::Buffer);
        });
    for (auto texture : { mUi->texture, mUi->fromTexture })
        connect(texture, &ReferenceComboBox::listRequired, [this]() {
            return mPropertiesEditor.getItemIds(Item::Type::Texture);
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
            mUi->texture->currentData().toInt())))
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

    mapper.addMapping(mUi->texture, SessionModel::CallTextureId);
    mapper.addMapping(mUi->fromTexture, SessionModel::CallFromTextureId);
    mapper.addMapping(mUi->clearColor, SessionModel::CallClearColor);
    mapper.addMapping(mUi->clearDepth, SessionModel::CallClearDepth);
    mapper.addMapping(mUi->clearStencil, SessionModel::CallClearStencil);

    mapper.addMapping(mUi->buffer, SessionModel::CallBufferId);
    mapper.addMapping(mUi->fromBuffer, SessionModel::CallFromBufferId);
}

bool CallProperties::canInherit() const
{
    return mGroup || currentType() == Call::CallType::Invoke
        || mPropertiesEditor.model().item<CallGroup>(
            mPropertiesEditor.currentModelIndex().parent());
}

void CallProperties::updateInheritanceLabels()
{
    const auto label = canInherit() ? tr("Inherit") : QString();
    for (auto box : { mUi->program, mUi->target, mUi->vertexStream,
             mUi->indexBufferBlock })
        box->setItemText(box->findData(0), label);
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
    else if (sender() == mUi->type)
        updateInheritanceLabels();
    setFormVisibility(mUi->formLayout, mUi->labelExecuteOn, mUi->executeOn,
        !mGroup && !kind.sound);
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
        mUi->indexBufferBlock, resources || kind.indexed);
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
    setFormVisibility(mUi->formLayout, mUi->labelBaseVertex, mUi->baseVertex,
        kind.draw && kind.indexed && !kind.mesh && !kind.indirect);
    setFormVisibility(mUi->formLayout, mUi->labelBaseInstance,
        mUi->baseInstance, kind.draw && !kind.mesh && !kind.indirect);
    setFormVisibility(mUi->formLayout, mUi->labelDrawCount, mUi->drawCount,
        kind.draw && kind.indirect);

    setFormVisibility(mUi->formLayout, mUi->labelFromTexture, mUi->fromTexture,
        type == Call::CallType::CopyTexture
            || type == Call::CallType::SwapTextures);

    setFormVisibility(mUi->formLayout, mUi->labelTexture, mUi->texture,
        type == Call::CallType::ClearTexture
            || type == Call::CallType::GenerateMipmaps
            || type == Call::CallType::CopyTexture
            || type == Call::CallType::SwapTextures);

    const auto texKind = currentTextureKind();
    setFormVisibility(mUi->formLayout, mUi->labelClearColor, mUi->clearColor,
        type == Call::CallType::ClearTexture && texKind.color);
    setFormVisibility(mUi->formLayout, mUi->labelClearDepth, mUi->clearDepth,
        type == Call::CallType::ClearTexture && texKind.depth);
    setFormVisibility(mUi->formLayout, mUi->labelClearStencil,
        mUi->clearStencil,
        type == Call::CallType::ClearTexture && texKind.stencil);

    setFormVisibility(mUi->formLayout, mUi->labelBuffer, mUi->buffer,
        type == Call::CallType::ClearBuffer
            || type == Call::CallType::CopyBuffer
            || type == Call::CallType::SwapBuffers);

    setFormVisibility(mUi->formLayout, mUi->labelFromBuffer, mUi->fromBuffer,
        type == Call::CallType::CopyBuffer
            || type == Call::CallType::SwapBuffers);

    setFormVisibility(mUi->formLayout, mUi->labelWorkGroups, mUi->workGroups,
        kind.usesWorkGroups());
    setFormVisibility(mUi->formLayout, mUi->labelLaunchSize, mUi->launchSize,
        kind.usesLaunchSize());
}
