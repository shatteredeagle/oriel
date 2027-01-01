# Remote access

Oriel can reach a server that sits behind Cloudflare in two ways. The first is the **Oriel gateway** (recommended): the device holds no Cloudflare secret, the owner approves it once. The second is the older **Cloudflare Access service token** (see "Advanced (legacy)" below, section 1 onward).

## Connect through the Oriel gateway

The gateway is a Cloudflare Worker you run (repository `oriel-gateway`, see its `docs/API.md`). It is the only holder of the Access token; devices hold a key and a 30 minute session.

**On the phone** the sign-in is three steps. Step 1: enter the address and tap **Continue**; Oriel asks the address (`GET /ping`) what it is. A gateway is recognised by the `X-Oriel-Gateway-Error` header only the Worker sets; a bare 401/403 or a Cloudflare Access refusal is confirmed with an empty-key `POST /pair/start`, which the Worker refuses with that header and which stores nothing. Step 2 starts the request by itself and shows the **code**, the **key fingerprint** and the countdown with **Copy code** and **Share code**, what to tell the owner, and the live state (waiting, approved, denied, expired, offline) with a retry or **Cancel and change server**. **First device? Use the owner's claim code** is a small link there. When approved, the screen moves on by itself after about 1.5 seconds (**Continue** is there as a fallback) to step 3, the username and password, which starts with "Connected to <host>". **On the desktop and under Settings > Remote access** (sign-in screen, or Settings > Remote access): enter the gateway address (the same address as your server, if the gateway serves it) and tap **Sign In**: the request starts by itself and the device signs in after it is approved. The screen shows a **code** (for example `ABCD-2F7K`), the device's **key fingerprint**, and a countdown (the code lives 10 minutes). There is no QR code or pairing link to share: the request shows up in an approver's Devices list.

**The owner** compares the fingerprint with the one on the admin page, then types the code there (or on an already approved device that may approve, below). When approved, the device connects and signs in as usual. States shown: waiting, connected, denied, expired, revoked (each with a sentence and a way to ask again).

**First device:** the owner runs `npm run claim` on the gateway and gets a one-time code (15 minutes). On the waiting screen, enter it under **Claim with code**: the device is approved at once and may approve later devices.

**Devices** (Settings, shown only on a device that may approve): tap Approve on the request under Waiting for approval (the new device never shows its id) and type the code on its screen, then **Approve**. The approval is signed by this device's key. A device approved this way cannot approve others. The list of devices, Deny and Revoke are available here too, device-signed (see Devices below); the owner can also do them on the gateway's admin page.

Revoking a device: its next session fetch answers "revoked", Oriel clears the session and shows "The gateway says this device has no access. You are still signed in and nothing is lost."; an open websocket closed by the gateway with code 4401 does the same and is not retried.

### What is stored where

| What | Where |
|---|---|
| Device private key | Android: generated inside the Android Keystore and not exportable (`org.oriel.core.DeviceKey`; the vault-encrypted software key is the fallback). Linux, macOS, Windows: the OS keychain (QtKeychain, account `oriel:gateway-key`), 32 bytes |
| Gateway address, device id, "may approve" | settings (`gateway/url`, `gateway/deviceId`, `gateway/canApprove`), not secret |
| An open pairing request | settings `gateway/pending` (gateway address, device id, key fingerprint, expiry), not secret; never the code. After a restart the app asks `/pair/start` again with the same key: the gateway answers `200 resumed` with the same code, so the screen shows the code it showed before |
| Session token (30 min) | memory only, in `RequestGate`; never written to disk. On the phone it is shared with the UI process over the private local socket |
| Fingerprint, code | shown on screen only. The fingerprint is SHA-256 of the public JWK, first 10 bytes |

### How requests carry the session

