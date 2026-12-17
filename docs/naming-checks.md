# Naming checks for "Oriel"

Run on 2026-12-17 from a Linux shell (curl) and a web search tool. This supplements [name-candidates.md](name-candidates.md), whose DNS-only domain check could not tell registered from unregistered. This is a risk summary, not legal advice and not a trademark clearance.

## 1. Domains (RDAP)

Method: the registry's own RDAP server, found through the IANA bootstrap file (https://data.iana.org/rdap/dns.json). A 200 response with registration events means registered; a 404 "Object not found" from the registry means no registration. The shared aggregator rdap.org rate-limited after a few queries (HTTP 429) and returned 404 for TLDs it could not route, so its first answers for .io, .audio and .fm were not used.

| Domain | Result | Registered | Notes |
|---|---|---|---|
| oriel.app | registered | 2018-05-15 | Google registry RDAP |
| oriel.com | registered | 1995-01-31 | |
| oriel.org | registered | 2001-09-12 | |
| oriel.dev | registered | 2025-10-01 | |
| oriel-app.com | registered | 2026-08-28 | to 2029 |
| getoriel.app | registered | 2026-09-01 | |
| orielapp.com | registered | 2026-09-27 | |
| useoriel.com | registered | 2026-10-08 | |
| oriel.audio | not registered | | CentralNic RDAP: 404 Object not found |
| oriel.fm | not registered | | CentralNic RDAP: 404 Object not found |
| oriel.io | unknown | | .io has no RDAP service in the IANA bootstrap; DNS lookup for NS records returned nothing, which is weak evidence. Check a registrar. |

Several lookalike domains were registered in 2026, which suggests other people are using or squatting the name. The only free candidates found are oriel.audio and oriel.fm, and a registrar must confirm they can be bought (premium or reserved status does not show in RDAP).

## 2. GitHub

Method: GitHub REST API search, unauthenticated.

- `github.com/oriel` is a user (6 public repos). `oriel-app` is an organization. `getoriel` does not exist. `shatteredeagle` (the planned home) exists as a user account. About 966 users and orgs have "oriel" in the login.
- Repository search for `oriel in:name` returns about 706 repos. Top by stars: wojciech-graj/oriel (57, interpreter for the 1991 Oriel scripting language), Rinorsi/Oriel-Video (41), carpaaaaa/oriel (17, "free, open source web browser for Windows 10 and 11"), ParadoxInfinite/oriel (15, GUI for Colima and Docker), tiagot2003/oriel-releases (9, "Dynamic Island for your Mac's notch", music with lyrics), Niix-x/Oriel-Releases (8, similar for Windows, music and lyrics), domus-apps/oriel (4, macOS window manager), liamg/oriel (3, IDE).
- Searches `oriel audiobook`, `oriel podcast`, `oriel music player`, `oriel media player`, `oriel audiobookshelf`: no results. `oriel audio`: two unrelated repos, one star at most.

So no audiobook or Audiobookshelf client uses the name on GitHub. A few desktop apps (browser, notch music widget) share it.

## 3. Package registries

Method: public registry APIs.

| Registry | Result |
|---|---|
| npm | `oriel` was published and unpublished (0.0.1, unpublished 2026-06-21); the name is not usable right now. Irrelevant unless Oriel ships an npm package. |
| crates.io | taken: `oriel`, "A desktop UI framework for Rust", updated 2026-10-23 |
| PyPI | taken: `oriel`, a Markdown-to-website tool, 0.1.0 |
| Homebrew | formula `oriel`: not found. Cask `oriel`: not found. |
| Flathub | search for "oriel" finds no app with that name (two fuzzy hits, unrelated). |
| Chocolatey | packages titled "Oriel" exist (versions 0.1.12, 0.1.40, 0.1.42; likely the 1991 interpreter, not inspected). |
| Winget | could not be queried (GitHub code search needs authentication). Check `winget search oriel` or the winget-pkgs repository. |

