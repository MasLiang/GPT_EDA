# GPT_EDA · OpenROAD 全局布局与后布线时序

这里发布可观测时序阶段选定的 **R12**。模型修改 OpenROAD 的 C++ 布局算法，最终由编译后的求解器直接处理设计。复现时不需要模型、账号或训练记录。

**结果边界**　相对无时序驱动的 Config 3，后布线 setup WNS 在 6/7 题改善，setup TNS 在 5/7 题改善。四道训练题和三道开发验证题均通过逐题检查。开发验证集平均归一化 setup TNS 仍落后 0.0785%，冻结裁决为 **NOT_PROMOTED**。四道盲题未运行，未发布。

| 目录 | 内容 |
| --- | --- |
| [flow](flow/README.md) | 七题输入、两组执行流程、原评分规则、正式日志和[结果分析](flow/results/ANALYSIS.md) |
| [eda](eda/README.md) | [最终补丁](eda/r12.patch)、四个改动后的源文件、固定版本的双构建脚本 |

## 下载后先复算

在仓库根目录运行。Python 3.9 或更新版本即可，离线可用。

~~~bash
git clone https://github.com/MasLiang/GPT_EDA.git
cd GPT_EDA
python3 flow/report.py
~~~

程序会从两组共 14 份正式记录重新提取时序、过孔、线长与修复成本，核对输入、表格、验证集分数和裁决。最后一行应为 `Verified all 14 receipts and the archived decision.`。程序正常退出代表复算一致。是否晋级看上方的独立裁决。

## 从布局输入重新运行

在 Linux x86-64 上安装 Git、Bash、curl、GNU 工具、Python 3.9+ 和 Bazel 9.2.0 或 Bazelisk（命令名为 `bazel`）。首次构建需要联网获取上游源码和依赖。请预留八个空闲物理核和充足的编译空间，先用最小题检查环境。

~~~bash
bash eda/build.sh
python3 flow/replay.py --case T05 --out runs/gcd
python3 flow/replay.py --all --out runs/panel
python3 flow/report.py --run runs/panel
~~~

每次实跑使用新输出目录。默认串行跑基线与 R12，每个进程使用 8 个 CPU。详见 [CPU 绑定、预装二进制和复现差异](flow/README.md)。[构建说明](eda/README.md)包含源码镜像用法。仓库内不存放编译缓存、可执行文件、候选搜索历史、模型会话或盲测输入。

## 如何读结果

以 GCD 为例，R12 的 setup WNS 从 −179.11 ps 改善到 −163.39 ps，TNS 从 −7.277 ns 改善到 −6.863 ns，过孔从 3,352 减到 3,275，详布线长从 4,527 降到 4,384 µm。其他题的时序和布线成本有不同取舍。完整数据见 [逐题绝对值](flow/results/absolute.tsv)、[配对差值](flow/results/paired.tsv) 与 [冻结裁决](flow/results/decision.json)。
