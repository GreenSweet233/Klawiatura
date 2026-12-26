# 总体设计：按种子生成关卡的随机模式

## 1. 设计目标与非目标

### 目标

- **运行时生成**：玩家输入一个随机种子（字符串或整数），游戏在开局时按种子拼接地形块，得到一张完整关卡；不同种子得到不同关卡。
- **确定性**：同一版本块库 + 同一种子 → 逐字节相同的关卡文档 → 完全相同的敌人布局、碰撞网格、背景装饰。这既方便分享种子，也与本项目原本的回滚联机所需的确定性传统一致。
- **可编辑的块库**：人工用独立的 HTML 编辑器决定「哪些区域能切、哪些区域排除、出入口约束是什么」，导出机器可读的块库。
- **最小侵入**：生成器输出的是与现有关卡 JSON **同构**的 `yyjson` 文档，尽量复用 `load_level()` 的解析逻辑；不重写物理、渲染、敌人 AI。

### 非目标（第一阶段）

- 不做噪声/元胞自动机式的纯程序化地形；本方案是「基于人工标注片段的约束拼接（chunk-based procedural assembly）」。
- 第一阶段不删联机代码；随机模式作为单机菜单入口存在，与联机功能互不干扰。删联机是独立任务，可随时另行推进。
- 不要求支持在生成中途任意修改块库并热重载；修改块库后重启游戏或提供明确的刷新入口。

## 2. 现状分析（基于本机 `58eea006` 源码）

### 2.1 关卡数据与加载链路

- 关卡文件：`assets/data/<mod>/levels/*.json`，共 79 个（MarioForever 59 + MarioTogether 20）。
- 加载入口：`src/K_levels.c` 的 `levels_init()` 扫描所有 `levels/*`，`load_level_json()` 按名字读取并校验文件字节和 `level.hash`。
- 解析入口：`src/K_game.c:586` 的 `load_level(TinyHash key)`，读取 `label`、`tracks`、`warps`、`secrets`、`size`、`bounds`、`time`、特殊关卡布尔标志、`backdrops`、`collisions`、`actors`。
- 关卡切换：`src/K_worlds.c` 的 `jump_to_world()` 从 `worlds/*.json` 的 `"levels"` 数组取关卡名 → `init_game_context()` → `jump_to_game()` → `set_screen(SCR_GAME, &ctx, ...)`。`GameContext.level` 是 `TinyHash`（关卡名的字符串哈希），**不是文件名**。
- 关卡尺寸：`K_game.h` 定义 `MAX_ACTORS = 1000`、`MAX_CELLS = 128`、`CELL_SIZE = 256`（空间哈希覆盖约 32768 像素），单关 `collisions` 数量受 `Uint8` 限制（≤255）。现有最长关 25000 像素、最多 425 个 actor、最多 3979 条 backdrop。

### 2.2 为什么「运行时生成」需要改一点 C 代码

`load_level()` 目前只接受 `TinyHash key`，再经 `load_level_json()` 去磁盘读文件。要按种子在内存中生成关卡，最小改动是：

1. 把 `load_level()` 拆分出 `load_level_doc(yyjson_doc* json)`（把现有从 `yyjson_doc_get_root(json)` 开始的解析主体搬进去），`load_level()` 变成「取文档 → 调 `load_level_doc()` → 释放文档」。
2. 给 `GameContext` 增加一个生成来源字段（或全局 `RandomSession`）：标记本关是由随机模式生成的，携带 `seed` 和 `chunk_library`。
3. 在 `start_game()` 调用 `load_level()` 之前，若处于随机模式，则调用 `generate_level_doc(seed, library)` 得到内存 `yyjson_doc*`，直接交给 `load_level_doc()`。

这样随机生成的关卡和原关卡走**完全同一条**解析、物理、渲染、回放链路，不会出现「两套引擎」的分叉。

### 2.3 单机流程已存在

`is_connected()` 为假时：`is_host()` 恒真、`populate_game()` 把所有 actor 加为 `GekkoLocalPlayer`（`src/K_net.c:829`）。随机模式只需保持 `is_connected() == FALSE`，无需改动回滚层。

## 3. 系统架构

```text
┌─────────────────────────────────────────────────────────────┐
│ 离线：HTML 地形块编辑器 (tools/chunk-editor/index.html)       │
│  输入: assets/data/*/levels/*.json + editor.json(贴图元数据)   │
│  操作: 划分区块 / 排除区 / 不可切分区 / 标注出入口与主题        │
│  输出: data/random/chunks.json + chunks.manifest.json        │
└───────────────────────────┬─────────────────────────────────┘
                            │ 人工确认后提交到仓库或 mod 目录
                            ▼
┌─────────────────────────────────────────────────────────────┐
│ 运行时：src/K_random.c (新增)                                 │
│  - 读 chunks.json                                             │
│  - 种子 → xoshiro128** / splitmix32 确定性 PRNG               │
│  - 约束拼接器 → 输出内存 yyjson_doc (关卡 JSON 同构)           │
└───────────────────────────┬─────────────────────────────────┘
                            │ load_level_doc(doc)
                            ▼
┌─────────────────────────────────────────────────────────────┐
│ 现有引擎：K_game.c / K_video.c / K_audio.c / actors/*         │
└─────────────────────────────────────────────────────────────┘
```

## 4. 随机模式入口与种子输入

### 4.1 启动命令行（第一优先，最易验证）

沿用 `K_cmd.c` 的 `CmdArg` 机制，在 `src/K_main.c` 的 `CMDLINE[]` 中新增：

