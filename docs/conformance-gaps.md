# Skyline Linux 对 Windows 原版一致性缺口报告

由 `npm run gaps:update` 生成，`npm run gaps:check`（CI 中为 `--no-l5 --check`）逐节比对。本机算不出的小节会被跳过：第 2 节需要 debug 引擎与 JIT kernel，第 3 节的导出检查需要 `libflutter_engine.so`，第 5 节需要 `../awesome-skyline/examples`。

## 1. Windows API oracle（L1/L2）

录制用例：60（ok 50 / skip 0 / crash 10 / timeout 0 / error 0）

engine-context 用例已通过 Wine 渲染进程 oracle 补录。官方进程崩溃 10 个（无稳定基准，契约测试跳过）。

- `notify.httpRequestComplete` — process crashed (exit -36861)
- `create.dprZero` — [FATAL:skyline/platform/devtools/flutter_window.cc(97)] Check failed: device_pixel_ratio == 2.
- `create.dprOne` — [FATAL:skyline/platform/devtools/flutter_window.cc(97)] Check failed: device_pixel_ratio == 2.
- `create.dprThree` — [FATAL:skyline/platform/devtools/flutter_window.cc(97)] Check failed: device_pixel_ratio == 2.
- `create.dprNaN` — [FATAL:skyline/platform/devtools/flutter_window.cc(97)] Check failed: device_pixel_ratio == 2.
- `create.bundleNumber` — Can't load AOT data from <winpath>; no such file.
- `create.descriptorString` — process crashed (exit -36861)
- `create.descriptorArray` — process crashed (exit -36861)
- `create.noDescriptor` — process crashed (exit -36861)
- `create.destroyUnknownAfterAttempt` — Can't load AOT data from <winpath>; no such file.

## 2. L5 像素对比（官方 Windows 引擎帧）

夹具：48，逐像素一致 30，容差内 4，已知差异 11，超差 0，不可比 3，错误 0。

| 夹具 | 状态 | maxDelta | 失配率 | 说明 |
| --- | --- | ---: | ---: | --- |
| appservice-transform3d | known-divergence | 255 | 0.179661 | Linux 3D transform fidelity differs from the official engine |
| appservice-overflow | known-divergence | 99 | 0.001028 | rounded clip edges differ by at most 109/255; mismatch ratio < 0.2% |
| appservice-shadow | tolerance | 1 | 0 |  |
| appservice-gridview | skipped | - | - | official engine requires a grid builder callback; synthetic ops leave the grid empty |
| appservice-listview | skipped | - | - | official engine requires a list builder callback; synthetic ops leave the list empty |
| appservice-radial-conic | tolerance | 1 | 0 |  |
| appservice-background-size | tolerance | 1 | 0 |  |
| appservice-transform-origin-z | known-divergence | 255 | 0.100671 | official engine ignores the transform-origin z component (3D projection also differs) |
| appservice-aspect-ratio | exact | 0 | 0 |  |
| appservice-vertical-align | known-divergence | 255 | 0.008327 | inline-block line layout now matches; residual is text rasterization/metrics (~0.8%) |
| appservice-text-overflow | known-divergence | 255 | 0.015047 | Linux applies the container-inherited ellipsis (real WXSS pages); the official engine clips in this synthetic op stream, so residual is the ellipsis plus text rasterization (~1.5%) |
| appservice-white-space | known-divergence | 238 | 0.02267 | nowrap/normal switching now matches; residual is Skyline breakAll vs Flutter word wrapping (~2.3%) |
| appservice-map | exact | 0 | 0 |  |
| appservice-inline-bold-price | skipped | - | - | inline span/text defaults come from the DevTools WASkylineStyle base sheet, which the synthetic ops replay does not carry: the official engine stacks the runs while the Linux runtime applies its documented inline defaults, so only the Linux frame is checked |
| appservice-text-padding | known-divergence | 238 | 0.005101 |  |
| appservice-style-scope | known-divergence | 255 | 0.027992 |  |
| appservice-content-box | known-divergence | 255 | 0.005664 |  |
| appservice-image | tolerance | 1 | 0 |  |
| appservice-picker-view | known-divergence | 33 | 0.004259 | rows keep their CSS height and overflow the indicator slots like the official engine; residual is the default 0.1px indicator lines, which the official engine antialiases to ~12% black over one or two device rows and Linux Skia to 25% on one row (~0.4%) |
| appservice-input-placeholder | known-divergence | 238 | 0.01397 | box, placeholder colour and text positions match; residual is the host fallback font (Wine vs Linux) of the placeholder/value text (~1.4%) |

