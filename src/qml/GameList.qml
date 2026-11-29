import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

Item {
    id: root
    anchors.fill: parent

    signal editRequested(string gameId)
    signal deleteRequested(string gameId)
    signal launchRequested(string gameId)
    signal stopRequested(string gameId)
    signal fetchArtworkRequested(string gameId)
    signal runExeInPrefixRequested(string gameId)

    Kirigami.PlaceholderMessage {
        anchors.centerIn: parent
        width: parent.width - Kirigami.Units.largeSpacing * 4
        visible: Backend.gameModel.count === 0
        icon.name: "applications-games"
        text: "No games yet"
        explanation: "Add your first game with the + button in the header."
    }

    ListView {
        id: listView
        anchors.fill: parent
        model: Backend.gameModel
        spacing: Kirigami.Units.smallSpacing
        clip: true
        focus: true
        keyNavigationEnabled: true

        Keys.onReturnPressed: {
            const item = currentItem as GameListItem;
            if (item && !item.isRunning)
                root.launchRequested(item.gameId);
        }
        Keys.onEnterPressed: {
            const item = currentItem as GameListItem;
            if (item && !item.isRunning)
                root.launchRequested(item.gameId);
        }

        QQC2.ScrollBar.vertical: QQC2.ScrollBar {}

        delegate: GameListItem {
            width: ListView.view.width
            gameId: model.gameId
            title: model.title
            onSelectRequested: itemIndex => {
                listView.currentIndex = itemIndex;
                listView.forceActiveFocus();
            }
            iconSource: {
                const p = model.steamgridIconPath || model.iconPath;
                return p ? Backend.localFileToUrl(p) : "";
            }
            isRunning: model.isRunning
            onLaunchRequested: root.launchRequested(model.gameId)
            onStopRequested: root.stopRequested(model.gameId)
            onEditRequested: root.editRequested(model.gameId)
            onDeleteRequested: root.deleteRequested(model.gameId)
            onFetchArtworkRequested: root.fetchArtworkRequested(model.gameId)
            onRunExeInPrefixRequested: root.runExeInPrefixRequested(model.gameId)
        }
    }
}