| 短参 | 长参 | 参数 | 说明 |
|---|---|---|---|
| `-r` | `-random` | 无 | 开启随机模式（单机默认世界随机） |
| `-seed` | `-random_seed` | `<字符串>` | 指定随机种子，可与 `-r` 合用；若只给 `-seed` 也隐含开启随机模式 |
| `-chunks` | `-chunk_library` | `<路径>` | 覆盖默认块库路径（调试 HTML 编辑器产物用） |

示例：

```bat
Klawiatura.exe -r -seed 20261226
Klawiatura.exe -seed mario-hello-world
Klawiatura.exe -r -seed 42 -chunks data/random/chunks.json
```

### 4.2 菜单入口（第二阶段）

在 `src/screens/K_menu.c` 的 `MEN_MAIN` 增加 `option.random_mode`，进入 `MEN_RANDOM`：

- `Seed: <输入>`：文本输入（`Option.prompt` / `submit` 机制已支持，参考 `CLIENT.join_code`）。
- `Regenerate / New Seed`：用系统时间生成一个新种子并回显，便于玩家复述。
- `Play`：以该种子开启一局随机世界。
- 可选：`Mode: Single Stage / Endless Run`（见 §7 里程碑）。

### 4.3 配置文件持久化

在 `src/K_config.c` 的 `OPTIONS[]` 中增加 `random_seed`（string）与 `random_mode`（bool），随 `config.json` 读写。这样玩家不必每次敲命令行。

### 4.4 HUD / 结算显示种子

开局时在关卡 HUD 或暂停菜单显示当前 `seed`，方便玩家截图分享、复现同一关。

## 5. 随机块库与拼接流程

块库格式见 [CHUNK_FORMAT.md](CHUNK_FORMAT.md)；拼接算法与确定性要求见 [SEED_SPEC.md](SEED_SPEC.md)。总体流程：

1. 读取块库，按 `allowed` 过滤可用 chunk，按 `theme`、`tags` 分组。
2. 由种子初始化 PRNG；根据 `seed` 决定目标段数 `N`（例如 3–5 段）与总时长。
3. 从 `start` 类块开始，维护当前出口约束（`exit_ground_y`、`exit_open_height`、`theme`、`difficulty`）。
4. 每步从满足入口约束的候选中按权重随机抽一个；若没有候选则回退放宽约束或直接终止到 `end` 类块。
5. 拼装输出 JSON：
   - `size` / `bounds`：宽度累加；
   - `backdrops`、`collisions`、`actors`：X 坐标按块偏移平移；
   - 全局唯一 actor（玩家出生点、终点旗、边界、自动卷轴、传送门）只取首/尾一份；
   - `actors` 按最终 X 坐标排序以保持 actor ID 顺序稳定（见 `K_game.c:724` 注释）；
   - `time` 按最终宽度重算；
   - 剔除被排除区域对应的所有元素。
6. 产出 `yyjson_doc*`，交给 `load_level_doc()`。

## 6. 与联机代码的关系

- 随机模式只在单机路径启用；不会向 `K_net.c` 发送任何新包，也不改变 `PT_WORLD` / `PT_GAME` 协议。
- 若未来同时保留联机与随机模式：`CLIENT.random_seed` 应参与 `get_game_hash()` 或房间校验，防止主机和客机生成不同关卡。第一阶段直接禁止在随机模式下开房即可。
- 后续若执行「删除联机」任务，随机模式所依赖的 `K_game.c` 生成链路与 `K_net.c` 无关，可平滑迁移。

## 7. 里程碑

| 阶段 | 内容 | 验收标准 |
|---|---|---|
| M0 | 本设计文档 + fork 分支 | 文档落库、fork 存在 |
| M1 | HTML 编辑器可用：导入关卡 JSON、可视化切片、画排除区、导出块库 | 能在浏览器里切 1_1 并导出 `chunks.json` |
| M2 | C 侧 `K_random.c` + `-r/-seed` 命令行 + `load_level_doc` 重构 | 运行 `Klawiatura.exe -r -seed 42` 能进随机关；同种子两次输出一致 |
| M3 | 菜单种子输入 + 配置持久化 + HUD 显示种子 | 不敲命令行也能玩随机模式 |
| M4 | 约束拼接完善（主题/出入口/难度曲线）+ 多关连续随机世界 | 连续通关 10 个种子不出现明显死路 |
| M5（可选） | 删除联机代码、精简菜单 | 单机二进制不再链接 NutBlast/GekkoNet 网络传输 |

## 8. 风险与对策

| 风险 | 说明 | 对策 |
|---|---|---|
| actor 上限 | `MAX_ACTORS = 1000`，拼接过多段会截断实体 | 生成器限制总段数与总宽，并在导出前校验 |
| 碰撞网格上限 | `level_info->num_collisions` 为 `Uint8`，且空间网格 `MAX_CELLS=128` | 单块重新打包碰撞网格，合并时限制总数 ≤255、总宽 ≤30000 |
| 检查点与 actor 顺序 | `load_level()` 注释要求保留 actor ID 顺序 | 输出前按最终 X 升序稳定排序 |
| 背景主题突兀 | 草地/地下/城堡的 `backdrops` sprite 不同 | 块标注 `theme`，拼接时仅同主题或按固定主题序列 |
| 哈希校验 | `load_level_json()` 会校验文件字节和 | 随机关卡直接走内存文档，不写盘，绕过 `level.hash`；或写入临时 mod 后经 `rediscover_levels()` 重算 |
| JS/C 随机数不一致 | HTML 编辑器若也做预览，需要与 C 端同 PRNG | 两端统一实现 `SEED_SPEC.md` 的 xoshiro128** + splitmix32，并用测试向量互校 |
