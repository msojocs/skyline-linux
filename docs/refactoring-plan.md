# 重构方案：剩余任务

P0–P6 已于 2026-11-27 至 2026-11-30 在分支 `refactor/stabilize` 上完成。原方案与各阶段
的状态记录不再保留在本文，需要时从 git 历史查看
（`git show 30fb087:docs/refactoring-plan.md`）。本文只跟踪仍未完成或做了调整的条目，
完成的条目移入 [CHANGELOG.md](CHANGELOG.md) 并在这里勾选。

## 运行时

- [x] **全局状态收敛**：视口、安全区与 `prefers-color-scheme` 组成值类型
      `MediaEnvironment`（`core/environment.hh`），由 `RuntimeState::media` 持有；core
      不再保存全局量，`ParseStyleSheet` / `ResolveStyles` / `ApplyDeclarations` /
      `ApplyDomOperation` / `LayoutNode` 显式接收它，单测与 `skyline_layout_cli` 各自构造。
      无障碍状态同样移入 `RuntimeState`。`g_page` 与节点表只属于 UI 线程，按
      `RuntimeState` 的约定不搬入；它在每个进程只创建一次（启动回放或首个实时批次），
      不存在重复分配。
- [ ] **回放统一**：录制回放与实时回放已合并为 `OpsSession::ApplyBatch`，但
      `session/ops_session.cc` 的 `BatchPolicy` 仍保留 3 处来源差异：只有录制 updates
      批次同步 builder；只有实时批次在创建路由后更新页面；只有录制首批在 attach 失败
      时重试物化。
- [ ] **sticky 子算法**：sticky 仍在流布局中处理，没有和 flex / inline / grid /
      positioned 一样的独立子算法。
- [ ] **装饰链表驱动**：装饰链是函数 `DecorateContent`（`appservice_widget.cc`，
      WrapVisualStyle → Hero → Snapshot → Semantics），没有做成表。
- [x] **`SkylinePageConfig`**：`appservice_page.cc` 中每个路由的 `SkylinePageConfig`
      曾是函数内 `static`。Dart 的 `createPageRoute`（`ffi_registry.dart`）在调用期间
      把背景色与 `pageUrl` 复制成 Dart 值、不保留指针，所以并不是实际缺陷；改为每次
      调用的局部值，单独提交。

## 原生层

- [ ] **ASan**：没有用 ASan 运行过 ops 测试。引擎本身没有插桩，只能覆盖宿主与
      addon 代码。
- [ ] **napi 返回值**：addon 中 napi 调用的返回值只在 helper 中统一检查，没有逐个
      调用审查。

## Bootstrap

- [ ] **类型检查**：`@ts-check` / `tsc` 需要 typescript devDependency，与“零 npm
      依赖、测试离线运行”冲突，P5 主动放弃。

## CI

- [x] **Actions 固定到 commit**：`.github/workflows/release.yml` 中的 actions 固定到
      完整 commit，注释写明对应的版本 tag；`test/workflows.test.js` 拒绝未固定的
      `uses:`。

## 交付

- [ ] `refactor/stabilize` 尚未推送、未合入 master。master 的 CI 同样从
      `build-deps` 下载引擎与 AOT，而该 release 已按本分支重新发布：合入前不要单独
      推送 master。运行时源码再有变化时，合入前需要按
      [dev-workflow.md](dev-workflow.md) §9 重新发布 `build-deps`。
