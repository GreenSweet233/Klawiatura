# 地形块库格式（chunks.json）

块库由 [HTML 编辑器](HTML_EDITOR.md) 生成，供 C 侧 `K_random.c` 读取。所有坐标单位为像素，与关卡 JSON 一致（Y 向下为正，地面通常在 y=416 附近）。

## 0. 用户约束（必须遵守）

1. **矩形即地形块**：每个 chunk 对应一个矩形，矩形高度固定为 **480 px**（`height` 必须为 480），宽度默认 640 px（可编辑，建议 32 的倍数）。
2. **W8 全部预先排除**：`8_1`、`8_2`、`8_3`、`8_4`、`8_4_boss` 一律不进入块库；连同带特殊标志的关卡在生成阶段即过滤。
3. **extra_width_left / extra_width_right**：除长宽外，每个块带这两个参数（像素，默认 0，上限 `extra_width_max = 640`）。设计动机：划分时经常出现「两侧余裕的纯地面/纯景物，上面没有物品」，这部分宽度可有可无，交给随机器或拼接系统在组合时自由决定实际加多少。见 §7。
4. **第一版块库已自动生成**：`tools/chunk-editor/chunks.json`（由 `tools/chunk-editor/slice_chunks.py` 产出），供人工审查与编辑器载入后二次编辑。

## 1. 顶层结构

```json
{
  "format": "klawiatura-random-chunks",
  "version": 1,
  "source_checksums": {
    "MarioForever/levels/1_1.json": 12345678
  },
  "chunks": [
    {
      "id": "mf_1_1_c00",
      "source": "MarioForever/levels/1_1.json",
      "theme": "overworld",
      "role": "start",
      "allowed": true,
      "weight": 10,
      "bounds": [640, 0, 1920, 480],
      "width": 1280,
      "entry": { "ground_y": 416, "open_height": 240, "can_land": true },
      "exit":  { "ground_y": 416, "open_height": 240 },
      "tags": ["ground", "safe"],
      "excluded_regions": [[800, 0, 960, 480]],
      "data": {
        "backdrops": [],
        "collisions": [],
        "actors": []
      }
    }
  ],
  "excluded_sources": ["8_4_boss.json", "koopa_the_devastator.json"]
}
```

## 2. 字段说明

| 字段 | 类型 | 说明 |
|---|---|---|
| `format` / `version` | string / int | 固定为 `klawiatura-random-chunks` / `1`；版本不匹配时生成器拒绝加载 |
| `source_checksums` | object | 源关卡文件名 → 文件字节和（与 `K_levels.c` 的 hash 算法一致），用于检测源文件被改后块库过期 |
| `excluded_sources` | string[] | 被整体排除的关卡名（特殊关、Boss 关、强制卷轴关等），仅供编辑器回显 |
| `chunks[].id` | string | 全局唯一，字典序用于确定性排序 |
| `chunks[].source` | string | 来源关卡路径，便于回溯 |
| `chunks[].theme` | string | 主题标签：`overworld` / `underground` / `castle` 等，决定背景与贴图兼容性 |
| `chunks[].role` | string | `start`（含出生点）/ `middle` / `end`（含终点旗） |
| `chunks[].allowed` | bool | 编辑器里勾选「允许参与随机」；false 的块仍保留数据但不进入候选池 |
| `chunks[].weight` | int ≥ 1 | 抽取权重，默认 10；简单段可调高，高难段调低 |
| `chunks[].bounds` | [x0,y0,x1,y1] | 在原关卡中的矩形范围；切块边界必须是 `CELL_SIZE` 或 `32` 的整数倍 |
| `chunks[].width` | int | `bounds[2] - bounds[0]` |
| `chunks[].entry` / `exit` | object | 入口/出口约束，见 §3 |
| `chunks[].tags` | string[] | 自由标签，如 `jump`、`enemies`、`rest` |
| `chunks[].excluded_regions` | array | 块内被画掉的子矩形 `[x0,y0,x1,y1]`（原关卡坐标）；其中的元素已不写入 `data` |
| `chunks[].data` | object | 已**局部化**的关卡片段：`backdrops`、`collisions`、`actors`，坐标相对 `bounds[0]`，与关卡 JSON 同构 |

## 3. 出入口约束元数据

```json
"entry": { "ground_y": 416, "open_height": 240, "can_land": true }
"exit":  { "ground_y": 416, "open_height": 240 }
```

- `ground_y`：入口/出口处玩家可站立的地面 Y；若没有地面则填 `null`（深坑）。
- `open_height`：从地面往上到最近天花板/障碍的净空高度。
- 拼接兼容判定：前一块 `exit.ground_y ==` 后一块 `entry.ground_y`；`entry.open_height >= 160`（玩家安全通行下限）。后续可放宽为允许有限落差（编辑器里手工给每块标 `max_step_up` / `max_step_down`）。
- `can_land`：入口是否允许安全落地（避免把出口直接接到尖刺/悬崖上）。

## 4. 切片时的数据变换规则（编辑器必须实现）

### 4.1 backdrops

取所有与块矩形 `[x0, x1]` 相交的项：

- 若 `pos[0]` 在块内：复制，`pos[0] -= x0`。
- 若 `pos[0] < x0` 且该项有 `size[0]`：裁剪宽度 `new_size_x = size[0] - (x0 - pos[0])`，`pos[0] = 0`（适用于 `Gradient Background`、`Cave Background` 等铺满全关的背景条）。
- 若 `pos[0]` 超出 `x1`：丢弃。
- 若无 `size[0]`（单图瓦片）：仅当 `pos[0] >= x0 && pos[0] < x1` 时保留并平移。

