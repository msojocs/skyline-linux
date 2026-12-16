# 变更记录

按日期记录项目进展；每天的提交细节见 `git log`。测试数量以 CI 摘要与本地运行输出
为准，这里不记录。重构的剩余任务见
[refactoring-plan.md](refactoring-plan.md)，阶段 3 的逐项记录见
[phase-3-tasks.md](phase-3-tasks.md)（已冻结），待办见 [roadmap.md](roadmap.md)。

## 2026-12-15

- 新增 Linux arm64 支持：引擎目录、工具链产物、CMake 默认引擎路径、Release 归档
  与构建脚本统一按主机架构命名为 `linux-<arch>`（`x64` / `arm64`），JS 工具与测试
  通过 `tools/lib/arch.js` 取得同一架构标签。
- `ARTIFACTS.json` 补充 arm64 Dart SDK、`artifacts.zip` 与 gtk debug 参考包，
  `fetch-toolchain.sh` 按主机架构筛选下载项。
- CI 改为 x64（`ubuntu-latest`）与 arm64（`ubuntu-24.04-arm`）矩阵构建，各架构分别
  下载 `skyline-linux-deps-linux-<arch>.tar.gz` 并产出
  `skyline-linux-<label>-linux-<arch>.tar.gz`，由单独的 publish 任务统一发布；
  arm64 的 build-deps 尚未发布时该架构任务告警跳过，不影响 x64 发布。
- 构建脚本支持在 x64 主机上交叉编译 arm64（`SKYLINE_TARGET_ARCH=arm64`）：release
  引擎用 checkout 自带的 arm64 sysroot 构建，AOT 由宿主上运行的 arm64 `gen_snapshot`
  生成，Dart 工具链与 patched SDK 沿用本机；`build:status` 增加引擎与 `libapp.so`
  的 ELF 架构检查。
- 以此发布 `skyline-linux-deps-linux-arm64.tar.gz`（sha256 `bbc93fd2…`，与 x64 的
  deps 指纹相同）；qemu-aarch64 下 arm64 引擎 + AOT 的 stripes 页面像素与 x64 一致，
  CI 的 arm64 任务（`ubuntu-24.04-arm`）不再跳过，测试与打包均通过。

## 2026-12-01

- 实时页面的 `<list-builder>` / `<grid-builder>` 不再为空：`BridgeElement` 补上
  `onBuildChild` / `onDisposeChild`，运行时对节点表里还没有的 item 发
  `builderBuildChild` 请求，JS 创建 item 的批次由 builder 原地 mount；dispose 发
  `builderDisposeChild`。
- 非自定义路由的转场改为 400 ms 默认值（原先传 0）：navigateTo / navigateBack 有
  转场动画与 Hero 飞行。
- 只触及未显示树的 DOM op 不再刷新当前页：navigateTo 前构建下一页、navigateBack
  后释放旧页节点的批次不再整页重建；被覆盖的页面在揭开后的下一个批次重建一次。
- 布局用 SkParagraph 测量文本，字体与绘制一致（28px 的 “Hero” 不再测量为单行、
  绘制成两行）；`@font-face` 加载后原地重新布局整页。`SKYLINE_TEXT_METRICS=glyph`
  保留字形宽度表，layout golden 用它。L5 基线中只有 Linux 专属的
  `inline-bold-price` 帧变化。
- 按以上修复重新发布 `build-deps`，并在干净 worktree 中按 CI 的方式校验。
- 真实 DevTools 复测：list-builder / grid-builder 首屏按需请求并 mount，滚动后请求
  视口外的 item；navigateTo / navigateBack 各约 400 ms 转场，Hero 沿路径飞行；
  目标页 28px 的 “Hero” 单行绘制；navigateBack 揭开的页面只重建一次，旧页的拆除
  批次不触发重建。复测中发现的两个问题记入 [roadmap.md](roadmap.md)。
- 页面重建不再误删新 builder 的 item：重建时旧 builder 随滚动视图子树拆除，其 item
  卸载回调带着与新 builder 相同的 `ptr`。app_compat 补丁
  `builder-dispose.patch` 让 builder 自身已 deactivate 时不再上报 item dispose，
  只保留滑出缓存区的 sliver GC。
