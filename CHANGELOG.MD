## v0.2.0 / 2026-12-01
- fix: 适配 3.16+ 基础库的 picker-view-column 内置组件，列能收到选中行、indicator 高度与 change / pickstart / pickend 事件
- fix: picker-view 与官方引擎对齐：内置基础样式，行保持 CSS 高度，默认 indicator 34px
- fix: picker-view 的 indicator-style 边框与背景、行 margin、列背景生效
- fix: scroll-view(type="list") 中的 picker 在 setData 后不再丢行
- fix: border 简写与 border-color 中的 rgba(...) 解析错误
- test: L5 补齐静态对比，新增 picker-view、input-placeholder、sticky-section、share-element 夹具
- build: build:status 检查 skyline.node 是否过期，devtools:stage 拒绝部署旧的 addon

## v0.1.0 / 2026-12-01
- refactor: 使用Claude重构项目
