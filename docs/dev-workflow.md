# 开发流程

本文是日常开发的操作手册：改了什么就重建什么、怎么确认产物不过期、怎么跑测试、
怎么在 DevTools 里调试、怎么做 Windows 逐像素比对。组件与数据流见
[architecture.md](architecture.md)，环境变量见 [env.md](env.md)。

## 1. 首次搭建

```bash
# 只跑 L1–L4 与引擎无关的测试：不需要引擎
npm run native:build
npm test

# 完整环境（工具链约 250 MB；引擎 checkout 20–30 GB，构建 1–2 小时）
SKYLINE_PROXY=http://127.0.0.1:54321 npm run toolchain:fetch
SKYLINE_PROXY=http://127.0.0.1:54321 npm run engine:fetch
npm run ui:patch                                 # dart:ui 兼容补丁 + patched SDK
npm run kernel:skyline                           # 恢复 package:skyline 源码并重编译 kernel
npm run runtime:embed                            # debug 引擎（嵌入运行时）
npm run runtime:embed -- --runtime-mode release  # release 引擎 + gen_snapshot
npm run devtools:aot                             # release AOT libapp.so
npm run native:build                             # 链接 debug 引擎
npm run native:build:release                     # 链接 release 引擎
npm run build:status                             # 应全部为 ok
```

`SKYLINE_PROXY` 只是 `http_proxy`/`https_proxy` 的简写；只有 fetch 脚本访问网络，
测试从不联网。引擎相关细节见 [native/engine/README.md](../native/engine/README.md)。

## 2. 改了什么就重建什么

| 修改内容 | 需要按顺序执行 |
| --- | --- |
| `native/runtime/**`、`sources.txt` 及其 `[shared]` 段（`native/common/*`、`native/include/skyline/*`） | `npm run runtime:embed` 与 `npm run runtime:embed -- --runtime-mode release`（都会重建引擎）→ `npm run native:build` 与 `npm run native:build:release` → `npm run devtools:stage`；导出签名变化时再加 `npm run kernel:skyline` 与 `npm run devtools:aot` |
| `native/engine/patches/*`、`dart_ui_compat/*` | `npm run ui:patch` → `npm run kernel:skyline` → `npm run runtime:embed`（两种模式）→ `npm run native:build*` → `npm run devtools:aot` → `npm run devtools:stage` |
| `native/engine/app_compat/*.patch` | `npm run kernel:skyline` → `npm run devtools:aot` → `npm run devtools:stage` |
| `native/src/**`（含 bootstrap）、`native/host/**` | `npm run native:build` 与 `npm run native:build:release` → `npm run devtools:stage`（bootstrap 各部分是 CMake configure 依赖，会自动重新拼接） |
| 重新执行 `engine:fetch` | `npm run ui:patch` → `npm run runtime:embed`（两种模式） |
| `tools/env-vars.json` | `npm run env:doc`（重写 `docs/env.md` 与 `config_vars.inc`）→ 按第一行重建 |
| `spec/kernel-symbols.json` / `native/runtime/ffi/overrides.json` | `npm run ffi:gen` → 按 `native/runtime` 一行重建 |
| 新增或修改夹具 | `npm run golden:update -- --only <夹具>`；在 `tools/l5-baseline.js` 中归入 `FIXTURES` 或 `EXCLUDED_FIXTURES`，进入 L5 的再 `npm run l5:baseline` 并采集 Windows 帧（§6） |

`runtime:embed` 调用 `build-engine.sh`，因此会重建对应模式的引擎；只想复制运行时
源码而不构建时加 `--no-build`。

## 3. 产物新鲜度：`build:status`

每个构建步骤在产物旁写入输入指纹（`skyline-build*.json`），引擎还把内嵌运行时的
源码指纹编进 `libflutter_engine.so`（`SkylineRuntimeBuildId`），所以复制或下载来的
引擎也能被校验。

```bash
npm run build:status                                     # 列出每一步与重建命令（按流水线顺序）
node tools/build-status.js --check engine-debug,kernel   # 指定步骤过期时 exit 1
node tools/build-status.js --json
```

