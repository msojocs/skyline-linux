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
- [x] **回放统一**：`BatchPolicy` 与 `BatchOrigin` 已删除，录制与实时批次的处理完全
      一致：
      - 所有批次都原地同步 list/grid builder（实时页面因此也走细粒度 builder 回调）；
      - 创建路由的批次不再更新页面：attach 在整批应用后才物化，路由已由最终的树构建，
        实时路径原先紧接着的一次结构重建是多余的；该批次只调度 animated style；
      - 录制首批的 attach 重试删除：物化失败的原因（缺根节点、缺回调、构建出错）在同一
        批次内不会变化，重试必然失败。
- [x] **sticky 子算法**：不需要单独拆出。core 中 sticky 与 relative 一样留在流内并
      作为绝对定位子节点的包含块（`layout_test.cc` 的 “sticky boxes stay in the flow”
      用例），没有自己的布局算法；吸顶偏移由 `appservice_widget_scroll.cc` 构建的
      StickySection / StickyHeader sliver 在滚动时计算，`IsScrollAnchored` 只在选择器
      查询与命中测试换算视口坐标时区分它。
- [x] **装饰链表驱动**：`appservice_widget.cc` 的 `kWidgetDecorators` 按由内到外的
      顺序列出（视觉样式 → Hero → Snapshot → Semantics），每项是“是否适用”谓词与包装
      函数；包装函数统一为 `(DomNode*, Dart_Handle, const RuntimeCallbacks&)`，
      `DecorateContent` 只遍历该表，与 `kWidgetBuilders` 对称。
- [x] **`SkylinePageConfig`**：`appservice_page.cc` 中每个路由的 `SkylinePageConfig`
      曾是函数内 `static`。Dart 的 `createPageRoute`（`ffi_registry.dart`）在调用期间
      把背景色与 `pageUrl` 复制成 Dart 值、不保留指针，所以并不是实际缺陷；改为每次
      调用的局部值，单独提交。

## 原生层

- [x] **ASan**：CMake 选项 `SKYLINE_SANITIZE`，`npm run native:build:asan` 以
      ASan + UBSan 构建到 `native/build-asan`；`npm run test:asan`（`tools/asan-tests.js`）
      经 `SKYLINE_TEST_NATIVE_BUILD` 把 core 单测、布局 CLI、ops 回放、addon 生命周期
      与契约测试指向该目录，`test/lib/host.js` 把宿主输出中的 sanitizer 报告判为失败。
      首次运行没有任何 ASan / UBSan 报告（core 单测在开启泄漏检测时同样干净）。
      覆盖范围：core 全部插桩；ops 回放只插桩宿主与 embedder，编进引擎的
      `appservice_*` 需要 ASan 引擎才能覆盖，没有做。三个依赖启动时序的 ops 用例
      因 ASan 宿主首帧约晚 0.5 s 而跳过。
- [x] **napi 返回值**：逐个审查了 `native/src` 的 napi 调用。
      - 补上检查：`Args::String` / `ToString` 第二次读取字符串、`createWindow` 参数的
        数字与布尔读取、`addIntersectionObserver` 的阈值数组长度。
      - 修正：bootstrap 脚本抛错时，删除 `globalThis.__skylineNative` 原先排在清除
        异常之前，必然失败；改为先取出异常再删除，删除失败记 warning。
      - 有意忽略并加注释的：`napi_unref_threadsafe_function` 只会因参数非法失败；
        `napi_release_threadsafe_function` 只在函数已关闭时失败，此时无需释放；
        `CallJs` 中回调抛出的异常保持 pending，由 Node 报告；`Dispatch` 与模块入口的
        `napi_throw_error` 是最后的出错路径。
      - `native/shared-memory` 用 node-addon-api 的 C++ 异常模式，每个调用都检查
        状态并抛出，不在审查范围内。

## Bootstrap

- [x] **类型检查**：不引入 `tsc`。`@ts-check` 需要 typescript devDependency 与整套
      JSDoc 类型，与“零 npm 依赖、测试离线运行”冲突。它能发现的主要错误由现有的
      静态分析覆盖：`test/source-manifest.test.js` 用 Node 内置的 acorn
      （`test/lib/bootstrap-analysis.js`）检查每个部分都能以严格模式编译、只声明顶层
      函数、`ctx` / `state` / `api` 成员都有定义、只读取已知全局量，且没有空 `catch`。
      `SkylineShell` 的参数与返回形状由 `shell-definitions.js` 与契约测试约束。

## CI

- [x] **Actions 固定到 commit**：`.github/workflows/release.yml` 中的 actions 固定到
      完整 commit，注释写明对应的版本 tag；`test/workflows.test.js` 拒绝未固定的
      `uses:`。

## 交付

- [ ] `refactor/stabilize` 尚未推送、未合入 master。master 的 CI 同样从
      `build-deps` 下载引擎与 AOT，而该 release 已按本分支（a573c3e，含 builder
      dispose 补丁与 Hero shuttle 布局）重新发布：合入前不要单独推送 master。之后
      若再改动运行时、dart:ui 或 app_compat，合入前需要按
      [dev-workflow.md](dev-workflow.md) §9 重新发布 `build-deps`。
