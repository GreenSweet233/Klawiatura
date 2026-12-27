# 种子与确定性拼接规范

当前 v2 拼接规则见 [使用说明](PLAY.md)。下文第 6、7 节保留原设计供后续扩展。

本文定义随机模式的种子解析、伪随机数生成器（PRNG）和拼接器算法。目标是让 **C 运行时** 与 **HTML 编辑器预览** 在运行库、宽度设置和种子相同时得到完全一致的结果。

## 1. 种子表示

- 玩家输入的种子是任意 UTF-8 字符串（允许空串，空串等价于 `"default"`）。
- 字符串先经 **FNV-1a 32-bit** 散列成 `Uint32 seed32`，再作为 `splitmix32` 的种子生成 `xoshiro128**` 的 4 个初始状态字。
- 若输入是纯十进制整数（如 `20261226`），**仍然按字符串处理**，不单独走整数路径，避免「`42` 与 `"42"` 是否等价」的歧义。
- 种子区分大小写：`"Mario"` 与 `"mario"` 不同。

## 2. FNV-1a 32-bit

```c
uint32_t fnv1a32(const uint8_t* s, size_t n) {
    uint32_t h = 0x811c9dc5u;
    for (size_t i = 0; i < n; i++) {
        h ^= s[i];
        h *= 0x01000193u;   // 溢出即模 2^32
    }
    return h;
}
```

## 3. splitmix32（用于扩展状态）

```c
uint32_t splitmix32(uint32_t* state) {
    uint32_t z = (*state += 0x9e3779b9u);
    z = (z ^ (z >> 16)) * 0x85ebca6bu;
    z = (z ^ (z >> 13)) * 0xc2b2ae35u;
    return z ^ (z >> 16);
}
```

## 4. xoshiro128**（主 PRNG）

```c
typedef struct { uint32_t s[4]; } Rng;

static inline uint32_t rotl(uint32_t x, int k) {
    return (x << k) | (x >> (32 - k));
}

Rng rng_from_seed(uint32_t seed32) {
    uint32_t st = seed32;
    Rng r;
    for (int i = 0; i < 4; i++) r.s[i] = splitmix32(&st);
    return r;
}

uint32_t rng_next(Rng* r) {
    const uint32_t result = rotl(r->s[1] * 5u, 7) * 9u;
    const uint32_t t = r->s[1] << 9;
    r->s[2] ^= r->s[0];
    r->s[3] ^= r->s[1];
    r->s[1] ^= r->s[2];
    r->s[0] ^= r->s[3];
    r->s[2] ^= t;
    r->s[3] = rotl(r->s[3], 11);
    return result;
}

// 返回 [0, n)，使用 Lemire 方法避免取模偏差（buf 为栈上 64 位临时量）
uint32_t rng_below(Rng* r, uint32_t n) {
    uint64_t buf = (uint64_t)rng_next(r) * n;
    uint32_t lo = (uint32_t)buf;
    if (lo < n) {
        uint32_t threshold = (uint32_t)(-n) % n;
        while (lo < threshold) {
            buf = (uint64_t)rng_next(r) * n;
            lo = (uint32_t)buf;
        }
    }
    return (uint32_t)(buf >> 32);
}
```

## 5. 测试向量（实现时必须逐项核对）

| 输入种子 | FNV-1a 32 | `rng_next` 前 4 个输出（十六进制） |
|---|---|---|
| `""` | `0x933b5bde` | `0x88c03844`, `0x7ff3e67a`, `0x8c2c8a73`, `0xe15e8b94` |
| `"42"` | `0x87e38583` | `0xcb9af173`, `0x0d24a074`, `0xd419a8ad`, `0x8ca63882` |
| `"mario"` | `0xd57aaf0b` | `0x39cde2c2`, `0x4ab5e65e`, `0xe01bd08e`, `0x879bf153` |
| `"20261226"` | `0x8c60b294` | `0x6a54c8b4`, `0x69aab278`, `0x73d09ab6`, `0x7318c1c6` |

> 上述向量由与下文等价的 JS 参考实现算出；C 与 JS 两侧实现都必须通过这 4 组校验后才能进入拼接阶段。

## 6. extra_width_left / extra_width_right 与接缝余裕带

每个块可带 `extra_width_left`（`EL`）与 `extra_width_right`（`ER`），表示左右两侧「可有可无的余裕宽度」（纯地面/纯景物，上方无物品）。这些值由 HTML 编辑器标注，默认 0，上限 `extra_width_max`（默认 640）。

拼接块 A 与块 B 时，在接缝处插入一段余裕带：

```text
gap_cap = min(A.extra_width_right, B.extra_width_left)
gap = gap_cap == 0 ? 0 : rng_below(rng, gap_cap + 1)   // 0 .. gap_cap 均匀
```

