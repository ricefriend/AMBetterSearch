# AMBetterSearch

[English](README.md) | **简体中文**

AMBetterSearch 是一个面向 **Windows 版 Apple Music** 的轻量独立增强组件，直接挂载在当前打开歌单的原生筛选框（`FilterTextBox`）上——无需额外快捷键、无需新增工具栏按钮，也不触碰音频播放或资料库文件。

它解决的是**全球 Apple Music 用户**在歌单内筛选时的通用痛点：原生筛选只做字面子串匹配，遇到跨文字音译、简繁混用或拉丁变音符号就会漏歌。其中**日区账号**是最典型的重灾区（大量欧美、华语和韩国艺人都以片假名显示），同时韩区谚文音译、中港台简繁混排、俄/泰/希腊/阿拉伯/希伯来等非拉丁文字以及带重音的欧美歌手/专辑名（如 `Beyoncé`、`Björk`、`AVĪCI`）也都能受益。

## 解决的问题

| 场景 | 原生筛选表现 | AMBetterSearch |
| --- | --- | --- |
| 本地化译名艺人 — **日区**（`jp`，最典型） | 搜 `avicii` / `weeknd` 会漏掉 `アヴィーチー` / `ザ・ウィークエンド` | 自动反查为 `Avicii` / `The Weeknd`，本地永久缓存 |
| 本地化译名艺人 — **韩区**（`kr`） | 搜 `beatles` 匹配不到 `비틀즈` | 通过 `storefront=kr` 反查（已实测 `비틀즈` → `The Beatles`） |
| 其他非拉丁文字（`ru` / `th` / `gr` / `sa` / `il`） | 仅做字面匹配 | 根据艺人字符集自动推断 `storefront`（也可在配置中手动指定） |
| **简繁中文与日文汉字异体** | 搜 `陈奕迅`、`泽野弘之`、`久石让` 会漏掉 `陳奕迅`、`沢野弘之`、`久石譲` | 调用 Windows `LCMapStringEx` + 215 对日文新字体/异体字补丁表（补齐 `沢`/`浜`/`桜`/`欅`/`譲`/`黒`/`髙`/`﨑` 等系统漏转字），完全离线即时匹配 |
| **拉丁变音符号与全角字符** | 搜 `beyonce` / `bjork` / `avici` 会漏掉 `Beyoncé` / `Björk` / `AVĪCI` | 调用 Windows 内置 `NormalizeString` 离线折叠（保留日语浊音与韩语音节） |
| **片假名 ↔ 平假名与间隔号** | 严格区分字符编码 | 完全离线统一折叠与分隔符归一 |

### 实测效果

在一个 `1,318` 首的「お気に入りの曲」歌单（日区账号）上：
- 输入 `avicii`：原生筛选只剩 **24** 首；AMBetterSearch 命中 **77** 首（补回原生漏掉的 53 首），并提供一键按钮 **`按「アヴィーチー」筛选原列表 (67 首)`**。
- 输入 `陈奕迅`：原生筛选显示 **0** 首（`没有项目`）；AMBetterSearch 命中全部 **4** 首 `陳奕迅`（含合作曲 `陳奕迅 & フェイ・ウォン`），点一下即可把原生列表改写筛选为 `陳奕迅`。

## 工作原理

1. **只注入 UI 进程**：伴随进程在 `AppleMusic.exe` 启动时将 `bettersearch-ui.dll` 仅注入到 `AppleMusic.exe` 界面进程，绝不注入 `AMPLibraryAgent.exe`，不修改音频链路或 Apple Music 安装目录。
2. **延迟安全挂载**：等待 Apple Music 完成资料库加载并显示主窗口后再调用 WinUI 接口，避免启动竞态导致的资料库报错（如错误代码 `9039`）。
3. **打开歌单即自动预索引**：进入任意歌单（`ContentPage`）后，AMBetterSearch 就会自动在内存中索引该歌单的 `ListView` 并提前开始后台反查——**不再需要先点开筛选框才开始预热**。
4. **离线规范化 + 低频跨区反查**：
   - 简繁中文、日文异体汉字、假名、全半角与变音符号折叠全部在本地完成，零第三方词典依赖；
   - 需要跨区反查的非拉丁艺人按**歌单内出现频次从高到低**排队（常听的歌手最先解析），直接请求苹果公开的 `itunes.apple.com` Search API，每个艺人仅发 1 次请求，遇到 `HTTP 403`/`429` 自动退避 60 秒重试，并永久缓存到 `artist_cache.json`。
