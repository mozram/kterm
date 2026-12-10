function isKTerm(window) {
    return window && !window.deleted && window.desktopFileName === "kterm";
}

function placeAtTopCenter(window) {
    if (!isKTerm(window)) {
        return;
    }

    var output = workspace.screenAt(workspace.cursorPos) || workspace.activeScreen;
    if (!output) {
        return;
    }

    var desktop = workspace.currentDesktopForScreen(output);
    var area = workspace.clientArea(KWin.WorkArea, output, desktop);
    var screenGeometry = output.geometry;
    var geometry = window.frameGeometry;
    var left = Math.max(area.x, screenGeometry.x);
    var top = Math.max(area.y, screenGeometry.y);
    var right = Math.min(area.x + area.width, screenGeometry.x + screenGeometry.width);
    if (right <= left) {
        return;
    }

    window.frameGeometry = {
        x: Math.round(left + (right - left - geometry.width) / 2),
        y: Math.round(top),
        width: geometry.width,
        height: geometry.height
    };
}

function trackWindow(window) {
    if (isKTerm(window)) {
        window.windowShown.connect(function() {
            placeAtTopCenter(window);
        });
    }
}

workspace.windowAdded.connect(trackWindow);
workspace.windowActivated.connect(placeAtTopCenter);

var windows = workspace.stackingOrder;
for (var i = 0; i < windows.length; ++i) {
    trackWindow(windows[i]);
}
