
import QtQuick;
import QtQuick.Controls

ScrollView {
  id: root
  property int boundsBehavior: Flickable.StopAtBounds

  Binding {
    target: root.contentItem
    property: "boundsBehavior"
    value: root.boundsBehavior
  }

  palette.alternateBase: app.palette.alternateBase
  palette.base: app.palette.base
  palette.brightText: app.palette.brightText
  palette.button: app.palette.button
  palette.buttonText: app.palette.buttonText
  palette.dark: app.palette.dark
  palette.highlight: app.palette.highlight
  palette.highlightedText: app.palette.highlightedText
  palette.light: app.palette.light
  palette.link: app.palette.link
  palette.linkVisited: app.palette.linkVisited
  palette.mid: app.palette.mid
  palette.midlight: app.palette.midlight
  palette.placeholderText: app.palette.placeholderText
  palette.shadow: app.palette.shadow
  palette.text: app.palette.text
  palette.toolTipBase: app.palette.toolTipBase
  palette.toolTipText: app.palette.toolTipText
  palette.window: app.palette.window
  palette.windowText: app.palette.windowText
}

