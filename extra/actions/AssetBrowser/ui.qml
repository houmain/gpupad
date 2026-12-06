import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
  id: root
  implicitWidth: 980
  implicitHeight: 650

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
  }

  Component.onCompleted: script.initializeUi(root)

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
          { text: "All assets", value: "" },
          { text: "Sessions", value: "sessions" },
          { text: "Actions", value: "actions" },
          { text: "Libraries", value: "libs" }
        ]
        onCurrentValueChanged: root.applyFilters()
      }

      ComboBox {
        id: tagFilter
        model: ["All tags"]
        onCurrentIndexChanged: root.applyFilters()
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
      orientation: Qt.Horizontal

      Frame {
        SplitView.preferredWidth: 390
        SplitView.minimumWidth: 280

        ListView {
          id: assetList
          anchors.fill: parent
          clip: true
          spacing: 2
          model: root.filteredAssets

          ScrollBar.vertical: ScrollBar {}

          delegate: Rectangle {
            required property var modelData
            width: assetList.width
            height: 66
            radius: 3
            color: root.selectedAsset?.id === modelData.id
              ? palette.highlight : (hover.hovered ? palette.alternateBase : palette.base)

            HoverHandler { id: hover }
            TapHandler { onTapped: root.selectAsset(modelData) }

            Column {
              anchors.fill: parent
              anchors.margins: 8
              spacing: 3

              Row {
                spacing: 7
                Label {
                  text: modelData.name
                  font.bold: true
                  color: root.selectedAsset?.id === modelData.id
                    ? palette.highlightedText : palette.text
                }
                Label {
                  text: script.collectionTitle(modelData)
                  opacity: 0.65
                  color: root.selectedAsset?.id === modelData.id
                    ? palette.highlightedText : palette.text
                }
              }
              Label {
                width: parent.width
                elide: Text.ElideRight
                text: modelData.tags.join(" · ")
                opacity: 0.75
                color: root.selectedAsset?.id === modelData.id
                  ? palette.highlightedText : palette.text
              }
            }
          }

          Label {
            anchors.centerIn: parent
            visible: assetList.count === 0
            text: "No matching assets"
            opacity: 0.7
          }
        }
      }

      Frame {
        SplitView.fillWidth: true
        SplitView.minimumWidth: 360

        ScrollView {
          anchors.fill: parent
          clip: true

          ColumnLayout {
            width: parent.width
            spacing: 12

            Label {
              Layout.fillWidth: true
              text: root.selectedAsset?.name || "Select an asset"
              font.pixelSize: 24
              font.bold: true
              wrapMode: Text.Wrap
            }

            Label {
              visible: !!root.selectedAsset
              text: root.selectedAsset
                ? script.collectionTitle(root.selectedAsset)
                  + (root.selectedAsset.bundled ? " · Bundled"
                    : root.selectedAsset.installed ? " · Installed" : "")
                : ""
              opacity: 0.7
            }

            Rectangle {
              Layout.fillWidth: true
              Layout.preferredHeight: 250
              visible: !!root.selectedAsset
              color: palette.alternateBase
              radius: 4

              Image {
                anchors.fill: parent
                anchors.margins: 6
                source: root.selectedAsset?.preview?.url || ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                visible: source !== ""
              }

              Label {
                anchors.centerIn: parent
                visible: !root.selectedAsset?.preview?.url
                text: "No preview available"
                opacity: 0.55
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
              text: root.selectedAsset ? root.selectedAsset.tags.join("  ·  ") : ""
              wrapMode: Text.Wrap
              opacity: 0.75
            }

            Label {
              Layout.fillWidth: true
              visible: root.readmeText !== ""
              text: root.readmeText
              textFormat: Text.MarkdownText
              wrapMode: Text.Wrap
              onLinkActivated: link => Qt.openUrlExternally(link)
            }

            RowLayout {
              visible: !!root.selectedAsset

              Button {
                visible: root.selectedAsset?.collection === "sessions"
                enabled: !root.busy
                text: root.selectedAsset?.installed ? "Load" : "Download and Load"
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

              Label {
                visible: !!root.selectedAsset?.bundled
                  && !root.selectedAsset?.archive
                text: "Included with GPUpad"
                opacity: 0.7
              }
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