### 4.2 collisions

每个碰撞网格项有 `pos`、`size=[cols,rows]`、`cell_size=[cw,ch]`、`cells=[[cx,cy,flags],...]`。

- 网格覆盖世界范围 `[pos[0], pos[0] + cols*cw)`。
- 与块范围求交后，计算新的 `cx0 = floor((max(pos[0], x0) - pos[0]) / cw)`、`cx1 = ceil((min(pos[0]+cols*cw, x1) - pos[0]) / cw)`，同理得 `cy0/cy1`。
- 只保留 `cx0 <= cx < cx1 && cy0 <= cy < cy1` 的 cells，新坐标为 `[cx - cx0, cy - cy0, flags]`。
- 新 `pos = [max(pos[0], x0) - x0, max(pos[1], y0) - y0]`；新 `size = [cx1-cx0, cy1-cy0]`；`cell_size` 不变。
- 这样跨切分线的地面网格会被干净地拆成两段，拼接后无缝衔接。

### 4.3 actors

- 保留 `pos[0] ∈ [x0, x1)` 的 actor，`pos[0] -= x0`，其余字段（`id`、`values`、`flags`、`scale`、`vel`、`sprout`、`once`、`singleplayer`、`multiplayer`）原样保留。
- **全局唯一 actor 处理**：`ACT_PLAYER_SPAWN`(2)、`ACT_GOAL_BAR`(9)、`ACT_GOAL_MARK`(10)、`ACT_BOUNDS`(15)、`ACT_AUTOSCROLL`(16)、`ACT_WARP`(6) 在切块阶段即从所有 `middle` 块中剔除；仅 `start` 块允许保留出生点，`end` 块允许保留终点旗。
- `excluded_regions` 内的 actor 一律剔除。
- 块内 actor 按最终 X 升序稳定排序（与 `load_level()` 对 actor ID 顺序的要求一致）。

## 5. 排除区与特殊关卡规则

### 5.1 切块前先整体排除的关卡

根据 `load_level()` 读取的布尔标志与关卡内容，默认排除：

- 带 `hardcore` / `lost_map` / `funny_tanks` / `starman_running` / `liberation` / `stupidity` / `ambush` 标志的关卡；
- `8_4_boss.json`、`koopa_the_devastator.json` 等 Boss/固定事件关；
- 含 `ACT_AUTOSCROLL`、`ACT_WARP` 或大量 `ACT_CHECKPOINT` 的特殊关；
- 建议保留的主素材：普通世界关 `1_1`–`8_3`（其中 `6_2` 为迷宫，也应排除或只取少量安全段）。

### 5.2 块内排除区

编辑器里用鼠标画矩形 `[x0,y0,x1,y1]`（原关卡坐标），命中规则：

- actor：按 `pos[0]`（或包围盒中心）落入矩形即剔除；
- backdrop：按 `pos` 落入矩形即剔除；
- collision cell：按格心 `pos + (cx+0.5)*cell_size, pos + (cy+0.5)*cell_size` 落入矩形即清除该 cell 的 flags。

排除区在导出前从 `data` 中实际删掉，同时在 `excluded_regions` 中记录以便编辑器回显；生成器不再需要二次计算。

## 6. 校验清单（编辑器导出前必须全部通过）

1. 所有 `chunk.id` 唯一且非空。
2. `bounds` 在源关卡 `size` 范围内，且 `x1 > x0`。
3. `data.actors.length <= MAX_ACTORS (1000)`，建议单块 ≤ 200。
4. `data.collisions.length <= 255`。
5. `entry.ground_y` / `exit.ground_y` 与对应边缘的实际碰撞格一致（编辑器自动计算并允许人工覆盖）。
6. 每个 `start` 块含恰好 1 个 `ACT_PLAYER_SPAWN`，每个 `end` 块含至少 1 个 `ACT_GOAL_BAR`。
7. 拼接后总宽 ≤ 30000（安全低于空间哈希 128×256 = 32768 上限）。

## 7. extra_width_left / extra_width_right 的拼接语义

这两个字段表示块左右两侧「可有可无的余裕宽度」，不参与块的核心内容，仅供随机器/拼接系统伸缩：

- `extra_width_left`：块左侧最多可额外延伸的空白/地面宽度；`extra_width_right`：右侧同理。
- 实际拼接时，系统按 `0 <= actual_left <= extra_width_left`、`0 <= actual_right <= extra_width_right` 决定加多少，并在块之间插入相应的「余裕带」（blank 或 ground，由 `extra_policy` 决定：`blank_or_ground` / `ground_only` / `blank_only`）。
- 余裕带本身不是 chunk，不消耗候选抽取次数，也不影响出入口约束（其地面高度取相邻块 `exit.ground_y` / `entry.ground_y`）。
- 若两个相邻块都有余裕，系统只在**接缝处**插入一次余裕带，宽度取两侧协商值（例如 `min(前块.extra_width_right, 后块.extra_width_left)` 或随机取其中一个，由 `SEED_SPEC.md` 定义），避免重复拉伸。
- 第一版由 `slice_chunks.py` 统一填 0（保守），审查时在 HTML 编辑器里把「只有地面/景物、上方无物品」的块两侧余裕标出来并增大这两个值。
