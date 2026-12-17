# How Oriel refers to Audiobookshelf

Written 2026-12-17. This is a project convention, not legal advice.

## Rules

- Oriel is an unofficial community client. It is not affiliated with, endorsed by or sponsored by Audiobookshelf or its authors. Say so in the README and in the app (Settings already does).
- Use "Audiobookshelf" only descriptively, to say what Oriel connects to: "a desktop client for Audiobookshelf servers", "works with Audiobookshelf". Write it as one word, capital A, plain text.
- Do not use the Audiobookshelf logo, icon, colours or screenshots of its interface in Oriel's icon, README, store pages or website. Oriel has its own icon (currently placeholder artwork).
- Do not put "Audiobookshelf" in Oriel's name, executable, bundle id, domain or repository name. The name is Oriel, the executable is `oriel`.
- Do not write anything that implies the Audiobookshelf project reviewed, supports or recommends Oriel. Do not describe Oriel as "the official desktop app".
- Bugs that come from the server go to the Audiobookshelf project, not to Oriel's users' support channels, and Oriel does not speak for that project.
- Where Oriel depends on server behaviour, cite the server's own API documentation (`docs/api-notes.md` lists what Oriel uses) rather than copying its text.

## What Audiobookshelf says (checked 2026-12-17)

I looked for trademark, logo, brand or third-party-client guidance in:

- the project website, https://www.audiobookshelf.org (home page and the FAQ, docs and contribute pages): no trademark notice, brand guidelines, logo usage rules or statement about third-party clients found. The home page links to its own Android and iOS apps and shows its logo.
- the repository, https://github.com/advplyr/audiobookshelf: root files are `LICENSE`, `readme.md`, `SECURITY.md` and build and config files; no `TRADEMARK`, `BRAND` or `CONTRIBUTING` file. The README says the server and its Android and iOS apps are open source. The licence is GPL-3.0. Its only trademark text is the standard GPL clause that the licence does not grant rights to use trade names or marks.
- the mobile app repository, https://github.com/advplyr/audiobookshelf-app: licence GPL-3.0; not checked for brand guidance beyond that.

So: no published trademark or third-party-client policy was found. That is an absence of guidance, not permission. I could only read public pages; the site pages may be rendered client-side, so a plain-text grep of them is weaker evidence than reading them in a browser. If the maintainers want certainty, ask the maintainers (for example on their GitHub Discussions or Discord) and record the answer here.

## Licence relationship

Oriel (MIT) talks to the server over its HTTP API and shares no source with Audiobookshelf (GPL-3.0). Do not copy code from the Audiobookshelf server or apps into Oriel without checking that the licence allows it; MIT code cannot absorb GPL code.
