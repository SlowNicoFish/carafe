# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/).

## [Unreleased]

## [0.2.4] - 2026-12-14

### Fixed

- Accept SteamGridDB's current `cdn2.steamgriddb.com` image host.
- Report unmanaged Wine prefix deletion correctly.
- Avoid changing saved settings when a SteamGridDB API-key update fails.

## [0.2.3] - 2026-11-29

### Changed

- Prefer Qt's XDG Desktop Portal platform theme for integrated file dialogs.
- Store application settings in `~/.config/carafe/settings.json` and UI preferences in `~/.config/carafe/carafe.conf`.
- Harden launch and artwork handling with bounded process output, safer process cleanup, trusted SteamGridDB downloads, and transactional API-key changes.
- Add regression coverage for launch arguments, Proton discovery, artwork validation, and release scripts.

## [0.2.2] - 2026-11-28

### Changed

- Store Wine prefixes under `~/Carafe/prefixes/`.
- Store the game library under `~/.local/share/carafe/library.json`.
- Use `carafe` as the application name for Qt application data paths.
- Automate version bumps, changelog promotion, AppStream metadata, testing, tagging, and GitHub releases.

### Fixed

- Add regression coverage for the managed Wine prefix location.

## [0.2.1] - 2026-11-28

### Added

- One-time SteamGridDB API key entry and regression tests for recovery and shutdown.
- Application About metadata.

### Changed

- Store SteamGridDB API keys in KWallet. Retain legacy settings keys until migration succeeds.
- Use Qt Quick file and folder dialogs for desktop integration, and the KDE desktop style.
- Open executable selection in the prefix used by a successfully completed installer.

### Fixed

- Preserve empty quoted launch arguments, safely terminate processes, and limit artwork downloads.
- Preserve corrupt settings and invalid library records. Import artwork atomically.
- Preserve existing game icons when extraction fails and clean stale temporary icon files.
- Refuse to remove a game when its requested prefix deletion is unsafe, and report prefix cleanup failures.

### Documentation

- Document KF6 and file-picker dependencies, and add a `just test` recipe for the CTest workflow.

### Removed

- Remove the desktop file association for opening Windows executables directly.

## [0.2.0] - 2026-09-18

### Added

- Grid cards: hover highlight, single-click select, double-click launch.
- Keyboard navigation (arrow keys + Enter), scrollbars, and an empty-library message in both views.
- Right-click menu for list rows
- API key show/hide toggle
- Minimum window size.

### Changed

- Improved how games launch and how Proton/UMU settings are resolved.
- Refactored the code to be more readable
- Renamed manager source files to use clearer names.
- The grid/list view choice is remembered across restarts.
- Error notifications stay visible longer (8s vs 4s)
- Consistent menu labels and icons.
- Artwork keeps its real file extension.
- GAMEID is only sent to umu-run when a UMU ID is configured.

### Fixed

- Failed library writes now keep dialogs open and report errors, prefix deletion is restricted to Carafe-managed prefixes.
- Sometimes the proton version was not shown in settings.
- Queued icon extraction requests are preserved and stale extraction results are ignored.
- "Fetch Artwork" no longer gets stuck on failure and shows the error in the dialog.
- Games without artwork show the placeholder in list view instead of a blank icon.
- Removing a running game no longer freezes the window.
- SteamGridDB failures report the actual cause (e.g. invalid API key) instead of "No games found".
- Artwork fetching waits for both grid and icon requests to finish.
- Invalid SteamGridDB responses are reported as errors.
- Installer launches fail clearly when the selected Proton version is unavailable.
- Settings save failures are no longer ignored.
- A corrupt library.json is quarantined as library.json.corrupt-<timestamp> instead of being overwritten.
- Launching an already-running game gives feedback

## [0.1.3] - 2026-08-17

### Added

- Launch wrapper support (e.g. `game-performance`, `gamemoderun`) with a global default in Settings and a per-game override in Add/Edit Game. Wrappers apply to game launches, installers, and "Run exe in prefix".

### Changed

- AddGameDialog does not close when clicking the empty space around it anymore.

### Removed

- The "Extra Proton search paths" setting. Proton builds are now only discovered in the standard locations.

## [0.1.2] - 2026-07-10

### Changed

- File picker now uses Qt Quick file and folder dialogs for desktop integration.

### Fixed

- Installer text should now reset color even if install fails

## [0.1.1] - 2026-07-05

## [0.1.0] - 2026-07-05

### Added

- None

### Changed

- None.

### Fixed

- None.

### Removed

- None.
