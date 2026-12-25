# Play Store listing: Oriel

Text for the Play Console "Main store listing". Character limits are Play's: title 30, short description 80, full description 4000. Oriel is an unofficial client, so the text says which server it needs and never presents itself as the Audiobookshelf app (`docs/brand.md`). Play's metadata policy forbids "best", "#1", price claims and keyword stuffing; none is used.

## App name (30)

    Oriel for Audiobookshelf

(24 characters. "Oriel" alone is fine if the name is free in Play; keep "for Audiobookshelf" out if the Audiobookshelf project objects, see `docs/brand.md`.)

## Short description (80)

    Listen to and read your Audiobookshelf library. Offline downloads, Android Auto.

Count: 79 characters.

## Full description (4000)

    Oriel is an unofficial Android app for your own Audiobookshelf server. Sign in with your server address and account, and your audiobooks and ebooks are on your phone, in your car and offline.

    You need an Audiobookshelf server of your own (or one a friend runs for you). Oriel does not provide books, a server or an account.

    LISTEN
    - Chapters, playback speed from 0.75x to 3x remembered per book, skip back and forward, sleep timer (minutes or end of chapter) and bookmarks.
    - Playback keeps going when you swipe the app away. Lock-screen and notification controls, headset and Bluetooth buttons, and pause when headphones are unplugged (a setting).
    - Your position syncs with the server while you listen, and a listening session without a connection is uploaded when the network comes back. Pick up on another device where you stopped.

    ANDROID AUTO
    - Browse Continue Listening, Recently Added, series, authors and your downloads from the car screen, search by voice ("play ...") and resume your book.
    - Buttons for skip 30 seconds, speed, sleep timer and bookmark.

    OFFLINE
    - Download books and play them with no connection. Downloads continue in the background and resume after a lost connection or a restart. Optional Wi-Fi only.

    READ
    - Built-in EPUB reader with page, two-page and scroll layouts, themes, fonts, highlights and notes.
    - Switch between listening and reading and keep your place. With a book that has both, Oriel starts from wherever you stopped in the other format.

    PRIVATE BY DESIGN
    - Oriel talks only to the addresses you enter: your server and, if you set them up, a gateway and an ebook sync server. There are no ads, no analytics, no tracking and no account with us.
    - Your password is never stored: the sign-in token is kept in the Android Keystore.
    - Servers behind Cloudflare Access are supported with a service token.
    - If something goes wrong you can share a diagnostic log yourself; it is never sent anywhere automatically and tokens and passwords are removed from it.

    FREE AND OPEN
    Oriel is free software under the MIT licence. Source code, issues and build instructions are on the project page.

    Oriel is an independent community project. It is not affiliated with, endorsed by or sponsored by the Audiobookshelf project.

(About 2,200 characters.)

## Feature bullets (for the graphic, the website and the first line of release posts)

- Your Audiobookshelf library, on your phone
- Chapters, speed, sleep timer, bookmarks
- Android Auto: browse, search by voice, resume
- Offline downloads that survive a restart
- Built-in EPUB reader, and one place across listening and reading
- No ads, no analytics, nothing leaves your server connection

## Category and details

| Field | Value |
|---|---|
| App or game | App |
| Category | Books & Reference (alternative: Music & Audio; Books & Reference fits ebook plus audiobook, Music & Audio gives more weight to the media-app audience) |
| Tags | Audiobooks, Ebook readers |
| Contact email | owner to choose (shown publicly) |
| Website | project page URL (owner) |
| Privacy policy URL | the published `privacy-policy.md` (owner hosts it; GitHub or Forgejo raw page is accepted if it is a public, non-PDF page) |
| Free or paid | Free, no in-app purchases, no ads |
| Default language | English (United States) |

## Graphics

| Asset | Size | File |
|---|---|---|
| App icon | 512 x 512 PNG, 32-bit, up to 1 MB | `docs/play/assets/icon-512.png` (full-bleed square; Play rounds it) |
| Feature graphic | 1024 x 500 PNG or JPEG | `docs/play/assets/feature-graphic.png` (a first version; replace with real artwork if wanted) |
| Phone screenshots | 2 to 8, 16:9 or 9:16, 320 to 3840 px per side | see the shot list below |
| 7-inch and 10-inch tablet screenshots | optional, but required to be featured on large screens | same list on a tablet |

Regenerate the two PNGs with `scripts/play-assets.sh`.

## Screenshot shot list

Take them from a release build on a phone (Settings, Display: light theme for the first set, dark for the last two), signed in to a demo server with public-domain books (LibriVox, Project Gutenberg). No real library, no real user name, no server address visible. Hide the status bar notifications (Android demo mode: `adb shell settings put global sysui_demo_allowed 1`, then `adb shell am broadcast -a com.android.systemui.demo -e command clock -e hhmm 1200` and `-e command network -e wifi show -e level 4`). Portrait 1080 x 2400.

| # | Screen | What must be visible | Caption (optional overlay, 5 words) |
|---|---|---|---|
| 1 | Home | Continue Listening row with real covers, Recently Added | Pick up where you left off |
| 2 | Now Playing | Cover, chapter scrubber, play, chapters button, speed | Chapters, speed, sleep timer |
| 3 | Library | Grid with covers, filter chips | Your whole library |
| 4 | Book page | Description, Listen, Read, Download | Listen, read, or both |
| 5 | Reader | A page of text, Read Along bar | Read along as it plays |
| 6 | Downloads | A finished download and one in progress, storage bar | Offline, with Wi-Fi only option |
| 7 | Android Auto | Now Playing on the DHU with the five buttons (screenshot from the Desktop Head Unit, `docs/mobile/auto-checklist.md`) | Android Auto ready |
| 8 | Settings | Pause on unplug, headset buttons, Remote access | Your server, your rules |

For tablets repeat 1, 2, 5 on a 10-inch emulator in landscape (two-column layouts). Never show the Audiobookshelf logo in a screenshot or the graphic.
