import QtQuick
import QtQuick.Controls
import App

ThemedScrollView {
  id: root
  implicitWidth: 600
  implicitHeight: 600
  clip: true

  background: Rectangle {
    color: root.palette.window
  }

  Label {
    width: root.availableWidth
    padding: 16
    text: app.readTextFile(markdownFileName) || ""
    textFormat: Text.MarkdownText
    wrapMode: Text.Wrap
    onLinkActivated: link => Qt.openUrlExternally(link)

    HoverHandler {
      cursorShape: parent.linkAt(point.position.x, point.position.y)
        ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
  }
}
