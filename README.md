# AMBetterSearch

**English** | [简体中文](README.zh-CN.md)

AMBetterSearch is a lightweight, standalone UI companion for **Apple Music on Windows** that upgrades the active playlist's native filter box (`FilterTextBox`) — with no custom hotkeys, no extra toolbar buttons, and no changes to audio playback or library files.

It is built for **global Apple Music libraries** where native substring filtering misses songs because of script, localization, or diacritic differences. The problem is sharpest on Japanese-storefront accounts (where many Western, Chinese, and Korean artists are displayed in katakana), and also affects Korean Hangul transliterations, mixed Simplified/Traditional Chinese catalogs, Cyrillic/Thai/Greek/Arabic/Hebrew scripts, and accented Latin names.

## What It Fixes

| Scenario | Native Filter | AMBetterSearch |
| --- | --- | --- |
| Localized artist names — **Japan** (`jp`, heaviest case) | Searching `avicii` or `weeknd` misses tracks credited as `アヴィーチー` / `ザ・ウィークエンド` | Resolves to `Avicii` / `The Weeknd` and caches locally forever |
| Localized artist names — **Korea** (`kr`) | Searching `beatles` misses `비틀즈` | Resolves via `storefront=kr` (verified live on `비틀즈` → `The Beatles`) |
| Other non-Latin scripts (`ru`, `th`, `gr`, `sa`, `il`) | Literal substring match only | Automatic storefront inference from artist script (configurable via `storefront`) |
| **Simplified ↔ Traditional Chinese & Japanese kanji variants** | Searching `陈奕迅`, `泽野弘之`, or `久石让` misses `陳奕迅`, `沢野弘之`, `久石譲` | Instant offline matching via Windows `LCMapStringEx` + 215-pair Japanese shinjitai/variant kanji table (covering gaps like `沢`/`浜`/`桜`/`欅`/`譲`/`黒`/`髙`/`﨑`) |
| **Latin diacritics & fullwidth text** | Searching `beyonce`, `bjork`, or `avici` misses `Beyoncé`, `Björk`, `AVĪCI` | Instant offline folding via Windows `NormalizeString` (preserves kana dakuten and Hangul syllables) |
| **Katakana ↔ Hiragana & middle dots** | Strict character-code match | Instant offline kana and separator normalization |

### Real-World Example

On a 1,318-track Favorites playlist (Japanese storefront):
- Typing `avicii`: Apple Music's native filter showed **24** matches; AMBetterSearch surfaced **77** (53 missed), with a one-click **`Filter native list by "アヴィーチー" (67)`** button.
- Typing `陈奕迅`: Apple Music's native filter showed **0** matches; AMBetterSearch surfaced all **4** `陳奕迅` tracks (including a collaboration track credited to `陳奕迅 & フェイ・ウォン`) and rewrote the native filter to `陳奕迅` in one click.

## How It Works

1. **Non-invasive UI attachment**: A small companion broker launches on `AppleMusic.exe` startup and injects `bettersearch-ui.dll` into the **UI process only** — never `AMPLibraryAgent.exe`, never audio APIs, and never Apple Music installation files.
2. **Delayed safe initialization**: Waits until Apple Music finishes opening its library and displays `MainWindow` before accessing WinUI exports, preventing startup race errors (such as library error `9039`).
3. **Automatic playlist pre-indexing**: As soon as you open a playlist (`ContentPage`), AMBetterSearch indexes its `ListView` tracks in memory and begins resolving eligible artists in the background — you do not need to click Filter first to start warming up.
4. **Offline normalization + polite cross-region lookup**:
   - Simplified/Traditional Chinese, Japanese kanji variants, kana, fullwidth/halfwidth, and Latin diacritic matching run 100% locally with zero external libraries.
   - Eligible non-Latin artist names are queued **by track frequency** (artists with the most songs in your playlist resolve first) and queried against Apple's public `itunes.apple.com` Search API in the background, one request per artist, with HTTP `403`/`429` backoff and permanent local caching in `artist_cache.json`.
5. **Native-first popup with live progress**: A themed WinUI 3 popup opens right-aligned below `FilterTextBox` when AMBetterSearch finds tracks that the native filter would miss. While background lookups are still running, typing 2+ characters shows a compact progress line (e.g., `BetterSearch · Resolving artists (12/353)…` or `rate-limited, backing off…`) so you can tell immediately that the plugin is active and see progress. Once lookups finish, it stays completely silent unless extra matches are found.

## Installation & Updates

