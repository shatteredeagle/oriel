# Play Console: content rating (IARC) and target audience

The IARC questionnaire (Play Console, App content, Content rating) is answered by the owner. Draft answers for 0.2.0:

| Question | Answer | Why |
|---|---|---|
| Category | **Utility, Productivity, Communication or other** (not Game, not Social, not News) | A media player and reader client; ask Play's list for "Reference, News or Educational" only if the owner prefers it for the books angle |
| Violence (any depiction) | No | Oriel has no content of its own |
| Sexuality, nudity | No | same |
| Profanity or crude humour | No | same |
| Controlled substances (drugs, alcohol, tobacco) | No | same |
| Gambling, simulated gambling | No | |
| User interaction: can users communicate with each other, share content with other users, or is there user-generated content shared publicly? | **No** | No chat, no sharing. Bookmarks and notes are private to the user's account on their own server |
| Shares the user's current physical location with other users | No | no location |
| Allows users to purchase digital goods | No | free, no in-app purchases |
| Is the app a web browser or search engine | No | |
| Contains ads | No | |

Expected result: **IARC 3+ / Everyone / PEGI 3 / USK 0**, with the standard note that the app can open content the user's own server provides. Do not answer "Yes" to any content question to be on the safe side: the questionnaire asks about what the app contains, and a wrong "No" is the only mistake that can get the listing removed. If you believe a user's server can serve mature audiobooks and want to say so, add it to the listing description ("plays whatever your server holds"), which the full description already does.

## Target audience and content

| Setting | Answer |
|---|---|
| Target age groups | 18 and over (simplest; keeps the app out of the Families programme and its extra rules). 13+ is also acceptable |
| Appeals to children | No |
| Government app | No |
| News app | No |
| COVID-19 contact tracing / status app | No |
| Financial features | None |
| Health features | None |

## Other declarations with a yes/no answer

- Ads: **No**.
- Data safety: see `data-safety.md`.
- Photo and video permissions: none requested.
- Advertising ID: **not used**.
- Foreground services: declaration needed, see `release-readiness.md`.
- Exact alarms, `MANAGE_EXTERNAL_STORAGE`, `QUERY_ALL_PACKAGES`, SMS and call log, accessibility service: **none used**; do not add them.
