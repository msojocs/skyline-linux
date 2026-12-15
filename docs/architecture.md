# 架构

本文描述 skyline-linux 当前的组件划分、数据流、线程与通道，以及原生运行时的分层。
构建与调试流程见 [dev-workflow.md](dev-workflow.md)，环境变量见 [env.md](env.md)，
各阶段的历史记录见 [CHANGELOG.md](CHANGELOG.md)。

## 1. 复刻对象

官方 `skyline.node`（Windows）是一个约 18 MB 的 PE32+ x64 DLL：静态链接了微信定制的
Flutter Engine（Dart VM、Skia、`flutter/lib/ui/skyline_ext/*`）与 Skyline 渲染运行时
（`skyline/*`，1.4.21），通过 Node-API 在宿主进程注册全局 `SkylineShell` /
`SkylineDebugInfo`，并经同目录的 `sharedMemory.node` 把帧交给 pageframe 渲染进程。
两者都未开源，因此本项目以公开 Flutter 3.35.3 / Dart 3.9.2 引擎为底座，按二进制与
行为观测复刻（论证见 [feasibility.md](feasibility.md)）：

| 官方组件 | Linux 对应 |
| --- | --- |
| `SkylineShell` / `SkylineDebugInfo` 的 JS 面 | `native/src/bootstrap/`（内嵌 bootstrap），契约来自 `shell-definitions.js` |
| N-API 原生方法 | `native/src/main.cc` 的 `kBindings` 表 |
| 定制 Flutter Engine | 公开引擎 + `native/engine/patches/`（私有 `dart:ui` 兼容层） |
| Skyline 运行时（C++） | `native/runtime/`，以 `SKYLINE_EMBEDDED` 编进 `libflutter_engine.so` |
| `package:skyline`（Dart） | 从官方 kernel 恢复源码 + `native/engine/app_compat/*.patch` 后重编译 |
| `sharedMemory.node` | `native/shared-memory/`（内置） |

## 2. 目录

```
native/src/            skyline.node：N-API 绑定、WindowBackend 接口实现、内嵌 bootstrap
native/src/bootstrap/  SkylineShell/SkylineGlobal 的 JS 实现（按 parts.txt 拼接）
native/host/           flutter_window_backend.cc（addon 的引擎后端）、skyline_host（独立 headless 宿主）
native/host/embedder/  两个宿主共用的嵌入层：引擎启动、平台任务循环、AOT 查找、BGRA→RGBA
native/runtime/        Skyline 运行时复刻（见 §5）；sources.txt 是唯一的源文件清单
native/include/        window_backend.hh 与 skyline/{runtime_api.h,config.h,log.h,frame_protocol.h}
native/common/         config.cc / log.cc：所有原生组件共用的环境变量读取与分级日志
native/shared-memory/  sharedMemory.node（源自 msojocs/skyline-shared-memory）
native/cli/            skyline_layout_cli：不依赖引擎的布局 CLI（golden 校验）
native/engine/         引擎版本固定、fetch/build/patch/stage 脚本、dart:ui 与 app_compat 补丁
native/test/           引擎、宿主、appservice 回放（ops/）、布局 golden、L5 测试
reference/             skyline-node.js：无引擎的可执行接口规范
spec/                  官方 Windows 模块的契约快照、kernel 符号清单、L5 Windows 基线
test/                  契约/差分/bootstrap/工具测试；fixtures/ 为 appservice 操作流夹具
tools/                 符号提取、源树恢复、FFI/环境变量生成器、构建新鲜度、L5/golden/缺口报告
tools/win-host/        Wine 中运行官方 Windows 模块的宿主（oracle 录制与 L5 采集）
apps/                  最小 dart:ui 页面与兼容层 smoke
```

`native/engine/work/`（恢复出的官方源码）、`checkout/`、`toolchain/`、`out/` 都不入库。

## 3. 进程与线程

```
DevTools Electron 主进程 / appservice 上下文
└─ skyline.node（N-API，JS 线程）
   ├─ bootstrap JS：SkylineShell / SkylineGlobal / PageContext / FramePump
   ├─ kBindings → WindowBackend（flutter_window_backend.cc）
   │   └─ 每个 window 一个 platform 线程：FlutterEngineRun + vsync baton
   │       ├─ UI 线程（Dart isolate：package:skyline + 嵌入式运行时）
   │       └─ raster 线程（软件光栅化 → present 回调）
   └─ runtime_api.h 导出（libflutter_engine.so，弱引用）

pageframe 渲染进程
└─ sharedMemory.node：按 key 读取 /dev/shm/skyline_<key>.dat 中的帧
```

