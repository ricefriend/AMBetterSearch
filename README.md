# AMBetterSearch

Standalone UI companion plugin for Apple Music on Windows (`1.7.3.57` baseline).
Enhances the active playlist's native filter box with:
- Automatic cross-region artist name lookup (JP katakana ↔ US original name, cached locally).
- Built-in Windows `LCMapStringEx` Simplified/Traditional Chinese, fullwidth/halfwidth, case, and kana normalization.

Only injects into `AppleMusic.exe`; never modifies `AMPLibraryAgent.exe`, audio playback, or `AMExclusive`.
