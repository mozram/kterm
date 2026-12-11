const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

function signal() {
    const callbacks = [];
    return {
        connect(callback) { callbacks.push(callback); },
        emit(...args) { callbacks.forEach(callback => callback(...args)); }
    };
}

const largeOutput = { geometry: { x: 0, y: 0, width: 3072, height: 1728 } };
const smallOutput = { geometry: { x: 3072, y: 0, width: 2560, height: 1440 } };
const workspace = {
    cursorPos: { x: 4000, y: 100 },
    screenAt: point => point.x < 3072 ? largeOutput : smallOutput,
    currentDesktopForScreen: () => ({}),
    clientArea: (_, output) => ({
        x: output.geometry.x,
        y: 30,
        width: output.geometry.width,
        height: output.geometry.height - 30
    }),
    windowAdded: signal(),
    windowActivated: signal(),
    stackingOrder: []
};
const calls = [];
const script = path.join(__dirname, "../data/kwin/kterm-positioning/contents/code/main.js");
vm.runInNewContext(fs.readFileSync(script, "utf8"), {
    workspace,
    KWin: { WorkArea: 1 },
    callDBus: (...args) => calls.push(args)
});

let frame = { x: 0, y: 0, width: 2611, height: 1500 };
const window = {
    desktopFileName: "kterm",
    minimized: false,
    frameGeometryChanged: signal(),
    get clientGeometry() { return { width: frame.width, height: frame.height - 28 }; },
    get frameGeometry() { return frame; },
    set frameGeometry(value) {
        frame = value;
        this.frameGeometryChanged.emit();
    }
};
workspace.windowAdded.emit(window);
assert.deepEqual(calls[0].slice(0, 4), [
    "org.kterm.Dropdown", "/org/kterm/Dropdown", "org.kterm.Dropdown",
    "windowSizePercentages"
]);
calls[0][4]("85,45");
assert.equal(frame.width, 2176);
assert.equal(frame.height, 663);
assert.equal(frame.x, 3264);
assert.equal(frame.y, 30);

window.frameGeometry = { x: 3300, y: 100, width: 2176, height: 663 };
assert.equal(frame.x, 3264);
assert.equal(frame.y, 30);

workspace.cursorPos = { x: 100, y: 100 };
workspace.windowActivated.emit(window);
calls.at(-1)[4]("85,45");
assert.equal(frame.width, 2611);
assert.equal(frame.height, 792);
assert.equal(frame.x, 231);
assert.equal(frame.y, 30);

workspace.windowActivated.emit(window);
const staleCall = calls.at(-1);
workspace.cursorPos = { x: 4000, y: 100 };
workspace.windowActivated.emit(window);
calls.at(-1)[4]("70,30");
staleCall[4]("85,45");
assert.equal(frame.width, 1792);
assert.equal(frame.height, 451);
assert.equal(frame.x, 3456);
assert.equal(frame.y, 30);

window.move = true;
window.frameGeometry = { x: 3300, y: 100, width: 1792, height: 451 };
assert.equal(frame.x, 3300);
assert.equal(frame.y, 100);

window.move = false;
workspace.windowActivated.emit(window);
calls.at(-1)[4]("100,100");
assert.equal(frame.width, 2560);
assert.equal(frame.height, 1410);
assert.equal(frame.x, 3072);
assert.equal(frame.y, 30);