### 线程与通道

| 通道 | 调用线程 → 执行线程 | 机制 |
| --- | --- | --- |
| 页面操作 `native.applyPageOps` → `SkylineApplyLiveOps` | JS → UI | `[any->ui]`：投递到 UI task runner；Dart 就绪前暂存在 `RuntimeState::pending_live_ops` |
| 节点几何 `SkylineGetNodeRect` | JS 同步读 | UI 线程 `PublishNodeRects` 写入 `RuntimeState::rects`（`rect_mutex`） |
| 运行时事件（滚动/widget/JSON/HTTP/无障碍） | UI → JS | `RuntimeState` 里的原子 sink → addon 的 `ThreadsafeSink` → bootstrap 分发 |
| 帧 | raster → JS | present 回调写共享内存 → `ThreadsafeSink` 调 `onWindowRasterized` |
| 指针 `dispatchTouch` / `dispatchWheel` | JS → platform | `WindowBackend::DispatchPointer` → `PostPlatformTask` → `FlutterEngineSendPointerEvent`（逻辑像素 × dpr） |
| 键盘 | JS → UI | `skyline/keyboard` 平台消息 → `DispatchSkylineKeyEvent` |
| 资源/字体/HTTP 平台通道 | Dart ↔ 运行时 | `appservice_channel.cc` |

`runtime_api.h` 的每个函数都标注了 `[any]` 或 `[any->ui]`。跨线程状态只有
`RuntimeState`（`native/runtime/internal/skyline_runtime_state.hh`）：UI runner、
live 交接、媒体环境（视口、安全区）、sink、无障碍状态与节点矩形快照。其余回放状态
（`g_page`、节点表、图片/字体/动画）只属于 UI 线程，访问它们的函数以
`SKY_DCHECK_UI_THREAD()` 开头。core 不保存媒体环境：运行时用 `SharedMedia()` 取一份
副本，显式传给样式解析与布局。

## 4. 数据流

### 启动

1. DevTools `require('skyline.node')`：addon 用 `napi_run_script` 执行内嵌 bootstrap，
   注册 `SkylineShell` / `SkylineDebugInfo`，后续 `SkylineGlobal` 由 bootstrap 提供。
2. `createWindow` → `WindowBackend` 为该窗口启动 platform 线程与引擎，加载
   `bundle/`（release：AOT `libapp.so`；debug：JIT `kernel_blob.bin`），入口
   `devtools.dart` → `initSkylineForDevtools`。
3. 打过补丁的 `SkylineApplication` 以 `DynamicLibrary.open(skylineAddonPath)` 打开
   已加载的 `skyline.node`：它依赖的 `libflutter_engine.so` 导出全部 73 个 lookup
   符号（与官方 Windows/macOS 的做法一致），不再需要单独的 `libskyline.so`。

### 页面操作

```
appservice exparser（官方 JS）
  → bootstrap BridgePageContext 记录 createElement/appendChild/setStyle/... 操作
  → FramePump 的 liveFlush 任务（16ms）→ native.applyPageOps(windowId, json)
  → SkylineApplyLiveOps [any->ui]
  → OpsSession::ApplyBatch(ops)                              (UI 线程)
      core：DOM 操作 → CSS 级联 → 布局
      含 attach 的批次：整批应用后 BuildWidget → CreatePageRoute（package:skyline 回调），不再重建
      list/grid builder：SyncAppServiceBuilders 原地同步
      其余改动：ApplyTargetedUpdates（样式 diff → TargetedUpdate → updater）或重建
  → PublishNodeRects
```

录制夹具（`SKYLINE_APP_SERVICE_OPS`）的首批与 `updates` 各批走同一个
`OpsSession::ApplyBatch`，且不区分来源，因此测试回放与 DevTools 实时回放是同一条路径。

### 帧

```
raster 线程软件光栅化 → present 回调
  → BGRA→RGBA 写入调用方给的共享内存数据区
     （createWindow 第 6 个参数 ArrayBuffer，或第 9 个参数 16 字节 ptr+size 描述符）
  → ThreadsafeSink → bootstrap 的 frames 任务（8ms）→ onWindowRasterized
  → pageframe 经 sharedMemory.node 读帧
```

### 事件与输入