余裕带宽度 `gap` 加到 B 及其后续所有块的 X 偏移量上；带的内容由 `extra_policy` 决定：

- `blank_or_ground`（默认）：若 `A.exit.ground_y == B.entry.ground_y` 则补同高度地面碰撞格 + 对应草地/砖块 backdrop，否则留空；
- `ground_only`：总是补地面；
- `blank_only`：总是留空。

余裕带不消耗候选抽取次数，也不改变 PRNG 之外的状态；敌人等 actor 不生成，确保「可有可无」不改变玩法核心。

## 7. 拼接器算法（确定性）

拼接器是纯函数 `generate(seed, library) -> level_json`，不读取系统时间、不读取任何全局游戏状态、不依赖数组遍历顺序以外的随机源。

```text
rng = rng_from_seed(fnv1a32(seed))
chunks = library.chunks.filter(c => c.allowed && version_compatible(c))
starts = chunks.filter(c => c.role == "start")
ends   = chunks.filter(c => c.role == "end")
mids   = chunks.filter(c => c.role == "middle")

target_segments = 3 + rng_below(rng, 3)     // 3..5 段
current = weighted_pick(rng, starts)
selected = [current]
theme = current.theme
cursor_x = 0
exit_y = current.exit.ground_y
exit_height = current.exit.open_height

for i in 1 .. target_segments - 2:
    candidates = mids.filter(c =>
        c.theme == theme  &&
        c.entry.ground_y == exit_y &&
        c.entry.open_height >= min_height(exit_height) &&
        c.width <= MAX_REMAINING_WIDTH)
    if candidates is empty:
        // 放宽到「允许落差」：见 CHUNK_FORMAT.md 的 max_step_down / max_step_up
        candidates = relax(candidates)
    if candidates is empty: break
    current = weighted_pick(rng, candidates)
    selected.push(current)
    cursor_x += current.width
    exit_y = current.exit.ground_y
    exit_height = current.exit.open_height

end = weighted_pick(rng, ends.filter(c => c.theme == theme && entry_ok(c, current)))
selected.push(end)  // 若没有兼容 end，则手动补一段安全平地过渡 + 终点旗
```

### weighted_pick

对每个候选取 `weight = max(1, chunk.weight)`，计算总和 `W`，取 `r = rng_below(rng, W)`，顺序累加候选权重，返回使 `acc > r` 的第一个候选。候选数组必须先按 `chunk.id` 字典序排序，保证跨语言一致。

### 输出文档组装

1. `offset = 0`；遍历 `selected`：
   - `backdrops`：逐条复制，`pos[0] += offset`；对于标记 `"tile": [true, ...]` 且 `size[0]` 跨越整块宽度的背景条，将其 `size[0]` 设为剩余总宽并只保留一次。
   - `collisions`：逐块复制，`pos[0] += offset`，`cells` 中的 `cx` 不变（因为整个碰撞网格整体平移）；若某块碰撞网格跨越切分线，则在 HTML 编辑器切块时已把它拆成多个网格，见 [CHUNK_FORMAT.md](CHUNK_FORMAT.md)。
   - `actors`：逐条复制，`pos[0] += offset`。跳过全局唯一 actor（见下）。
2. 全局唯一 actor 规则：
   - `ACT_PLAYER_SPAWN`：只保留第一段中的第一个；
   - `ACT_GOAL_BAR` / `ACT_GOAL_MARK`：只保留最后一段中的最后一个，并放到最终宽度附近；
   - `ACT_BOUNDS` / `ACT_AUTOSCROLL` / `ACT_WARP`：默认在切块阶段标记为排除，不进入块库。
3. `actors` 按最终 `pos[0]` 升序稳定排序（相同 X 保持原相对顺序），以维持 `load_level()` 对 actor ID 顺序的依赖。
4. 设置 `size = [max_x, 480]`、`bounds = [0, 0, max_x, 480]`、`time = clamp(round(max_x / 20), 180, 600)`；`label` 设为 `"@random:<seed>"` 或翻译键；`tracks` 取第一段的 `tracks`。
5. 剔除种子生成中 `excluded_regions` 命中的一切元素（编辑器导出时已剔除，生成器只做二次保险）。

## 8. 可复现性验证

- 同一 `seed` 与同一 `chunks.json` 运行两次，输出 JSON 的规范化字符串（键按字典序、数组保序）必须逐字节相同。
- 在 `K_random.c` 中提供调试开关（如 `-dump_random <path>`），把生成的关卡 JSON 写出到文件，便于和 HTML 编辑器预览对比。
- 自动化测试：JS 参考实现与 C 实现共用 §5 测试向量，并比较 100 个种子的输出 JSON 哈希。