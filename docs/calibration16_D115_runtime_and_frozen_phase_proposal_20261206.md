# D115实板结果与冻结相位系数候选（2026-12-06）

本次用户“同意”已用于备份板上D114镜像、烧录分量遍历优化版并校验复位，然后采集D115连续32窗。该授权已执行完成。板上现为f20d64450b4dc8dbeb8e0f21398257d2d7ee626108921d3104fd6082c82a052b，生产FFT.h四项相位系数仍是原值；下面的参数候选未写入生产文件、未烧录。

## D115已完成的测量

旧Flash512KiB备份与D114镜像全部已定义字节一致；新镜像编程/校验/复位成功，512KiB读回与f20d6445...全部已定义字节一致，按新map核对常规模式1、2MHz采样、倍率1.0、ADC错误0。回执：D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\EIDE\build\BoardTesting\phase_window_component_major_20261206_193244\deployment_20261206_194541_068084\runtime_validation.json。

烧录前出现一次输入守卫异常：先有五分量窗口，之后出现削顶/拟合失效和零分量CAL，程序在接触调试器前停止，未绕过守卫。用户确认“设置未动，输出与供电正常”。第二批短暂恢复五分量后又出现RESET|MODEL_CHANGED；只读状态核查时模式1、倍率1.0、ADC错误0，Backup SRAM故障记录CRC有效、fault_count=0、fault_type=0，未见HardFault记录，尚不能唯一判断瞬态根因。后续完整稳定CAL通过才继续已批准的烧录；未要求修改源设置或偏置。所有守卫失败原文及只读恢复日志保留在D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\phase_window_component_major_candidate_20261206\pre_flash_guard_incident.json。

烧录后4条完整CAL源守卫通过，再采独立连续32个PCAL及32条配对原CAL。窗口ID25～56连续，验证块与原CAL一一对应，每窗纳入256个不复用的4096点块，共1048576个样本/窗。32窗valid=1、flags=0，ADC错误/削顶均0；起止序号和软件跳块/overrun全部保留。周期1453～1454ms，主机接收间隔约1.446～1.454s；最大热路径周期785072cycles，按168MHz为4.67305ms，比D114最大周期降低约52.1%。本配置1～2秒响应要求通过。

当前板上旧相位系数下，H2/H5/H9/H16的32窗最大最短圆周误差分别0.385464°、0.964676°、1.768570°、2.252319°；H9/H16未通过1°。H16圆周覆盖弧约1.311126°、中心化标准差约0.299500°，明显小于原4096点D113的波动，但固定偏差尚未消除。不能将“窗口有效”或“更新及时”解释为相位精度通过。

原32条CAL中，分量频率按打印精度均为既定值；分量峰值最大误差≤0.256157mV，总Upp最大误差0.873734mV、交流RMS0.205109mV，均在既有1mV电压容差内。原始CSV/JSONL/完整统计：D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\phase_window_component_major_candidate_20261206\D115_runtime_result.json。所有数据属于已训练C082配置的诊断，不是独立验收，不增加原102组3264条正式覆盖；V001～V012仍12组未采。

## 冻结模型的离线复核

使用D115之前已经选定的C111 coupled_quartic相位模型，文件D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\amplitude_phase_refit_after_C111_20261206_180112_285639.json，SHA256 604545f9faecdd27e8d3c4add567aa389a628b24fba037480ddf8926476208c9。没有用D115重新拟合或单点回调系数，也没有选择D115“最好”的32窗。模型按theta_corr=wrap(theta_raw-[g(n*f1)-n*g(f1)])计算，系数由训练报告的度转换为固件弧度：

- FFT_CONVENTIONAL_PHASE_CAL_C0 = -0.015259993355f
- FFT_CONVENTIONAL_PHASE_CAL_C2 = -0.702045546137f
- FFT_CONVENTIONAL_PHASE_CAL_C3 = 0.976783778292f
- FFT_CONVENTIONAL_PHASE_CAL_C4 = -0.820295666378f

在原D115全部32窗上离线使用这四项参数，H2/H5/H9/H16最大圆周误差约0.204504°、0.234025°、0.450931°、0.951752°，本配置离线全部≤1°。这不是新固件实测结果，也不能证明整个频率/幅度范围达标。

同时对原32条CAL的保存分量，调用实际FFT.c重建函数比较新旧参数：候选总Upp最大误差约0.784394mV，RMS最大约0.205107mV；RMS新旧逐项相同，Upp相对旧参数最大改变0.091187mV。旧模型主机重建与板上原Upp最大差约0.001625mV。主机三角/FFT替身与实际STM32 CMSIS仍有区别，必须再上板核验。

## 已准备的具体参数候选

生产FFT.h未修改；暂存候选在D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\phase_window_frozen_C111_phase_candidate_20261206\FFT.h，仅四项常规相位宏改变。幅度、频率、ADC/TIM8/DMA、模式/阻抗控制、窗口块数/时限及抗干扰参数保持。

目标构建：D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\EIDE\build\BoardTesting\phase_window_frozen_C111_20261206_195548

候选HEX SHA256：7808840fd77b85f2d958a361093042a41deccbf5b037171bfb2f58a068685bfd

35源文件ARMCC5构建0警告、HEX与五区内存检查通过；目标依赖文件确认FFT使用暂存新头文件，其他C编译的头文件搜索优先指向候选。与f20d6445...相比，HEX地址集合相同，仅4个浮点常量字共12个字节变化，代码和其他数据字节完全一致。Flash RO187452/524288、SRAM1 93144/114688、CCM65536/65536、SRAM2 16384/16384、Backup SRAM748/4096，布局与D115一致；静态最大栈856字节（预留1024，仍含原有未知栈信息）。

主机窗口状态/异常/协议检查、48组合成数值、32个真实历史ADC块回放及58组完整FFT回归通过。常规幅频输出不变、相位改变与冻结公式一致；7组抗干扰全部输出逐项不变。证据见host_verification.json、ROM_delta_verification.json、resource_verification.json及frozen_C111_phase_coefficients.patch。

下一步若用户另行同意：重新核对当前C082源设置，先备份并验证板上f20d6445...镜像，再备份生产FFT.h，仅写入上述四项系数，核对生产头文件与已编译暂存头文件一致，烧录校验复位后保持当前源设置采D116连续32窗和32条原CAL。脚本docs/calibration16_apply_flash_frozen_C111_phase.py默认仅给计划；本轮只做过默认计划检查，没有执行参数写入或此新镜像烧录。D116需真实复测，V点在模型冻结及阶段核验前仍不使用。