## 3. 官方符号清单

FFI lookup 73、注册回调 375、engine @Native 275、addon named exports 638、typedef 591、struct 21。

引擎导出：73/73（全部存在）。

## 4. 原生运行时回调接线

C++ 通过 RuntimeCallbacks 调用 144/375 个官方注册回调；其余 231 个中，New/Update/Append/Set 等属性构造类由 C++ 直接实现，以下“事件/观察/命令”类回调是最可能的功能缺口候选：

- `CustomElementMeasure`
- `DropGestureHandler`
- `GetWindowHeight`
- `GetWindowWidth`
- `HitTestNode`
- `InputSetOnPageBottomPaddingChange`
- `MeasureInput`
- `MeasureText`
- `OpenContainerTriggerPreRoute`
- `RenderParagraphNativeMarkNeedsSemanticsUpdate`
- `ScrollViewAddObserverIntersectionRootMargin`
- `ScrollViewGetScrollPosition`
- `ScrollViewRemoveObserverIntersectionRootMargin`
- `ScrollViewReplaceGestures`
- `ScrollViewUpdateRefresherTriggered`
- `ScrollViewUpdateTwoLevelTriggered`
- `SelectionUpdateDisableContextMenu`
- `SelectionUpdateSelectionColor`
- `SelectionUpdateSelectionHandleColor`
- `SwiperReplaceGestures`
- `TextGetDistanceToBaseline`
- `TextUpdateSelectOnGesture`
- `YGNodeGetBoundingClientRect`
- `YGNodeSetOnPerformLayout`
- `YGNodeTriggerLayoutFinished`

> 注意：候选不等于未实现；部分能力可能由 C++ 直接处理或在 Dart 侧完成。
> D3 的逐项分类与探针状态见 `docs/callback-coverage.md`。

## 5. 真实示例覆盖（awesome-skyline/examples）

扫描 76 个 WXSS/WXML 文件；CSS 属性 59 个，其中运行时没有解析分支的 2 个；内置 WXML 标签 14 个，运行时未识别 1 个。

### 5.1 示例使用但运行时无解析分支的 CSS 属性

- `vertical-align` — associated-scroll-view/components/category-list/category-list.wxss、expanded-scroll-view/pages/index/index.wxss — L5 探针 `appservice-vertical-align`（结果见第 2 节）
- `will-change` — album/components/previewer/preview-image/index.wxss — 纯渲染提示，D3 已确认无行为差异

### 5.2 示例使用但运行时未识别的内置标签

- `map` — segmented-half-screen/pages/index/index.wxml — L5 探针 `appservice-map`（结果见第 2 节）

> 自定义组件（如 `album-image`、`navigation-bar`）不在内置标签集合内，未计入缺口。

## 建议的下一步

1. D4：录制真实页面的 ops 流，在 Wine 官方引擎和 Linux 引擎上重放并做整页对比（`docs/roadmap.md`）。
2. 第 5 节的候选先用 L5 探针夹具判定（`npm run l5:windows -- --only <fixture>` 录制官方帧），确认有像素差异再修复；候选不等于官方引擎支持。
3. 第 4 节候选回调的逐项分类见 `docs/callback-coverage.md`；接线或新增夹具后用 `npm run gaps:update` 更新本报告。
