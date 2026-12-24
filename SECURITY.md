# Security policy

## Reporting a vulnerability

Please report vulnerabilities privately, using GitHub's "Report a vulnerability" button on the repository's Security tab (private vulnerability reporting). Do not open a public issue or pull request for a security problem.

Include the Oriel version or commit, your platform, what you did, and what you expected. Do not include real tokens, passwords or server addresses; redact them.

This is a volunteer project. Expect an acknowledgement within about a week, but there is no guaranteed response time and no service-level agreement. There is no bug bounty.

## Supported versions

Oriel is alpha and has no releases yet. Only the current `master` branch is supported; fixes go there.

## In scope

- Handling of the access token and password: storage, logging, leaking into files, URLs, crash output or other processes.
- TLS and certificate handling, including anything that makes Oriel accept an invalid certificate or downgrade a connection.
- URL handling: redirects that send credentials to another host, server-supplied URLs (media, covers, artwork) that could be abused, path or scheme confusion with a subpath server address.
- Local file handling in the downloads and cover cache (path traversal from server-supplied names, for example).
- Parsing of untrusted server responses leading to crashes or code execution.

## Out of scope

- Vulnerabilities in Audiobookshelf itself: report those to [the Audiobookshelf project](https://github.com/advplyr/audiobookshelf/security).
- Vulnerabilities in Qt, FFmpeg, QtKeychain or the operating system; report those upstream, though a report that Oriel misuses them is in scope.
- Attacks that need an already-compromised machine or keychain.
- Problems that follow from running over plain `http://` that you chose to use.
- Unsigned or un-notarized builds triggering OS warnings (known, see the README).
- Denial of service by a server you chose to connect to.

## Known issues

Listed in [docs/known-gaps.md](docs/known-gaps.md): stream and cover URLs carry `?token=` (as Audiobookshelf clients do), libav logging is not silenced on Windows, there is no opt-in for self-signed certificates and the desktop sign-in form does not warn about plain http yet (the phone does). You do not need to report these again.

## Maintainer TODO (not part of the policy)

Private vulnerability reporting must be switched on in the repository settings (Settings, Code security, Private vulnerability reporting) before this policy is accurate. Until then the "Report a vulnerability" button does not exist.
