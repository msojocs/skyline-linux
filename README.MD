# skyline-linux

把微信开发者工具内置的 Skyline 渲染模块（`skyline.node`）移植到 Linux，并提供可重复
执行的 Windows / Linux 行为一致性测试。

## 项目是什么

官方 `skyline.node` 不是轻量的 Node 原生模块，而是：

1. 一个 PE32+ x64 DLL（约 18 MB，638 个具名导出）；
2. 静态链接了微信定制的 Flutter Engine（Dart VM、Skia、Impeller 与
   `flutter/lib/ui/skyline_ext/*`）；
3. 静态链接了 Skyline 渲染运行时（`skyline/*`，1.4.21）；
4. 通过 Node-API 在宿主进程注册全局 `SkylineShell` / `SkylineDebugInfo`；
5. 经同目录的 `sharedMemory.node` 用共享内存交换帧。

定制引擎与 `skyline/*` 都未开源，本项目因此走 **原生引擎复刻** 路线：以公开
Flutter 3.35.3 引擎为底座，补上私有 `dart:ui` 兼容层，从官方 kernel 恢复
`package:skyline` 源码并重编译，按二进制与行为观测复刻 Skyline 运行时与 N-API 层；
同时以 Wine 中运行的官方 Windows 模块作为回归基准。论证见
[docs/feasibility.md](docs/feasibility.md)，组件与数据流见
[docs/architecture.md](docs/architecture.md)。

相关项目：

