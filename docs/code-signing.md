# Code signing and release integrity

Releases aren't code-signed yet, so Windows SmartScreen may warn the first time `cs-demo-ui.exe` or `hud-launcher.exe` runs. Where Smart App Control is on, Windows blocks the files instead, and cs-demo-ui doesn't run. Every release can be checked against its checksums, and releases built while the repository is public also against GitHub build attestations.

## How releases are built

- Only GitHub Actions builds release files, from a version tag or by hand from a branch, in [`release.yml`](../.github/workflows/release.yml). Locally built binaries are never published.
- Every input is pinned: Actions and submodules by commit, the Go toolchain by version (`GOTOOLCHAIN`, downloaded and checked against Go's checksum database), Go modules by `go.sum`. Each was at least 3 days old when adopted.
- Every build runs twice, in two folders, and must produce byte-identical `server.dll`, `hud-csgo.dll`, `cs-demo-ui.exe`, `hud-launcher.exe` and `hud-history.exe`. Nothing in them depends on the machine or folder: the same tag with the same compilers gives the same bytes.
- Each release lists what built it: commit, runner image, MSVC, Windows SDK and Go versions, weapon data, and the five binaries' hashes.
- Releases start as drafts. A person reviews and publishes each one.

## Checking a download

- Checksums: `SHA256SUMS.txt` lists every file on the release page.
- The launcher's check: `hud-launcher --version` prints the SHA-256 of the only `server.dll` and `hud-csgo.dll` it installs and the only `hud-history.exe` it runs. It refuses any other. `cs-demo-ui.exe` runs only the `hud-launcher.exe` it was built with; `cs-demo-ui.exe --version`, or About in its menu, prints that SHA-256.
- Attestations, for releases built while the repository is public:

  ```bash
  gh attestation verify cs-demo-ui-windows-x64.zip -R kauffinger/cs-demo-ui --signer-workflow kauffinger/cs-demo-ui/.github/workflows/release.yml --source-ref refs/tags/v1.17.3
  ```

  Put the release you downloaded in `--source-ref`. Without the last two options any workflow and branch of the repository passes. A release made by hand has its branch there (`refs/heads/main`).

  The same works for each file inside (`server.dll`, `hud-csgo.dll`, `cs-demo-ui.exe`, `hud-launcher.exe`, `hud-history.exe`). The SBOM (third-party code inside) is attested to them too: add `--predicate-type https://cyclonedx.org/bom`. Releases built while the repository was private have no attestations; their notes and `README.txt` leave this check out.

- Rebuild it yourself: check out the release's commit with its submodules and build with `tools\build.ps1 -Clean -Version <version>` and the MSVC and Windows SDK versions in its notes. You get the same five binaries; incremental builds can differ in the build-hash fields. `tools\history\build.ps1` gives the same `hud-history.exe` on any machine with Go 1.21 or later; it fetches the pinned toolchain itself.

## Code signing plan

The project will apply to the [SignPath Foundation](https://signpath.org) for free open-source code signing, which needs a public repository.

- `server.dll` is built against Valve's Source 2 SDK headers, which aren't open source ([THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md)). The application will say so up front.
- If the DLL can't be signed, only `hud-launcher.exe` will be. If neither can, releases stay unsigned and attested.

Once signing is in place, this page will carry SignPath's required statement and the signing roles:

- Free code signing provided by SignPath.io, certificate by SignPath Foundation.
- Committers, reviewers and approvers: Konstantin Auffinger (kauffinger).
- Every signing request is approved by hand.

## Privacy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

None of `cs-demo-ui.exe`, `hud-launcher.exe`, `server.dll`, `hud-csgo.dll` and `hud-history.exe` links a networking library; CI checks this on every build. The window's two credit links and the panel's one open in your browser only when clicked. `hud-history.exe` is Go, where networking would be Go's own `net` package, not a DLL: its build leaves out the demo parser's live-broadcast reader (the only code that used `net`) and fails if any `net` package remains.

The files it writes on this computer: [launcher/README.md](../launcher/README.md), [What it does](../launcher/README.md#what-it-does) (a session's own, removed when it ends) and [What it leaves](../launcher/README.md#what-it-leaves).
