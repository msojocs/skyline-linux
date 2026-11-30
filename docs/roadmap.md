# 路线图

`docs/phase-3-tasks.md` 冻结之后，未完成的工作在这里跟踪。完成的条目移入
[CHANGELOG.md](CHANGELOG.md) 并从本文删除。逐夹具的像素结果与候选缺口以
[conformance-gaps.md](conformance-gaps.md) 为准（`npm run gaps:update` 生成），这里
只列需要立项的工作。重构的剩余任务与合入前事项见
[refactoring-plan.md](refactoring-plan.md)。

## 一致性

- [ ] **D4 真实页面整页对比**：用 `SKYLINE_DUMP_OPS` 录制真实页面的 ops 流，在 Wine
      官方引擎与 Linux 引擎上重放并整页比较（合成 op 流覆盖不到 builder 回调、
      wxlib 基础样式等）。
- [ ] L5 已知差异：`transform3d` 与 `transform-origin-z` 的 3D 投影、
      `vertical-align` / `text-overflow` / `white-space` 的文本栅格化与换行
      （Skyline `breakAll` 对 Flutter 单词换行）；`text-padding`、`style-scope`、
      `content-box` 的残差尚未分析。
- [ ] 不可比夹具：`gridview` / `listview` 需要能驱动官方 native builder 回调的
      op 流；`inline-bold-price` 依赖 wxlib 基础样式。
- [ ] `wxlibfile://WASkylineStyle` / `WASkylineStyleV2` 基础样式在 DevTools 中为空
      （资源端点不提供），内置组件默认样式不完整。
- [ ] DevTools 项目级返回拦截（`setNavigateBackInterceptionById`）尚未接入，拦截
      后的 alert 对话框需要这段胶水。
- [ ] 实时页面的 `<list-builder>` / `<grid-builder>` 渲染为空：基础库（3.17.6 的
      `WARenderContext`）在后端元素上调用 `onBuildChild` / `onDisposeChild` 注册
      回调，由 JS 按需创建 item 子树；bootstrap 的 `BridgeElement` 没有这两个方法，
      appservice 抛出 `TypeError`。运行时的 builder 同步目前只由预先捕获
      `*builderitem` 的录制夹具覆盖。
- [ ] 非自定义路由的 `transitionMs` / `reverseTransitionMs` 传 0
      （`appservice_page.cc`）：navigateTo / navigateBack 没有转场动画，也就没有
      Hero 飞行（Dart 侧 `CustomPageRouteConfig` 的默认值是 400 ms）；手势返回不受
      影响。需要对照官方确认取值。
- [ ] CSS `vertical-align` 与 `will-change` 没有解析分支（后者已确认无行为差异）。
- [ ] `native/runtime/core/known_divergences_test.cc` 中以 `should_fail` 记录的
      CSS 偏差：`#RRGGBBAA`、`env()` 回退值、`calc` 中百分比与 px 混用、
      `flex: 1 30%`、负 margin、拉伸块忽略 `max-width`、relative 偏移、
      伪元素 / 伪类、`:not()`。修复时同步更新 golden 与 L5。
- [ ] 候选回调的接线状态见 [callback-coverage.md](callback-coverage.md)。

## 运行时

- [ ] 节点在页面存续期间不释放；`previous_style` 以 `StyleBaseline` 旁路表跨批次
      保留。
- [ ] native view（`<texture>`）的真实原生内容：Linux 目前是占位 slot。
- [ ] N-API 多 view 与运行时 resize：契约没有对应 JS 方法，每个窗口固定一个
      implicit view（独立宿主的 `--resize-script` 已验证）。
- [ ] 引擎崩溃转储与性能指标接口（契约没有对应 JS 方法）。
- [ ] DevTools shell 图片请求的 2 s 超时（`appservice_image.cc`）偏短：卡片转场
      列表的网络图片全部超时回退 dart:io，晚到的 shell 响应被记为 unknown
      request 丢弃，每张图片请求两次。
- [ ] 卡片转场 push 方向的 Hero 飞行只呈现约 2 帧（pop 方向约 12 帧），原因未
      确认，疑似目标页首次绘制图片时的解码停顿。
- [ ] 导航前后的批次会整页重建当前页：navigateTo 前新页面的
      createContext / createElement / release / appendStyleSheet 批次，以及
      navigateBack 后释放旧页节点的批次，都按结构变化重建当前页，而这些 op 不涉及
      当前页的树。

### 评估项

- [ ] 基于 SkParagraph 的 `TextMeasurer`：布局用字形表近似测量、绘制用
      SkParagraph，二者不一致是文本类差异的根源之一。例如 28px 的 “Hero” 被测量
      为单行，绘制时却折成 “Her” / “o” 两行。
- [ ] 以上游 Yoga 替换自研 flexbox 子集，借助 golden 做 A/B 评估。

## 测试与 CI

- [ ] 42 个内联 ops 用例没有抽成夹具；ops 测试中仍有硬编码坐标的 `pixelAt` 与
      日志正则断言，按需改为结构化断言。
- [ ] debug 引擎测试在 CI 中全部跳过：考虑自托管 runner 运行 `test:ops`、
      `test:golden`、`test:l5`。