- `X-Oriel-Session: <token>` on every request to the gateway host (API, downloads, covers, the socket.io handshake), added in `RequestGate::headersFor`. It goes to the gateway host only, not to the BookBridge host or a sibling subdomain.
- Desktop audio goes through the loopback stream relay (it adds the header), so no token is in a media url. Android audio: Media3's data source gets the header (`PlayerBridge.setGatewaySession`, `UrlAuth.requestProperties`) and is updated whenever the session rolls. The gateway accepts `?oriel_session=` on GET/HEAD for a player that cannot send headers (the app has no such caller; the helper was removed, see `kSessionParam`). The gateway refuses the query form on writes.
- The session is refreshed silently at 80 % of its life (never later than 15 s before expiry). A refusal from the gateway (the header `X-Oriel-Gateway-Error` on a 401/403, which is authoritative; older gateways without it: JSON 401/403 with `Cache-Control: no-store`) triggers one new session at once (at most every 5 s); the answer decides: new session, or "revoked". Network failures keep the old session until it expires and retry with backoff (2 s to 60 s). The device's clock is corrected from `serverTime` / the `Date` header.

### Migrating from the token mode

Nothing is removed. Request access through the gateway, then point the server address at the gateway; once it works, open **Advanced (legacy)** and press Clear on the Access token. Both can be set at once (the gateway session goes to the gateway host, the Access headers as before).

### Security notes

- The gateway URL must be https (plain http only to localhost / private addresses, for tests).
- If the gateway reports a fingerprint different from the key the device holds, the request is abandoned ("do not approve").
- Pairing and session requests carry no credential and are never read as "the app is blocked".
- ABS's own 401 (expired ABS token) is told apart from the gateway's: through the Worker both lack `Server`/`X-Powered-By`, so in gateway mode only the Worker's JSON `no-store` errors count as refusals. The gateway marks every error it makes with `X-Oriel-Gateway-Error: <code>` (Audiobookshelf's never carry it): on a 401/403 that is a refusal of this app; its 429 / 502 / 414 and `query_token_read_only` are not (they say nothing about the credential). Without the header the JSON `no-store` rule above applies.
- `canApprove` comes from `/pair/poll` (approved) and from every `/session` answer, so a right granted or taken away by the owner shows up at the next session. Oriel shows **Devices** only while it is true. If a management call is answered 403 `approver_not_allowed` the right is dropped at once.

### Devices (a device that may approve)

Device-signed `POST /device/pending`, `/device/devices`, `/device/deny`, `/device/revoke` (messages `list-pending|actor|nonce|ts`, `list-devices|...`, `deny|actor|target|nonce|ts`, `revoke|...`). The Devices panel lists the open requests (Approve fills the form: the code is still read off the other screen; Deny) and the approved and revoked devices (Revoke, with a confirm step). Revoking this device itself is disabled and explained (the gateway answers 403 `cannot_revoke_self`; `last_approver` is explained too). The lists refresh when the panel opens, every 10 s while it is open, and after each action.

### Tests

