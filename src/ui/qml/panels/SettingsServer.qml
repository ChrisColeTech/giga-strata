import QtQuick
import QtQuick.Layouts
import GigaStrata.App

// Settings > Server (04 sections 3, 6 and 7.3), as a property grid: off runs the bundled
// llama-server; on picks another llama-server file. Turning it off clears the override. GPU
// headroom is the VRAM every model leaves free per GPU. On macOS, MLX models (docs/08 section 7)
// run on the bundled MLX runtime, or on another Python that has mlx-vlm installed.
Workspace {
    id: root

    property bool isOverrideChosen: false
    readonly property string overridePath: SettingsStore.serverOverride
    readonly property bool isOverrideOn: isOverrideChosen || overridePath !== ""
    property bool isMlxPythonChosen: false
    readonly property string mlxPython: SettingsStore.mlxPython
    readonly property bool isMlxPythonOn: isMlxPythonChosen || mlxPython !== ""

    PropertySection {
        title: qsTr("llama-server")
        Layout.topMargin: Theme.space1

        PropertyRow {
            label: qsTr("Use a different llama-server")
            labelWidth: Theme.propertyLabelWideWidth
            toolTipText: qsTr("Off runs the llama-server bundled with the app. On lets you pick a different llama-server file.")
            status: root.isOverrideOn ? "" : qsTr("bundled")

            Toggle {
                accessibleName: qsTr("Use a different llama-server")
                isOn: root.isOverrideOn
                onSwitched: isOn => {
                    root.isOverrideChosen = isOn
                    if (!isOn) {
                        SettingsStore.serverOverride = ""
                    } else {
                        // The field appears now; open its picker so the user picks at once.
                        Qt.callLater(serverField.openPicker)
                    }
                }
            }
        }

        PropertyRow {
            label: qsTr("llama-server file")
            labelWidth: Theme.propertyLabelWideWidth
            visible: root.isOverrideOn
            isControlWide: true

            PathField {
                id: serverField
                placeholderText: Qt.platform.os === "windows" ? qsTr("llama-server.exe") : qsTr("llama-server")
                dialogTitle: qsTr("Locate a llama-server executable")
                // The mac llama-server has no extension, so a *.exe filter would hide every file.
                nameFilters: Qt.platform.os === "windows"
                             ? [qsTr("Executable files (*.exe)"), qsTr("All files (*)")]
                             : [qsTr("All files (*)")]
                fieldHeight: Theme.propertyControlHeight
                text: root.overridePath
                startFolder: SettingsStore.folderUrl(root.overridePath)
                Layout.fillWidth: true
                onCommitted: value => SettingsStore.serverOverride = value.trim()
                onPicked: fileUrl => SettingsStore.serverOverride = SettingsStore.nativePath(fileUrl)
            }
        }
    }

    PropertySection {
        title: qsTr("MLX engine")
        visible: Qt.platform.os === "osx"
        Layout.topMargin: Theme.space2

        PropertyRow {
            label: qsTr("Use a different MLX Python")
            labelWidth: Theme.propertyLabelWideWidth
            toolTipText: qsTr("Off runs MLX models on the runtime bundled with the app. On lets you pick a "
                              + "python3 whose environment has mlx-vlm installed.")
            status: root.isMlxPythonOn ? "" : qsTr("bundled")

            Toggle {
                accessibleName: qsTr("Use a different MLX Python")
                isOn: root.isMlxPythonOn
                onSwitched: isOn => {
                    root.isMlxPythonChosen = isOn
                    if (!isOn) {
                        SettingsStore.mlxPython = ""
                    } else {
                        Qt.callLater(mlxField.openPicker)
                    }
                }
            }
        }

        PropertyRow {
            label: qsTr("MLX Python")
            labelWidth: Theme.propertyLabelWideWidth
            visible: root.isMlxPythonOn
            isControlWide: true

            PathField {
                id: mlxField
                placeholderText: qsTr("…/bin/python3")
                dialogTitle: qsTr("Locate a Python with mlx-vlm")
                nameFilters: [qsTr("All files (*)")]
                fieldHeight: Theme.propertyControlHeight
                text: root.mlxPython
                startFolder: SettingsStore.folderUrl(root.mlxPython)
                Layout.fillWidth: true
                onCommitted: value => SettingsStore.mlxPython = value.trim()
                onPicked: fileUrl => SettingsStore.mlxPython = SettingsStore.nativePath(fileUrl)
            }
        }
    }

    PropertySection {
        title: qsTr("GPU headroom")
        Layout.topMargin: Theme.space2

        PropertyRow {
            label: qsTr("Headroom (GB)")
            labelWidth: Theme.propertyLabelWideWidth
            toolTipText: qsTr("VRAM every model leaves free on each GPU for other programs, such as the display or another app. A model's own headroom replaces it.")
            disabledReason: MonitorController.gpus.length > 0 ? "" : MonitorController.gpuError

            GpuHeadroomFields {
                text: SettingsStore.gpuHeadroom
                fallbackText: ""
                gpuIndices: MonitorController.gpus.map(gpu => gpu.index)
                onEdited: text => SettingsStore.gpuHeadroom = text
            }
        }
    }
}
