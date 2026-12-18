# Skyline Node 模块（`native/`）

本目录实现 `skyline.node` 的 **Native N-API API 层**：

- 在模块加载时注册全局 `SkylineShell` / `SkylineDebugInfo`，方法顺序、属性描述符、
  参数校验与错误消息与官方 Windows 模块一致；
- bootstrap 通过 `__skylineNative` 原生对象调用原生侧：`src/main.cc` 的
  `kBindings` 表登记每个方法的名字、最少参数个数与缺参时的错误消息，参数解码、
  错误转换和 threadsafe function 的生命周期由 `src/napi_binding.hh` 统一处理；
- 窗口生命周期、输入与出帧经 `skyline::WindowBackend`（`include/window_backend.hh`），
  页面操作、查询、sink 与自动化直接调用嵌入式运行时的 C ABI
  （`include/skyline/runtime_api.h`）；
- 引擎后端：`native/build/skyline.node` 在固定引擎已构建时链接
  `libflutter_engine.so`（`SKYLINE_HAVE_ENGINE`），`createWindow` 为每个窗口启动
  独立 platform thread；未构建引擎时回退到 `StubWindowBackend`，契约测试不受影响。

## 引擎后端

`native/host/flutter_window_backend.cc` 实现 `skyline::WindowBackend`：

- `createWindow` 解析 `bundle_path`（`flutter_assets/kernel_blob.bin` 或直接指向
  assets 目录）与 `icudtl.dat`（bundle、`SKYLINE_ICU`、引擎 stage 默认路径），
  校验 width/height/dpr，然后启动 thread 执行 `FlutterEngineRun` + implicit view
  metrics；启动失败同步抛错。
- 出帧：`surface_present_callback` 把 BGRA 转成 RGBA，写入调用方数据区
  （6 号参数 ArrayBuffer/typed array，或 9 号参数 16 字节 `ptr+size` 描述符）的
  8 字节帧头之后，再通过 N-API threadsafe function 调用
  `onWindowRasterized(windowId, cb)`。首帧早于回调注册时会补发一次通知。
- AOT：`kernel_blob.bin` 缺失时自动查找 `libapp.so` 并走
  `FlutterEngineCreateAOTData` + `FlutterProjectArgs.aot_data`；两者都存在时用
  `SKYLINE_AOT_LIBRARY` 强制 AOT。release 引擎与 `npm run app:aot` 的验证见
  [engine/README.md](engine/README.md)。
- 多窗口：每个 window 独立引擎实例与 platform thread；`destroyWindow` 停止并
  join 线程，之后可重新创建同 id 窗口。
- 诊断：`window <id> ready` / `first frame WxH` / `destroy window` /
  `window <id> stopped` 输出到 stderr；宽度/高度/dpr 非法或 bundle 缺 kernel
  时 `createWindow` 同步抛错；引擎启动有 15 s 超时。
- 引擎启动与关闭、platform 线程循环（vsync baton、platform task、无障碍请求、
  `FlushPendingTasks`）、BGRA→RGBA 拷贝、帧头发布、语义树日志与 AOT 资源查找在
  `native/host/embedder/` 中实现，独立 `skyline_host` 共用同一份代码。
- 日志与配置：runtime、skyline.node、两个宿主与 sharedMemory.node 共用
  `include/skyline/log.h`（`SKY_LOG(level, category, fmt, ...)`，默认只输出
  warning 及以上，`SKYLINE_LOG_LEVEL` 调整）与 `include/skyline/config.h`
  （环境变量在 `tools/env-vars.json` 登记，参考见 `docs/env.md`）。skyline.node
  另把 info 及以上写入 `SKYLINE_ADDON_LOG`（默认 `/tmp/skyline-addon.log`，
  超过 1 MiB 轮转）。
- CMake 把 `rpath` 设为 `SKYLINE_ENGINE_ROOT`（`npm run native:build` 默认用
  `native/engine/out/linux-<arch>-debug`，`npm run native:build:release` 用
  `out/linux-<arch>-release`，`<arch>` 为主机架构 x64 或 arm64）；引擎缺失时仍生成
  StubWindowBackend 版本。
- `createWindow` 运行 bundle 的默认 `main`（官方契约没有 entrypoint 参数）；需要
  `--entrypoint-arg` 的 appservice 调试路径仍使用独立 `skyline_host`。

验证：`npm run test:host-engine`（单窗口出帧、窗口重建、双窗口、dpr=2 物理像素、
缺失 kernel）。

## 构建

```bash
npm run native:build           # native/build/：skyline.node、sharedMemory.node、skyline_host 等
npm run native:build:release   # native/build-release/：链接 release 引擎
```

各目录改动后需要重建什么见 [../docs/dev-workflow.md](../docs/dev-workflow.md) §2，
组件关系见 [../docs/architecture.md](../docs/architecture.md)。

## 验证

```bash
SKYLINE_LINUX_SKYLINE_ADDON=native/build/skyline.node npm run test:contract
```

契约用例（L1/L2）应与 `reference/skyline-node.js` 完全一致。

## Linux Flutter Engine 与 headless 宿主

- `engine/` 固定 Flutter 3.35.3 公开引擎（`REVISION`、`ARTIFACTS.json`）并提供
  fetch/build 脚本；详见 [engine/README.md](engine/README.md)。
- `host/` 是 headless embedder：软件渲染一帧，写入
  `/dev/shm/skyline_<key>.dat`（16 字节外层头 + 8 字节帧头 + RGBA）。
- 引擎未构建时，CMake 仍会生成一个返回 77 的 `skyline_host` stub，
  `npm run native:build` 不受影响。

```bash
npm run toolchain:fetch   # Dart SDK + patched SDK + icudtl.dat (~250 MB)
npm run app:build         # apps/empty-page -> kernel_blob.bin
npm run engine:fetch      # 20-30 GB gclient checkout
npm run engine:build      # libflutter_engine.so + header
npm run native:build      # 用真实 host / N-API 后端替换 stub
npm run test:engine       # 校验一帧共享内存
npm run test:engine:resize  # --resize-script 更新 view metrics 后的帧尺寸
npm run test:host-engine  # skyline.node createWindow -> 共享内存帧 -> onWindowRasterized
npm run test:host-engine:aot  # release skyline.node 在 AOT-only bundle 上 createWindow
npm run test:shm-frame    # 与内置 sharedMemory setMemory/getMemory 的帧桥接
npm run test:shared-memory  # 内置 native/shared-memory 的 API 回归
```

符号清单：`npm run spec:symbols`（`tools/extract-kernel-symbols.js --write`），产物为
`spec/kernel-symbols.json` 与 `docs/engine-symbols.md`。

