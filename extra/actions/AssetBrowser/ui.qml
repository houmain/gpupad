import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
  id: root
  implicitWidth: 600
  implicitHeight: 600

  property var allAssets: []
  property var filteredAssets: []
  property var selectedAsset: null
  property string readmeText: ""
  property bool busy: false
  property string statusText: ""

  function setCatalog(assets, tags, selectedId) {
    allAssets = assets
    tagFilter.model = ["All tags"].concat(tags)
    applyFilters(selectedId)
  }

  function applyFilters(preferredId) {
    const collection = collectionFilter.currentValue
    const tag = tagFilter.currentIndex > 0 ? tagFilter.currentText : ""
    const query = search.text.trim().toLowerCase()
    filteredAssets = allAssets.filter(asset =>
      (!collection || asset.collection === collection)
      && (!tag || asset.tags.indexOf(tag) >= 0)
      && (!query || asset.name.toLowerCase().includes(query)
        || asset.description.toLowerCase().includes(query)
        || asset.id.includes(query)
        || asset.tags.some(value => value.includes(query))))

    const selectedId = preferredId || selectedAsset?.id
    selectAsset(filteredAssets.find(asset => asset.id === selectedId)
      || filteredAssets[0] || null)
  }

  function selectAsset(asset) {
    selectedAsset = asset
    readmeText = script.readme(asset)
    const index = asset ? filteredAssets.findIndex(value =>
      value.id === asset.id && value.collection === asset.collection) : -1
    if (assetGrid.currentIndex !== index)
      assetGrid.currentIndex = index
  }

  function isSelected(asset) {
    return selectedAsset?.id === asset.id
      && selectedAsset?.collection === asset.collection
  }

  Component.onCompleted: {
    script.initializeUi(root)
    assetGrid.forceActiveFocus()
  }

  ColumnLayout {
    anchors.fill: parent
    anchors.margins: 12
    spacing: 10

    RowLayout {
      Layout.fillWidth: true

      ComboBox {
        id: collectionFilter
        textRole: "text"
        valueRole: "value"
        model: [
          { text: "Sessions", value: "sessions" },
          { text: "Actions", value: "actions" },
          { text: "Libraries", value: "libs" }
        ]
        onCurrentValueChanged: root.applyFilters()
      }

      ComboBox {
        id: tagFilter
        model: ["All tags"]
        onActivated: root.applyFilters()
      }

      TextField {
        id: search
        Layout.fillWidth: true
        placeholderText: "Search name, description, or tag"
        onTextChanged: root.applyFilters()
      }

      Button {
        text: "Refresh"
        enabled: !root.busy
        onClicked: script.refresh(root.selectedAsset?.id || "")
      }
    }

    SplitView {
      Layout.fillWidth: true
      Layout.fillHeight: true
      orientation: Qt.Vertical

      Frame {
        SplitView.fillWidth: true
        SplitView.preferredHeight: 500
        SplitView.minimumHeight: 200

        GridView {
          id: assetGrid
          anchors.fill: parent
          clip: true
          focus: true
          activeFocusOnTab: true
          keyNavigationEnabled: true
          cellWidth: Math.max(190,
            Math.floor(width / Math.max(1, Math.floor(width / 220))))
          cellHeight: 190
          model: root.filteredAssets

          onCurrentIndexChanged: {
            if (currentIndex >= 0 && currentIndex < root.filteredAssets.length)
              root.selectAsset(root.filteredAssets[currentIndex])
          }

          Keys.onPressed: event => {
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                && currentIndex >= 0) {
              script.open(root.filteredAssets[currentIndex])
              event.accepted = true
            }
          }

          ScrollBar.vertical: ScrollBar {}

          delegate: Rectangle {
            required property int index
            required property var modelData
            width: assetGrid.cellWidth - 8
            height: assetGrid.cellHeight - 8
            radius: 5
            color: mouse.containsMouse ? palette.alternateBase : palette.base
            border.width: root.isSelected(modelData) ? 2 : 1
            border.color: root.isSelected(modelData)
              ? palette.highlight : palette.mid

            Column {
              anchors.fill: parent
              anchors.margins: 6
              spacing: 5

              Rectangle {
                width: parent.width
                height: 118
                radius: 3
                color: palette.alternateBase
                clip: true

                Image {
                  anchors.fill: parent
                  anchors.margins: 3
                  source: modelData.preview?.url || ""
                  fillMode: Image.PreserveAspectFit
                  asynchronous: true
                  cache: true
                  mipmap: true
                  smooth: true
                  visible: source !== ""
                }

                Label {
                  anchors.centerIn: parent
                  visible: !modelData.preview?.url
                  text: script.collectionTitle(modelData)
                  opacity: 0.5
                }
              }

              Label {
                width: parent.width
                text: modelData.name
                font.bold: true
                elide: Text.ElideRight
              }

              Label {
                width: parent.width
                text: script.collectionTitle(modelData)
                  + (modelData.bundled ? " · Bundled"
                    : modelData.installed ? " · Installed" : "")
                opacity: 0.65
                elide: Text.ElideRight
              }
            }

            MouseArea {
              id: mouse
              anchors.fill: parent
              hoverEnabled: true
              onClicked: {
                assetGrid.currentIndex = index
                assetGrid.forceActiveFocus()
              }
              onDoubleClicked: {
                assetGrid.currentIndex = index
                script.open(modelData)
              }
            }

            ToolTip.visible: mouse.containsMouse
            ToolTip.text: modelData.description
            ToolTip.delay: 700
          }

          Label {
            anchors.centerIn: parent
            visible: assetGrid.count === 0
            text: "No matching assets"
            opacity: 0.7
          }
        }
      }

      Frame {
        SplitView.fillWidth: true
        SplitView.fillHeight: true
        SplitView.minimumHeight: 150

        ScrollView {
          id: detailsScroll
          anchors.fill: parent
          clip: true

          ColumnLayout {
            width: detailsScroll.availableWidth
            spacing: 10

            RowLayout {
              Layout.fillWidth: true

              Label {
                Layout.fillWidth: true
                text: root.selectedAsset?.name || "Select an asset"
                font.pixelSize: 22
                font.bold: true
                wrapMode: Text.Wrap
              }

              Button {
                visible: root.selectedAsset?.collection === "sessions"
                enabled: !root.busy
                text: root.selectedAsset?.installed
                  ? "Load" : "Download and Load"
                onClicked: script.open(root.selectedAsset)
              }

              Button {
                visible: !!root.selectedAsset?.archive
                  && (root.selectedAsset?.collection !== "sessions"
                    || root.selectedAsset?.installed)
                enabled: !root.busy
                text: root.selectedAsset?.installed ? "Reinstall" : "Download"
                onClicked: script.install(root.selectedAsset)
              }
            }

            Label {
              Layout.fillWidth: true
              visible: !!root.selectedAsset
              text: root.selectedAsset?.description || ""
              wrapMode: Text.Wrap
            }

            Label {
              Layout.fillWidth: true
              visible: !!root.selectedAsset
              text: root.selectedAsset
                ? root.selectedAsset.tags.join("  ·  ") : ""
              wrapMode: Text.Wrap
              opacity: 0.7
            }

            Label {
              Layout.fillWidth: true
              visible: root.readmeText !== ""
              text: root.readmeText
              textFormat: Text.MarkdownText
              wrapMode: Text.Wrap
              onLinkActivated: link => Qt.openUrlExternally(link)
            }
          }
        }
      }
    }

    Label {
      Layout.fillWidth: true
      text: root.statusText
      elide: Text.ElideMiddle
      opacity: 0.75
    }
  }
}
