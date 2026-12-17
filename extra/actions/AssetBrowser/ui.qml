import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import App

ThemedPane {
  id: root
  implicitWidth: 600
  implicitHeight: 600
  padding: 0

  background: Rectangle {
    color: root.palette.window
  }

  property var allAssets: []
  property var filteredAssets: []
  property var selectedAsset: null
  property var pendingInstalls: []
  property string readmeText: ""
  property bool busy: false
  property string statusText: ""
  property bool listMode: true

  function setCatalog(assets) {
    allAssets = assets
    applyFilters()
  }

  function setAsset(asset) {
    if (!asset.installed && !asset.archive) {
      allAssets = allAssets.filter(value =>
        value.id !== asset.id || value.collection !== asset.collection)
      applyFilters()
      return
    }

    const storedAsset = allAssets.find(value =>
      value.id === asset.id && value.collection === asset.collection)
    if (!storedAsset)
      return
    const selected = isSelected(storedAsset)
    Object.assign(storedAsset, asset)
    if (selected) {
      selectedAsset = null
      selectAsset(storedAsset)
    }
    else if (selectedAsset)
      pendingInstalls = script.pendingInstalls(selectedAsset)
  }

  function applyFilters(preferredAsset) {
    const collection = collectionFilter.currentValue
    const terms = search.text.trim().toLowerCase().split(/\s+/).filter(Boolean)
    filteredAssets = allAssets.filter(asset =>
      (!collection || asset.collection === collection)
      && terms.every(term => [asset.name, asset.description, asset.id]
        .concat(asset.tags).some(value => value.toLowerCase().includes(term))))

    const preferred = preferredAsset || selectedAsset
    selectAsset(filteredAssets.find(asset =>
      asset.id === preferred?.id
        && asset.collection === preferred?.collection)
      || filteredAssets[0] || null)
  }

  function selectAsset(asset) {
    selectedAsset = asset
    pendingInstalls = asset ? script.pendingInstalls(asset) : []
    readmeText = script.readme(asset)
    const index = asset ? filteredAssets.findIndex(value =>
      value.id === asset.id && value.collection === asset.collection) : -1
    if (assetGrid.currentIndex !== index)
      assetGrid.currentIndex = index
    if (assetList.currentIndex !== index)
      assetList.currentIndex = index
  }

  function focusAssetView() {
    Qt.callLater(() => (listMode ? assetList : assetGrid).forceActiveFocus())
  }

  function filterTag(tag) {
    search.text = tag
    search.forceActiveFocus()
  }

  function isSelected(asset) {
    return selectedAsset?.id === asset.id
      && selectedAsset?.collection === asset.collection
  }

  Component.onCompleted: {
    script.initializeUi(root)
    focusAssetView()
    cacheTimer.start()
  }

  Timer {
    id: cacheTimer
    interval: 100
    onTriggered: {
      script.loadCachedCatalog()
      refreshTimer.start()
    }
  }

  Timer {
    id: refreshTimer
    interval: 50
    onTriggered: script.refreshCatalog()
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
        onCurrentValueChanged: {
          root.applyFilters()
          root.focusAssetView()
        }
      }

      TextField {
        id: search
        Layout.fillWidth: true
        placeholderText: "Search name, description, or tag"
        placeholderTextColor: Qt.rgba(
          palette.text.r, palette.text.g, palette.text.b, 0.45)
        onTextChanged: root.applyFilters()
      }

      Button {
        id: viewToggle
        Layout.preferredWidth: 50
        text: root.listMode ? "List" : "Grid"
        onClicked: {
          root.listMode = !root.listMode
          root.focusAssetView()
        }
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
          visible: !root.listMode
          clip: true
          focus: visible
          activeFocusOnTab: true
          keyNavigationEnabled: true
          boundsBehavior: Flickable.StopAtBounds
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

          ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AlwaysOn
            visible: size < 1.0
          }

          delegate: Rectangle {
            required property int index
            required property var modelData
            width: assetGrid.cellWidth - 8
            height: assetGrid.cellHeight - 8
            radius: 5
            color: mouse.containsMouse
              ? root.palette.alternateBase : root.palette.base
            border.width: root.isSelected(modelData) ? 2 : 1
            border.color: root.isSelected(modelData)
              ? root.palette.highlight : root.palette.mid

            Column {
              anchors.fill: parent
              anchors.margins: 6
              spacing: 5

              Rectangle {
                width: parent.width
                height: 118
                radius: 3
                color: root.palette.alternateBase
                clip: true

                Image {
                  anchors.fill: parent
                  anchors.margins: 3
                  source: modelData.preview?.url || ""
                  fillMode: Image.PreserveAspectCrop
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
                text: modelData.tags.join(" · ")
                opacity: 0.65
                elide: Text.ElideRight
              }
            }

            MouseArea {
              id: mouse
              anchors.fill: parent
              hoverEnabled: true
              onPressed: {
                assetGrid.currentIndex = index
                assetGrid.forceActiveFocus()
              }
              onDoubleClicked: {
                assetGrid.currentIndex = index
                script.open(modelData)
              }
            }
          }
        }

        ListView {
          id: assetList
          anchors.fill: parent
          visible: root.listMode
          clip: true
          focus: visible
          activeFocusOnTab: true
          keyNavigationEnabled: true
          boundsBehavior: Flickable.StopAtBounds
          highlightMoveDuration: 0
          spacing: 4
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

          ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AlwaysOn
            visible: size < 1.0
          }

          delegate: Rectangle {
            required property int index
            required property var modelData
            width: assetList.width
            height: 74
            radius: 5
            color: listMouse.containsMouse
              ? root.palette.alternateBase : root.palette.base
            border.width: root.isSelected(modelData) ? 2 : 1
            border.color: root.isSelected(modelData)
              ? root.palette.highlight : root.palette.mid

            Row {
              anchors.fill: parent
              anchors.margins: 6
              spacing: 10

              Rectangle {
                width: 96
                height: parent.height
                radius: 3
                color: root.palette.alternateBase
                clip: true

                Image {
                  anchors.fill: parent
                  anchors.margins: 2
                  source: modelData.preview?.url || ""
                  fillMode: Image.PreserveAspectCrop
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

              Column {
                width: parent.width - 106
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Label {
                  width: parent.width
                  text: modelData.name
                  font.bold: true
                  elide: Text.ElideRight
                }

                Label {
                  width: parent.width
                  text: modelData.tags.join(" · ")
                  opacity: 0.65
                  elide: Text.ElideRight
                }

                Label {
                  width: parent.width
                  text: modelData.description
                  opacity: 0.75
                  elide: Text.ElideRight
                }
              }
            }

            MouseArea {
              id: listMouse
              anchors.fill: parent
              hoverEnabled: true
              onPressed: {
                assetList.currentIndex = index
                assetList.forceActiveFocus()
              }
              onDoubleClicked: {
                assetList.currentIndex = index
                script.open(modelData)
              }
            }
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
                text: root.selectedAsset?.name || ""
                font.pixelSize: 22
                font.bold: true
                wrapMode: Text.Wrap
              }

              Button {
                enabled: !root.busy && (root.pendingInstalls.length > 0
                  || (!!root.selectedAsset?.archive
                    && (!root.selectedAsset.installed || root.selectedAsset.updateAvailable)))
                opacity: enabled ? 1.0 : 0.45
                text: root.selectedAsset?.updateAvailable ? "Update"
                  : root.selectedAsset?.installed && root.pendingInstalls.length
                    ? "Install dependencies" : "Install"
                onClicked: script.install(root.selectedAsset)
              }

              Button {
                visible: root.selectedAsset?.collection === "libs"
                  && root.selectedAsset.entry === "CMakeLists.txt"
                  && root.selectedAsset.userInstalled
                enabled: !root.busy
                text: "Rebuild"
                onClicked: script.rebuild(root.selectedAsset)
              }

              Button {
                visible: root.selectedAsset?.collection === "sessions"
                enabled: !root.busy && !!root.selectedAsset?.installed
                  && !!root.selectedAsset?.localEntry
                opacity: enabled ? 1.0 : 0.45
                text: "Open"
                onClicked: script.open(root.selectedAsset)
              }

              Button {
                enabled: !root.busy && !!root.selectedAsset?.userInstalled
                opacity: enabled ? 1.0 : 0.45
                text: "Remove"
                onClicked: script.remove(root.selectedAsset)
              }
            }

            Label {
              Layout.fillWidth: true
              visible: root.pendingInstalls.length > 0
              text: "Also installs " + root.pendingInstalls.join(", ")
              wrapMode: Text.Wrap
            }

            Label {
              Layout.fillWidth: true
              visible: !!root.selectedAsset?.needsBuild
              text: "The native library needs to be built."
              wrapMode: Text.Wrap
            }

            Label {
              Layout.fillWidth: true
              visible: !!root.selectedAsset && root.readmeText === ""
              text: root.selectedAsset?.description || ""
              wrapMode: Text.Wrap
            }

            Flow {
              Layout.fillWidth: true
              visible: !!root.selectedAsset
              spacing: 12
              Layout.preferredHeight: childrenRect.height

              Repeater {
                model: root.selectedAsset?.tags || []

                delegate: Label {
                  required property string modelData
                  text: modelData
                  color: tagMouse.containsMouse
                    ? root.palette.highlight : root.palette.text
                  opacity: tagMouse.containsMouse ? 1.0 : 0.7
                  font.underline: tagMouse.containsMouse

                  MouseArea {
                    id: tagMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.filterTag(parent.modelData)
                  }
                }
              }
            }

            Label {
              Layout.fillWidth: true
              visible: root.readmeText !== ""
              text: root.readmeText
              textFormat: Text.MarkdownText
              wrapMode: Text.Wrap
              onLinkActivated: link => Qt.openUrlExternally(link)

              HoverHandler {
                cursorShape: parent.linkAt(point.position.x, point.position.y)
                  ? Qt.PointingHandCursor : Qt.ArrowCursor
              }
            }
          }
        }
      }
    }

    RowLayout {
      Layout.fillWidth: true

      Label {
        Layout.fillWidth: true
        text: root.statusText
        elide: Text.ElideMiddle
        ToolTip.visible: statusHover.hovered && truncated
        ToolTip.text: root.statusText
        HoverHandler { id: statusHover }
        opacity: 0.75
      }

      Label {
        text: '<a href="https://github.com/houmain/gpupad-assets">'
          + 'https://github.com/houmain/gpupad-assets</a>'
        textFormat: Text.RichText
        onLinkActivated: link => Qt.openUrlExternally(link)

        HoverHandler {
          cursorShape: Qt.PointingHandCursor
        }
      }
    }
  }
}
