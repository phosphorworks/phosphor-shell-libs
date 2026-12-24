// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T

// The link between a slider and a host that can answer late, for example an audio service.
//
// The link sets `value` of the slider, so give the host value to `host` and do not bind `value`.
// `asked` tells each value that the user wants: from a drag, a key, the wheel or a screen reader. A
// screen reader sets the value with no `moved` signal, also of a disabled slider. Thus each value that
// is not the shown one comes from the user.
//
// The slider shows the newest value that the user asked for until the host answers it. A value that
// goes back to the old value of the host is thus not lost while an earlier one is on its way.
QtObject {
    id: root

    required property T.Slider slider
    // The value that the host reports. It can be out of the range of the slider.
    required property real host
    // The object that has the value, such as a player. A new one ends the wait and a drag.
    property var subject: null
    // Send during a drag, and not only at its end.
    property bool live: true
    // The host value moves with no change from the user, as the position of a track does. Then a new
    // value is no answer, and only `patience` ends the wait.
    property bool runs: false
    // How far an answer of the host can be from the value that it answers.
    property real tolerance: 0
    // After this time in ms with no answer, the slider shows the value of the host again. A service of
    // the desktop answers in a few ms, and a busy one gets more time here. Only a slow device needs a
    // longer time. Set 0 for a host that answers before `asked` returns.
    property int patience: 500

    signal asked(real value)

    // The values with no answer yet, oldest first.
    property list<real> _waiting: []
    // The last value of this drag that the host got.
    property real _last: NaN
    // The user moved the slider since the press.
    property bool _moved: false
    // The subject changed during the drag.
    property bool _void: false
    // The host can still take a value of this drag after the wait for it ended. Until the release, a new
    // value then goes out also when it is the one of the host.
    property bool _unsure: false
    // Before that, the slider does not limit its value to its range.
    property bool _ready: false

    // Move the value from the newest value that the user asked for. No new value sends nothing.
    function step(delta: real): void {
        if (!slider.enabled)
            return;
        const base = _shown();
        const next = _clamp(base + delta);
        if (next !== base)
            _send(next);
    }

    // The host refused a value, so the slider shows the value of the host at once. It is not known which
    // value, so the host can still take a newer one.
    function refuse(): void {
        if (_waiting.length > 1)
            _unsure = slider.pressed;
        _forget();
    }

    // The slider makes a value that is almost zero exactly zero.
    function _clamp(value: real): real {
        const inRange = Math.max(slider.from, Math.min(slider.to, value));
        return Math.abs(inRange) < 1e-12 ? 0 : inRange;
    }

    // Not a property: a new range changes `value` before a binding on the range.
    function _shown(): real {
        return _clamp(_waiting.length > 0 ? _waiting[_waiting.length - 1] : host);
    }

    // A millionth of the range is for a host that stores 32-bit floats.
    function _same(a: real, b: real, difference: real): bool {
        return Math.abs(a - b) <= difference + 1e-6 * Math.abs(slider.to - slider.from);
    }

    // The first value is there before the slider starts its animations, and the slider limits it itself.
    function _show(): void {
        if (!_ready) {
            if (slider)
                slider.value = host;
        } else if (!slider.pressed) {
            // The new value comes from here, and not from the user.
            _unsure = false;
            slider.value = _shown();
        }
    }

    function _forget(): void {
        _timer.stop();
        _waiting = [];
        _show();
    }

    // With no value on its way, the host does not answer a value that it has already. It can answer a
    // value that is only in the tolerance.
    function _send(value: real): void {
        if (patience > 0 && (_waiting.length > 0 || !_same(value, host, 0))) {
            _waiting = _waiting.slice(-63).concat([value]);
            _timer.restart();
        }
        if (slider.pressed)
            _last = value;
        asked(value);
        _show();
    }

    function _take(): void {
        const value = slider.value;
        if (_ready && slider.enabled && !_void && value !== _last && (_unsure || value !== _shown()))
            _send(value);
        else
            _show();
        // Back at the value of the host: the next value goes out, also the one before.
        if (slider.pressed && value === _shown())
            _last = value;
    }

    // An answer ends the wait for its value and for the older ones. Another value is a change of the
    // host, and it ends the wait for all of them.
    onHostChanged: {
        if (_waiting.length > 0 && !runs) {
            const answered = _waiting.findIndex(value => _same(value, host, tolerance));
            if (answered < 0)
                _unsure = slider.pressed;
            _waiting = answered < 0 ? [] : _waiting.slice(answered + 1);
            if (_waiting.length === 0)
                _timer.stop();
        }
        _show();
    }
    onSubjectChanged: if (_ready) {
        _void = slider.pressed;
        _unsure = false;
        _forget();
    }
    onSliderChanged: _show()
    Component.onCompleted: {
        _ready = true;
        _pointer = _pointerComponent.createObject(slider);
        _show();
    }

    readonly property Timer _timer: Timer {
        interval: root.patience
        onTriggered: {
            root._unsure = root.slider.pressed;
            root._forget();
        }
    }

    // The handler gets its parent when it is made: as a child of this object, which is no Item, it crashes.
    readonly property Component _pointerComponent: PointHandler {}
    property PointHandler _pointer: null

    readonly property Connections _signals: Connections {
        target: root.slider

        function onValueChanged(): void {
            if (!root.slider.pressed)
                root._take();
        }
        function onMoved(): void {
            root._moved = true;
            if (root.live || !root.slider.pressed)
                root._take();
        }
        function onPressedChanged(): void {
            // A press that does not move the slider asks for no value.
            if (!root.slider.pressed && root._moved)
                root._take();
            else
                root._show();
            root._last = NaN;
            root._moved = false;
            root._void = false;
        }
        // The slider does not get the release of a key after the focus goes, and it would stay pressed.
        // A drag goes on.
        function onActiveFocusChanged(): void {
            if (!root.slider.activeFocus && root.slider.pressed && !root._pointer?.active)
                root.slider.pressed = false;
        }
        // The old range can limit the value of the host.
        function onFromChanged(): void {
            root._show();
        }
        function onToChanged(): void {
            root._show();
        }
    }
}
