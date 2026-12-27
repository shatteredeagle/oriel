# Secrets handling

Nothing secret is stored in this repository, and nothing should be added. This note says what counts as a secret here, where each one lives, and what to do before pushing.

## What is a secret

- Audiobookshelf access tokens, refresh tokens, API keys and passwords.
- Cloudflare Access service tokens (Client ID and Client Secret) and `oriel-access://` share strings.
- Gateway pairing codes and device keys.
- Android upload keystores (`*.jks`, `*.keystore`) and `keystore.properties`.
- Apple signing identities and notarisation credentials; CI tokens.

## Where they live

| Secret | Location |
|---|---|
| Sign-in token, Cloudflare Access token | OS keychain (QtKeychain) or the Android Keystore, never a file in the tree |
| Android upload key | outside the tree: `$ORIEL_KEYSTORE_PROPERTIES` or `~/.oriel/keystore.properties` (`docs/play/signing.md`) |
| CI credentials | repository secrets, never workflow files |
| Development sign-in | `ABP_DEV_SERVER` + `ABP_DEV_TOKEN_FILE` pointing at a file outside the tree; only in `-DABP_DEV_TOKEN=ON` builds, which are never released |

### Desktop keychain layout

On desktop all secrets share ONE keychain item (service `oriel`, account `vault`, a JSON blob: `{"v":1,"items":{<account>:<secret>},"checked":[...],"pending_delete":[...]}`; every item value and list member must be a string), implemented by `VaultStore` (`src/api/vault_store.*`). The reason is macOS: every keychain item has its own access list, and an ad-hoc signed build has a new code identity after each update, so separate items prompted for the password separately (the old layout held, per account, an access token and a `#refresh` token, plus `oriel:cf-access`, `oriel:gateway-key` and `bookbridge:<user>`). The blob is read once per launch and cached; writes and deletes are serialized, and a failed write is rolled back in memory. Old one-item entries are migrated lazily on first read of that account: the blob is written first, then the old item is deleted, so a refused write leaves the old items intact. If deleting an old item fails, its account stays in `pending_delete` (saved with the blob) and every later read, write and remove, and the next launch, retries the delete; `remove` reports an error until the old copy is gone. All `KeychainTokenStore` instances of one service on one thread share a single `VaultStore` (one cache, one queue), so one instance cannot overwrite another's newer values. An unreadable, corrupt or wrongly typed blob is reported as an error and never overwritten. Android (Keystore) and iOS (Keychain, Secure Enclave) keep their own stores. Tests: `tests/api/tst_vault.cpp`.

## Rules for contributions

- Use placeholders in docs, tests and scripts: `abs.example.com`, `192.0.2.x` or `192.168.1.x` for LAN examples, `<token>`, environment variables such as `$ABS_URL` and `$ABS_TOKEN_FILE`.
- Test fixtures must be synthetic: `FIXTURE.token.not-a-real-secret`, invented titles, procedurally drawn covers. Do not commit screenshots, covers or library data from a real server.
- Do not commit logs, build directories, `.claude/` or editor state; `.gitignore` covers them.
- Never print a token in logs, URLs shown to users or bug reports. `OrielLog` redacts bearer tokens, `token=` parameters and Cloudflare headers; keep it that way.

## Before pushing

1. `git ls-files | grep -Ei 'keystore|\.jks|\.pem|\.p12|\.env'` returns nothing.
2. Run a scanner over the whole history, for example `gitleaks detect --source . --log-opts="--all" --redact`.
3. Grep for your own hostnames, home paths and email addresses.

## If a secret was committed

Treat it as leaked: revoke or rotate it first (ABS: regenerate the user's API key or change the password; Cloudflare: delete the service token; keystore: Play App Signing upload-key reset). Then remove it from history with `git filter-repo` and force-push; a later commit that deletes the file is not enough.

Report vulnerabilities privately as described in `SECURITY.md`.