步骤依次为 `patched-sdk`、`engine-debug`、`engine-release`、`addon-debug`、
`addon-release`、`app-sources`、`kernel`、`aot`。`skyline.node` 的戳
（`native/build*/skyline-build.addon.json`）由 CMake 在每次构建该目录后写入，记录
`native/src`（含 bootstrap）、`host`、`common`、`include` 与 `CMakeLists.txt` 的
指纹。宿主测试、`npm run l5:baseline`、`npm run golden:update`、
`npm run devtools:stage`（含对应模式的 addon）、`pack-build-deps.sh` 与 CI 都会拒绝
过期产物；有意使用旧产物时，测试设 `SKYLINE_ALLOW_STALE_BUILD=1`，脚本加
`--allow-stale`。

## 4. 测试

| 命令 | 内容 | 需要 |
| --- | --- | --- |
| `npm test` | 契约、差分、bootstrap、生成文件（FFI/环境变量/符号清单）、缺口报告的已入库部分、宿主/ops/golden/L5 | 缺少引擎或 kernel 的用例 skip |
| `npm run test:core` | `runtime/core` 的 doctest 单测与 `skyline_layout_cli` 对 golden 的校验 | 只要 CMake |
| `npm run test:ops` | appservice 操作流回放（`native/test/ops/`，按领域拆分、并行） | debug 引擎 + kernel |
| `npm run test:golden` | 结构化布局快照逐节点比较（`test/golden/layout/`） | debug 引擎 + kernel |
| `npm run test:l5` | L5 夹具/基线集合校验 + Linux 确定性基线 + Windows 逐像素容差比较 | debug 引擎 + kernel |
| `npm run test:skyline:aot` | release 引擎 + AOT 上回放条纹页 | release 引擎 + AOT |
| `npm run test:native` | 用 `native/build/skyline.node` 对比官方契约（L1/L2） | — |
| `npm run test:asan` | 在 `npm run native:build:asan`（ASan + UBSan）的产物上跑 core 单测、布局 CLI、ops 回放、addon 生命周期与契约测试 | debug 引擎 + kernel |
| `npm run gaps:check` | 缺口报告全部章节与 `docs/conformance-gaps.md` 一致 | debug 引擎；示例扫描需要 `../awesome-skyline` |

宿主测试统一经 `test/lib/host.js` 启动 `skyline_host`；缺少前提时 skip，设
`SKYLINE_REQUIRE_ENGINE=1` 改为失败（CI 对 AOT 冒烟测试这样做）。`npm test` 的
并发度由 `SKYLINE_TEST_CONCURRENCY` 控制。测试数量只以命令输出与 CI 摘要为准，
文档里不手写。

`test:asan` 插桩的是 `native/` 的 CMake 目标：`runtime/core`（单测与布局 CLI 回放
全部夹具）、`skyline_host` 与 embedder、`skyline.node`。引擎和编进引擎的
`appservice_*` 没有插桩，ops 回放只检查宿主一侧。Node 本身也没有插桩，脚本用
`LD_PRELOAD` 预加载 ASan 运行时并关闭泄漏检测（引擎与 Dart VM 持有进程级分配）。
ASan 宿主的首帧约晚 0.5 s，三个在启动后固定时刻注入指针或结束的 ops 用例在
`tools/asan-tests.js` 中跳过。

### 提交前

1. `npm run build:status` 没有过期步骤（否则按 §2 重建）。
2. `npm test` 全部通过；改动 `native/runtime/core`、CSS 或布局时再跑
   `npm run test:core`。
3. 改动 CSS、布局、绘制或夹具时跑 `npm run gaps:check`；结果有意变化时
   `npm run gaps:update` 并把 `docs/conformance-gaps.md` 的变化一起提交。
4. 改动 bootstrap、addon 或运行时桥接时，部署到 DevTools 手工验证（§7）。

## 5. 夹具与布局 golden

- 夹具是 `test/fixtures/<名称>.ops.json`：
  - 合成页面由 `npm run ops:record` 在 Node V8 中运行官方渲染层 bundle 录制
    （`--tap-option N`、`--tap-text <文字>`、`--animate-ms` 录制交互与动画）；
  - DevTools 中的真实页面用 `SKYLINE_DUMP_OPS=<目录>` 把每批 live ops 写成
    `ops-NNN.json` 再整理成夹具。
