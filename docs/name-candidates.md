# Name candidates

> Decision: Oriel was chosen on 2026-12-17. The rest of this document is the research that led to it and is kept as written.

Product: a free, MIT-licensed, native (Qt 6) desktop audiobook player that is a client for a self-hosted Audiobookshelf server. The name must not contain "Audiobookshelf" or suggest it is official. The tagline can say "a desktop client for Audiobookshelf" in plain descriptive text.

Checked 2026-12-17. No check here is legal advice and none is a trademark clearance. Run a USPTO/EUIPO/WIPO search and ask a lawyer before you commit to a public name.

## How the checks were done (reproducible)

- GitHub: `GET api.github.com/users/<name>` for the user/org handle, and `search/repositories?q=<name>+in:name&sort=stars` for existing projects.
- npm: `registry.npmjs.org/<name>`. crates.io: `crates.io/api/v1/crates/<name>`. Homebrew: `formulae.brew.sh/api/{formula,cask}/<name>.json`.
- Domains: only whether `<name>.com` and `<name>.app` resolve in DNS. A resolving name is taken. A name that does not resolve is not proof of availability, and none of the 24 lookups here failed, so I have no free-domain data at all. Run a registrar/WHOIS lookup. Parked domains may be for sale.
- Existing software: web search for "<name>" plus audiobook/audio/media/ebook. Search results were dominated by App Store listings and were thin, so "no hit found" is weak evidence.
- Trademark: I could not query USPTO TESS or EUIPO directly. I noted what turned up and what I know from general knowledge, and I mark which is which.

Result common to all 12: the bare GitHub handle, npm package and `.com`/`.app` domain are taken for every candidate. That is normal for real words. The practical plan is a repo under your own account (`<you>/<name>`) or a decorated handle (`<name>-app`, `get<name>`), and a domain such as `<name>.audio`, `<name>player.app` or `<name>-app.com`. The Homebrew formula and cask slots, and the crates.io slot for the first three below, are open (see table).

## Summary table

"GH handle / npm / crates / brew" show whether the bare name is already registered (taken = T, free = F). Brew is formula and cask.

| # | Name | GH handle | npm | crates | brew | Same-name software found | Verdict |
|---|------|-----------|-----|--------|------|--------------------------|---------|
| 1 | Oriel | T | T | T | F/F | Oriel (1991 Windows scripting language, interpreter repo 57 stars); small "Oriel" web browser repos; Oxford college | Low clash in audio |
| 2 | Skald | T | T | T | F/F | skaldlabs/skald (562 stars, AI context platform); BuLEEto/Skald (Odin GUI toolkit); a self-hosted analytics repo | Low clash in audio, some dev-tool noise |
| 3 | Carrel | T | T | T | F/F | k4yt3x/carrel (10 stars, browser e-book reader); VoxCarrel (Mac audio/ebook library manager) | Adjacent product with a derived name |
| 4 | Lectern | T | T | T | F/F | "Lectern: EPUB & PDF Reader" (Android, Hofstack, with TTS); lectern-audiobooks repo (1 star); mcbeet/lectern; Minecraft block name | Same category, so avoid |
| 5 | Colophon | T | T | T | F/F | Colophon Foundry (typefaces, Monotype group); colophon.cards; expired 1947 US word mark | Foundry is a design brand, moderate risk |
| 6 | Hark | T | T | T | F/T | Homebrew cask "Hark" (AI assistant); otalk/hark (570 stars, audio-stream speech events JS lib) | Audio-adjacent clash |
| 7 | Harken | T | T | T | F/F | Near-homophone of Hearken (offline text-to-audio reader, ProductHunt); VladUZH/harken (60 stars, social listening) | Confusable with Hearken |
| 8 | Verso | T | T | T | F/F | Verso Books (publisher); versotile-org/verso (5,370 stars, browser); Verso Reader (Android ebook reader) | Crowded, avoid |
| 9 | Quire | T | T | T | F/F | Quire (quire.io project management, a commercial product with GitHub org); Quire Android EPUB reader (OPDS, calibre-web) | Commercial mark plus a book reader, avoid |
| 10 | Raconteur | T | T | F | F/F | sequitur/raconteur (42 stars, interactive-fiction authoring) | Low clash, long and awkward to type |
| 11 | Orate | T | T | F | F/F | orateurhq/orateur (3 stars, speech-to-text/TTS); LibOrate (7 stars, video-conferencing) | Speech tooling overlap |
| 12 | Recto | T | T | F | F/F | Search noise only (rector). Not found as an app. | Easy to mistype, weak meaning |

## The 12 candidates

