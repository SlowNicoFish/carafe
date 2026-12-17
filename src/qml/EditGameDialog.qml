import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

Kirigami.Dialog {
    id: dialog
    title: "Edit Game"
    padding: Kirigami.Units.largeSpacing
    width: Kirigami.Units.gridUnit * 35

    property string gameId: ""
    property var protonBuilds: []
    property var filePicker
    property bool _advancedOptionsExpanded: false
    property bool _fetchingArtwork: false
    property string _originalProtonVersion: ""
    property string _gridRequestId: ""
    property string _iconRequestId: ""
    property string _pendingFetchTitle: ""
    property bool _gridArtworkDone: false
    property bool _iconArtworkDone: false
    property string _gridPath: ""
    property string _iconPath: ""

    function openGame(id) {
        Backend.reloadProtonBuilds();
        gameId = id;
        const game = Backend.gameById(id);
        if (!game || Object.keys(game).length === 0)
            return;
        titleField.text = game.title ?? "";
        exeField.text = game.exePath ?? "";
        prefixField.text = game.prefixPath ?? "";
        launchArgsField.text = game.launchArgs ?? "";
        wrapperField.text = game.wrapperCommand ?? "";
        umuField.text = game.umuId ?? "";
        _gridPath = game.gridPath ?? "";
        _iconPath = game.steamgridIconPath ?? "";
        _fetchingArtwork = false;
        _advancedOptionsExpanded = false;
        _gridRequestId = "";
        _iconRequestId = "";
        _originalProtonVersion = game.protonVersion ?? "";
        const idx = protonCombo.find(_originalProtonVersion);
        protonCombo.currentIndex = idx;
        dialog.open();
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            id: validationMessage
            Layout.fillWidth: true
            type: Kirigami.MessageType.Warning
            text: "Game name and executable path are required."
            visible: false
        }

        Kirigami.FormLayout {
            Layout.fillWidth: true

            QQC2.TextField {
                id: titleField
                Kirigami.FormData.label: "Game name:"
                onTextChanged: validationMessage.visible = false
            }

            RowLayout {
                Kirigami.FormData.label: "Executable:"
                spacing: Kirigami.Units.smallSpacing

                QQC2.TextField {
                    id: exeField
                    Layout.fillWidth: true
                    onTextChanged: validationMessage.visible = false
                }
                QQC2.Button {
                    text: "Browse…"
                    onClicked: {
                        filePicker.chooseFile("Select game executable", ["Executables (*.exe)", "All Files (*)"], prefixField.text, path => {
                            if (path.length > 0)
                                exeField.text = path;
                        });
                    }
                }
            }

            QQC2.ComboBox {
                id: protonCombo
                Kirigami.FormData.label: "Proton version:"
                model: dialog.protonBuilds
                displayText: currentIndex < 0 ? "Choose Proton version" : currentText
            }

            QQC2.Button {
                text: dialog._advancedOptionsExpanded ? "Hide advanced options" : "Advanced options"
                icon.name: dialog._advancedOptionsExpanded ? "arrow-down" : "arrow-right"
                onClicked: dialog._advancedOptionsExpanded = !dialog._advancedOptionsExpanded
            }

            RowLayout {
                visible: dialog._advancedOptionsExpanded
                Kirigami.FormData.label: "Wine prefix:"
                spacing: Kirigami.Units.smallSpacing

                QQC2.TextField {
                    id: prefixField
                    Layout.fillWidth: true
                }
                QQC2.Button {
                    text: "Browse…"
                    onClicked: {
                        filePicker.chooseDirectory("Select Wine prefix directory", prefixField.text, path => {
                            if (path.length > 0)
                                prefixField.text = path;
                        });
                    }
                }
            }

            QQC2.TextField {
                id: launchArgsField
                visible: dialog._advancedOptionsExpanded
                Kirigami.FormData.label: "Launch arguments:"
                placeholderText: "Optional"
            }

            QQC2.TextField {
                id: wrapperField
                visible: dialog._advancedOptionsExpanded
                Kirigami.FormData.label: "Launch wrapper:"
                placeholderText: "Optional, e.g. game-performance"
            }

            QQC2.TextField {
                id: umuField
                visible: dialog._advancedOptionsExpanded
                Kirigami.FormData.label: "UMU game ID:"
                placeholderText: "Optional"
            }

            RowLayout {
                Kirigami.FormData.label: "Grid image:"
                spacing: Kirigami.Units.smallSpacing

                Image {
                    source: _gridPath.length > 0 ? Backend.localFileToUrl(_gridPath) : ""
                    visible: _gridPath.length > 0
                    fillMode: Image.PreserveAspectFit
                    Layout.preferredHeight: 100
                    Layout.preferredWidth: 160
                }

                QQC2.Button {
                    text: "Browse…"
                    icon.name: "image-x-generic"
                    onClicked: {
                        filePicker.chooseFile("Select grid image", ["Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)", "All Files (*)"], "", path => {
                            if (path.length === 0)
                                return;
                            const imported = Backend.importImage(path, dialog.gameId, "grid");
                            if (imported.length > 0)
                                dialog._gridPath = imported;
                        });
                    }
                }
            }

            RowLayout {
                Kirigami.FormData.label: "Icon:"
                spacing: Kirigami.Units.smallSpacing

                Image {
                    source: _iconPath.length > 0 ? Backend.localFileToUrl(_iconPath) : ""
                    visible: _iconPath.length > 0
                    fillMode: Image.PreserveAspectFit
                    Layout.preferredHeight: 100
                    Layout.preferredWidth: 100
                }

                QQC2.Button {
                    text: "Browse…"
                    icon.name: "image-x-generic"
                    onClicked: {
                        filePicker.chooseFile("Select icon image", ["Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)", "All Files (*)"], "", path => {
                            if (path.length === 0)
                                return;
                            const imported = Backend.importImage(path, dialog.gameId, "icon");
                            if (imported.length > 0)
                                dialog._iconPath = imported;
                        });
                    }
                }
            }

            QQC2.Button {
                Kirigami.FormData.label: "Artwork:"
                text: _fetchingArtwork ? "Fetching…" : "Fetch from SteamGridDB"
                icon.name: _fetchingArtwork ? "view-refresh" : "download"
                enabled: titleField.text.trim().length > 0 && !_fetchingArtwork
                onClicked: {
                    const title = titleField.text.trim();
                    dialog._pendingFetchTitle = title;
                    steamGridKeyDialog.openForRequest("");
                }
            }
        }
    }

    customFooterActions: [
        Kirigami.Action {
            text: "Save"
            icon.name: "document-save"
            onTriggered: {
                if (titleField.text.trim() === "" || exeField.text.trim() === "") {
                    validationMessage.text = "Game name and executable path are required.";
                    validationMessage.visible = true;
                    return;
                }
                if (Backend.updateGame(dialog.gameId, {
                    title: titleField.text.trim(),
                    exePath: exeField.text.trim(),
                    launchArgs: launchArgsField.text,
                    wrapperCommand: wrapperField.text,
                    prefixPath: prefixField.text.trim(),
                    protonVersion: protonCombo.currentIndex >= 0 ? protonCombo.currentText : dialog._originalProtonVersion,
                    umuId: umuField.text.trim(),
                    gridPath: dialog._gridPath,
                    steamgridIconPath: dialog._iconPath
                }))
                    dialog.close();
            }
        },
        Kirigami.Action {
            text: "Cancel"
            icon.name: "dialog-cancel"
            onTriggered: dialog.close()
        }
    ]

    SteamGridKeyDialog {
        id: steamGridKeyDialog
        onKeyAccepted: (apiKey, requestContext) => {
            dialog._gridArtworkDone = false;
            dialog._iconArtworkDone = false;
            dialog._fetchingArtwork = true;
            dialog._gridRequestId = Backend.fetchGridArtwork(dialog._pendingFetchTitle, apiKey);
            dialog._iconRequestId = Backend.fetchIconArtwork(dialog._pendingFetchTitle, apiKey);
        }
    }

    Connections {
        target: Backend
        function onGridPreviewReady(requestId, gameName, path) {
            if (requestId === dialog._gridRequestId) {
                dialog._gridArtworkDone = true;
                dialog._gridPath = path;
                dialog._fetchingArtwork = !dialog._gridArtworkDone || !dialog._iconArtworkDone;
            }
        }
        function onIconPreviewReady(requestId, gameName, path) {
            if (requestId === dialog._iconRequestId) {
                dialog._iconArtworkDone = true;
                dialog._iconPath = path;
                dialog._fetchingArtwork = !dialog._gridArtworkDone || !dialog._iconArtworkDone;
            }
        }
        function onGridPreviewFailed(requestId, gameName, error) {
            if (requestId === dialog._gridRequestId) {
                dialog._gridArtworkDone = true;
                dialog._fetchingArtwork = !dialog._gridArtworkDone || !dialog._iconArtworkDone;
                validationMessage.text = error;
                validationMessage.visible = true;
            }
        }
        function onIconPreviewFailed(requestId, gameName, error) {
            if (requestId === dialog._iconRequestId) {
                dialog._iconArtworkDone = true;
                dialog._fetchingArtwork = !dialog._gridArtworkDone || !dialog._iconArtworkDone;
                validationMessage.text = error;
                validationMessage.visible = true;
            }
        }
    }
}
