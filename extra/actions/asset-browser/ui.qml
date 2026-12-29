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
  property var selectedAsset: null
  property var pendingInstalls: []
  property string readmeText: ""
  property bool busy: false
  property string statusText: ""
  property bool listMode: true
  readonly property var group: app.selection.length === 1 && app.selection[0].type === "Group"
                               ? app.selection[0] : null
  onGroupChanged: replaceDialog.close()
  onSelectedAssetChanged: replaceDialog.close()

  readonly property var filteredAssets: {
    const collection = collectionFilter.currentValue
    const terms = search.text.trim().toLowerCase().split(/\s+/).filter(Boolean)
    return allAssets.filter(asset =>
      (!collection || asset.collection === collection)
      && terms.every(term => [asset.name, asset.description, asset.id]
        .concat(asset.tags).some(value => value.toLowerCase().includes(term))))
  }

  onFilteredAssetsChanged: {
    // Find the selection before replacing the model resets the current item.
    const index = filteredAssets.findIndex(asset => asset.key === selectedAsset?.key)
    assetView.model = filteredAssets
    assetView.currentIndex = index >= 0 ? index : filteredAssets.length ? 0 : -1
  }

  onListModeChanged: Qt.callLater(() => {
    assetView.forceLayout()
    if (assetView.currentIndex >= 0)
      assetView.positionViewAtIndex(assetView.currentIndex, GridView.Contain)
  })

  function updateDetails() {
    const item = assetView.currentItem?.modelData
    const asset = item ? script.getAsset(item.key) : null
    if (item && !asset) {
      // Removing a local-only asset leaves no catalog entry to select.
      const index = assetView.currentIndex
      allAssets = allAssets.filter(row => row.key !== item.key)
      assetView.currentIndex = Math.min(index, filteredAssets.length - 1)
      return
    }
    if (item?.userInstalled && !item.available && asset.bundled) {
      // Removing a local override can reveal different bundled metadata.
      allAssets = allAssets.map(row => row.key === item.key ? asset : row)
        .sort((a, b) => a.name.localeCompare(b.name) || a.key.localeCompare(b.key))
      return
    }
    selectedAsset = asset
    pendingInstalls = asset ? script.pendingInstalls(asset) : []
    readmeText = script.readme(asset)
  }

  function openSelected() {
    const asset = selectedAsset
    if (busy || !asset)
      return
    if (asset.collection === "sessions")
      script.install(asset, { open: true })
    else if (asset.collection === "scenes") {
      if (!group)
        statusText = "Select a Group in the session tree to load the scene."
      else if (group.items.length)
        replaceDialog.open()
      else
        script.install(asset, { open: true, group })
    }
  }

  Dialog {
    id: replaceDialog
    anchors.centerIn: parent
    modal: true
    title: "Load scene"
    standardButtons: Dialog.Ok | Dialog.Cancel
    width: Math.min(root.width - 16, 360)
    Label {
      text: "Replace the contents of " + root.group?.name + " with " + root.selectedAsset?.name + "?"
      textFormat: Text.PlainText
      wrapMode: Text.Wrap
    }
    onAccepted: script.install(root.selectedAsset, { open: true, group: root.group })
  }

  function filterTag(tag) {
    search.text = tag
    search.forceActiveFocus()
  }

  function showDependency(key) {
    const collection = collectionFilter.indexOfValue(key.split("/")[0])
    if (collection < 0)
      return
    collectionFilter.currentIndex = collection
    search.clear()
    const index = filteredAssets.findIndex(asset => asset.key === key)
    if (index >= 0) {
      assetView.currentIndex = index
      assetView.forceActiveFocus()
    }
  }

  Component.onCompleted: {
    script.initializeUi(root)
    assetView.forceActiveFocus()
    cacheTimer.start()
  }

  Timer {
    id: cacheTimer
    interval: 100
    onTriggered: {
      script.loadCatalog(false)
      refreshTimer.start()
    }
  }

  Timer {
    id: refreshTimer
    interval: 50
    onTriggered: script.loadCatalog(true)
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
          { text: "Scenes", value: "scenes" },
          { text: "Actions", value: "actions" },
          { text: "Libraries", value: "libs" }
        ]
        onCurrentValueChanged: assetView.forceActiveFocus()
      }

      TextField {
        id: search
        Layout.fillWidth: true
        placeholderText: "Search name, description, or tag"
        placeholderTextColor: Qt.rgba(
          palette.text.r, palette.text.g, palette.text.b, 0.45)
      }

      Button {
        id: viewToggle
        Layout.preferredWidth: 50
        text: root.listMode ? "List" : "Grid"
        onClicked: {
          root.listMode = !root.listMode
          assetView.forceActiveFocus()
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
        SplitView.minimumHeight: 190 + topPadding + bottomPadding

        GridView {
          id: assetView
          anchors.fill: parent
          clip: true
          focus: true
          activeFocusOnTab: true
          keyNavigationEnabled: true
          boundsBehavior: Flickable.StopAtBounds
          highlightMoveDuration: 0
          cellWidth: root.listMode ? width : Math.max(190,
            Math.floor(width / Math.max(1, Math.floor(width / 220))))
          cellHeight: root.listMode ? 78 : 190
          onCurrentItemChanged: root.updateDetails()
          Keys.onReturnPressed: root.openSelected()
          Keys.onEnterPressed: root.openSelected()

          ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AlwaysOn
            visible: size < 1.0
          }

          delegate: Rectangle {
            id: tile
            required property int index
            required property var modelData
            readonly property bool selected: GridView.isCurrentItem

            width: assetView.cellWidth - (root.listMode ? 0 : 8)
            height: assetView.cellHeight - (root.listMode ? 4 : 8)
            radius: 5
            color: mouse.containsMouse ? root.palette.alternateBase : root.palette.base
            border.width: selected ? 2 : 1
            border.color: selected ? root.palette.highlight : root.palette.mid

            Rectangle {
              id: preview
              x: 6
              y: 6
              width: root.listMode ? 96 : tile.width - 12
              height: root.listMode ? tile.height - 12 : 118
              radius: 3
              color: root.palette.alternateBase
              clip: true

              Image {
                anchors.fill: parent
                anchors.margins: root.listMode ? 2 : 3
                source: tile.modelData.previewUrl
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                mipmap: true
              }

              Label {
                anchors.centerIn: parent
                visible: !tile.modelData.previewUrl
                text: script.collectionTitle(tile.modelData)
                opacity: 0.5
              }
            }

            Column {
              anchors.left: root.listMode ? preview.right : parent.left
              anchors.leftMargin: root.listMode ? 10 : 6
              anchors.right: parent.right
              anchors.rightMargin: 6
              anchors.top: root.listMode ? undefined : preview.bottom
              anchors.topMargin: 5
              anchors.verticalCenter: root.listMode ? parent.verticalCenter : undefined
              spacing: root.listMode ? 2 : 5

              Label {
                width: parent.width
                text: tile.modelData.name
                font.bold: true
                elide: Text.ElideRight
              }

              Label {
                width: parent.width
                text: tile.modelData.tags.join(" · ")
                visible: text.length > 0
                opacity: 0.65
                elide: Text.ElideRight
              }

              Label {
                width: parent.width
                visible: root.listMode
                text: tile.modelData.description
                opacity: 0.75
                elide: Text.ElideRight
              }
            }

            MouseArea {
              id: mouse
              anchors.fill: parent
              hoverEnabled: true
              onPressed: {
                assetView.currentIndex = tile.index
                assetView.forceActiveFocus()
              }
              onDoubleClicked: root.openSelected()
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
                  || (!!root.selectedAsset?.available
                    && (!root.selectedAsset.installed || root.selectedAsset.updateAvailable)))
                opacity: enabled ? 1.0 : 0.45
                text: root.selectedAsset?.updateAvailable ? "Update"
                  : root.selectedAsset?.installed && root.pendingInstalls.length
                    ? "Install dependencies" : "Install"
                onClicked: script.install(root.selectedAsset)
              }

              Button {
                visible: !!root.selectedAsset?.native && root.selectedAsset.installed
                enabled: !root.busy
                text: "Rebuild"
                onClicked: script.rebuild(root.selectedAsset)
              }

              Button {
                visible: root.selectedAsset?.collection === "sessions"
                enabled: !root.busy && !!root.selectedAsset?.installed
                  && !!root.selectedAsset?.entryFileName
                opacity: enabled ? 1.0 : 0.45
                text: "Open"
                onClicked: root.openSelected()
              }

              Button {
                enabled: !root.busy && !!root.selectedAsset?.userInstalled
                opacity: enabled ? 1.0 : 0.45
                text: "Remove"
                onClicked: script.remove(root.selectedAsset)
              }
            }

            RowLayout {
              visible: root.selectedAsset?.collection === "scenes"
              Layout.fillWidth: true
              Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: !root.group ? "Select a Group in the session tree."
                    : root.group.dynamic ? root.group.name + " is dynamic. Use a reset Script to reload it."
                    : "Destination: " + root.group.name
                wrapMode: Text.Wrap
              }
              Button {
                text: "Load into Group"
                enabled: !root.busy && !!root.group && !!root.selectedAsset?.installed
                opacity: enabled ? 1.0 : 0.45
                onClicked: root.openSelected()
              }
            }

            Label {
              Layout.fillWidth: true
              visible: text.length > 0
              textFormat: Text.StyledText
              text: {
                const asset = root.selectedAsset
                const parts = []
                if (asset?.size !== undefined) {
                  const label = asset.archiveUrl?.startsWith("https://")
                    ? '<a href="zip">Asset ZIP</a>' : "Asset ZIP"
                  parts.push(label + " " + Qt.locale().formattedDataSize(asset.size))
                }
                if (asset?.updatedAt) {
                  const date = new Date(asset.updatedAt)
                  if (!isNaN(date.getTime()))
                    parts.push("Updated " + date.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
                }
                if (root.pendingInstalls.length) {
                  const links = root.pendingInstalls.map((key, index) => {
                    const label = key.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                    return '<a href="' + index + '">' + label + '</a>'
                  })
                  parts.push("Also installs " + links.join(", "))
                }
                return parts.join(" · ")
              }
              wrapMode: Text.Wrap
              onLinkActivated: link => {
                if (link === "zip")
                  Qt.openUrlExternally(root.selectedAsset.archiveUrl)
                else
                  root.showDependency(root.pendingInstalls[Number(link)])
              }

              HoverHandler {
                cursorShape: parent.linkAt(point.position.x, point.position.y)
                  ? Qt.PointingHandCursor : Qt.ArrowCursor
              }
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
              visible: !!root.selectedAsset?.tags?.length
              spacing: 2
              Layout.preferredHeight: childrenRect.height

              Repeater {
                model: root.selectedAsset?.tags || []

                delegate: Label {
                  required property string modelData
                  text: modelData
                  rightPadding: 10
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

            // Qt 6.12 can crash when reusing text nodes across Markdown documents.
            Repeater {
              model: root.readmeText ? [root.readmeText] : []
              delegate: Label {
                required property string modelData
                Layout.fillWidth: true
                text: modelData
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
          + 'gpupad-assets</a>'
        textFormat: Text.RichText
        onLinkActivated: link => Qt.openUrlExternally(link)

        HoverHandler {
          cursorShape: Qt.PointingHandCursor
        }
      }
    }
  }
}
