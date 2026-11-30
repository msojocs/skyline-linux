# 工作约定

给在本仓库工作的代码助手。项目结构与数据流见 [docs/architecture.md](docs/architecture.md)，
完整操作手册见 [docs/dev-workflow.md](docs/dev-workflow.md)。

## 基本约束

- 不引入 npm 依赖；测试不联网，仓库不提交官方二进制或从官方 kernel 恢复的源码
  （`native/engine/work/`）。
- 运行时源文件只在 `native/runtime/sources.txt` 登记；环境变量只在
  `tools/env-vars.json` 登记，改后运行 `npm run env:doc`。
- `SkylineShell` 的方法表、参数校验与错误消息只在
  `native/src/bootstrap/shell-definitions.js` 修改。
- 测试数量只以命令输出与 CI 摘要为准，不写进文档。
- 提交信息用中文，前缀为模块名：`runtime: …`、`devtools: …`、`tools: …`、
  `test: …`、`docs: …`、`ci: …`、`engine: …`。

## 改了什么就重建什么

| 修改内容 | 重建 |
| --- | --- |
| `native/runtime/**`、`native/common/*`、`native/include/skyline/*` | `npm run runtime:embed`（debug 与 `-- --runtime-mode release`）→ `npm run native:build` / `native:build:release` |
| `native/engine/patches/*`、`dart_ui_compat/*` | `npm run ui:patch` → `npm run kernel:skyline` → `npm run runtime:embed`（两种模式）→ `npm run native:build*` → `npm run devtools:aot` |
| `native/engine/app_compat/*.patch` | `npm run kernel:skyline` → `npm run devtools:aot` |
| `native/src/**`、`native/host/**` | `npm run native:build` / `native:build:release` |
| `tools/env-vars.json` | `npm run env:doc` → 按第一行重建 |
| `spec/kernel-symbols.json`、`native/runtime/ffi/overrides.json` | `npm run ffi:gen` → 按第一行重建 |

需要部署到开发者工具时最后执行 `npm run devtools:stage`。不确定时运行
`npm run build:status`，它列出过期的步骤与重建命令；完整矩阵见 dev-workflow.md §2。

## 提交前

1. `npm run build:status`：没有过期步骤。
2. `npm test` 全部通过；改动 `native/runtime/core`、CSS 或布局时加跑
   `npm run test:core`。
3. 改动 CSS、布局、绘制或夹具时：`npm run gaps:check`；结果有意变化时
   `npm run gaps:update` 并一起提交 `docs/conformance-gaps.md`。
4. 布局有意变化时：`npm run golden:update -- --only <夹具>` 并检查 golden 的 diff。
5. 改动 bootstrap、addon 或运行时桥接时：`npm run devtools:stage` 后在开发者工具中
   手工验证。

## 问题排查规范

1. 渲染问题以官方 Windows 引擎的帧为准，逐像素比对：
   - 采集官方帧：`npm run l5:windows -- --only <夹具>`（夹具名不含 `.ops.json`，
     需要 Wine 11 与官方 Windows Electron/资源）；
   - 只与已提交的 Windows 基线比较：`npm run test:l5:windows -- --only <夹具>`；
   - 失败时期望/实际/差异 PNG 在 `test/results/l5/`，布局 golden 的差异在
     `test/results/layout/`。
2. 新夹具放在 `test/fixtures/<名称>.ops.json`，在 `tools/l5-baseline.js` 中归入
   `FIXTURES` 或 `EXCLUDED_FIXTURES`（注明原因）。
3. 日志：原生组件默认只输出 warning 及以上，`SKYLINE_LOG_LEVEL=debug` 放宽；
   `SKYLINE_APP_SERVICE_DEBUG=1` 打开 appservice 回放日志；addon 日志在
   `SKYLINE_ADDON_LOG`（默认 `/tmp/skyline-addon.log`）；ops 测试用
   `runOps(path, { debugLogs: true })`。
4. 在真实开发者工具中调试：以 `--remote-debugging-port=9222` 启动并经 CDP 检查各
   上下文，步骤见 dev-workflow.md §7。
