import QtQuick
import QtQuick.Dialogs

Item {
    id: root

    visible: false
    width: 0
    height: 0

    property var _callback: null

    function chooseFile(title, filters, initialDirectory, callback) {
        _callback = callback;
        fileDialog.title = title;
        fileDialog.nameFilters = filters;
        if (initialDirectory && Backend.directoryExists(initialDirectory))
            fileDialog.currentFolder = Backend.localFileToUrl(initialDirectory);
        fileDialog.open();
    }

    function chooseDirectory(title, initialDirectory, callback) {
        _callback = callback;
        folderDialog.title = title;
        if (initialDirectory && Backend.directoryExists(initialDirectory))
            folderDialog.currentFolder = Backend.localFileToUrl(initialDirectory);
        folderDialog.open();
    }

    function finish(path) {
        const callback = _callback;
        _callback = null;
        if (callback)
            callback(path);
    }

    FileDialog {
        id: fileDialog
        fileMode: FileDialog.OpenFile
        onAccepted: root.finish(Backend.urlToLocalFile(selectedFile))
        onRejected: root.finish("")
    }

    FolderDialog {
        id: folderDialog
        onAccepted: root.finish(Backend.urlToLocalFile(selectedFolder))
        onRejected: root.finish("")
    }
}
