# AMBetterSearch

Standalone UI companion plugin for Apple Music on Windows (`1.7.3.57` baseline).

Enhances the active playlist's native filter box (`FilterTextBox`) with zero extra hotkeys or toolbar buttons:
- **Automatic cross-region artist lookup**: Resolves Japanese storefront katakana artist names (e.g., `アヴィーチー` → `Avicii`, `ザ・ウィークエンド` → `The Weeknd`, `レスリー・チャン` → `張國榮`) in the background via Apple's public `itunes.apple.com` API, prioritizes by track frequency in the opened playlist, backs off on HTTP `403`/`429`, and caches permanently in `C:\Users\Public\AMBetterSearch\artist_cache.json`.
- **Zero-dependency normalization**: Uses Windows built-in `LCMapStringEx` for Simplified/Traditional Chinese equivalence, fullwidth/halfwidth folding, casing, and kana normalization.
- **Native-first popup**: Appears directly beneath `FilterTextBox` (right-aligned and clamped inside the window) only when enhanced matching finds tracks Apple Music's literal filter misses, with a one-click `按「…」筛选原列表 (N 首)` rewrite button and clickable song rows.

Only injects into `AppleMusic.exe`; never modifies `AMPLibraryAgent.exe`, audio playback, or `AMExclusive`.

## Install / Update

Download `BetterSearch-Setup.exe` from GitHub Actions artifacts (or build via `.github/workflows/build-setup.yml`) and run:

```powershell
.\BetterSearch-Setup.exe --install
```

The installer deploys to `C:\Users\Public\AMBetterSearch`, registers the `AMBetterSearch-Companion-<SID>` scheduled task (triggered on `AppleMusic.exe` launch), preserves existing `auto_lookup` and `artist_cache.json`, and restarts Apple Music if it was running.

## Configuration (`C:\Users\Public\AMBetterSearch\config.ini`)

```ini
[bettersearch]
auto_lookup=1
```

Set `auto_lookup=0` to disable background `itunes.apple.com` lookups while keeping Simplified/Traditional Chinese matching and existing cached entries.

## Uninstall

Run `C:\Users\Public\AMBetterSearch\Uninstall.cmd` or uninstall **AMBetterSearch** from Windows Settings → Installed apps.

## Logs & Cache

- `C:\Users\Public\AMBetterSearch\bettersearch.log` — UI attach, snapshot index count, lookup results, rewrite/selection events.
- `C:\Users\Public\AMBetterSearch\broker.log` — Companion launcher and injection status.
- `C:\Users\Public\AMBetterSearch\artist_cache.json` — Persistent JP ↔ original artist cache (negative lookups expire after 30 days).
