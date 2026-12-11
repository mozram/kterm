function isKTerm(window) {
    return window && !window.deleted && window.desktopFileName === "kterm";
}

var placementRequest = 0;
var placement = null;

function recenter(window) {
    if (!placement || placement.window !== window || window.move || window.resize) {
        return;
    }
    var frame = window.frameGeometry;
    var x = Math.round(placement.left + (placement.width - frame.width) / 2);
    if (frame.x === x && frame.y === placement.top) {
        return;
    }
    window.frameGeometry = {
        x: x,
        y: placement.top,
        width: frame.width,
        height: frame.height
    };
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
    var left = Math.max(area.x, screenGeometry.x);
    var top = Math.max(area.y, screenGeometry.y);
    var right = Math.min(area.x + area.width, screenGeometry.x + screenGeometry.width);
    var bottom = Math.min(area.y + area.height, screenGeometry.y + screenGeometry.height);
    if (right <= left || bottom <= top) {
        return;
    }

    var request = ++placementRequest;
    callDBus("org.kterm.Dropdown", "/org/kterm/Dropdown", "org.kterm.Dropdown",
             "windowSizePercentages", function(percentages) {
        if (request !== placementRequest || !isKTerm(window) || window.hidden || window.minimized) {
            return;
        }
        var parts = String(percentages).split(",");
        var widthPercent = Number(parts[0]);
        var heightPercent = Number(parts[1]);
        if (parts.length !== 2 || widthPercent < 10 || widthPercent > 100
            || heightPercent < 10 || heightPercent > 100
            || !isFinite(widthPercent) || !isFinite(heightPercent)) {
            print("KTerm: could not read window size percentages");
            return;
        }
        var frame = window.frameGeometry;
        var client = window.clientGeometry;
        var width = Math.min(right - left,
                             Math.round((right - left) * widthPercent / 100)
                             + frame.width - client.width);
        var height = Math.min(bottom - top,
                              Math.round((bottom - top) * heightPercent / 100)
                              + frame.height - client.height);
        placement = { window: window, left: left, top: Math.round(top), width: right - left };
        window.frameGeometry = {
            x: Math.round(left + (right - left - width) / 2),
            y: Math.round(top),
            width: width,
            height: height
        };
    });
}

function trackWindow(window) {
    if (isKTerm(window)) {
        window.frameGeometryChanged.connect(function() {
            recenter(window);
        });
        placeAtTopCenter(window);
    }
}

workspace.windowAdded.connect(trackWindow);
workspace.windowActivated.connect(placeAtTopCenter);

var windows = workspace.stackingOrder;
for (var i = 0; i < windows.length; ++i) {
    trackWindow(windows[i]);
}
