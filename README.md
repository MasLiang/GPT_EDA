# GPT_EDA · 独立布局器与 OpenROAD 后布线时序

仓库发布两项可以分别复现的工作。两项均可在本地运行，无需调用模型。

| 研究问题 | 复现入口 | 主要结果 |
| --- | --- | --- |
| LLM 从布局骨架出发，能否开发出可复用的标准单元布局器？ | [独立 Placer v3 · 下载与复现](standalone_placer/README.md) | 六个新家族上，两轨均 6/6 合法。对同预算自研基线，60 秒和 15 秒轨的 HPWL 逐题等权降低 16.37% 和 21.89% |
| 修改 OpenROAD 全局布局后，布线后的时序如何变化？ | [R12 · 七题复测结果](#七题复测结果) · [下载与复现](#下载与复现) | 7/7 通过逐题检查，开发验证面板未晋级 |

### 只下载独立 Placer

~~~bash
git clone --depth 1 --filter=blob:none --sparse https://github.com/MasLiang/GPT_EDA.git
cd GPT_EDA
git sparse-checkout set standalone_placer
cd standalone_placer
python3 flow/report.py
~~~

这一步用 Python 标准库复算六题配对结果。[独立目录](standalone_placer/README.md)还提供从最终坐标核验 30 份布局和从源码重跑双轨的方法。[结果分析](standalone_placer/results/ANALYSIS.md)将同预算比较与 OpenROAD 的 60 秒主参考、600 秒辅助参考分开报告。下文仅涉及 OpenROAD 时序实验。

## OpenROAD 全局布局与后布线时序

这里发布可观测时序阶段选定的 **R12**。模型修改 OpenROAD 的 C++ 布局算法，最终由编译后的求解器直接处理设计。复现时无需调用模型或提供 API 密钥。

**结果边界**　相对无时序驱动的 Config 3，后布线 setup WNS 在 6/7 题改善，setup TNS 在 5/7 题改善。四道训练题和三道开发验证题均通过逐题检查。开发验证集平均归一化 setup TNS 仍落后 0.0785%，冻结裁决为 **NOT_PROMOTED**。四道盲题未运行，未发布。

| 目录 | 内容 |
| --- | --- |
| [flow](flow/README.md) | 七题输入、两组执行流程、原评分规则、正式日志和[结果分析](flow/results/ANALYSIS.md) |
| [eda](eda/README.md) | [最终补丁](eda/r12.patch)、四个改动后的源文件、固定版本的双构建脚本 |

## 七题复测结果

2026 年 12 月 14 日，从 GitHub 下载 [8149ccb](https://github.com/MasLiang/GPT_EDA/tree/8149ccb78b05e29d5abb9f0e1badc386e7d1d45a) 并重新编译两个版本，在同一台机器上独占八个 P 核，完成 7 题 × 2 组共 14 次后端运行。**全局布局、详细布局和详布终态的 42 对数据库哈希全部相同**。两组的 setup/hold WNS 和 TNS、过孔、线长与各自归档的差值均为零，全部连通且终态零 DRC。

| 全流程合计 | 原归档 | 重编译复测 | 变化 |
| --- | ---: | ---: | ---: |
| Config 3 | 1,119.75 s | 1,114.98 s | −0.43% |
| R12 | 1,079.96 s | 1,088.30 s | +0.77% |

除耗时外，六份 Config 3 回执的净缓冲面积有浮点末位差异，按整数面积复核一致。逐题检查和验证面板分数均复现，最终裁决仍为 **NOT_PROMOTED**。

[最终复现报告](flow/results/reproduction/README.md) · [逐题对照表](flow/results/reproduction/recheck.tsv) · [核验记录](flow/results/reproduction/verification.json)

## 下载与复现

| 目的 | 操作 | 需要什么 |
| --- | --- | --- |
| 核对归档表格和晋级裁决 | 第 1、2 步 | Python 3.9+ 标准库，下载后可离线运行 |
| 检查本机能否跑通完整后端 | 第 1、3、4 步 | Linux x86-64、八个可用 CPU、两份 OpenROAD 可执行文件 |
| 从冻结布局重跑七题 | 完成单题检查后执行第 5 步 | 八个空闲物理核，首次构建与获取依赖需要联网 |

### 1. 下载仓库

~~~bash
git clone https://github.com/MasLiang/GPT_EDA.git
cd GPT_EDA
~~~

也可以[下载 main 分支 ZIP](https://github.com/MasLiang/GPT_EDA/archive/refs/heads/main.zip)，解压后进入 `GPT_EDA-main`。下列命令均在含 `flow/` 和 `eda/` 的仓库根目录执行。

### 2. 离线复算已发布结果

~~~bash
python3 flow/report.py
python3 flow/test_reproduction.py
~~~

第一条命令校验归档文件，从 Config 3 和 R12 共 14 份签核记录重新计算时序、过孔、线长、修复成本和开发验证面板分数。第二条命令检查评分规则。预期看到以下裁决、校验信息和 5 项测试通过。

~~~text
NOT_PROMOTED ['validation.regressed.mean_scaled_tns.setup']
Verified all 14 receipts and the archived decision.
~~~

`NOT_PROMOTED` 是原实验的晋级裁决。看到这两行表示复算与归档一致。此步骤不编译或运行 OpenROAD。

### 3. 构建两个版本并获取工艺库

实跑需要 Git、Bash、curl、tar、GNU coreutils、Python 3.9+ 和 Bazel 9.2.0。也可将 Bazelisk 安装为 `bazel`，在脚本进入上游源码目录后自动选择固定版本。首次运行需要能访问 GitHub 和 Bazel 依赖源。

~~~bash
bash eda/build.sh
python3 flow/replay.py --fetch-only
~~~

构建脚本拉取[固定提交的 OpenROAD](https://github.com/The-OpenROAD-Project/OpenROAD/tree/f131605002c80444f79b18e95e0c7cb657ec024d) 和子模块，先编译 `eda/bin/stock`，再应用 [R12 补丁](eda/r12.patch) 并编译 `eda/bin/r12`。第二条命令按[清单](flow/data/manifest.json)下载并校验五个 Liberty 文件。七题起始布局、时钟约束和布线配置已随仓库提供。

已有对应二进制或本地依赖镜像时，参见[预装工具与库文件](flow/README.md)及[离线源码镜像](eda/README.md)。只想校验补丁可运行 `CHECK_ONLY=1 bash eda/build.sh`，该命令不生成可执行文件。

### 4. 先跑 GCD 单题

~~~bash
python3 flow/replay.py --case T05 --out runs/gcd
~~~

程序依次运行 Config 3 和 R12。仅全局布局切换可执行文件，两组从详细布局到后布线时序分析都使用原版 OpenROAD。两组均显示 `changed metrics []` 和 `changed ODB hashes []` 时，说明非耗时指标的绝对差均不超过 10⁻⁷，且 GP、DPL 文件哈希与归档一致。单题只报告配对结果，不给出整组晋级裁决。

| GCD 核对项 | Config 3 | R12 |
| --- | ---: | ---: |
| Setup WNS | −179.11 ps | −163.39 ps |
| Setup TNS | −7.277 ns | −6.863 ns |
| 详布过孔 | 3,352 | 3,275 |
| 详布线长 | 4,527 µm | 4,384 µm |
| 终态 DRC | 0 | 0 |

### 5. 重跑七题并读取结果

~~~bash
python3 flow/replay.py --all --out runs/panel
python3 flow/report.py --run runs/panel
~~~

第一条命令执行 4 道训练题和 3 道开发验证题，每题两组，共 14 次完整后端运行。结束时自动汇总。第二条命令可随时重读该次结果，不会重复布线。两个辅助时序参照沿用[归档指标](flow/results/controls.json)。完成后可按[核对方法](flow/results/reproduction/README.md#如何核对)检查三个阶段的全部 42 份数据库。

| 生成文件 | 内容 |
| --- | --- |
| `runs/panel/absolute.tsv` | 两组逐题绝对值 |
| `runs/panel/paired.tsv` | R12 减 Config 3 的差值及各题检查结果 |
| `runs/panel/panel.json` | 开发验证面板分数、晋级判断和原因 |
| `runs/panel/{Config3,R12}/<题号>/` | 分阶段日志、签核回执和本次生成的物理文件 |

**重复运行请换用新目录**，例如 `--out runs/panel-02`。也可省略 `--out`，程序会按时间新建目录并打印路径。

**计时需独占资源。** 用 `lscpu -e` 查看核心拓扑，必要时在运行命令后加 `--cpus 0,2,4,6,8,10,12,14`，按本机实际编号替换。避免与编译或其他重负载任务并行。`formal_gp_cap` 表示 R12 的 GP 墙钟超过 `max(1 秒, 同题 Config 3 耗时 × 2.5)`，即使物理结果一致也可能触发。不同工具链或主机导致的哈希与数值差异会单独列出。

## 如何读结果

[结果分析](flow/results/ANALYSIS.md)解释了时序收益、布线成本和最终裁决。可将本机输出与发布的[逐题绝对值](flow/results/absolute.tsv)、[配对差值](flow/results/paired.tsv)和[冻结裁决](flow/results/decision.json)逐项核对。
