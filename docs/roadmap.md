# 路线图

`docs/phase-3-tasks.md` 冻结之后，未完成的工作在这里跟踪。完成的条目移入
[CHANGELOG.md](CHANGELOG.md) 并从本文删除。逐夹具的像素结果与候选缺口以
[conformance-gaps.md](conformance-gaps.md) 为准（`npm run gaps:update` 生成），这里
只列需要立项的工作。重构的任务记录见
[refactoring-plan.md](refactoring-plan.md)。

## 一致性

- [ ] **D4 真实页面整页对比**：用 `SKYLINE_DUMP_OPS` 录制真实页面的 ops 流，在 Wine
      官方引擎与 Linux 引擎上重放并整页比较（合成 op 流覆盖不到 builder 回调、
      wxlib 基础样式等）。
- [ ] L5 已知差异：`transform3d` 与 `transform-origin-z` 的 3D 投影、
      `vertical-align` / `text-overflow` / `white-space` 的文本栅格化与换行
      （Skyline `breakAll` 对 Flutter 单词换行）、`input-placeholder` 的宿主回退
      字体；`text-padding`、`style-scope`、`content-box` 的残差尚未分析。
- [ ] picker-view 与官方引擎的差异（L5 `picker-view` 约 3.8%）：
  - 官方列的行保持 CSS 高度，Linux 把每行布局成 indicator 槽高（core 布局本身
    保持 CSS 高度，槽高来自 `BuildPickerColumnContent` 的重新布局；
    `layout-cli.test.js` 因此把该夹具列入 `MATERIALIZED`）；
  - 未设置 indicator 高度时官方默认 34px，Linux 默认 50px；
  - 合成 op 流中行高等于 indicator 高度（或 indicator ≥ 约 45px）时，官方不绘制
    中心以外的行，原因未明，需要用真实页面（D4）确认。
- [ ] 不可比夹具：`gridview` / `listview` 需要能驱动官方 native builder 回调的
      op 流；`inline-bold-price` 依赖 wxlib 基础样式。
- [ ] `wxlibfile://WASkylineStyle` / `WASkylineStyleV2` 基础样式在 DevTools 中为空
      （资源端点不提供），内置组件默认样式不完整。
- [ ] DevTools 项目级返回拦截（`setNavigateBackInterceptionById`）尚未接入，拦截
      后的 alert 对话框需要这段胶水。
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
- [ ] 卡片转场 push 与 navigateBack 的 Hero 飞行都只呈现约 2 帧（手势返回由拖动
      驱动，约 12 帧）：转场开始时引擎停顿约 0.5–0.9 s，回到 100 张卡片的列表后
      每帧约 140 ms。原因未确认，疑似大图首次绘制时的延迟解码
      （`DecodeEncodedImage`）。
- [ ] Hero shuttle 在飞行尺寸下重新布局时以 share-element 自身为包含块：包含块在
      share-element 之外的绝对定位后代会与页面布局不同（固定尺寸与百分比内容不受
      影响）。

### 评估项

- [ ] 以上游 Yoga 替换自研 flexbox 子集，借助 golden 做 A/B 评估。

## 测试与 CI

- [ ] 内联 ops 用例没有抽成夹具；ops 测试中仍有硬编码坐标的 `pixelAt` 与
      日志正则断言，按需改为结构化断言。
- [ ] debug 引擎测试在 CI 中全部跳过：考虑自托管 runner 运行 `test:ops`、
      `test:golden`、`test:l5`。