`tests/api/tst_gateway.cpp` (fake gateway: key vectors checked against the gateway's own `util.js`, state machines, gate rules, QR payload), `tests/app/tst_gateway_live.cpp` (opt-in, the real Worker under `wrangler dev`: `ABP_GATEWAY_DIR=~/code/oriel-gateway ctest -R core_gateway_live`), QML tests in `mockups/tests/tst_ui.qml` and `tst_mobile_m1.qml`, Java `SigFormat` / `UrlAuth` in `packaging/android/test`.

---

## Advanced (legacy): Cloudflare Access service token

Use this when Audiobookshelf (and the BookBridge ebook server) sit behind a Cloudflare Tunnel whose Access policy only accepts a **service token**. Oriel then sends the token with every request, so the same address works at home and away with no mode switch. If your server is not behind Cloudflare Access, ignore this page: with no token set, Oriel adds nothing.

## 1. Create a service token

In the Cloudflare Zero Trust dashboard:

1. **Access > Service Auth > Service Tokens > Create Service Token.** Name it (for example `oriel-phone`), pick a duration. Copy the **Client ID** (it ends in `.access`) and the **Client Secret**. The secret is shown once.
2. **Access > Applications > your Audiobookshelf application > Policies.** Add a policy with action **Service Auth** that includes this token (selector "Service Token"). A policy with action Allow does not accept tokens.
3. On the application, turn on **service_auth_401_redirect** (the setting that answers a request without valid service credentials with `401` instead of a `302` to the login page). Oriel understands both, but `401` is cleaner.
4. Repeat for the BookBridge application if it has its own hostname (the same token and policy can cover both).

## 2. Give it to Oriel

Where: **Remote access > Advanced (legacy)** on the sign-in screen (collapsed; the Remote access section opens when the gateway refuses the app, and Advanced opens only when a token is already configured), and the same section in **Settings**. Desktop and phone are the same.

Accepted input, in one field or two:

| You paste | Result |
|---|---|
| Client ID in the first field, Client Secret in the second | used as typed |
| `<id>:<secret>` in the first field | split at the first `:` |
| `oriel-access://<base64>` | the base64 (or base64url) is `<id>:<secret>`, or JSON `{"id":"...","secret":"..."}`; this is the form a QR code or a share sheet can carry |

On the phone, **Paste token** reads the clipboard and saves in one tap. Use **Replace** to change it and **Clear** to remove it. Settings shows only whether a token is configured and the last 4 characters of the Client ID (before `.access`); the secret is never shown again. Typing a token on the sign-in screen and pressing **Sign In** saves it first (on the phone: **Advanced: Cloudflare Access token** under the address in step 1, saved when you tap **Continue**).

To make the share string: `printf '%s' 'abc123.access:thesecret' | base64 -w0 | tr '+/' '-_' | tr -d '=' | sed 's|^|oriel-access://|'`.

## 3. What the app sends

Two headers on every request to the server's host:

```
CF-Access-Client-Id: <id>.access
CF-Access-Client-Secret: <secret>
```

Covered, all through one choke point (`src/api/request_gate.*`):

- every Audiobookshelf HTTP call, the login request and the token refresh included;
- downloads (audio, covers, ebooks) and the download plan request;
- the realtime socket handshake;
- cover images in the UI (the QML network manager is the same gated manager);
- BookBridge requests (manifest, word map, ebook download, sync-now);
- desktop audio streaming: Qt Multimedia cannot send headers, so with a token set the player reads from a loopback relay (`127.0.0.1`, random port, `src/api/stream_proxy.*`) that adds them. Without a token the relay is not used;
- Android audio streaming: ExoPlayer's HTTP data source gets the same two request properties (`UrlAuth.requestProperties`, `PlayerBridge`). Android Auto covers are read from disk, no network.

The headers go only to the server's own host, the BookBridge host and the gateway host, each matched exactly (`books.example.com`, not `bridge.example.com` or `evil.com`), and on the scheme and port the address was entered with (not plain `http` or another port on the same name). There is no "same domain" rule: it cannot tell `example.com` from `co.uk` or `duckdns.org`, which belong to many people. Redirects are only followed within the same origin (scheme, host and port; `http` to `https` on the same host is the one upgrade), on every request path: the loopback audio relay, every network manager including the one QML covers use, and Android's player (`SameOriginDataSource`). They are never followed to `*.cloudflareaccess.com`. An absolute media URL in a play session is used only when it is on the server's own origin; anything else (another host, `file:`, `content:`, `udp:`) is dropped.

At home your split DNS sends the name to the LAN, where the headers are ignored.

## 4. When the token is missing, wrong or revoked

Cloudflare answers with a `401` or `403` (or a `302` to `<team>.cloudflareaccess.com`). Oriel recognises the edge's refusal by any of: a `cf-access-*` response header on a `401`/`403` or a redirect; a redirect to `cloudflareaccess.com`; or a `401`/`403` from `Server: cloudflare` with no `X-Powered-By` header (Audiobookshelf is Express and sets it, so its own 401 is not mistaken for the gateway's).