- 布局 golden 记录每个节点的矩形、解析后的样式摘要与物化出的 widget
  （运行时写到 `SKYLINE_LAYOUT_DUMP`），存于 `test/golden/layout/<夹具>.json`。
  有意的布局变化用 `npm run golden:update -- --only <夹具>` 重新记录；比较失败的
  差异写到 `test/results/layout/`。

## 6. L5：与 Windows 官方引擎逐像素比对

渲染问题以官方 Windows 引擎的帧为准。官方引擎只接受 dpr=2，因此帧为 320×240 CSS
像素 / 640×480 设备像素；Windows 原始帧是 BGRA，工具转换为 RGBA。

```bash
# Linux 基线（spec/l5-baseline.json）
npm run l5:baseline

# Wine 中用官方引擎采集指定夹具（名称不含 .ops.json，逗号分隔），合并进基线
npm run l5:windows -- --only appservice-stripes
#   → spec/l5/win32/<夹具>.png，索引 spec/l5-baseline.win32.json
npm run l5:windows:reuse                 # 复用 tmp/l5-win 中已采集的帧重新写基线

# 只用已提交的 Windows 基线与当前 Linux 引擎比较（不需要 Wine）
npm run test:l5:windows -- --only appservice-stripes
npm run test:l5
```

- 比较失败时期望/实际/差异 PNG 写入 `test/results/l5/`。
- 参与 L5 的夹具由 `tools/l5-baseline.js` 的 `FIXTURES` 决定，其余夹具在
  `EXCLUDED_FIXTURES` 中注明原因；`npm run test:l5` 校验夹具目录、两份列表与两份
  基线一致，新夹具必须先归入其中之一。
- 每个夹具的容差与已知残余差异（`note`）记录在 Windows 基线里；当前逐夹具结果见
  [conformance-gaps.md](conformance-gaps.md)。
- Wine 侧需要 Wine 11 与官方 Windows Electron/资源：`SKYLINE_WIN_RESOURCES`
  （默认 `$SKYLINE_DEVTOOLS_DIR/cache/devtools/resources/app.asar.unpacked`）、
  `SKYLINE_WIN_ELECTRON`（默认
  `../skyline-client-server/cache/electron-win32-x64/electron.exe`）、`SKYLINE_WINE`。

## 7. 部署到 DevTools 与调试

```bash
npm run build:status                 # release 引擎、release addon 与 AOT 必须是新的
npm run devtools:stage               # release 引擎 + AOT，需要 patchelf
npm run devtools:stage:debug         # debug 引擎 + JIT kernel（改 Dart 后免 AOT）
../wechat-web-devtools-linux/bin/wechat-devtools
```

DevTools 目录由 `SKYLINE_DEVTOOLS_DIR` 指定（默认 `../wechat-web-devtools-linux`）。
`devtools:stage` 写入 `skyline.node`、`sharedMemory.node`、`libflutter_engine.so`、
`icudtl.dat` 与 `bundle/`，不需要 `libskyline.so`。debug 引擎是 `-O0` 软件光栅化，
模拟器里约 25fps；性能相关的验证要用 release 部署。

### 日志

- 原生组件默认只输出 warning 及以上：`SKYLINE_LOG_LEVEL=info|debug` 放宽，
  `SKYLINE_APP_SERVICE_DEBUG=1` 打开 appservice 回放的调试日志。
- addon 日志写入 `SKYLINE_ADDON_LOG`（默认 `/tmp/skyline-addon.log`）。
- 宿主测试默认 info 级别；ops 测试的 `runOps(path, { debugLogs: true })`
  （`native/test/ops/helpers.js`）打开逐批次/逐事件的 debug 日志。

### CDP

```bash
cd ../wechat-web-devtools-linux
setsid env APPDATA=$HOME/.config/wechat-devtools/app \
  USERPROFILE=$HOME/.config/wechat-devtools/app \
  WECHAT_DEVTOOLS_DIR=$PWD/electron ELECTRON_ENABLE_LOGGING=1 \
  SKYLINE_APP_SERVICE_DEBUG=1 \
  ./electron/electron --remote-debugging-port=9222 --no-sandbox resources/app
```

- `--remote-debugging-port` 必须放在 `--no-sandbox` 之前；项目需在
  `project.private.config.json` 中设 `skylineRenderEnable: true`。
