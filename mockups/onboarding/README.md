# Mobile sign-in onboarding (phase 1 sketch, not wired)
Screens `qml/mobile/onboarding/OnboardingPage.qml`, mock state `qml/mock/MockOnboarding.qml`, scene `OnboardingScene.qml`, render `mockups/render-onboarding.sh`, test `mockups/tests/tst_onboarding.qml`. `LoginPage.qml` is untouched.

## Flow (Back on every step; on step 1 only when opened from Settings, `canLeave`)
```
1 Server --Continue--> checking --> direct  --> 2 Connected --Continue--> 3 Sign in --> signed in
                              \--> gateway --> 2 Pairing: waiting --> approved --Continue--> 3
                              \--> unreachable: stay on 1 with the error
2 denied / expired / offline --retry--> waiting     2 "Change server" or Cancel --> 1     3 Back --> 2
```
States: 1 empty, checking, unreachable, http warning. 2 direct Connected; gateway starting, waiting, approved, denied, expired, offline. 3 empty, signing in, error.

## Wording (qsTr strings, in the page file)
- 1: "Where is your server?" / "Enter the address you use in a browser. Oriel checks it before you sign in." / "Checking the address..." / "Can't reach %1. Check the address and your network connection." / "Enter the address of your server." / hint keeps scheme-optional and subpath rules / http: the existing PlainHttpWarning text.
- 2 direct: "Connected" / "Connected to %1" / "This is an Audiobookshelf server. Next you sign in with your account."
- 2 gateway: "Get this device approved" / "This server sits behind an Oriel gateway. Its owner has to approve each new device once. Nothing is sent to the server until then." / "Waiting for approval. Oriel checks by itself and moves on as soon as the owner approves." / "What to do: 1. Send the owner this code. 2. The owner checks that the key fingerprint below matches, then approves the device on the gateway admin page, or in Settings, Devices on a device that is already approved." / "Code copied." / "Approved. This device is connected through the gateway." / "The owner denied this request." / "The code expired before it was approved. A code lasts 10 minutes..." / "The gateway cannot be reached right now. Oriel tries again by itself." Buttons: Copy code, Share code, First device? Use the owner's claim code, Cancel and change server, Continue, Request access again, Get a new code, Try again, Change server.
- 3: "Sign in" / "Your password is only sent to %1." / Username, Password, Show password / "Enter your username." / "Enter your password." / "The server rejected that username or password." / "Oriel remembers the server address and your username. Your password is never stored; Oriel keeps a sign-in token in the system keychain instead."

## Binding in phase 2
- 1: no standalone probe exists. `Session.login(url,...)` normalises the address; saved address `Session::serverUrl`. Build the probe on `AbsClient::ping()` (GET /ping, `pingFinished(ok, error)`) and `RequestGate::gatewayDetected(origin)`.
- 2: `GatewayManager::requestAccess / requestAccessFromRefusal / cancel / claim / retry / forget`, `changed()`, `json()` (phase, userCode, fingerprint, secondsLeft, claimable, resumed, canRetry). Phases: starting, waiting, connecting (approved), denied, expired, offline, storeWait, revoked, error. `GatewayPanel.qml` and `GatewayApprovedCue.qml` read the same JSON.
- 3: `Session.login / error / busy / ready / username`, `changed()`.
- Carried over from LoginPage: http warning, address and username restore, the error texts, busy state, restore-gave-up `note`, Cloudflare token (the "Advanced" row opens `RemoteAccessForm`). There is no API key option in the current page or Session, so none is sketched.

## Open questions and risks
- Direct vs gateway: `GET <address>/ping` gives `{"success":true}` on Audiobookshelf; a gateway answers 401/403 with `X-Oriel-Gateway-Error`, which RequestGate already turns into `gatewayDetected`. A bare 401/403 or a Cloudflare Access refusal is not proof of a gateway; confirm with the gateway's unauthenticated `/pair/start`. Untested against a real gateway.
- "Connected to <name>": Audiobookshelf has no server name before sign-in, so the sketch shows the host (`/status` could add the version).
- After pairing, step 3 needs a live gateway session before the sign-in request can pass.
- Step 1 Back is hidden at first launch; decide whether a welcome screen exists. A saved session still skips the flow (restore splash).
- TalkBack: alerts use the AlertMessage role; waiting to approved may need an explicit platform announce. No auto-advance from "Connected" on purpose.
- The keyboard-overlap and field reveal code from LoginPage must be ported; the sketch has no on-screen keyboard.