- Hero 飞行中 shuttle 随插值 rect 缩放：share-element 的子节点改为根 YGNode，
  `YogaCalculateLayout` 对实时页面在 shuttle 尺寸下重新布局 share-element 子树并
  写入布局缓冲（DOM 几何保持页面布局），落地后写回页面布局。固定尺寸内容保持尺寸，
  百分比内容随 shuttle 伸缩。
- 按以上两项修复再次重新发布 `build-deps`，同样在干净 worktree 中按 CI 的方式校验。
- 真实 DevTools 复测两项修复：
  - 百分比内容的 Hero 在 push 时逐帧从 80×80 长到 240×240，pop 时缩回；
  - navigateBack 揭开页面后，builder 不再上报 item dispose 或重新请求 item，列表
    与网格完整；
  - 滚动时滑出缓存区的 item 仍正常回收；
  - 卡片转场的 shuttle 内容在飞行帧中布局正确。
- 重构分支 `refactor/stabilize` 快进合入 master 并推送，master 的 CI 通过。
- L5 补齐静态对比：
  - `inline-text-wrap` / `scroll-static` / `transform` 补录 Windows 帧，均逐像素一致；
  - Windows 捕获的 `loadResourceAsync` 与 Linux 的 `SKYLINE_RESOURCE_ROOT` 都从
    `l5ResourceRoot()` 提供相对路径资源，`image` 进入对比；
  - `font` 移入排除列表：`@font-face` 字节不是字体，两侧回退到 generic
    sans-serif 后解析为不同的宿主字体。
- 新增按 SDK 节点形态编写的内置组件夹具：`picker-view`、`input-placeholder`
  （`wx-x` 宿主 + `native-input` 子节点）、`sticky-section`（scrollTop 120 时
  header 吸顶并被下一节顶出）与 `share-element`。后两者逐像素一致，前两者记为已知
  差异，见 [roadmap.md](roadmap.md)。
- 3.16+ 基础库的 `<picker-view-column>` 是 JS 内置组件，`attached` 中调用
  `$$.onStartEvent` 等方法，缺失时抛错，列收不到选中行与 indicator 高度。
  `BridgeElement` 补上 `onStartEvent` / `onEndEvent` / `setCurrent` /
  `setIndicatorStyle` / `setImmediateChangeChanged`；原生列事件交给这些回调，
  不再另外向 picker-view 合成一次事件；pickstart / pickend 不再把列的 `value`
  覆盖为 0。
- picker-view 与官方引擎一致（L5 `picker-view` 由 3.8% 降到 0.43%，残差为 indicator
  带边缘的抗锯齿）：
  - 行保持 CSS 高度，在 itemExtent 槽内顶部对齐并向下溢出；auto / 百分比高度仍按
    indicator 高度解析。app_compat 补丁 `picker-overflow.patch` 用槽高的
    `OverflowBox` 包住每一行，debug 引擎不再因 ListWheel 的紧约束断言而只绘制首行；
  - 未设置 indicator 时默认 34px（原先 50px）；
  - 列构建之后再设置或移除 `indicator-height`（`attached` 之后的
    `setIndicatorStyle`）会重建该列，原先保持旧的槽高；
  - `layout-cli.test.js` 不再把该夹具列入 `MATERIALIZED`。
- 按 picker-view 行高修复重新发布 `build-deps`。
- 真实 DevTools 实测 picker-view 发现并修复：
  - 宿主不下发 wxlib 基础样式 `WASkylineStyle`，各列按内容高度纵向堆叠、滚轮画到
    picker 框外。`stylesheet.cc` 内置从基础库 3.16.2 转录的 picker-view /
    picker-view-column 规则，按用户代理来源在页面规则之前层叠；
  - `<scroll-view type="list">` 子项里的 picker 在 setData 原地重排后大多数行消失：
    sliver 根按节点表的任意顺序恢复，外层子项的布局改写了内层行的缓冲。现按深度
    由外到内恢复，行恢复时重新按槽高测量；
  - 行的左右 margin 收窄行宽、margin-top 在槽内下移该行，与官方一致；
  - `indicator-style` 的 border 与 background 生效：默认上下各一条 0.1px 黑色实线，
    `border` / `border-<side>` 简写与长写法、`none`、dashed / dotted 与官方
    一致，background 画在选中行之上；`setIndicatorStyle` 的完整字符串记为
    `indicator-style` 属性，变化时重建该列；
  - 列自身的 CSS background / border 画满整列（原先只当作 indicator 背景）；
  - border 简写与 `border-color` 中带空格的 `rgba(...)` 不再被拆开。

  L5 `picker-view` 比例不变（0.43%），残差改为默认 0.1px 线的抗锯齿：官方约 12%
  黑、跨一到两行，Linux Skia 单行 25%。复测：默认指示线可见；切换到 60px 红边
  半透明背景的 indicator 后列重建、再切回默认；编程式设值后 setData 重排，行仍在
  槽内；带 margin 的行收窄；触摸拖动触发 bindchange。
