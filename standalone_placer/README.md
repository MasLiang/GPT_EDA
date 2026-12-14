# 独立标准单元布局器 · Tier 3 v3

从仅能读写输入、按行占位的程序起步，GPT-6.2 Sol Medium 逐轮开发 C++ 布局器。最终程序独立完成全局布局、合法化和详细布局。**下载后可以离线求解，无需模型、密钥、OpenROAD 或工艺库。**

六个独立设计家族，30,278 至 564,237 个可移动单元。两版求解器均在六题上得到合法布局，且逐题优于相同时间预算的自研基线。HPWL 表示按引脚计算的加权半周长，越低越好。

| 最终版本 | 同预算对照 | 合法 | 胜对照 | 逐题等权 HPWL 变化 |
| --- | --- | ---: | ---: | ---: |
| [quality60](solvers/quality60/placement.cpp) · 60 秒 | [baseline](solvers/baseline/placement.cpp) · 60 秒 | 6/6 | 6/6 | −16.37% |
| [fast15](solvers/fast15/placement.cpp) · 15 秒 | 同一 baseline · 15 秒 | 6/6 | 6/6 | −21.89% |

**与 OpenROAD 比较时要分开看。** OpenROAD 60 秒内完成两题，两轨均胜其中一题。其余四题均用 600 秒辅助参考补齐，两轨都未胜出。六题现已公开，只适合复现和回归。它们与仓库中 OpenROAD 时序项目的密封题池相互独立。

[逐题分析](results/ANALYSIS.md) · [30 份终态记录](results/final.csv) · [输入和版本指纹](data/manifest.json) · [数据来源](data/README.md)

## 1. 下载

只取独立 Placer 及其六题数据。以下各节均在 `standalone_placer/` 下执行。

~~~bash
git clone --depth 1 --filter=blob:none --sparse https://github.com/MasLiang/GPT_EDA.git
cd GPT_EDA
git sparse-checkout set standalone_placer
cd standalone_placer
~~~

也可以[下载整个仓库 ZIP](https://github.com/MasLiang/GPT_EDA/archive/refs/heads/main.zip)，解压后进入 `GPT_EDA-main/standalone_placer`。已有完整仓库时，在根目录执行 `git pull --ff-only` 和 `cd standalone_placer`。

## 2. 先复算表格

只需 Python 3.9+ 标准库。Linux 上还可先校验本目录的发布文件。

~~~bash
sha256sum -c SHA256SUMS
python3 flow/report.py
~~~

输出按题列出 HPWL、同预算差值和 OpenROAD 参照。两轨分别应出现以下汇总行。

~~~text
paired: 6/6 wins, mean -16.37%
paired: 6/6 wins, mean -21.89%
~~~

## 3. 从最终坐标独立核验

推荐 Linux x86-64、Python 3.10、NumPy、G++ 11 或更新版本。以下环境安装仅用于缺少 NumPy 的情况，下载依赖需要联网。若已有 NumPy，直接执行最后一条即可。

~~~bash
python3 -m venv .build/venv
. .build/venv/bin/activate
python3 -m pip install numpy
python3 flow/placer.py verify
~~~

该命令编译[原 C++ 检查器](flow/fast_verify.cpp)，对六份输入逐项校验哈希，读取每题五份最终坐标，检查行、站点、朝向、间距、障碍、边界和重叠，再从引脚位置重算 HPWL。需要看到 `Verified 30 final placements.`。24 份独立求解结果和 6 份 OpenROAD 参考均须与归档 NPZ、OpenDB、DEF 三项数值一致。

这里读取历史 OpenDB/DEF 回填回执。本包省略了上游 RTL、完整物理数据库和原生回填环境。复核坐标无需重新运行 OpenROAD。

## 4. 从源码重跑

需要支持 OpenMP 的 G++、Linux 的 `taskset` 和八个空闲物理核。每次 `replay` 自动重新编译所需版本。只检查构建时可单独运行 `python3 flow/placer.py build`。构建产物写入 `.build/`，编译与验分均在求解计时之外。

先跑最小题 Keccak 的 15 秒轨与同预算基线，预期两次都返回 `VALID`。

~~~bash
python3 flow/placer.py replay --case keccak --track fast15 --out runs/keccak
~~~

再串行运行完整六题双轨及基线，共 24 次求解。名义求解预算合计 900 秒，另计编译与检查。

~~~bash
python3 flow/placer.py replay --all --out runs/panel
python3 flow/report.py --run runs/panel
~~~

第二条命令只重读本次结果。若只跑一轨，在 `replay` 后加 `--track quality60` 或 `--track fast15`。每次请使用新的输出目录。每题每轨可在 `runs/panel/<设计>/<角色>/` 下找到 `answer.npy` 与 `solve.log`。总表 `scores.csv` 保留超时、错误与非法状态，`run.json` 记录 CPU、编译器版本和本次二进制指纹。

### 如何控制计时与解释差异

- 归档使用 Intel Core i9-12900 的 8 个 P 核，CPU 编号为 `0,2,4,6,8,10,12,14`。脚本优先沿用原编号，否则按拓扑选八个不同物理核。异构机器建议用 `lscpu -e` 核对后显式传入 `--cpus 0,2,4,6,8,10,12,14`，按本机替换编号。绑核无法排除其他进程，请预留空闲核心。
- 全部采用 seed 1、C++17、`-O3 -march=native -DNDEBUG`，两版候选额外开启 `-fopenmp`。基线为原串行实现，允许使用相同核心集合。比较涵盖并行化、时间分配及算法改动的合并效果。
- 每次求解从启动 Python 加载器到写出坐标，严格执行墙钟上限。公开复现直接运行本机编译的冻结源码，原盲测另有隔离沙箱。CPU、编译器、调度或运行环境变化都会影响可完成的迭代数。二进制哈希差异会打印，不能保证重新求解逐位复现。核验历史数值请用第 3 步。
- 新运行只重算独立求解器和同预算基线，OpenROAD 固定使用已发布的参考。重跑的合法性由本地几何检查器判定，未重复原生 ODB/DEF 回填。

## 发布范围

| 路径 | 内容 |
| --- | --- |
| [flow/](flow/) | 编译、计时、原几何检查、HPWL 与配对统计 |
| [solvers/](solvers/) | 质量版、快速版、R22-BudgetOnly O3 基线的冻结 C++ 和各自输入适配器 |
| [data/](data/) | 匿名化数值题面、来源、输入及代码指纹、OpenROAD 参考预算和超时记录 |
| [results/](results/) | 最终坐标、逐题验收记录、实验设计及结果分析 |

复现从固定的三份源代码开始。模型搜索、试错版本、会话记忆、训练缓存、二进制和中间布局均未收入。
