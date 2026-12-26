# HTML 地形块编辑器

独立的单文件网页编辑器：[tools/chunk-editor/index.html](../../tools/chunk-editor/index.html)。无需构建、无需服务器，直接用浏览器打开即可（若用「加载示例」读取同目录 `chunks.json`，需通过本地静态服务器打开，例如 `python -m http.server`；也可以手动选择块库文件）。

## 1. 显示与编辑形式（按用户约定）

- **正常读取 JSON 文件**：载入现有关卡 JSON 与块库 `chunks.json`，把关卡内容（碰撞格、actor）画成 2D 平面图。
- **矩形即地形块**：在画布上拖出矩形就是定义一个地形块；**矩形高度固定为 480 px**（`height` 强制 480，编辑时自动锁定），宽度默认 640 px，按 32 px 对齐。
- **排除区矩形**：切到「画排除区矩形」工具，用红框圈出不想进入随机池的区域（如卡关点、密集陷阱、特殊脚本区）。
- **W8 全部预先排除**：`8_1`、`8_2`、`8_3`、`8_4`、`8_4_boss` 在源文件列表里直接标红删除线，不参与自动切块。
- **extra_width_left / extra_width_right**：每个块除长宽外带这两个参数（默认 0，上限 640），在画布上用黄色带显示。用来标注「两侧可有可无的纯地面/景物余裕」，由随机器在拼接时自由决定加多少。

## 2. 首次自动生成的一版（供审查）

已用 [slice_chunks.py](../../tools/chunk-editor/slice_chunks.py) 生成第一版块库 [chunks.json](../../tools/chunk-editor/chunks.json)：

| 项目 | 数值 |
|---|---|
| 源关卡总数 | 82 |
| 纳入切块 | 30 |
| 预先排除 | 52（其中 W8 共 5 个） |
| 地形块数 | 468（每块高 480，宽 640，末块按余宽） |
| 总 actor / 碰撞网格 / 背景瓦片 | 4237 / 920 / 22857 |
| 文件体积 | 约 2.32 MB |

排除原因分布：W8 5、特殊布局 6（含 6-2 迷宫、Boss、超短关）、flag 类 32（hardcore 10、lost_map 14、stupidity 3、funny_tanks 2、ambush 2、starman_running 1）、含 Boss/PEACH 6、含强制卷轴 3。

审查要点：
1. `entry.ground_y` / `exit.ground_y` 是启发式估算（138 个入口 / 122 个出口为 `null`，表示边界附近未采到地面），需要在编辑器里人工校正。
2. 43 个块没有 actor，41 个块只有 6 个 actor，适合作为 `extra_width` 余裕候选或调低权重。
3. `theme` 由背景 def 推断，目前 overworld 347 / underground 49 / starland 30 / water 26 / athletic 16；审查时可按视觉再改。

## 3. 编辑器功能清单

| 功能 | 说明 |
|---|---|
| 文件输入 | 块库 JSON、一个或多个关卡 JSON、可选贴图根目录 |
| 源关卡列表 | 显示纳入/排除状态，排除项标灰加删除线 |
| 绘制地形块 | 拖拽矩形，H 锁 480，宽按 32 对齐；自动裁切 `backdrops` / `collisions` / `actors` 并平移坐标 |
| 自动等分 | 按指定块宽（默认 640）一键把当前关卡等分 |
| 画排除区 | 红框标记排除矩形，导出时记录到 `excluded_regions` |
| 参数面板 | 编辑 `id`、X 范围、`extra_width_left/right`、`weight`、`role`、`theme`、出入口 `ground_y`、`allowed` |
| 种子预览 | 用 [SEED_SPEC.md](SEED_SPEC.md) 的 PRNG 即时预览按种子抽出的块序列 |
| 导出 | 把当前编辑结果写回块库并下载 `chunks.json` |

## 4. 与运行时生成器的衔接

编辑器导出的 `chunks.json` 直接作为 `K_random.c` 的输入：`extra_width_left/right` 决定接缝余裕带宽度，`entry/exit.ground_y` 决定拼接兼容性，`allowed` 决定候选池。种子算法与 [SEED_SPEC.md](SEED_SPEC.md) 共用，保证预览与实机一致。
