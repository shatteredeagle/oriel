# Phone sign-in onboarding (three steps)
Screens `qml/mobile/onboarding/OnboardingPage.qml` (in the phone window instead of the old single form). Scene `OnboardingScene.qml` runs it on `qml/mock/MockSession.qml`; render with `mockups/render-onboarding.sh`; test `mockups/tests/tst_onboarding.qml`. The desktop sign-in (`views/LoginView.qml`) is unchanged.

## Flow (Back on steps 2 and 3; on step 1 it stays hidden at first launch; the Android Back key does the same, `handleBack`)
```
1 Server --Continue--> checking --> direct  --> 2 Connected --Continue--> 3 Sign in --> signed in
                              \--> gateway --> 2 Pairing: waiting --> approved --after ~1.5 s, or Continue--> 3
                              \--> unreachable / refused / not Audiobookshelf: stay on 1 with the reason
2 denied / expired / offline / revoked --retry--> waiting     2 "Change server" or Cancel --> 1     3 Back --> 2
```
States: 1 empty, checking, unreachable, http caution (amber, never blocks). 2 direct Connected; gateway starting, waiting, approved, denied, expired, offline, store wait. 3 empty, signing in, error.

## Wording (qsTr strings, all in the page file)
- 1: "Where is your server?" / "Enter the address you use in a browser. Oriel checks it before you sign in." / "Checking the address..." / the probe's sentence ("Can't reach %1. ..."), "Enter the address of your server." / the http text of `PlainHttpWarning`.
- 2 direct: "Connected" / "Connected to <host>" / "This is an Audiobookshelf server. Next you sign in with your account."
- 2 gateway: "Get this device approved" / "This server sits behind an Oriel gateway. Its owner has to approve each new device once. Nothing is sent to the server until then." / "What to do: 1. Send the owner this code. 2. The owner checks that the key fingerprint below matches, then approves the device ..." / "Waiting for approval. Oriel checks by itself and moves on as soon as the owner approves." / approved, denied, expired, revoked, offline, store-wait sentences. Buttons: Copy code, Share code (Android), First device? Use the owner's claim code (small link), Cancel and change server, Continue, Request access again, Get a new code, Try again.
- 3: "Sign in" / "Your password is only sent to <host>." / Username, Password, Show password / the three input errors / "Oriel remembers the server address and your username. Your password is never stored ..."

## Code it binds to
- Step 1: `Session::probeServer / probeReset / probeJson` (`ServerProbe`, `src/api/server_probe.*`: GET /ping, `X-Oriel-Gateway-Error`, confirm with an empty-key POST /pair/start). Mirrored to the phone UI process by `CoreServer` / `RemoteSession`.
- Step 2: `GatewayManager` through `Session::gatewayJson` and `gatewayRequestAccess / Cancel / Claim / Retry`; a confirmed gateway starts the request by itself. Step 3: `Session::login / error / busy`.
- Kept from the old form: http note, saved address and username, the error texts, busy state, restore-gave-up note, keyboard overlap and field reveal, Cloudflare token (Advanced, `RemoteAccessForm` with `tokenOnly`, saved on Continue). No API key option ever existed. Android: `PlatformServices::shareText / announce` (TalkBack).

## Open points
- A real gateway answers /ping 401 with the marker; the local Worker test (`core_gateway_live`) confirms it. Not tried against a production gateway or a real device.
- Settings > Remote access still holds the gateway panel, Devices (approve, deny, revoke) and Disconnect; they were not part of sign-in.