- `build:status` 新增 `addon-debug` / `addon-release`：CMake 每次构建 `native/build*`
  后写入 `skyline-build.addon.json`，记录 `native/src`（含 bootstrap）、`host`、
  `common`、`include` 与 `CMakeLists.txt` 的指纹。`devtools:stage` 同时检查对应
  模式的 addon，只改 bootstrap 而没有重建 `skyline.node` 时拒绝部署（实测中曾因此
  部署了旧的 bootstrap）。
- 按 picker-view 实测修复重新发布 `build-deps`，在干净 worktree 中按 CI 的方式
  校验（含打包步骤新增的 addon 检查）。

## 2026-11-30

- 重构方案 P4（运行时内部结构）：
  - 由 kernel 清单生成 FFI 回调表与导出签名检查；
  - CSS 枚举改为 `enum class`，属性名在入口统一规范化；
  - `OpsSession::ApplyBatch` 合并录制回放与实时回放；
  - `AppNode` 改名 `DomNode`，Dart 句柄与图片/输入/builder 状态移入旁路表；
  - 抽出 `runtime/core` 静态库，补 doctest 单测与 `skyline_layout_cli`；
  - `ApplyDeclaration` 按属性名查表，CSS 按属性族拆文件；布局按 flex/inline/grid/positioned 拆分；
  - `BuildWidget` 拆为 `WidgetBuilder` 注册表与装饰链；`ApplyTargetedUpdates` 拆为样式 diff → 变更集 → updater；
  - 演示页移入 `runtime/demo`，只编入 debug 引擎；
  - 嵌套 `@media` / `@supports` 保留样式作用域。
- 重构方案 P5（bootstrap）：
  - 各部分改为 `installXxx(ctx)` 安装函数，状态集中到 `createBootstrapState`；
  - 统一 `FramePump` 调度帧补发、live flush、动画与 worklet mapper；
  - `sdk-compat` 集中管理 SDK 私有字段与基础库版本探测；
  - `shell-definitions.js` 成为 `SkylineShell` 契约的单一来源。
- 缺口报告 `docs/conformance-gaps.md` 入库并进入 CI（D5）。
- 重构方案 P6：新增 [architecture.md](architecture.md)、[dev-workflow.md](dev-workflow.md)、
  [roadmap.md](roadmap.md) 与本文件，README 精简为入口页。
- 按本分支重新发布 `build-deps`（附 `.sha256` 与构建 stamp）。
- 真实 DevTools 冒烟验证 P3–P5：app-bar、卡片转场、tab 指示条、通讯录示例的滚动、
  手势返回、Hero、swiper、sticky、A-Z 与 Network 面板正常；`sdk-compat` 能从
  render frame 读到 `__libVersionInfo__`，基础库 3.16.2 / 3.17.6 / 3.18.1 的钩子
  齐全，加入已验证列表。
- 重构方案改为剩余任务清单；CI 的 actions 固定到 commit。
- 路由的 `SkylinePageConfig` 改为每次调用的局部值（Dart 同步复制，原先的 `static`
  不会被旧路由读到）。
- 视口、安全区与配色偏好合并为 `MediaEnvironment`，由 `RuntimeState` 持有并显式传给
  core 的样式解析与布局；无障碍状态移入 `RuntimeState`。
- 录制与实时批次统一处理，删除 `BatchPolicy`：所有批次原地同步 list/grid builder；
  创建路由的批次不再紧接着重建页面（实时导航少一次整页重建）；删除必然失败的
  attach 重试。
- 关闭重构清单的 sticky 子算法一项：core 中 sticky 按流内盒子布局，吸顶偏移由
  sticky sliver 计算，没有可拆出的算法。