- `http://127.0.0.1:9222/json/list` 列出 `小程序逻辑层` 与 `skyline_renderer`
  等目标；Node 22 自带 `WebSocket`，可直接写脚本发 CDP 命令。
- 上下文：主 frame 有 `SkylineShell`、`SkylineGlobal` 与 `__skylineDebug`；
  `appContext` iframe 有 `getCurrentPages`；`app_sub_render` iframe 有
  `__skylineEngine__`。
- 在 `skyline_renderer` 上发 CDP `Input` 事件时坐标是嵌入方 frame 坐标，需要加上
  webview 矩形的偏移。

## 8. 生成文件

| 生成 | 检查 | 来源 → 产物 |
| --- | --- | --- |
| `npm run env:doc` | `node tools/env-doc.js --check` | `tools/env-vars.json` → `docs/env.md`、`native/include/skyline/config_vars.inc` |
| `npm run ffi:gen` | `npm run ffi:check` | `spec/kernel-symbols.json` + `ffi/overrides.json` → `native/runtime/ffi/*.hh` |
| `npm run spec:symbols` | `npm run spec:symbols:check` | 官方 kernel → `spec/kernel-symbols.json`、`docs/engine-symbols.md` |
| `npm run gaps:update` | `npm run gaps:check` | oracle / L5 / 符号 / 接线 / 示例扫描 → `docs/conformance-gaps.md` |
| `npm run spec:record` | `npm run test:contract` | Wine 中的官方模块 → `spec/skyline-node.win32.json` |
| `npm run wxlib:style` | — | DevTools 的 wxlib vendor 包 → `tmp/wxlib-style/<版本>/`（不入库） |

生成文件都不含时间戳与绝对路径，`npm test` 会校验前三项与缺口报告的已入库部分。

## 9. CI 与 build-deps

`.github/workflows/release.yml` 不构建引擎，而是下载 `build-deps` release 中预编译的
release 引擎与 AOT bundle，用 `node tools/build-status.js --check engine-release,aot`
确认它们对应当前提交的源码。CI 为每个架构（Linux x64 与 arm64）运行同一构建流程，
各自归档为 `skyline-linux-<label>-linux-<arch>.tar.gz`。引擎与 AOT snapshot 都是目标
架构的二进制，每个架构各有一份 `skyline-linux-deps-linux-<arch>.tar.gz`：修改运行时、
`dart:ui` 补丁或 `app_compat` 补丁后，重建并重新发布每个架构的 deps（`<arch>` 默认
取本机架构 `x64` 或 `arm64`）：

```bash
npm run build:status
bash native/engine/pack-build-deps.sh      # 拒绝过期产物；写入 dist/
gh release upload build-deps dist/skyline-linux-deps-linux-<arch>.tar.gz \
  dist/skyline-linux-deps-linux-<arch>.tar.gz.sha256 --clobber
```

arm64 的 deps 可以在 x64 主机上交叉编译（`SKYLINE_TARGET_ARCH=arm64`，见
[env.md](env.md)）：引擎用 checkout 自带的 arm64 sysroot 构建到
`out/linux-arm64-release/`，AOT 由宿主上运行的 arm64 `gen_snapshot` 生成；Dart 工具链
与 patched SDK 仍用本机的。arm64 的 `devtools:aot` 会覆盖本机共用的
`work/skyline-app/build/libapp.so`，打包后重新生成本机的 AOT：

```bash
export SKYLINE_TARGET_ARCH=arm64
npm run runtime:embed -- --runtime-mode release   # out/linux-arm64-release
npm run devtools:aot                               # arm64 libapp.so
bash native/engine/pack-build-deps.sh              # dist/skyline-linux-deps-linux-arm64.tar.gz
unset SKYLINE_TARGET_ARCH
npm run devtools:aot                               # 恢复本机架构的 libapp.so
```

`build:status` 会比对 `libflutter_engine.so` 与 `libapp.so` 的 ELF 架构，架构不符时
报告 stale。

`arm64` 的 deps 缺失时，arm64 任务只输出 warning 并跳过，x64 归档仍正常发布。

`--clobber` 之后，按文件名的下载地址（`releases/download/build-deps/...`）可能在一段
时间内仍返回旧文件；触发 CI 之前先从该地址下载并用 `sha256sum -c` 核对。
