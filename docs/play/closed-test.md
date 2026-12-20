# Closed test checklist (12 testers for 14 days)

Applies to a **personal** Play developer account created after 13 November 2023: before production access you must run a closed test with **at least 12 testers opted in, continuously for 14 days**, then apply for production access in Play Console (Dashboard, "Apply for production"). An organisation account is exempt. Google has adjusted these numbers before; read the Dashboard checklist when you start, it is the authority.

Start the clock as soon as there are 12 opted-in testers on a release that is **live on the closed track** (not draft). Every tester who opts out or removes the app during the 14 days can drop you below 12: recruit 15 to 20.

## Before the first upload

- [ ] Play developer account paid and identity verified (can take days; start first). Personal accounts also verify a phone and a device.
- [ ] App created: name, default language, free, app or game, declarations accepted.
- [ ] Upload key made and backed up (`signing.md`), Play App Signing accepted at first AAB upload.
- [ ] Privacy policy hosted at a public URL (`privacy-policy.md`).
- [ ] App content forms: privacy policy, ads (no), app access with demo server and account, content rating, target audience, data safety (`data-safety.md`), government, financial, health, news (all no).
- [ ] Foreground service declarations filled in with a short demo video each (`release-readiness.md`).
- [ ] Store listing text, icon, feature graphic, 2+ phone screenshots (`listing.md`).
- [ ] A demo Audiobookshelf server reachable from the internet (HTTPS, public-domain books, a read-only reviewer account) running for the whole test and the review that follows.
- [ ] **Form factors**: add Android Auto so the car review runs inside the 14 days (`android-for-cars.md`).

## Build and upload

- [ ] `git tag` is owner-made (`docs/releasing.md`); build from the tag with `ORIEL_RELEASE=ON`: `scripts/build-android-release.sh`.
- [ ] The AAB is signed with the upload key (`jarsigner -verify`, fingerprint equals App integrity in Play Console).
- [ ] versionName `0.2.0`, versionCode `200`. Every later upload needs a higher code (`0.2.1` is 201). A rejected or replaced upload still burns the code.
- [ ] Upload to Test and release, Testing, **Closed testing**, create a track, upload, paste the release notes (`release-notes-0.2.0.md`), roll out.
- [ ] Pre-launch report (Play's automatic device test) reviewed: it may show crashes caused by the app needing a server; the demo account in App access lets it sign in.

## Testers

- [ ] Create a tester list (emails of Google accounts or a Google Group; a Group is easiest to extend). 15 to 20 people.
- [ ] Share the **opt-in link** (Closed testing, Testers tab, "Copy link"). Each tester must **accept the invite on the web link and install from Play**; installing a side-loaded APK does not count.
- [ ] Send testers: what to try, the demo server details, and where to report (issue tracker or e-mail). Ask them to leave the app installed for 14 days and open it a few times.
- [ ] Check the count daily on the Testers tab; record the date the 12th joined and the date 14 days later.

## During the 14 days

- [ ] Fix crashes quickly; a new release on the same track does not reset the clock as long as 12 testers stay opted in.
- [ ] Reply to tester feedback. Play asks for evidence of "testing engagement" in the production application.
- [ ] Watch Android vitals (crash and ANR rate).
- [ ] Android Auto car review result arrives (`android-for-cars.md`); fix and resubmit if rejected.

## Production access application

- [ ] After day 14, Dashboard, "Apply for production access": answer about the test (how testers were recruited, feedback received, what changed), about the app (target users, how it provides value, expected installs) and the production readiness.
- [ ] Approval takes up to about a week. Then create a production release (staged rollout 20%, then 100%).
- [ ] Update the README status table and `docs/known-gaps.md`.