5. **原生优先弹窗 + 实时查询进度**：发现**原生筛选会漏掉的歌曲**时，在 `FilterTextBox` 正下方右对齐弹出 WinUI 3 悬浮框；当后台仍有待解析艺人时，输入 2 个及以上字符会显示一行简洁进度提示（如 `BetterSearch · 正在后台解析艺人别名 (12/353)…` 或触发限速退避提示），既能一眼确认插件已正常工作，也能看到进度。全部解析完成后，无额外漏歌时保持完全静默。

## 安装与升级

1. 从 [GitHub Releases](https://github.com/ricefriend/AMBetterSearch/releases/latest) 下载最新的 `BetterSearch-Setup.exe`（或按下方步骤自行编译）。
2. 任选一种方式运行：
   - **双击运行**：输入 `1` 回车，安装完成后窗口不会自动闪退，会明确显示 **`[SUCCESS]`** 或 **`[FAILED (exit code N)]`** 汇总与自检结果，按回车退出。
   - **命令行 / PowerShell**：
     ```powershell
     .\BetterSearch-Setup.exe --install
     ```

安装器会：
- 检查本机 Apple Music 版本（若与已验证的 `1.1795.14598.0` 不同会给出提醒）并检测 `Microsoft-Windows-AppModel-Runtime/Admin` 事件触发通道是否启用；
- 部署到 `C:\Users\Public\AMBetterSearch`；
- 注册当前用户的计划任务 `AMBetterSearch-Companion-<SID>`，随 `AppleMusic.exe` 启动自动拉起（普通用户权限）；
- 升级时自动保留已有的 `config.ini` 设置和 `artist_cache.json` 缓存；
- 若安装前 Apple Music 正在运行，重启后会等待 4 秒验证 `bettersearch-broker.exe` 是否自动拉起；若事件触发器没生效，会自动兜底拉起一次并给出提示。

## 5 秒验证是否生效

1. 安装结束时确认看到 **`[SUCCESS] AMBetterSearch v0.3.2 installed.`**。
2. 打开 Apple Music 并进入一个歌单，等待约 8–10 秒完成延迟安全挂载，然后展开右上角**筛选框**。
3. **先测离线立即可见的词**（不用等联网反查）：例如搜 `陈奕迅`（命中 `陳奕迅`）、`樱`（命中 `桜`）、`黑`（命中 `黒`）或 `beyonce`（命中 `Beyoncé`）。
4. 在新电脑（空缓存）上搜需要跨区反查的片假名歌手（如 `weeknd` → `ザ・ウィークエンド`）时，输入 2 个以上字符就会看到实时解析进度（`已完成/总数`）。
5. 如果依然没弹出任何提示，直接查看 `C:\Users\Public\AMBetterSearch\broker.log`（现已记录注入失败的具体步骤和 `GetLastError()` 错误码）与 `bettersearch.log`。

## 配置说明

编辑 `C:\Users\Public\AMBetterSearch\config.ini`：

```ini
[bettersearch]
; 是否启用后台 iTunes Search API 跨区艺人查询（1 = 开启，0 = 关闭）
auto_lookup=1

; 查询所用的商店地区代码（ISO 3166-1 alpha-2）：
;   auto = 按艺人文字自动推断（片假名 -> jp，谚文 -> kr，西里尔 -> ru，泰文 -> th 等）
;   也可强制指定单个地区，如 jp、kr、cn、tw、hk、ru、th、us
storefront=auto

; 允许参与后台跨区查询的文字范围：
;   auto          = 片假名、谚文、西里尔、泰文、希腊文、阿拉伯文、希伯来文（跳过纯 ASCII 与纯汉字）
;   katakana      = 仅片假名
;   all_non_ascii = 所有非 ASCII 艺人名（请求数会更多）
lookup_scripts=auto

; 后台请求最小间隔（毫秒，自动限制在 1500..60000）
lookup_interval_ms=6000

; 弹窗界面语言：auto（跟随 Windows 显示语言）、en 或 zh
ui_lang=auto
```

如果你只想 **100% 离线使用**（保留简繁匹配、变音符号/全半角/假名归一以及已有缓存），把 `auto_lookup=0` 即可。

## 兼容性与已知限制

- **已实机验证环境**：Windows 11 x64，Apple Music for Windows `1.7.3.57`（`AppleInc.AppleMusicWin_1.1795.14598.0_x64__nzyj5cx40ttqa`）。
- **作用范围**：当前打开歌单的原生 `FilterTextBox` 筛选框（不接管左上角全站目录搜索）。
- **接口限速**：苹果公开的匿名 `itunes.apple.com/search` 对高频请求限速较严（连续触发会返回 `HTTP 403`）。插件默认按 `6000 ms` 间隔平滑请求，遇到 `403`/`429` 自动退避 60 秒且不会写入错误负缓存；由于结果永久保存在本地，挂着使用一段时间后常用歌手就会全部缓存在本地。
- **地区实测状态**：已完成日区（`jp`，多组欧美/华语/日本艺人）与韩区（`kr`，`비틀즈` → `The Beatles`）实测；俄/泰/希伯来/希腊/阿拉伯等地区复用同一套脚本推断与查询逻辑，具体返回值取决于苹果曲库数据。
- **客户端大版本更新**：`src/AppleSearchAbi.h` 中的 WinRT IID 基于 `1.7.3.57` 校验，Apple Music 若大版本改动接口，可能需要同步核对。

## 隐私与本地文件

AMBetterSearch **不含任何遥测**，不会上传你的歌单、Apple 账号信息或搜索词。仅在 `auto_lookup=1` 时，本机会直接向 `itunes.apple.com` 发起只读 HTTPS GET 请求以查询符合条件的单个艺人名称。

本地运行目录 `C:\Users\Public\AMBetterSearch\`：
- `config.ini` — 用户配置
- `artist_cache.json` — 艺人别名永久缓存（未查到的负缓存 30 天后过期重试）
- `bettersearch.log` — UI 挂载、歌单索引、查询结果与改写/跳转日志
- `broker.log` — 伴随进程启动与注入日志

## 卸载

运行 `C:\Users\Public\AMBetterSearch\Uninstall.cmd`，或在 **Windows 设置 → 应用 → 已安装的应用** 中卸载 **AMBetterSearch**。

## 从源码构建

仓库已配置 GitHub Actions（`.github/workflows/build-setup.yml`），会自动编译 Windows x64 DLL、伴随进程、自包含安装包，并运行单元测试（`bettersearch_normalizer_tests`）。

如需本地手动编译，需要：
- Windows x64 + Visual Studio Build Tools（MSVC C++20）+ Windows 10/11 SDK（含 `cppwinrt.exe`）+ CMake 3.24+
- Apple Music WinUI 元数据目录（通过 `-DAPPLE_MUSIC_PACKAGE_DIR=<目录>` 传入）

```powershell
cmake -B build -A x64 -DAPPLE_MUSIC_PACKAGE_DIR="<元数据目录>"
cmake --build build --config Release
.\build\Release\bettersearch_normalizer_tests.exe
```

## 开源协议

见 [LICENSE](LICENSE)。