- widget 装饰链改为 `kWidgetDecorators` 表，包装函数签名统一，回调从传入的
  `RuntimeCallbacks` 读取。
- addon 的 napi 返回值逐个审查：补齐字符串、`createWindow` 参数与阈值数组读取的
  检查；bootstrap 失败时先清除异常再删除 `__skylineNative`（原先必然删除失败）。
- ASan + UBSan 构建（`npm run native:build:asan`）与 `npm run test:asan`：core 单测、
  布局 CLI、ops 回放、addon 生命周期与契约测试均无 sanitizer 报告；引擎内的运行时
  不在插桩范围内。
- 关闭 bootstrap 类型检查一项：不引入 `tsc`，由 acorn 静态分析（未定义的
  `ctx` / `state` / `api` 成员与全局量）和契约测试覆盖。
- 在回放统一与装饰表之后再次按本分支重新发布 `build-deps`，并在干净 worktree 中按
  CI 的方式校验（`build:status`、release 构建、AOT 冒烟测试）。
- 真实 DevTools 复测：通讯录的首个路由批次、滚动、sticky 与 A-Z；卡片转场 grid-view
  的实时插入与修改、自定义路由与手势返回中的 Hero；navigateTo / navigateBack；
  snapshot 节点截图在实时更新后重新截图得到新内容。创建路由的批次之后不再有整页
  重建，运行时日志没有错误。

## 2026-11-28

- 重构方案 P3（原生层）：
  - 表驱动 N-API 绑定，TSFN 改用 `ThreadsafeSink`，`Engine` 改名 `WindowBackend`；
  - 两个宿主共用 `embedder` 层，帧协议常量收拢到 `frame_protocol.h`；
  - 环境变量注册表 `tools/env-vars.json`，原生组件统一经 `skyline::config` 读取；
  - 分级日志 `SKY_LOG`，默认只输出 warning 及以上；
  - 跨线程状态收拢到 `RuntimeState`，UI 线程函数加 `SKY_DCHECK_UI_THREAD`。
- CI 的契约测试改用链接了引擎的 release `skyline.node`。

## 2026-11-27

- 重构方案 P0–P2：
  - 构建脚本不再静默成功；`app_compat` 改为 unified diff 补丁；
  - 构建输入指纹与 `build:status`，拒绝过期的引擎 / kernel / AOT；
  - 统一 DevTools 目录与版本固定；
  - 统一宿主测试 harness，ops 测试按领域拆分；
  - 运行时输出结构化布局快照，夹具记录 layout golden；
  - 合并 Wine 宿主（`tools/win-host/`），Windows L5 基线改为逐夹具 PNG；
  - CI 用预编译 release 引擎真实运行 AOT 冒烟测试；
  - 运行时对外 C ABI 收拢到 `skyline/runtime_api.h`。
- L5 校验夹具目录、夹具列表与两份基线一致。

## 2026-11-26

- DevTools 版本的 `package:skyline` 在 Linux 上直接打开已加载的 `skyline.node`
  （引擎依赖导出全部 Skyline 符号），部署不再需要 `libskyline.so`。

## 2026-11-25

- 绝对定位 margin、text padding、app-bar 叠加与样式作用域、`defaultContentBox`、
  项目本地图片、flex 默认 shrink 与交叉轴尺寸、滚动范围与 app-bar 命中。
- 共享内存模块内置到 `native/shared-memory/`，移除 vcpkg 依赖。
- CI：master 推送发布滚动 `preview`，`v*` tag 发布 release；使用 `build-deps`
  中预编译的引擎与 AOT 构建完整发布包。
- 兼容 `app.asar.unpacked` 与解包后的 DevTools 布局。

## 2026-11-24

- 运行时回放拆成 `appservice_*` 模块；引擎 `dart:ui` 兼容层改为 diff 补丁。
- 提取 wxlib 基础样式并固定 vendor 版本（`npm run wxlib:style`）。
- scroll-view 自定义 refresher、二楼刷新、`scroll-into-view` 与 `scrollIntoView` 参数。
- 分类页 swiper、横向列表、tab 指示条与头像圆角；CSS transform transition 在文本上逐帧呈现。

## 2026-11-23

