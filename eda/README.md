# EDA 修改 · OpenROAD GPL

基于 [OpenROAD f1316050](https://github.com/The-OpenROAD-Project/OpenROAD/tree/f131605002c80444f79b18e95e0c7cb657ec024d)，仅修改 `src/gpl/`。GPL 在这里指全局布局模块。原项目许可见 [LICENSE.OpenROAD](LICENSE.OpenROAD)。引用上游文件时保留版权声明。

## 在哪里读代码

| 文件 | 作用 |
| --- | --- |
| [replace.cpp](src/gpl/src/replace.cpp) | 把 STA 对象传入时序权重计算 |
| [nesterovPlace.cpp](src/gpl/src/nesterovPlace.cpp) | 根据 keep 参数切换固定网表分析，传递可布线性膨胀是否结束 |
| [timingBase.h](src/gpl/src/timingBase.h) | 扩展时序回调接口和跨次观测状态 |
| [timingBase.cpp](src/gpl/src/timingBase.cpp) | 计算 setup 瓶颈、扇出阻尼、hold 风险和激活计数 |

[R12 补丁](r12.patch)直接对上游版本应用一次即可。上表文件是该补丁应用后的完整副本，供阅读或逐字节对照。不要同时拷贝文件和重复打补丁。

## 算法

1. **固定网表的 STA**。`-timing_driven -keep_resize_below_overflow 0` 下，在更新后的坐标上估算布局寄生并通过 `findResizeSlacks1()` 取 slack，跳过原虚拟重缓冲。其他 keep 设置走原时序估算路径。下游保留标准物理修复。
2. **扇出阻尼**。沿用默认最差 10% 网池，权重上限 2.5。只衰减超过 1 的额外拉力，公式为 `1 + (w − 1)/(1 + (pins − 2)/8)`。这里统计总引脚数。双引脚网的拉力在此步不变，不叠加 HPWL 衰减。
3. **双引脚 hold 保护**。沿最早到达路径反向跟踪低裕量风险，按低裕量端点比例调整保护范围。对 setup 有足够余量、位于短路径上的双引脚网降低拉力，在连续观测都敏感时进一步保护。多负载树不能通过此分支降至 1 以下。没有额外条件梯度刷新。
4. **setup 瓶颈**。沿同一条最晚到达路径比较线延迟，每个违例端点至多提名一个双引脚瓶颈，同网多次命中不累加。全局最差 hold 以及低分位裕量先过关，再做驱动端逐网安全检查。已大范围违例时要求前一轮也有权重。对稀疏违例，在膨胀结束且进入后续回调后，用前后两次拉力较弱者衡量一致性，仅对两次均在上半区的瓶颈追加有限增益。详见 `proposalWires` 和 `proposeWeight`。

`NR_POLICY` 与 `SPARSITY_WEIGHTED` 是只读日志。`applied` 统计相对原始权重获得额外拉力的网，`direct_up` 统计相对原有瓶颈规则进一步增权的网，二者不能相加。最终版后者只在 PicoRV32 第二次回调出现 19 次。

## 构建与校验

从仓库根目录执行。`build.sh` 在独立的 `.build/` 目录拉取固定上游提交与子模块，在同一棵树先编译原版，再校验并应用补丁，生成 `eda/bin/stock` 和 `eda/bin/r12`。采用 Bazel 9.2.0 的 release CLI 目标。首次编译较重，`JOBS` 只控制构建并行度。

~~~bash
JOBS=8 bash eda/build.sh
(cd eda && sha256sum -c r12.sha256)
~~~

已有完整源码镜像时可用下列方式。镜像须含冻结提交的 OpenSTA、sv-elab 及递归子模块。脚本只复制镜像，检查四个被修改文件的原始和最终内容。使用镜像时其余模块版本由镜像提供者保证。

~~~bash
OPENROAD_SOURCE=/path/to/OpenROAD CHECK_ONLY=1 bash eda/build.sh
OPENROAD_SOURCE=/path/to/OpenROAD bash eda/build.sh
~~~

`CHECK_ONLY=1` 不编译。构建从固定提交获取 toml++，校验 SHA-256 后使用 sv-elab 提供的 BUILD 文件。可通过 `TOML_ARCHIVE` 指定同一源码包。必要时在脚本末尾传入 Bazel 的 `--repository_cache=/path/to/cache` 等参数。

[provenance.json](provenance.json) 记录原构建工具与可执行文件指纹。[original.sha256](original.sha256) 与 [r12.sha256](r12.sha256) 分别锁定补丁前后源码。重新构建的 ELF 可能因路径、工具链与版本标记不同而改变。复核时同时核对 GP、DPL 哈希及后布线数值。
