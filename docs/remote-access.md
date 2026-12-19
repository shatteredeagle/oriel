# Remote access behind Cloudflare Access

Use this when Audiobookshelf (and the BookBridge ebook server) sit behind a Cloudflare Tunnel whose Access policy only accepts a **service token**. Oriel then sends the token with every request, so the same address works at home and away with no mode switch. If your server is not behind Cloudflare Access, ignore this page: with no token set, Oriel adds nothing.

## 1. Create a service token

In the Cloudflare Zero Trust dashboard:

1. **Access > Service Auth > Service Tokens > Create Service Token.** Name it (for example `oriel-phone`), pick a duration. Copy the **Client ID** (it ends in `.access`) and the **Client Secret**. The secret is shown once.
2. **Access > Applications > your Audiobookshelf application > Policies.** Add a policy with action **Service Auth** that includes this token (selector "Service Token"). A policy with action Allow does not accept tokens.
3. On the application, turn on **service_auth_401_redirect** (the setting that answers a request without valid service credentials with `401` instead of a `302` to the login page). Oriel understands both, but `401` is cleaner.
4. Repeat for the BookBridge application if it has its own hostname (the same token and policy can cover both).

## 2. Give it to Oriel

Where: **Remote access (Cloudflare Access)** on the sign-in screen (collapsed; it opens by itself when the gateway refuses the app), and the same section in **Settings**. Desktop and phone are the same.

Accepted input, in one field or two:

| You paste | Result |
|---|---|
| Client ID in the first field, Client Secret in the second | used as typed |
| `<id>:<secret>` in the first field | split at the first `:` |
| `oriel-access://<base64>` | the base64 (or base64url) is `<id>:<secret>`, or JSON `{"id":"...","secret":"..."}`; this is the form a QR code or a share sheet can carry |

On the phone, **Paste token** reads the clipboard and saves in one tap. Use **Replace** to change it and **Clear** to remove it. Settings shows only whether a token is configured and the last 4 characters of the Client ID (before `.access`); the secret is never shown again. Typing a token on the sign-in screen and pressing **Sign In** saves it first.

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

The headers go only to the server's host, the BookBridge host, and hosts under the same registered domain as the server (`books.example.com` and `bridge.example.com`, not `evil.com`). An address that is an IP only matches itself. Redirects are only followed within the same host (existing rule), and never to `*.cloudflareaccess.com`.

At home your split DNS sends the name to the LAN, where the headers are ignored.

## 4. When the token is missing, wrong or revoked

Cloudflare answers with a `401` or `403` (or a `302` to `<team>.cloudflareaccess.com`). Oriel recognises the edge's refusal by any of: a `cf-access-*` response header; a redirect to `cloudflareaccess.com`; or a `401`/`403` from `Server: cloudflare` with no `X-Powered-By` header (Audiobookshelf is Express and sets it, so its own 401 is not mistaken for the gateway's).

Then:

- one line appears, on the sign-in screen and over the main screen on desktop and phone: **Remote access token rejected or missing**, with a button to the Settings section;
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
- The token is only sent over the connection the address says: use `https://` away from home; the app warns about plain `http://` at sign-in.
- Do not paste a share string into chats or tickets: it contains the secret.

## 7. Tests

`tests/app/tst_remote_access.cpp` runs a fake gateway (the mock server refuses any request without exact headers) against every request family: login, API calls, refresh, cover, ebook, sessions, downloads, BookBridge, the websocket handshake, the audio relay, and a manager built by `makeNam`. It also checks the gateway signatures, the offline back-off, that the secret is absent from settings and logs, and **fails when a source file creates a bare `QNetworkAccessManager`, a `QWebSocket` without the headers, or a Java HTTP client that would bypass them.**
