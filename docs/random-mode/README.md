# Klawiatura 随机模式（Random Mode）设计文档

**[开始游戏、编辑块库与验证生成器](PLAY.md)**。以下为原始设计，当前实现的规则与限制见使用说明。

本目录是把 Klawiatura 改造成「按随机种子生成关卡」的设计落地文档。目标不是随机打乱一批预烘焙好的关卡文件，而是：

1. **运行时按种子生成**：同一个种子 + 同一份地形块库 = 完全相同的关卡，可复现、可分享、可重玩。
2. **作者可编辑的地形块库**：用独立的 HTML 编辑器把现有关卡 JSON 切成块、标注排除区与不可切分区，导出块库 JSON。
3. **尽量少动游戏引擎**：生成器只产出与原关卡 JSON 同构的内存文档，复用现有 `load_level()` 解析链路。

## 文档索引

| 文档 | 内容 |
|---|---|
| [DESIGN.md](DESIGN.md) | 总体架构、C 侧接入点、菜单/配置/命令行、工程分期 |
| [SEED_SPEC.md](SEED_SPEC.md) | 确定性种子、PRNG、拼接算法与测试向量（C / JS 共用） |
| [CHUNK_FORMAT.md](CHUNK_FORMAT.md) | 地形块库 JSON 格式与约束元数据 |
| [HTML_EDITOR.md](HTML_EDITOR.md) | 独立 HTML 地形块编辑器的功能与技术设计 |

## 一句话路线

```text
现有关卡 JSON ──(HTML 编辑器：切块 / 排除 / 标注)──> 块库 JSON
                                                          │
启动参数 / 菜单输入 seed ──> C 确定性生成器 ───────────────┤
                                                          ▼
                                          内存 yyjson 关卡文档（同构）
                                                          │
                                                          ▼
                                          load_level_doc() → 现有解析/物理/渲染
```

## 当前分支与上游

- 上游：`https://github.com/toggins/Klawiatura.git`（remote `origin`）
- 本分支所在 fork：`https://github.com/GreenSweet233/Klawiatura.git`（remote `fork`）
- 设计文档分支：`random-mode-design`

> 说明：本目录目前只有设计文档，尚未修改任何 C 源码或关卡数据。实现按 [DESIGN.md](DESIGN.md) 的里程碑推进。