运行时在 UI 线程产生滚动、widget、JSON、HTTP、无障碍事件，经原子 sink 交给 addon，
再由 `ThreadsafeSink` 回到 JS 线程，bootstrap（`events.js`、`100-json-dispatch.js`、
`90-scroll.js` 等）分发给 DevTools 注册的回调。模拟器的触摸、滚轮与键盘见上表。

## 5. 原生运行时分层

`native/runtime/sources.txt` 是运行时源文件的唯一清单，CMake、
`patch-skyline-runtime.sh` 与 `tools/build-status.js` 都从它读取：

| 段 | 内容 | 编译到 |
| --- | --- | --- |
| `[common]` | ABI 入口 `skyline_runtime_stub.cc`、模块/FFI 导出头 | 独立 `libskyline.so` 与引擎 |
| `[core]` | `core/*`：字符串、属性、DOM、CSS（按属性族拆分）、样式表、文本、盒模型、布局（flex/inline/grid/positioned）、快照、DOM 操作 | `skyline_core` 静态库（不依赖 Dart）与引擎 |
| `[shared]` | `runtime_api.h`、`config`、`log` | 所有原生组件 |
| `[embedded]` | `appservice_*`、`session/ops_session.cc`、FFI 回调表 | 仅引擎（`SKYLINE_EMBEDDED=1`） |
| `[demo]` | `demo/*` 演示页 | 仅 debug 引擎（`SKYLINE_RUNTIME_DEMO=1`） |

层次自下而上：

1. **core**：纯 C++ 的 DOM、CSS 级联与布局。`skyline_core_tests`（doctest）与
   `skyline_layout_cli` 直接链接它，`npm run test:core` 无需引擎。文本宽度与行数
   由可替换的 `TextMeasurer` 给出，core 自带字形宽度表。
2. **session**：`OpsSession::ApplyBatch` 把一批 op 应用到 core，并决定 builder 同步、
   重建或增量更新。
3. **物化**（`appservice_*`）：把布局结果变成 `package:skyline` 的 widget 与 YGNode。

| 模块 | 职责 |
| --- | --- |
| `appservice_bridge` | live DevTools 桥接导出与 pending live ops |
| `appservice_ops` / `_ops_input` / `_ops_automation` | 按 op 族分发；合成输入状态；DevTools 自动化 |
| `appservice_page` | 页面路由物化与 live 批次 |
| `appservice_node` | DOM 入口与每节点的 Dart 句柄 |
| `appservice_layout` | 写 YGNode 缓冲；sliver 相对布局 |
| `appservice_text_metrics` | 给 core 安装 SkParagraph 文本测量（`TextMeasurer`），字体与绘制一致 |
| `appservice_widget` | `BuildWidget`：按元素种类的 `WidgetBuilder` 注册表 + `WidgetDecorator` 装饰表（视觉样式 → Hero → Snapshot → Semantics） |
| `appservice_widget_component` / `_scroll` / `_text` | native view、图片、list/grid builder、swiper、picker、selection；slivers 与滚动视图；文本与输入 |
| `appservice_update` / `_update_targeted` | 样式基线、重建与 transition；attach 后的细粒度更新 |
| `appservice_builder` | list/grid builder 增量物化 |
| `appservice_gesture` | 滚动、swiper、picker、refresher、intersection、selection 回调 |
| `appservice_image` | 图片解码、绘制、加载与取消 |
| `appservice_channel` | 资源、字体与 HTTP 平台通道 |
| `appservice_model` | 回放数据模型状态与图片缓存 |
| `appservice_support` | isolate scope 与 UI runner |

Dart 调用的 FFI 面（`package:skyline` 查找的 73 个导出与回调哈希）由
`tools/gen-ffi.js` 从 `spec/kernel-symbols.json` 生成到 `native/runtime/ffi/`；
addon 与宿主调用的 C ABI 只在 `native/include/skyline/runtime_api.h` 声明，
引擎导出列表由 `patch-skyline-runtime.sh` 从中生成。

## 6. addon（`native/src`）

- `main.cc`：`kBindings` 表把每个 `native.*` 方法映射到参数解析与实现；
  `napi_binding.{hh,cc}` 提供 `Args`、`Binding`、`Dispatch` 与 `ThreadsafeSink`。
- 引擎后端通过 `native/include/window_backend.hh` 的 `WindowBackend` 接入：
  找到引擎时是 `native/host/flutter_window_backend.cc`，否则 CMake 回退到
  `window_backend_stub.cc` 的 `StubWindowBackend`（无渲染，契约测试仍可运行）。
