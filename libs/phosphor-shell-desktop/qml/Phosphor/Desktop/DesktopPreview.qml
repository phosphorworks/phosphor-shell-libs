// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design

// The content of a picture file. It loads in another thread, and in a small size.
//
// While the same file loads again for a new content or a new name, the old picture stays. It goes when the load of a
// new content fails, and at once when the item gets another file or another size. The icon shows its symbol while
// `ready` is false.
Artwork {
    id: root

    required property string path
    // The time of the last change of the content. A new time loads the picture again.
    required property real modified
    // The time of the last change of the file, also of its name or its rights. A new time loads the picture again only
    // when the last load failed, because the file can have been away.
    required property real changed
    // Which file it is. When it is empty, nothing tells that a new content is of the same file.
    required property string fileId

    // The fragment is not a part of the path. It makes a new URL for a new content.
    readonly property string _wanted: "file://" + path.split("/").map(encodeURIComponent).join("/") + "#" + [modified, changed, fileId].map(encodeURIComponent).join("/")
    // What `next` loaded last.
    property string _loadedUrl
    property string _loadedId
    property string _loadedPath
    property real _loadedModified
    // The picture that shows. `next` has it too, so it comes from the cache.
    property url _shown
    // The time of the content that shows.
    property real _shownModified

    function _isSame(): bool {
        return fileId === _loadedId && path === _loadedPath && modified === _loadedModified;
    }

    function _isOther(): bool {
        return fileId === "" ? !_isSame() : fileId !== _loadedId;
    }

    function _load(): void {
        if (_isSame() && next.status === Image.Loading)
            return;
        if (_isOther())
            _shown = "";
        const isReady = _isSame() && next.status === Image.Ready;
        _loadedId = fileId;
        _loadedPath = path;
        _loadedModified = modified;
        _loadedUrl = _wanted;
        if (!isReady)
            next.source = _wanted;
        _follow();
    }

    function _follow(): void {
        if (_isOther())
            return;
        if (next.status === Image.Ready) {
            _shown = next.source;
            _shownModified = _loadedModified;
        } else if (next.status === Image.Error) {
            // Only the name of the file is new, and the file can have its old name again. So the picture is still right.
            if (_loadedModified !== _shownModified)
                _shown = "";
            // The file changed during the load.
            if (_loadedUrl !== _wanted)
                Qt.callLater(_load);
        }
    }

    source: _shown

    // The roles of a row come one after the other, so the load waits for the last one.
    on_WantedChanged: {
        if (_isOther())
            _shown = "";
        Qt.callLater(_load);
    }

    // A new size loads the shown picture again, and its URL can be the old name of the file. `next` has the new name.
    onWidthChanged: {
        _shown = "";
        Qt.callLater(_load);
    }
    onHeightChanged: {
        _shown = "";
        Qt.callLater(_load);
    }

    // It loads the same picture as Artwork, with the same size and the same fill mode, so both share one in memory.
    Image {
        id: next

        anchors.fill: parent
        visible: false
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.width: Math.ceil(root.width * 2)
        sourceSize.height: Math.ceil(root.height * 2)
        onStatusChanged: root._follow()
    }
}