- [`msojocs/skyline-shared-memory`](https://github.com/msojocs/skyline-shared-memory)：
  Linux `sharedMemory.node` 的上游，已内置到 `native/shared-memory/`。
- [`msojocs/skyline-client-server`](https://github.com/msojocs/skyline-client-server)：
  Wine 服务端方案；本仓库的差分测试可作为它的回归基线。

## 当前能力与限制

- Linux 版 `skyline.node` 可部署到微信开发者工具，渲染 Skyline 页面：官方 appservice
  的节点操作流经嵌入式运行时做 CSS 级联与布局，再调用真实 `package:skyline` 回调
  物化；滚动、手势、swiper、list/grid builder、图片、文本输入、路由与手势返回、
  共享元素动画、Network 面板等可用。release 引擎 + AOT 约 60fps。
- 接口层与官方模块逐项对齐（全局对象、方法表、属性描述符、参数校验、错误消息），
  由差分测试持续校验。

| 层级 | 内容 | Windows 基准 |
| --- | --- | --- |
| L1 静态契约 | 模块导出、全局对象、方法表、属性描述符、arity | Wine + 官方 Electron |
| L2 参数校验 | 每个方法的参数数量/类型/越界错误、窗口生命周期 | Wine + 官方 Electron |
| L3 共享内存 | 外层头、key 校验、零初始化、跨进程可见性、代际替换 | Wine + 官方 `sharedMemory.node` |
| L4 帧协议 | 帧头、拷贝语义、跨平台读写互通 | Wine 写入 / Linux 读取 |
| L5 引擎渲染 | 夹具页面帧与官方 Windows 引擎逐像素比较 | Wine 中的官方渲染进程（dpr=2） |

限制：

- 支持 Linux x64 与 arm64；从源码构建引擎需要 20–30 GB 的 checkout。
- 运行时是复刻实现，CSS 与布局仍有缺口。逐夹具的像素结果（一致 / 容差内 /
  已知差异 / 不可比）与候选缺口见 [docs/conformance-gaps.md](docs/conformance-gaps.md)，
  待办见 [docs/roadmap.md](docs/roadmap.md)。
- `<texture>` 等 native view 在 Linux 上是占位 slot，没有真实原生内容。
- 共享内存 key 字符集比 Windows 更严格（防路径穿越）：测试按“安全 key 行为一致、
  危险 key 必须拒绝”判定。

## 快速开始

### 使用发布包

[Releases](https://github.com/msojocs/skyline-linux/releases) 中的
`skyline-linux-<版本>-linux-<arch>.tar.gz`（`<arch>` 为 `x64` 或 `arm64`，
`preview` 跟随 master）包含
`skyline.node`、`libflutter_engine.so`、`icudtl.dat`、`bundle/` 与
`sharedMemory.node`，布局与 `npm run devtools:stage` 写入开发者工具的文件相同。

### 从源码

```bash
# 不需要引擎：构建 N-API 模块并运行 L1–L4 与工具测试（引擎相关用例 skip）
npm run native:build
npm test
npm run test:native        # 用 native/build/skyline.node 对比官方契约
```

完整环境（工具链、引擎、kernel、AOT）的搭建步骤、改动后的重建矩阵与提交前检查见
[docs/dev-workflow.md](docs/dev-workflow.md)。准备好 release 引擎与 AOT 后部署到
开发者工具：

```bash
npm run build:status       # 确认产物没有过期
npm run devtools:stage     # 写入 ../wechat-web-devtools-linux（SKYLINE_DEVTOOLS_DIR）
../wechat-web-devtools-linux/bin/wechat-devtools
```

### 与官方 Windows 模块对比

需要 Wine 11 与官方 Windows Electron / DevTools 资源：

```bash
export SKYLINE_WIN_RESOURCES=/path/to/resources/app.asar.unpacked
export SKYLINE_WIN_ELECTRON=/path/to/electron.exe
npm run spec:record        # 录制 spec/skyline-node.win32.json

export SKYLINE_LINUX_SKYLINE_ADDON=native/build/skyline.node   # 可选，默认对比 reference/
npm run test:contract

npm run l5:windows -- --only <夹具>   # 采集官方引擎帧，见 dev-workflow.md §6
```

本机已有开发者工具时这些路径会自动发现（默认值见
[docs/dev-workflow.md](docs/dev-workflow.md) §6）。
测试从不联网，仓库不提交任何官方二进制；`spec/` 中的录制结果不含绝对路径。

`reference/skyline-node.js` 是不含引擎的可执行接口规范，与原生 addon 共用
`native/src/bootstrap/shell-definitions.js`，让 L1/L2 在没有引擎时也能运行。

## 文档索引

| 文档 | 内容 |
| --- | --- |
| [docs/architecture.md](docs/architecture.md) | 组件、数据流、线程与通道、运行时分层、帧协议 |
| [docs/dev-workflow.md](docs/dev-workflow.md) | 搭建、重建矩阵、`build:status`、测试、L5 比对、DevTools 调试、CI |
| [docs/env.md](docs/env.md) | 环境变量参考（`npm run env:doc` 生成） |
| [docs/roadmap.md](docs/roadmap.md) | 未完成的工作 |
| [docs/CHANGELOG.md](docs/CHANGELOG.md) | 按日期的进展记录 |
| [docs/conformance-gaps.md](docs/conformance-gaps.md) | 一致性缺口报告（`npm run gaps:update` 生成） |
| [docs/callback-coverage.md](docs/callback-coverage.md) | 运行时回调接线与探针状态 |
| [docs/contract.md](docs/contract.md) | `SkylineShell`、共享内存与帧协议契约 |
| [docs/engine-symbols.md](docs/engine-symbols.md) | 官方 kernel 符号清单（生成） |
| [docs/appservice-ops.md](docs/appservice-ops.md) | appservice 节点操作流的录制与回放 |
| [docs/feasibility.md](docs/feasibility.md) | 可行性分析与路线选择 |
| [docs/phase-3-dart-ui-compat.md](docs/phase-3-dart-ui-compat.md) | 私有 `dart:ui` 兼容层与 kernel 重编译 |
| [docs/native-roadmap.md](docs/native-roadmap.md) | 原生实现的分阶段计划（历史记录） |
| [docs/phase-3-tasks.md](docs/phase-3-tasks.md) | 阶段 3 任务清单（已冻结） |
| [docs/refactoring-plan.md](docs/refactoring-plan.md) | 重构的剩余任务 |
| [native/README.md](native/README.md) | N-API 模块的构建与结构 |
| [native/engine/README.md](native/engine/README.md) | 引擎版本固定、fetch/build/patch/stage 脚本 |
| [AGENT.MD](AGENT.MD) | 给代码助手的工作约定 |