1. **Oriel**. A projecting upper-storey bay window, a place to sit and look out. Two syllables, easy to say. Suggests a quiet reading spot. Checks: no audiobook, audio or media app found under this name. The 1991 Oriel scripting language and a few small repos exist, none commercial in audio. Oriel is also an Oxford college name and Oriel Chambers is a Liverpool building, which are not software uses. Trademark: nothing found, not verified.
2. **Skald**. An Old Norse court poet and oral storyteller. It fits a spoken-word product and is short, with a hard consonant ending that avoids the soft "AI assistant" sound. Checks: no audio or audiobook app found. Two developer repos (an AI context layer and an Odin GUI framework) share the name, and the first has a company behind it, which could make search results awkward. Trademark: nothing found for audio, not verified. "Skald" is used as a name in other software fields, so check class 9 and 41.
3. **Carrel**. A small study booth in a library. Short and unusual, with a library feel that matches Apple Books-style apps. Checks: the app "VoxCarrel" (Mac audio and ebook library manager) is in the same space and will look related. A 10-star browser e-book reader named carrel exists. Trademark: unknown. Pronunciation is split (CARE-ul or kuh-REL), which hurts word of mouth.
4. **Lectern**. A stand that holds a book while someone reads aloud. The best metaphor of the 12 and easy to spell. Checks: an Android "Lectern: EPUB & PDF Reader" with text-to-speech already ships under this name, and a tiny lectern-audiobooks repo exists. Same category and same app stores, so confusion and takedown risk are real.
5. **Colophon**. The note at the end of a book giving production details. Literary and distinctive. Checks: Colophon Foundry is an established type foundry (Monotype group). Its audience is designers, which this app also attracts, so I would expect it to defend the mark. Long at three syllables.
6. **Hark**. "Listen!" One syllable, clear meaning. Checks: a Homebrew cask named Hark (AI assistant) is taken, and otalk/hark is a popular JS audio-event library. Too crowded in audio and AI for a project that wants to avoid an AI-looking identity.
7. **Harken**. Variant of "hearken", to listen. Checks: confusable with Hearken (an offline text-to-audio app) and "harken" is already a social listening repo. Spelling variants cause search trouble.
8. **Verso**. The left-hand page of a book. Short. Checks: a publisher, a 5,000-star browser project and an ebook reader share the name. Heavily used.
9. **Quire**. A gathering of folded sheets, a bookbinding term. Checks: Quire (quire.io) is a commercial project-management product with active branding, and an OPDS ebook reader named Quire exists. High risk.
10. **Raconteur**. A skilled storyteller. Checks: only a small interactive-fiction authoring tool. Clash risk is low. It is four syllables, hard to spell, and a little twee, which is why it ranks low.
11. **Orate**. To speak formally. Short. Checks: several small speech/TTS repos. The meaning is the producer's act (speaking), not the listener's, and it reads as a speech-tool name.
12. **Recto**. The right-hand page of a book. Pairs with Verso, which is weak because Verso is crowded. Hard to search for because tools autocorrect it to "rector". No meaning for a listener.

## Ranking: top 3

1. **Oriel**. Cleanest search results in audio, media and books among all 12. No commercial software in this field was found. The name is short, easy to say and spell, and the image of a window for looking out fits a library window onto your own server. It has no AI-product connotation and no obvious tie to Audiobookshelf. Caveat: the bare npm, GitHub and domain names are taken, and a college and a scripting language share it.
2. **Skald**. A storyteller who recites aloud, which is exactly what an audiobook is. It is distinctive and sounds nothing like the generic compounds you want to avoid. Caveat: it has more developer-tool noise than Oriel (a funded AI context-layer project and a UI toolkit), so search visibility takes work.
3. **Carrel**. The most understated choice, with the quiet library feel of Apple Books and KDE apps. Caveat: VoxCarrel is a Mac audiobook/ebook library manager with an overlapping audience, so it is the weakest of the three on confusion. If a message to its author confirms no objection, it moves up. If it does not, drop it and take Lectern's idea elsewhere (see Notes).

## Notes

- Lectern is the best metaphor but is ruled out by the same-category Android app.
- Before committing to any name: do a registrar search for the domain, search the USPTO and EUIPO databases for classes 9 (software) and 41 (audio/book entertainment), check each platform's store (Flathub, Microsoft Store, Mac App Store, Homebrew), and check the name against Audiobookshelf's published brand guidance for third-party clients. Use plain wording like "a desktop client for Audiobookshelf" and avoid its logo.
- Not legal advice. Everything above is a quick public-web check on 2026-12-17 and may be wrong or out of date.
