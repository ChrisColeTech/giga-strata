import QtQuick
import QtQuick.Layouts
import GigaStrata.App

// An MLX model's parameters (docs/08 section 5): the fit check first, then the options
// mlx-vlm's server takes. llama.cpp's placement options (GPUs, headroom, margin, SSD streaming,
// flash attention, MTP, projector, expert usage) do not apply to MLX and are not shown. Vision
// loads by itself when the model has a vision tower.
PropertySection {
    id: root

    readonly property var parameters: PlannerRunner.parameters
    readonly property var info: PlannerRunner.modelInfo
    readonly property var contextValues: ["8192", "32768", "65536", "131072", "200000"]
    readonly property int contextIndex: contextValues.indexOf(String(parameters.ctx ?? ""))
    readonly property var kvValues: ["", "8", "4"]
    readonly property int kvIndex: kvValues.indexOf(String(parameters.kv_bits ?? ""))
    property bool isCustomContext: false

    title: qsTr("MLX")

    PropertyRow {
        label: qsTr("Memory")
        toolTipText: qsTr("Weights plus the KV cache for the context below, against the Metal working set. "
                          + "MLX keeps the whole model in memory.")
        isControlWide: true

        Text {
            text: PlannerRunner.isPlanning && PlannerRunner.summary === "" ? qsTr("Checking…")
                                                                           : PlannerRunner.summary
            font.family: Theme.monoFamily
            font.pointSize: Theme.captionSize
            color: root.info.fits === false ? Theme.warn : Theme.text2
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }

    PropertyRow {
        label: qsTr("Context")
        toolTipText: qsTr("Tokens of context (--max-kv-size). A request whose prompt does not fit is refused.")

        SegmentedControl {
            isCompact: true
            model: ["8K", "32K", "64K", "128K", "200K", qsTr("Custom")]
            currentIndex: root.isCustomContext || root.contextIndex < 0 ? root.contextValues.length
                                                                        : root.contextIndex
            onActivated: index => {
                root.isCustomContext = index === root.contextValues.length
                if (!root.isCustomContext) {
                    PlannerRunner.setParameter("ctx", root.contextValues[index])
                }
            }
        }
    }

    PropertyRow {
        label: qsTr("Context tokens")
        visible: root.isCustomContext || root.contextIndex < 0

        NumberField {
            placeholderText: "32768"
            minimum: 1
            fieldHeight: Theme.propertyControlHeight
            text: String(root.parameters.ctx ?? "")
            Layout.preferredWidth: Theme.columnSizeWidth
            Layout.fillWidth: false
            onCommitted: value => PlannerRunner.setParameter("ctx", value.trim())
        }
    }

    PropertyRow {
        label: qsTr("KV cache")
        toolTipText: qsTr("Quantizes the KV cache (--kv-bits): less memory per token of context, "
                          + "slightly lower quality.")

        SegmentedControl {
            isCompact: true
            model: [qsTr("16-bit"), qsTr("8-bit"), qsTr("4-bit")]
            currentIndex: Math.max(0, root.kvIndex)
            onActivated: index => PlannerRunner.setParameter("kv_bits", root.kvValues[index])
        }
    }

    PropertyRow {
        label: qsTr("Prefill step")
        toolTipText: qsTr("Prompt tokens per batch step (--prefill-step-size). Lower values shorten pauses "
                          + "in other streams; auto uses the engine's default.")

        NumberField {
            placeholderText: "auto"
            allowAuto: true
            minimum: 1
            fieldHeight: Theme.propertyControlHeight
            text: String(root.parameters.ubatch ?? "")
            Layout.preferredWidth: Theme.columnSizeWidth
            Layout.fillWidth: false
            onCommitted: value => PlannerRunner.setParameter("ubatch",
                                                             value.trim() === "" ? "auto" : value.trim())
        }
    }

    PropertyRow {
        label: qsTr("Extra args")
        toolTipText: qsTr("Appended to the mlx_vlm.server command line, e.g. --max-tokens 8192.")
        isControlWide: true

        TextField {
            placeholderText: qsTr("extra flags…")
            fieldHeight: Theme.propertyControlHeight
            text: String(root.parameters.extra ?? "")
            Layout.fillWidth: true
            onCommitted: value => PlannerRunner.setParameter("extra", value)
        }
    }

    GhostButton {
        text: qsTr("Restore defaults")
        iconName: "rotate-ccw"
        implicitHeight: Theme.propertyRowHeight
        toolTipText: qsTr("Puts every parameter of this model back to the automatic defaults; Save keeps them.")
        Layout.alignment: Qt.AlignRight
        onClicked: PlannerRunner.resetToDefaults()
    }
}
