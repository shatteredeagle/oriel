# Oriel privacy policy

Effective 2026-12-20 (version 0.2.0). Host this page at a public URL and enter it in Play Console (App content, Privacy policy). Replace the contact line before publishing.

**Short version: the developer of Oriel collects no data. Oriel talks only to the Audiobookshelf server you tell it to use.**

## Who is responsible

Oriel is free, open-source software (MIT licence). The developer has no servers for Oriel, no accounts, no analytics and no advertising. Contact: `<owner contact email>`.

## What Oriel does with your data

Oriel is a client for an Audiobookshelf server that you, or someone you trust, run. When you sign in, Oriel sends the server address you entered, your user name and your password to **that server** to get a sign-in token. After that it exchanges with the same server: your library (titles, covers, authors), the audio and ebook files you open or download, your listening and reading positions, bookmarks, and the book and file requests needed to play and sync. That data goes between your device and your server, whose owner decides how it is stored and who can see it. The developer never receives it.

If your server is behind Cloudflare Access, Oriel also sends the Cloudflare Access service token (client id and secret) you entered, as the headers `CF-Access-Client-Id` and `CF-Access-Client-Secret`, **only** to the host of your server. Cloudflare's own terms and privacy policy apply to that gateway.

## What stays on your device

- The sign-in token and the Cloudflare Access token: in the Android Keystore (encrypted, bound to the app). Your password is not saved.
- Your server address, user name and settings, the library list (titles, authors, progress) so it shows offline, listening positions waiting to be uploaded, downloaded books and ebooks and their covers.
- A diagnostic log of the last 7 days (playback events, errors, network results). Tokens, passwords and the path part of web addresses are removed. **The log never leaves the device unless you tap "Share log" in Settings, About and choose where to send it.** You can clear it by clearing the app's storage or uninstalling.

## What Oriel does not do

- No advertising, no analytics or crash-reporting service, no tracking, no profile, no third-party SDK that collects data.
- No sale or sharing of data. The developer has no data to sell or share.
- No location, contacts, camera, microphone or files access beyond the books you download into the app's own storage.
- Not directed to children; Oriel contains no content of its own. What you can play is whatever your server holds.

## Android permissions, and why

| Permission | Why |
|---|---|
| Internet, network state | Reach your server; wait for Wi-Fi when "Wi-Fi only" is on |
| Foreground service (media playback, data sync), notifications | Keep playback and downloads running with the screen off and show the controls and progress |
| Wake lock | Keep the CPU and Wi-Fi awake while a book plays |
| Run at startup | Android requires it to keep a pending download or upload job across a reboot; Oriel starts nothing on its own |

## Network traffic you should know about

Oriel allows plain `http://` addresses because many Audiobookshelf servers run on a home network without TLS. Traffic to such a server is not encrypted; use `https://` (or a VPN, or Cloudflare Access) for a server you reach over the internet.

## Your choices and deleting data

Sign out in Settings to remove the token. Uninstalling Oriel (or "Clear storage" in Android settings) deletes everything Oriel stored on the device. Data on your server (positions, bookmarks, accounts) is managed in Audiobookshelf; ask your server's administrator.

## Changes

If this policy changes, the new text is published at the same address with a new date, and the change is listed in the release notes.