- 彩色 emoji 作为主字体、行内文本空白折叠、文字底部裁切与容器 `text-overflow`。
- share-element 共享元素 Hero 飞行动画；native-view 手势代理接口。
- swiper 指示点位置、横滑不再冒泡触发路由返回、滑动返回时下层页面空白。
- 拆分 bootstrap 与运行时内部头文件。

## 2026-11-22

- DevTools 默认部署 release 引擎并补齐帧泵，滚动从约 25fps 提升到约 60fps。
- Windows engine-context oracle 与缺口报告；L5 特征探针（aspect-ratio、
  vertical-align、text-overflow、white-space、map）及对应修复。
- D3 `pointer-events` 与回调覆盖矩阵；D7 滚动事件回调；D8 原生
  Swiper/PickerView/Input 编程式 API；D9 IntersectionObserver/Selection/Refresher/
  返回拦截；D10 无障碍语义树与 DevTools 自动化快照。
- Skyline 网络请求显示在 Network 面板；自定义路由手势返回；grid-view 瀑布流。
- 启用 fontconfig 修复 emoji；worklet mapper 与 derived 共享值修复。

## 2026-11-21

- `radial-gradient` / `conic-gradient`、显式 `background-size`、`transform-origin`
  的 z 分量、内存 pending 字体与 `font-family`。
- 接入微信开发者工具：Linux `skyline.node` 出帧、WXSS 回放与整页渲染、
  Flutter 指针事件（触摸/滚轮）、A-Z 选择器、首次 appLaunch 路由、
  `workletUIModule` 全局、相册示例。

## 2026-11-20

- 路由栈回放、键盘输入、图片 `objectFit` / 网络图片、builder 增量 mount。
- N-API 引擎后端（每窗口独立 platform 线程、共享内存出帧、`onWindowRasterized`）、
  release 引擎与 AOT（`FlutterEngineCreateAOTData`）。
- CSS `transition` 与 `addAnimatedStyle` 时间线、`position: fixed`、3D/skew/perspective
  transform、图片 `repeat`/`background-image`/SVG/缓存与取消、输入法选区与组合输入、
  CJK 字体回退、L5 Linux 基线 harness。
- `transform-origin`、圆角与 gradient 增量更新、fixed 提升到页面根连接器、录制器
  worklet 采样；`flex-wrap`/`align-self`/`order`/按轴 gap、`flex-basis`/`flex-shrink`、
  逐边 border、`overflow: hidden`、`background-position`/`object-position`、
  `box-sizing: content-box`、百分比 padding/margin、`position: sticky`。
- 官方 Windows 引擎 L5 真实采集（Wine 渲染进程，dpr=2）与逐像素比较。
- 私有 `dart:ui` 文本编码标志（`backgroundUseLineMetrics`/`useCoreTextWordBreak`）
  在 SkParagraph 中落地；native view 通道（`<texture>` → `NewTexture`，
  `HandleNativeViewPointerEvent`）。

## 2026-11-19

- 可行性结论：官方 `skyline.node` 静态链接定制 Flutter Engine 与 Skyline 运行时
  1.4.21，均未开源；选择“原生引擎复刻”路线。
- 阶段 1：L1–L4 契约/共享内存/帧协议测试，`reference/skyline-node.js` 可执行规范，
  Native N-API API 层。
- 阶段 2：固定 Flutter 3.35.3 公开引擎，生成 kernel 符号清单（73 个 FFI lookup、
  375 个回调、275 个引擎 native 符号）；debug 引擎构建（357 MB
  `libflutter_engine.so`），headless host 跑通“空页面 → 一帧共享内存”。
- 阶段 3 起步：从官方 kernel 恢复 `package:skyline` 源码（1951 个文件），补私有
  `dart:ui` 兼容层并用公开 SDK 重编译（kernel 80.8 MB，SDK hash `a29e08c72e`）；
  stub `libskyline.so` 跑通 `initSkylineForDevtools` → appservice 第一帧；嵌入式
  运行时经官方 `CreatePageRoute`/`YGNode`/`DecoratedBox` 渲染多节点页面。
- 节点输入切换为官方渲染层 JS bundle 的真实操作流（`tools/record-skyline-ops.js`），
  覆盖滚动、`list-view`/`grid-view`、图片原生绘制与 HTTP/路由/键盘/触摸平台通道。
