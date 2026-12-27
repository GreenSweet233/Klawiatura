# 随机关卡使用说明

## 开始游戏

在 Singleplayer 界面按 ↓ 选中 Random level / Seed。左右键换一个数字种子，确认键开始编辑，Enter 开局，Esc 取消输入。输入框容量为 64 个 UTF-8 字节。空串使用 `default`，保留大小写和空格。当前角色和能力沿用单机设置。

也可以从游戏目录运行以下命令。

```powershell
.\Klawiatura.exe -r
.\Klawiatura.exe -seed 20261226
.\Klawiatura.exe -seed "雪山" -chunks library.json -dump_random level.json
```

- `-r` 单独使用时自动选择种子，种子写到日志。指定 `-seed` 时以输入为准。
- `-chunks` 指向编辑器导出的运行库。默认从游戏数据目录加载 `MarioForever/random/library.json`。
- `-dump_random` 在进入游戏前写出本次关卡，包含原始种子、seed32 和各段 ID。重复使用同一文件名会覆盖文件。
- 分享时请同时说明游戏版本和运行库版本。重试复用同一关卡和初始游戏种子。通关返回菜单。随机模式仅限本地单机，不写入世界进度，也不录制缺少地形信息的回放。

## 编辑与预览

在仓库根目录执行 `python -m http.server 8000 --bind 127.0.0.1`，打开 [地形块编辑器](http://127.0.0.1:8000/tools/chunk-editor/)。页面自动载入 1-1 和纹理。切换来源时优先加载完整关卡，离线可以选择关卡、块库和 textures 目录。

1. 在来源列表选择关卡。切换到“选择”后点击地形块，检查实际可用范围。高度固定 480 px，边界按 32 px 对齐。修改边界需要完整源关卡。选中排除区可以删除它。撤销保留当前关卡最近 16 次修改。
2. 填写权重和左右余裕上限。相邻两段取右、左上限的较小值，按 32 px 整格均匀抽取 0 到上限的补地宽度。上限为 640 px。原始块默认 0。`blank_only` 不插入空洞。
3. 输入种子生成可横向滚动的预览，或点击换种子。下载关卡 JSON 可与游戏导出对照。预览绘制静态帧和标记点，动态敌人、遮挡和碰撞以游戏为准。
4. **导出 chunks.json** 保存可继续编辑的标注。**导出游戏库 library.json** 保存筛选后的候选和起终点模板，具体路线仍在开局时抽取。将运行库放进游戏数据目录，或用 `-chunks` 试用。

## v1 实际规则

设计文档中有关主题匹配、自定义起终点和落差放宽的内容是后续设计。当前采用固定地表高度，避免首版块库全部标成 middle 导致无出生点、无终点的问题。

- 按源文件排除 W8 和 excluded_sources，跳过禁用块及任何与排除区相交的块。只考虑 middle。去掉需要其他场景的脚本、联机专属对象和地下副场景。保留常见敌人、方块、硬币及装饰。
- 碰撞格必须完整。左右各两列地面顶面为 416 px，连续空洞最多三格，相邻顶面高差最多 96 px，跨坑最多 32 px。剔除无互动的纯平地。640 px 候选未通过时，按 32 px 向内寻找最宽的可用部分，最小 384 px，同宽优先左侧。此检查不能保证所有敌人组合均可通关。
- 按 ID 排序，权重限制在 1 到 10000。使用 SEED_SPEC 的 UTF-8 FNV-1a、splitmix32、xoshiro128** 和 Lemire 抽样。先抽 3 至 5 个中段的目标数量，再逐个按权重无放回抽取，候选不足时用尽为止。每次选中后若可补地则立即抽取宽度。两端固定为 320 px 出生区和 640 px 终点区。游戏使用已有的关卡解析和物理系统。

## 开发与验证

从仓库根目录运行。需要 Node.js 18+、C11 编译器和项目使用的 yyjson 源码。按本机构建目录调整 yyjson 路径。

```sh
node tools/chunk-editor/random.js
cc -std=c11 -Iinclude -Ibuild/_deps/yyjson-src/src tools/chunk-editor/test_random.c src/K_random.c build/_deps/yyjson-src/src/yyjson.c -o test_random
node tools/chunk-editor/test_random.js ./test_random
```

第一条命令从编辑用 chunks.json 更新随游戏发布的运行库。仅测试时跳过它，以便检测过期的运行库。Windows 下将最后一个参数换成 `./test_random.exe`。测试比较两套库的完整输出，包括非 ASCII 种子、加权和余裕带，另测单候选和无效输入。
