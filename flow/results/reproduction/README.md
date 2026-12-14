# 七题复现报告

2026 年 12 月 14 日，从 GitHub 下载 [8149ccb](https://github.com/MasLiang/GPT_EDA/tree/8149ccb78b05e29d5abb9f0e1badc386e7d1d45a) 后，重新编译原版 OpenROAD 和 R12，分别跑完 4 道训练题和 3 道开发验证题。**14 次运行的布局、详布终态、后布线时序、过孔和线长均复现。** 逐题检查仍为 7/7 通过，综合裁决仍为 **NOT_PROMOTED**。

[逐题对照表](recheck.tsv) · [核验记录](verification.json) · [原始结果与分析](../ANALYSIS.md) · [下载与复现](../../../README.md#下载与复现)

## 核验范围

两组都从冻结的 GP 前输入开始。同一台机器、固定种子 1、独占八个 P 核，串行完成 14 次运行，面板墙钟约 36 分 55 秒。使用本地固定版本的上游源码镜像和依赖缓存。仅 R12 组的全局布局采用修改版，后续阶段统一使用本次重编译的原版 OpenROAD。模型调用与四道密封题运行均为 0。

| 与各自原归档比较 | 一致数 | 依据 |
| --- | ---: | --- |
| 输入数据库 | 14/14 | SHA-256 |
| GP、DPL、DRT 终态数据库 | 42/42 | 三个阶段各 14 对 SHA-256 |
| Setup 与 hold 的 WNS、TNS | 14/14 | 四个数值的最大绝对差均为 0 |
| 最差 setup、hold 路径报告 | 28/28 | 报告逐字节一致 |
| 过孔、详布线长、连通性、DRC | 14/14 | 过孔和线长差值均为 0，全部连通且终态零 DRC |
| CTS 后和 hold 修复后单元清单 | 28/28 | 解压后逐字节一致 |
| 除耗时外的全部评分指标 | 8/14 严格相等，14/14 差值 ≤ 10⁻⁷ | 仅有下述净缓冲面积的浮点差异 |

Config 3 在除 MemPool 外的六题上，`net_buffer_area_um2` 的最大绝对差为 1.36 × 10⁻¹² µm²。原始单元清单一致。用整数数据库面积先相减，再除以 2,000² 换算成 µm²，两次结果相同。该字段与逐题护栏使用的新增缓冲面积 `added_buffer_area_um2` 含义不同。

## 七题耗时与物理结果

表内单位为秒，箭头表示原归档 → 重编译复测。每个设计的两组各有 GP、DPL、DRT 三对数据库哈希。全流程耗时为 GP、DPL 和后续后端进程的墙钟之和，不含编译、输入准备和汇总。

| 设计 | 哈希相符 | Config 3 GP | R12 GP | Config 3 全流程 | R12 全流程 |
| --- | ---: | ---: | ---: | ---: | ---: |
| GCD | 6/6 | 0.214 → 0.214 | 0.530 → 0.565 | 9.52 → 9.42 | 11.71 → 11.47 |
| PicoRV32 | 6/6 | 2.267 → 2.218 | 3.207 → 3.224 | 72.38 → 69.93 | 78.02 → 77.74 |
| AES | 6/6 | 21.090 → 19.063 | 20.683 → 20.641 | 173.66 → 170.25 | 163.49 → 168.96 |
| MemPool | 6/6 | 3.170 → 3.070 | 4.898 → 4.929 | 179.83 → 181.11 | 174.33 → 174.73 |
| bp_fe | 6/6 | 35.418 → 35.590 | 39.288 → 39.035 | 434.33 → 434.14 | 401.66 → 401.30 |
| dynamic_node | 6/6 | 9.435 → 9.439 | 10.058 → 9.591 | 98.52 → 97.22 | 101.45 → 101.93 |
| TPU | 6/6 | 2.920 → 2.921 | 5.262 → 5.286 | 151.53 → 152.92 | 149.30 → 152.16 |
| **合计** | **42/42** | **74.51 → 72.52** | **83.93 → 83.27** | **1,119.75 → 1,114.98** | **1,079.96 → 1,088.30** |

相对各自归档，Config 3 全流程总耗时变化 −0.43%，R12 变化 +0.77%。两组的可执行文件指纹与原构建不同。此结果支持相同机器与固定种子下的物理结果可复现，尚不能判断跨平台稳定性、稳定加速或盲测泛化。

## 冻结裁决

下表每个分数在原归档和复测中完全相同。两组均使用同题 Config 3 的归一化分母，验证集三题等权。两个辅助时序参照使用[已发布指标](../controls.json)。

| 开发验证集指标 | Config 3 | R12 |
| --- | ---: | ---: |
| 最差归一化 setup WNS（周期） | −3.635834843 | −3.611377315 |
| 平均归一化 setup TNS | −0.989633186 | −0.990409971 |
| 最差归一化 hold WNS（周期） | 0 | 0 |
| 平均归一化 hold TNS | 0 | 0 |

R12 仍然在 6/7 题改善 setup WNS，在 5/7 题改善 setup TNS。开发验证集的平均归一化 setup TNS 比 Config 3 低 0.000776785，按基线绝对值计算落后 **0.0785%**。这是[原裁决](../decision.json)与复测裁决中唯一未通过的条件。

## 如何核对

- [recheck.tsv](recheck.tsv) 每行对应一个设计和一个版本。`archive` 是该版本原值，`rebuilt` 是重编译后的复测值，`delta` 是复测减原值。若要比较 R12 和 Config 3 之间的收益，请看[版本间配对表](../paired.tsv)。
- [verification.json](verification.json) 记录提交、重编译后的程序指纹、资源配置、对照表校验值、各项一致性计数及最终评分。原构建指纹见 [provenance.json](../../../eda/provenance.json)。
- [根目录复现步骤](../../../README.md#下载与复现)中的离线命令校验这些文件的完整性，并从已发布的原签核记录复算。若要独立检查本机重新生成的 42 份数据库，在完成七题重跑后，从仓库根目录执行下列命令。默认输出目录为 `runs/panel`，使用其他目录时替换命令中的路径。

~~~bash
python3 - runs/panel <<'PY'
import csv, hashlib, sys
from pathlib import Path
paths = {"gp": "gp/out.odb", "dp": "dp/out.odb", "post_drt": "postroute/post_drt.odb"}
count = 0
with open("flow/results/reproduction/recheck.tsv", newline="") as f:
    for row in csv.DictReader(f, delimiter="\t"):
        for stage, name in paths.items():
            db = Path(sys.argv[1]) / row["arm"] / row["alias"] / name
            digest = hashlib.sha256(db.read_bytes()).hexdigest()
            if digest != row[stage + "_sha256_archive"] or digest != row[stage + "_sha256_rebuilt"]:
                raise SystemExit(f"Mismatch: {db}")
            count += 1
if count != 42:
    raise SystemExit(f"Unexpected database count: {count}")
print("42/42 database hashes match")
PY
~~~