Then:

- one banner appears, on the sign-in screen and over the main screen on desktop and phone, with a button to the Settings section. Its wording depends on the state:
  - paired with the gateway but the gateway has revoked this device: **The gateway says this device has no access. You are still signed in and nothing is lost.** (with a **Try again** button that asks the gateway again, since the verdict may be temporary);
  - paired but the gateway refused the app: **The Oriel gateway refused the app**;
  - no pairing yet, or it was forgotten, or the request was denied, expired or failed: **This device is not connected to the Oriel gateway**;
  - the device key store cannot be read yet: **Waiting for the password store. Your pairing is kept; Oriel tries again by itself.** (calm styling, retries on its own, nothing is lost);
  - the legacy Access token case (no gateway involved): **Remote access token rejected or missing**;
- you are **not** signed out of Audiobookshelf and the refresh token is kept; a token refresh is not attempted (it would hit the same wall);
- sync treats the server as offline: queued positions and downloads wait; requests fail at once without touching the network, with a back-off that doubles from 10 s to 5 minutes; the realtime socket waits at least 2 minutes between attempts. Nothing retries in a storm;
- saving a new token (or the gateway letting a request through) ends it at once: the queue uploads, the socket reconnects and the catch-up pull runs.

Revoking the token in Cloudflare therefore behaves like "server unreachable" on the phone until a new token is pasted. Expiry is the same.

## 5. BookBridge server address

Settings already has **Ebook sync server (BookBridge)** with an address field (stored as `bookbridge/url`; the user name and password go to the keychain). It is not derived from the Audiobookshelf address, so it keeps working at home exactly as before; enter the same hostname family you published through the tunnel (for example `https://books.example.com/koreader` or `https://bridge.example.com/koreader`). Its host receives the Access token headers.

## 6. Security notes

- The Client ID and Secret are stored only in the secure store the app already uses for the sign-in token: macOS Keychain, Windows Credential Manager, libsecret, Android Keystore (`oriel:cf-access`). They are never written to settings files, never logged: every log line passes a redaction handler that removes the secret and the id and any `CF-Access-Client-*` header value, and the persistent Android log redacts the same.
- A service token is a bearer credential for the whole application: anyone holding it passes the gateway. Use a token per device if you can, give it a duration, and revoke it in Cloudflare if a device is lost. The Audiobookshelf password is still required to sign in.
- On the phone the credential is held by the core process and shared with the UI process over the app's private local socket (the UI process loads cover images itself). It lives in memory only there.
- The token is only sent over the connection the address says: use `https://` away from home; both the phone and the desktop sign-in forms warn about plain `http://` ("This address is not encrypted (http://)..."), and the gateway address itself must be `https://` (plain http is refused except on a local address).
- Do not paste a share string into chats or tickets: it contains the secret.

## 7. Tests

`tests/app/tst_remote_access.cpp` runs a fake gateway (the mock server refuses any request without exact headers) against every request family: login, API calls, refresh, cover, ebook, sessions, downloads, BookBridge, the websocket handshake, the audio relay, and a manager built by `makeNam`. It also checks the gateway signatures, the offline back-off, that the secret is absent from settings and logs, and **fails when a source file creates a bare `QNetworkAccessManager`, a `QWebSocket` without the headers, or a Java HTTP client that would bypass them.**

## Settings profile (ebook sync)

The gateway can hand an approved device defaults for its settings. Set `DEVICE_PROFILE` in `wrangler.toml [vars]` (a JSON string), for example `{"bookbridge":{"url":"https://books.example.com/koreader","user":"alice"}}`. `/session` returns it as `profile`; the app applies it when no ebook sync server is saved yet (address and user name only, never a password), and tries the Audiobookshelf sign-in against it once. Only the keys above are read; a URL with credentials or a scheme other than http(s) is ignored on both sides. See the gateway's `docs/API.md`.
