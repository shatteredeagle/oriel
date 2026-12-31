// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::cast::CastController (RemoteCast in the UI process): the same property and method names. Connecting is
// immediate unless `holdConnecting` keeps it in "connecting" for a test.
QtObject {
    id: c
    property bool available: true
    property bool discoveryAvailable: true
    property bool discovering: false
    property string state: "idle"           // idle | connecting | connected | reconnecting
    property string deviceName: ""
    property string deviceId: ""
    property string error: ""
    property bool holdConnecting: false
    property int connectCalls: 0
    property string lastHost: ""
    // roles id, name, model, host like the real model (a ListElement cannot have a role called id, so it is filled from script)
    property ListModel devices: ListModel {}
    Component.onCompleted: {
        devices.append({ id: "dev-kitchen", name: "Kitchen speaker", model: "Speaker", host: "192.0.2.10" })
        devices.append({ id: "dev-lounge", name: "Lounge display", model: "Display", host: "192.0.2.11" })
    }
    function startDiscovery() { discovering = true }
    function stopDiscovery() { discovering = false }
    function clearError() { error = "" }
    function connectDevice(id) {
        connectCalls += 1
        for (var i = 0; i < devices.count; ++i) {
            if (devices.get(i).id !== id) continue
            deviceId = id; deviceName = devices.get(i).name; error = ""
            state = holdConnecting ? "connecting" : "connected"
            return
        }
        error = "That device is no longer visible."
    }
    function connectHost(host) {
        lastHost = host
        if (!/^\d+\.\d+\.\d+\.\d+$/.test(host)) { error = "Enter the device's IP address on your network, for example 192.168.1.20."; return }
        deviceId = "host:" + host; deviceName = host; error = ""
        state = holdConnecting ? "connecting" : "connected"
    }
    function stopCasting() { state = "idle"; deviceId = ""; deviceName = "" }
}
