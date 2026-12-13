# Flow · 从冻结输入到后布线评测

## 研究流程

模型在四道训练题上提出通用 GPL 源码改动，编译后用布局、修复、实际走线与提取后的时序反馈选择提交。探索时每题 2 核、四题并发，轻量题可触发重题早停。训练候选定稿后，用 8 核分别执行七题正式评测。模型看不到开发验证题的反馈或盲题。开发验证结果供实验决策者分析，因此该面板不能充当独立盲测。

发布包从已定稿的代码开始。它保留正式测量与评分流程，省略模型搜索、重试、训练缓存和未采用的源码。复现问题是给定相同设计，最终 C++ 算法相对 Config 3 改变了什么。无需重新生成同一份代码。

~~~text
七份 GP 前 ODB + 固定约束
  ├── Config 3     原版 OpenROAD GP
  └── R12          修改版 OpenROAD GP + STA
                 ↓ 两臂独立运行，下游共用原版 OpenROAD
      DPL → CTS → repair_design → repair_timing -setup → -hold
       → FastRoute → TritonRoute → OpenRCX → SPEF 回读 → OpenSTA
       → 连通性、DRC、寄生覆盖与时序 → 逐题检查 → 开发验证面板
~~~

| 入口 | 测量边界 |
| --- | --- |
| [gp.tcl](tcl/gp.tcl) | 两臂 seed 1，均开启 routability，检查 overflow 0.24，RC 目标 1.01。Config 3 无 TD，R12 额外加载 Liberty、SDC 和 RC，启用固定网表 TD，最大权重 2.5 |
| [dp.tcl](tcl/dp.tcl) | 合法化、改进布局、镜像优化和放置检查 |
| [postroute.tcl](tcl/postroute.tcl) | CTS 时钟传播，修复前重新估算寄生，逐步合法化，GRT 最多 50 轮拥塞迭代，DRT 种子 1、末轮上限 64，SPEF 回读和路径报告 |
| [measure.py](measure.py) | 解析终态线长与过孔，检查约束与寄生覆盖，比较 CTS 后和 hold 修复后的标准单元清单 |
| [score.py](score.py) / [contract.json](contract.json) | 逐题阈值、统一分母、验证集排序和晋级规则 |
| [report.py](report.py) | 从归档或新运行复算，逐项检查差异，七题完整时给出裁决 |

## 运行

在仓库根目录使用 `python3 flow/report.py` 直接复核归档。`SHA256SUMS` 对应发布时的文件内容。墙钟和覆盖摘要从回执读取，实际时序、过孔、线长、修复单元数与面积从日志和两份压缩清单重新计算。归档的完整 SPEF 与各阶段输出数据库不随包分发。新运行会重新生成这些文件并检查已布线网和有负载驱动端的寄生覆盖。

使用 [eda/build.sh](../eda/build.sh) 编译后，可单独下载模型库、实跑一题或跑完整面板。完整面板需要依次执行 14 次后端流程。建议用独立目录保存输出。

~~~bash
python3 flow/replay.py --fetch-only
python3 flow/replay.py --case T06 --out runs/pico
python3 flow/replay.py --all --cpus 0,2,4,6,8,10,12,14 --out runs/formal
python3 flow/report.py --run runs/formal
~~~

若已备齐上游依赖，可直接使用对应的两份可执行文件和库镜像。`--lib-dir` 指向 ORFS 的 `flow/platforms/nangate45/lib`，所需文件名和 SHA-256 见 [manifest.json](data/manifest.json)。

~~~bash
python3 flow/replay.py --case T05 --out runs/smoke \
  --stock /path/to/stock --candidate /path/to/r12 \
  --lib-dir /path/to/flow/platforms/nangate45/lib
~~~

- 原始评测使用独占的八个 P 核。复现脚本优先选择原编号，否则选可用集合的前八个 CPU。请用 `lscpu -e` 检查 SMT 同胞和大小核，必要时指定 `--cpus`。本地锁只防同一仓库重复启动，独占资源需由所在环境保证。
- 复现采用 Linux 原生进程。历史计时取自当时的容器运行回执。主机、工具链、系统负载和文件缓存都会影响墙钟，新运行以同机重测的 Config 3 定时。每个进程设 1,200 秒运行保护。任何单题模式都只报告逐题差值。
- 新输出包括 `absolute.tsv`、`paired.tsv`、逐题日志及回执。七题运行再生成 `panel.json`。与归档不同的 GP/DPL 哈希、非耗时指标会逐项列出。新运行复用 [controls.json](results/controls.json) 中两组历史时序参照的开发验证值，只实跑主基线和最终候选。
- [evidence](evidence) 按版本和题号组织。`gp.log.gz`、`dp.log.gz`、`postroute.log.gz` 是去除本地路径的正式日志。`setup_path.rpt` 和 `hold_path.rpt` 是终态最差路径。`after_cts.tsv.gz` 与 `after_hold.tsv.gz` 是核算新增缓冲面积的最小证据。`receipt.json` 记录物理指标、覆盖、阶段耗时、电气检查和文件哈希。

## 数据来源

[ORFS 固定版本](https://github.com/The-OpenROAD-Project/OpenROAD-flow-scripts/tree/d0e5b3c13e4bb9bdbd33493d5e87656dcae66384/flow) 提供 Nangate45、GCD、PicoRV32、AES、bp_fe_top、dynamic_node 和 TPU 的来源。T12 取自 [MacroPlacement 的 MemPool](https://github.com/TILOS-AI-Institute/MacroPlacement/tree/20eddb6b35232e86e6008b9deec8da77633a2f07/Flows/NanGate45/mempool_tile)，使用提取并修正输入连接的 `mempool_icache` 子设计。每道题从归档 GP 前物理数据库起跑，使用本研究冻结的时钟、IO、布线层与 RC 设置。结果不代表完整 SoC 或上游默认 RTL 到 GDS 流程。

原项目资料和许可文本在 [notices](notices)。GCD 源自 PyMTL/OpenCelerity，PicoRV32 和 TPU 包含 LogikBench 来源，bp_fe 与 dynamic_node 分别保留 Washington 和 Princeton 的声明。MemPool 来源含 ETH Zürich 与 University of Bologna 的硬件，参见 [MemPool](https://github.com/pulp-platform/mempool)、[Solderpad 0.51](notices/SHL-0.51.txt) 和 [Apache 2.0](notices/Apache-2.0.txt)。Nangate45 为研究用通用工艺。各组件沿用各自的上游许可。
