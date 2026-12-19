import QtQuick
import QtQuick.Layouts
import GigaStrata.App

// The ADVANCED section of a model's parameters (04 sections 4 and 7.3), folded at first: margin,
// micro-batch, SSD streaming and flash attention on one row, extra arguments, and Restore
// defaults at its end.
PropertySection {
    id: root

    readonly property var parameters: PlannerRunner.parameters

    title: qsTr("Advanced")
    isCollapsible: true
    isOpen: false

    PropertyRow {
        label: qsTr("Margin (MiB)")
        toolTipText: qsTr("VRAM kept free per GPU on top of the estimated compute buffers. Raise it if the server crashes.")

        NumberField {
            placeholderText: "1536"
            fieldHeight: Theme.propertyControlHeight
            text: String(root.parameters.margin ?? "")
            Layout.preferredWidth: Theme.columnSizeWidth
            Layout.fillWidth: false
            onCommitted: value => PlannerRunner.setParameter("margin", value.trim())
        }
    }

    PropertyRow {
        label: qsTr("Micro-batch")
        toolTipText: qsTr("Auto starts at 2048 and tries 512 to fit more experts in VRAM. NemoChonk can also use 128 for long contexts.")

        NumberField {
            placeholderText: "auto"
            allowAuto: true
            minimum: 1
            fieldHeight: Theme.propertyControlHeight
            text: String(root.parameters.ubatch ?? "")
            Layout.preferredWidth: Theme.columnSizeWidth
            Layout.fillWidth: false
            onCommitted: value => PlannerRunner.setParameter("ubatch", value.trim() === "" ? "auto" : value.trim())
        }
    }

    PropertyRow {
        label: qsTr("RAM offload")
        toolTipText: qsTr("Allow expert weights that do not fit on the GPUs to use RAM. Turn off to require all experts in VRAM.")
        Toggle {
            accessibleName: qsTr("RAM offload")
            isOn: root.parameters.ram_offload !== false
            onSwitched: isOn => PlannerRunner.setParameter("ram_offload", isOn)
        }
    }

    PropertyRow {
        label: qsTr("RAM allocation")
        status: qsTr("GB")
        disabledReason: root.parameters.ram_offload === false ? qsTr("Enable RAM offload to set a budget.") : ""
        toolTipText: qsTr("Maximum RAM for offloaded expert weights, not total process memory. Auto uses available RAM. Enter 0 to stream all offloaded experts.")
        NumberField {
            allowAuto: true
            allowDecimal: true
            placeholderText: "Auto"
            text: String(root.parameters.ram_gb ?? "auto")
            fieldHeight: Theme.propertyControlHeight
            Layout.preferredWidth: Theme.columnSizeWidth
            Layout.fillWidth: false
            onCommitted: value => PlannerRunner.setParameter("ram_gb", value.trim() || "auto")
        }
    }

    PropertyRow {
        label: qsTr("SSD streaming")
        toolTipText: qsTr("Stream expert weights beyond the RAM allocation. Manual limits with overflow require a compatible server. Flash attention reduces VRAM requirements.")

        Toggle {
            accessibleName: qsTr("SSD streaming")
            enabled: root.parameters.ram_offload !== false
            isOn: enabled && root.parameters.mmap === true
            onSwitched: isOn => PlannerRunner.setParameter("mmap", isOn)
        }

        Text {
            text: qsTr("Flash attn")
            font.family: Theme.uiFamily
            font.pointSize: Theme.bodySize
            color: Theme.text2
            Layout.leftMargin: Theme.space4
        }

        Toggle {
            accessibleName: qsTr("Flash attention")
            isOn: root.parameters.fa === true
            onSwitched: isOn => PlannerRunner.setParameter("fa", isOn)
        }
    }

    PropertyRow {
        label: qsTr("Extra args")
        toolTipText: qsTr("Appended to the llama-server command line, split like a Windows command line.")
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