- `runtime_api.h` 以弱引用（`SKYLINE_RUNTIME_API_WEAK`）链接，引擎未嵌入运行时时
  这些函数为空，addon 照常加载。
- addon 日志写入 `SKYLINE_ADDON_LOG`（默认 `/tmp/skyline-addon.log`，1 MiB 轮转）。

### bootstrap

`entry.js` 是模板，CMake 与 `test/lib/bootstrap-source.js` 把 `parts.txt` 列出的
文件拼进去。每个编号部分是一个 `installXxx(ctx)` 安装函数，共享一个上下文：

| `ctx` 字段 | 来源 |
| --- | --- |
| `native` | addon 桥（`globalThis.__skylineNative`） |
| `state` | `state.js` 的 `createBootstrapState()`：所有可变状态 |
| `log` | `log.js`：分级日志与吞掉错误时的 `swallow` |
| `scheduler` | `frame-pump.js` 的 `createFramePump()`：帧补发、live flush、worklet mapper、动画帧与重试共用的按需调度器 |
| `events` | `events.js`：部分之间的生命周期事件 |
| `sdk` | `sdk-compat.js`：DevTools / 基础库私有字段与基础库版本探测 |
| `shell` | DevTools 通过 `set*Callback` 注册的回调 |
| `api` / `provide` | 安装函数之间互相调用的导出表 |

`shell-definitions.js` 是 `SkylineShell` 方法表、参数校验与错误消息的唯一来源，
`reference/skyline-node.js` 与 addon 共用（`test/shell-definitions.test.js` 校验）。
调试入口 `globalThis.__skylineDebug` 由 `debug.js` 提供。

## 7. 宿主

- `native/host/flutter_window_backend.cc`：addon 的引擎后端（见 §3）。
- `native/host/main.cc`：`skyline_host`，不依赖 GTK/EGL 的 headless 宿主，测试经
  `test/lib/host.js` 启动它回放夹具、注入指针/键盘/尺寸脚本并写出帧。
- `native/host/embedder/`：两个宿主共用的 `RunningEngine`、`PlatformLoop`、AOT
  查找、BGRA→RGBA 转换与语义树日志。
- 引擎缺失时 CMake 用 `unavailable_main.cc` 生成 exit-77 的 `skyline_host`，
  测试据此跳过（`SKYLINE_REQUIRE_ENGINE=1` 时改为失败）。

## 8. 帧协议

`native/include/skyline/frame_protocol.h`：共享内存文件为
`/dev/shm/skyline_<key>.dat`，布局如下（小端）：

```
u64 data_size (= 8 + 4 × frame_bytes) | i32 version = 1 | 4 字节填充 |
u32 frame_id | u32 frame_size | RGBA 像素
```

外层头与 key 校验由 `sharedMemory.node` 实现，与 Windows 的互通由 L3/L4 测试覆盖
（见 [contract.md](contract.md)）。Windows 原始帧是 BGRA，比较前交换 R/B。

## 9. 构建变体

| 产物 | 说明 |
| --- | --- |
| debug 引擎 `out/linux-<arch>-debug` | `--unoptimized --runtime-mode=debug`，JIT kernel，含 `[demo]` 演示页；软件光栅化约 25fps |
| release 引擎 `out/linux-<arch>-release` | `--runtime-mode=release`，配 AOT `libapp.so`；约 60fps，DevTools 默认部署它 |
| `native/build/` | `npm run native:build`，链接 `SKYLINE_ENGINE_ROOT`（默认 debug 引擎） |
| `native/build-release/` | `npm run native:build:release`，链接 release 引擎 |
| `native/build-asan/` | `npm run native:build:asan`，ASan + UBSan 插桩 CMake 目标（引擎不插桩），供 `npm run test:asan` |
| 独立 `native/build/libskyline.so` | 只含 `[common]` + `[shared]`，经 Dart API DL 做引导，供 `test:appservice` 经 `skyline_host` 使用；DevTools 不需要它 |

引擎内嵌运行时的源码指纹（`SkylineRuntimeBuildId`），`tools/build-status.js` 据此
判断引擎、kernel 与 AOT 是否过期；`skyline.node` 由 CMake 在构建目录写入的
`skyline-build.addon.json` 判断，见 [dev-workflow.md](dev-workflow.md)。