1. Download `BetterSearch-Setup.exe` from the [latest GitHub Release](https://github.com/ricefriend/AMBetterSearch/releases/latest) (or build from source below).
2. Run it in either way:
   - **Double-click**: enter `1` and press Enter. The window stays open until you press Enter and displays `[SUCCESS]` or `[FAILED (exit code N)]` together with environment checks (Apple Music version, event-trigger channel, and broker launch check).
   - **PowerShell / CLI**:
     ```powershell
     .\BetterSearch-Setup.exe --install
     ```

The installer:
- Checks your installed Apple Music version (warns if different from the verified `1.1795.14598.0` baseline) and checks whether the `Microsoft-Windows-AppModel-Runtime/Admin` event trigger channel is enabled.
- Installs to `C:\Users\Public\AMBetterSearch`.
- Registers the per-user scheduled task `AMBetterSearch-Companion-<SID>` triggered on `AppleMusic.exe` launch (standard user privileges).
- Preserves your existing `config.ini` settings and `artist_cache.json` across upgrades.
- Restarts Apple Music if it was running, verifies `bettersearch-broker.exe` started within 4 seconds, and falls back to launching the broker manually if the event trigger did not fire.

## Quick Verification (How to Tell It Is Working)

1. Confirm you saw **`[SUCCESS] AMBetterSearch v0.3.2 installed.`** at the end of setup.
2. Open Apple Music, enter a playlist, wait ~8–10 seconds for delayed safe initialization, and expand the playlist **Filter** icon (top right).
3. Test an **instant offline query** first (no waiting for `itunes.apple.com`): e.g. `陈奕迅` against `陳奕迅`, `樱` against `桜`, `黑` against `黒`, or `beyonce` against `Beyoncé`.
4. For localized non-Latin artists (like `weeknd` → `ザ・ウィークエンド`) on a fresh install with an empty cache, type 2+ characters to see the live lookup progress counter (`done/total`).
5. If nothing pops up, inspect `C:\Users\Public\AMBetterSearch\broker.log` (now includes exact `GetLastError()` injection failure details) and `bettersearch.log`.

## Configuration

Edit `C:\Users\Public\AMBetterSearch\config.ini`:

```ini
[bettersearch]
; Enable background artist-name lookups via Apple's public iTunes Search API (1 = on, 0 = off)
auto_lookup=1

; Storefront ISO 3166-1 alpha-2 code:
;   auto = infer per artist script (katakana -> jp, Hangul -> kr, Cyrillic -> ru, Thai -> th, etc.)
;   or force a specific storefront code such as jp, kr, cn, tw, hk, ru, th, us
storefront=auto

; Scripts eligible for remote cross-region lookup:
;   auto          = katakana, Hangul, Cyrillic, Thai, Greek, Arabic, Hebrew (skips ASCII and Han CJK)
;   katakana      = katakana only
;   all_non_ascii = any non-ASCII artist name (sends more requests)
lookup_scripts=auto

; Minimum interval between background API requests in milliseconds (clamped to 1500..60000)
lookup_interval_ms=6000

; Popup UI language: auto (follow Windows display language), en, or zh
ui_lang=auto
```

To run **100% offline** (Simplified/Traditional Chinese, diacritic/fullwidth/kana normalization, plus any previously cached artists), set `auto_lookup=0`.

## Compatibility & Limitations

- **Verified baseline**: Windows 11 x64, Apple Music for Windows `1.7.3.57` (`AppleInc.AppleMusicWin_1.1795.14598.0_x64__nzyj5cx40ttqa`).
- **Scope**: Active opened playlist's native `FilterTextBox` (not the global Apple Music catalog search bar).
- **Rate limiting**: Apple's anonymous `itunes.apple.com/search` endpoint aggressively rate-limits rapid bursts with HTTP `403`. AMBetterSearch paces requests at `6000 ms` by default and backs off for 60 seconds on `403`/`429` without writing bad negative cache entries. Because lookups are cached permanently in `artist_cache.json`, your library fills in over time and stays instant afterward.
- **Storefront coverage**: Live API verification has been run on `jp` (multiple Western/CJK/JP artists) and `kr` (`비틀즈` → `The Beatles`). Other non-Latin storefronts (`ru`, `th`, `il`, `gr`, `sa`) share the same code path and script inference, though exact API results depend on Apple's catalog.
- **App updates**: WinRT interface IIDs in `src/AppleSearchAbi.h` are pinned against `1.7.3.57`. Major Apple Music updates may require updating those definitions.

## Privacy & Files

AMBetterSearch sends **no telemetry** and never collects your playlist contents, Apple Account info, or search queries. When `auto_lookup=1`, the only outbound network traffic is direct HTTPS GET requests from your machine to `itunes.apple.com` containing individual eligible artist names from the opened playlist.

Local runtime files in `C:\Users\Public\AMBetterSearch\`:
- `config.ini` — User settings.
- `artist_cache.json` — Local persistent artist alias cache (negative lookups expire after 30 days).
- `bettersearch.log` — UI attach, snapshot counts, lookup results, and rewrite/selection events.
- `broker.log` — Companion launch and injection status.

## Uninstall

Run `C:\Users\Public\AMBetterSearch\Uninstall.cmd`, or remove **AMBetterSearch** from **Windows Settings → Apps → Installed apps**.

## Building from Source

The repository builds automatically on Windows x64 via GitHub Actions (`.github/workflows/build-setup.yml`), which compiles the C++20/WinRT DLL, broker, self-contained setup installer, and unit tests (`bettersearch_normalizer_tests`).

Local prerequisites if building manually:
- Windows x64 with Visual Studio Build Tools (C++20 / MSVC), Windows 10/11 SDK (`cppwinrt.exe`), and CMake 3.24+.
- Apple Music WinUI metadata directory (passed via `-DAPPLE_MUSIC_PACKAGE_DIR=<dir>`).

```powershell
cmake -B build -A x64 -DAPPLE_MUSIC_PACKAGE_DIR="<path-to-metadata>"
cmake --build build --config Release
.\build\Release\bettersearch_normalizer_tests.exe
```

## License

See [LICENSE](LICENSE).
