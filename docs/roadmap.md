# 路线图

`docs/phase-3-tasks.md` 冻结之后，未完成的工作在这里跟踪。完成的条目移入
[CHANGELOG.md](CHANGELOG.md) 并从本文删除。逐夹具的像素结果与候选缺口以
[conformance-gaps.md](conformance-gaps.md) 为准（`npm run gaps:update` 生成），这里
只列需要立项的工作。

## 合入 master 之前

- [ ] 重新发布 `build-deps`：运行时源码在 P3、P4 中变化，现有 release 也没有
      `.sha256` 与 stamp，CI 的校验步骤会失败。步骤见
      [dev-workflow.md](dev-workflow.md) §9。
- [ ] 在真实 DevTools 中验证 P3–P5（`npm run devtools:stage` 后打开通讯录、相册、
      卡片转场等示例，确认滚动、手势返回、Hero、swiper 与 Network 面板）。
- [ ] 确认 `sdk-compat` 在真实 DevTools 中能否从 frame window 读到
      `__libVersionInfo__`；把实际使用的基础库版本（本地项目请求 2.32.3 / 3.13.0）
      验证后加入已验证列表。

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
- [ ] CSS `vertical-align` 与 `will-change` 没有解析分支（后者已确认无行为差异）。
- [ ] `native/runtime/core/known_divergences_test.cc` 中以 `should_fail` 记录的
      CSS 偏差：`#RRGGBBAA`、`env()` 回退值、`calc` 中百分比与 px 混用、
      `flex: 1 30%`、负 margin、拉伸块忽略 `max-width`、relative 偏移、
      伪元素 / 伪类、`:not()`。修复时同步更新 golden 与 L5。
- [ ] 候选回调的接线状态见 [callback-coverage.md](callback-coverage.md)。

## 运行时

- [ ] `appservice_page.cc` 中每个路由的 `SkylinePageConfig` 是函数内 `static`，
      新的 attach 会覆盖仍被旧路由持有的指针（重构方案 3.9 第 2 条）。
- [ ] `g_page` 与节点表仍是 UI 线程独占的全局量，视口尺寸仍在 `[common]` 的
      全局量中，没有搬进 `RuntimeState`。
- [ ] 节点在页面存续期间不释放；`previous_style` 以 `StyleBaseline` 旁路表跨批次
      保留。
- [ ] sticky 仍在流布局中处理，没有单独的子算法；装饰链是函数
      `DecorateContent`，不是表。
- [ ] `BatchPolicy` 中仍有 3 处录制 / 实时来源的差异（见重构方案 P4 状态）。
- [ ] native view（`<texture>`）的真实原生内容：Linux 目前是占位 slot。
- [ ] N-API 多 view 与运行时 resize：契约没有对应 JS 方法，每个窗口固定一个
      implicit view（独立宿主的 `--resize-script` 已验证）。
- [ ] 引擎崩溃转储与性能指标接口（契约没有对应 JS 方法）。

### 评估项

- [ ] 基于 SkParagraph 的 `TextMeasurer`：布局用字形表近似测量、绘制用
      SkParagraph，二者不一致是文本类差异的根源之一。
- [ ] 以上游 Yoga 替换自研 flexbox 子集，借助 golden 做 A/B 评估。

## 测试与 CI

- [ ] 42 个内联 ops 用例没有抽成夹具；ops 测试中仍有硬编码坐标的 `pixelAt` 与
      日志正则断言，按需改为结构化断言。
- [ ] debug 引擎测试在 CI 中全部跳过：考虑自托管 runner 运行 `test:ops`、
      `test:golden`、`test:l5`。
- [ ] 在 debug 宿主上用 ASan 运行 ops 测试（引擎本身没有插桩）。
- [ ] 逐个审查 addon 中 napi 调用的返回值（目前只在 helper 中统一处理）。
- [ ] GitHub Actions 只按主版本 tag 固定，没有固定到 commit。
- [ ] bootstrap 没有类型检查：`@ts-check` / `tsc` 需要 typescript
      devDependency，与“零 npm 依赖、测试离线运行”冲突，暂不做。
