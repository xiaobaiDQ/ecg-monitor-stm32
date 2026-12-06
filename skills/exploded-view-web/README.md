# exploded-view-web

一个用于制作可交互三维结构拆解网页、装配爆炸图和零件清单的 Codex 技能包。

# 请把仓库地址复制给你的agent，让他安装这个skill

## 默认示例

用户没有提供模型时，技能默认使用 `assets/starter/` 的通用 12 零件示例。它包含可运行的 Vite + Three.js 网页、数学测试和静态 GLB 导入适配器，不需要远程模型下载。

```bash
python3 scripts/create_project.py /tmp/exploded-view-starter
cd /tmp/exploded-view-starter
npm ci
npm test
npm run build
npm run dev
```

需要固定的人体参考实现时使用 `--mode human-atlas`。

## 设计边界

技能保留原始零件、基准变换、单一状态来源、可点选与可复原的拆解流程；不会从照片或一体 Mesh 推断不存在的内部零件，也不把示意模型当作结构或施工依据。

Human Atlas 源码快照固定在提交 `7a383d3ee2759e3ddf157c704fb8814fd0c50bcb`，人体几何不随包提交，恢复和署名方式见 `references/NOTICE.md`。

## 许可证

技能代码、文档和通用模板按根目录 MIT License 分发。Human Atlas 代码保留其上游许可证；人体数据按随包归属文件处理。本精简版不包含上游 `assets/house/` 房屋数据，来源与移除说明见 `references/NOTICE.md`。
