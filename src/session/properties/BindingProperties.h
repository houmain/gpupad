#pragma once

#include "../Item.h"
#include <QVariant>
#include <QWidget>

namespace Ui {
    class BindingProperties;
}

class FunctionEditor;
class ItemPropertySelector;
class PropertiesEditor;
class QDataWidgetMapper;

class BindingProperties final : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap editor READ editor WRITE setEditor USER true)
public:
    explicit BindingProperties(PropertiesEditor *propertiesEditor);
    ~BindingProperties();

    void addMappings(QDataWidgetMapper &mapper);
    Binding::BindingType currentType() const;
    TextureKind currentTextureKind() const;

private:
    QVariantMap editor() const;
    void setEditor(const QVariantMap &editor);
    void updateEditor();
    void showValues();
    void showControls();
    void setSliderValue(int index, double value);
    void resizeValues();
    void updateWidgets();
    int getTextureStride(QVariant textureId) const;
    int getBufferStride(QVariant blockId) const;
    void filterImageFormats(int stride);

    PropertiesEditor &mPropertiesEditor;
    Ui::BindingProperties *mUi;
    FunctionEditor *mFunction;
    ItemPropertySelector *mProperty;
};