Package id on Flathub and Homebrew would be namespaced by the app id (`org.oriel.client` is the bundle id in use; that reverse-domain id implies control of a domain called oriel.org, which the maintainer does not own. Consider an id based on the GitHub account, such as `io.github.shatteredeagle.oriel`, before publishing to Flathub, which validates this).

## 4. App stores

Method: Apple's public iTunes Search API (US storefront) and web search. Google Play, Microsoft Store and the Mac App Store web UI could not be queried programmatically; web search found no "Oriel" listing on any of them but results were dominated by Apple pages, so treat that as weak evidence.

Apple App Store, US, software search "oriel" (21 results). Apps actually called Oriel:

- "Oriel" (Business)
- "Oriel: Astrology & Journal" (Lifestyle)
- "Oriel: Sleep Sounds Mixer" (Health & Fitness), the closest to audio
- "Oriel: Menopause & HRT Tracker" (Health & Fitness)
- "Oriel: Habit Tracker" (Productivity)
- "Oriel Home Security Camera" (Lifestyle), "The Oriel" (Education), "Oriel Llythrennau Unigol" (Education, Welsh)

None is in Books or Music, and none is an audiobook player. Seven separate developers use the name, which is normal for a common word but means a store listing under the bare name Oriel would not be unique. Apple's audiobook catalogue has a book titled "Oriel: Fallen Angels, Book Two"; a book title is not a software mark.

## 5. Trademarks

I cannot query these databases from here (they need interactive searches or API keys). Search them yourself, for the word ORIEL, in classes 9 (downloadable software), 41 (audio and book entertainment, publishing) and 42 (SaaS, software development):

- USPTO: https://tmsearch.uspto.gov/ (search "oriel", filter classes 9, 41, 42, live records)
- EUIPO TMview: https://www.tmdn.org/tmview/ (all offices, same classes)
- WIPO Global Brand Database: https://branddb.wipo.int/ (name "oriel", classes 9, 41, 42)
- UK IPO: https://trademarks.ipo.gov.uk/ipo-tmtext

What web search found (aggregator sites that can lag the official record, so verify):

- US Reg. 5189059 / Serial 86765588, stylized ORIEL, owned by Oriel Ventures (Cyprus) Limited, registered 2017-04. One aggregator lists it as registered, another as dead with a 2023 cancellation. Goods not confirmed.
- US Serial 99361020, ORIEL, filed 2025-08-27 by Vibe, Inc. in classes 9 and 42 (software for submitting documents to insurers, SaaS for transcribing conversations and generating documents). Reported published for opposition 2026-02-10, pending. This is the one that matters most: same word, class 9 and 42 software.
- Canada TMA631897 (web content management software), expunged 2020.
- UK Trade Mark Journal entries for ORIEL-family marks in classes 9 and 42 in 2025 and 2026, not read in detail.

Other uses of the word found earlier: the 1991 Windows scripting language, Oriel College Oxford, Oriel Chambers in Liverpool.

## 6. Risk summary

- Availability: the usual handles are taken (GitHub user, npm, crates, PyPI, .com/.app/.org/.dev and several lookalike .com domains registered in 2026). A repo under the maintainer's own account is fine. oriel.audio and oriel.fm appear unregistered.
- Same-category clash: none found among audiobook, audio or media apps on GitHub, Homebrew, Flathub or the Apple App Store. Closest: a sleep-sounds app and two notch music widgets named Oriel.
- Trademark: there are live or recent ORIEL filings in software classes (notably Vibe, Inc., classes 9 and 42, pending as of the last aggregator update). A free, non-commercial open source desktop client for audiobooks is in a different market from document and transcription SaaS, so a conflict is possible but not obvious. Nobody has checked the official databases yet. If a mark owner objects, renaming is cheap now and expensive later.
- Practical advice: do the three official searches above before the repository goes public or anything is submitted to a store; do not buy domains or file marks until then; keep using "Oriel, a desktop client for Audiobookshelf" so the descriptive context is clear. Consider a lawyer if you ever plan store listings or a trademark filing.
