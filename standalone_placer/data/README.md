# 六题输入和终态格式

本目录只含已完成 v3 评测的六个设计家族。每个 `<design>.npz` 是该轮使用的原始匿名数值输入，文件内容与冻结时的 SHA-256 相同。可移动单元、线网及外部端点以整数索引表示，去掉了实例名和源代码。无须还原 RTL 或下载库文件。

## 来源

| 题名 | 数值输入来源 | 平台 |
| --- | --- | --- |
| chi_async_bridge | [ORFS 的 XiangShan 异步桥](https://github.com/The-OpenROAD-Project/OpenROAD-flow-scripts/tree/d0e5b3c13e4bb9bdbd33493d5e87656dcae66384/flow/designs/src/chi_async_bridge) | ASAP7 |
| keccak | [FreeCores SHA3](https://github.com/freecores/sha3/tree/c25a5befc75e8f8392fdbff040165428b2f54bfd) | Nangate45 |
| modexp | [Secworks ModExp](https://github.com/secworks/modexp/tree/7a3211e0008c7b77c295640079bf014bc57ac6d6) | Nangate45 |
| or1200 | [OpenRISC 1200](https://github.com/openrisc/or1200/tree/83ac6b42d73f00daa88a996a1f6738d5a639a105) | Nangate45 |
| vga_lcd | [FreeCores VGA/LCD](https://github.com/freecores/vga_lcd/tree/6baa0f08e50457dc528ec877420e97e3eea68233) | Nangate45 |
| nvdla | [TILOS MacroPlacement 的 NV_NVDLA_partition_c](https://github.com/TILOS-AI-Institute/MacroPlacement/tree/20eddb6b35232e86e6008b9deec8da77633a2f07/Flows/NanGate45/nvdla) | NanGate45，128 个固定宏 |

Keccak、ModExp、OpenRISC 和 VGA/LCD 使用原始 RTL 经 ORFS 生成布局输入，目标核心利用率为 50%。NVDLA 使用上游已映射网表与公布的宏位置。设计与平台保留各自来源及许可。[相关声明](notices/)包括 XiangShan、Rocket Chip、SHA3、ModExp 和 OpenCores。上游完整工程请使用表中固定版本。

## 文件约定

- [manifest.json](manifest.json) 的 `source_sha256` 标识物理输入，`input_sha256` 标识实际求解用 NPZ，`identity_sha256` 来自历史物理回填检查。每个 `revision` 是研发归档中的冻结版本号，发布文件可通过 `sources` 中的哈希校验。清单还保留两种 OpenROAD 时间上限下的测量记录。
- 行信息含原点、行高、站点宽度、可用站点数、类型和朝向。单元信息含宽高、可动标志、对称性和固定坐标。障碍物为矩形集合，左右 padding 以站点数表示。
- `net_ptr` 与 `net_cells` 为 CSR 连接表。小于单元数的索引表示单元引脚，结合 `pin_dx`、`pin_dy` 和朝向计算位置。其余索引减去单元数后访问 `terminal_xy`。每条网的引脚包围盒半周长乘以 `net_weights`，累加后除以 `dbu_per_um` 得到 µm。
- [最终坐标](../results/placements/)每题一个压缩 NPZ，含 `quality60`、`base60`、`fast15`、`base15` 和 `openroad` 五个整数数组。每行依次为零起始的行号、站点号和朝向码。0、1、2、3 对应 R0、MX、MY、R180。固定单元行保留三个 −1。为节省空间，发布时对整数做无损窄化并逐值核对。OpenROAD 参考使用同一匿名索引编码。
- `openroad` 每题只对应一份合法终态。60 秒超时的四题保留超时记录，坐标来自 600 秒辅助运行。所有公开布局均为最终结果。

[返回复现说明](../README.md)
