# D125双音对照及电压参考核对前状态（2026-12-06）

当前固件仍为7808840fd77b85f2d958a361093042a41deccbf5b037171bfb2f58a068685bfd，本轮仅接收UART及离线计算，无改源码/校准参数、烧录或复位。

## D125已完成

用户ok确认H1=40kHz/180mVpp/0°，H2=80kHz/36mVpp/90°，其他关闭。源DC0V、50Ω显示、滤波器输入51Ω、偏置旋钮/接线/常规模式/倍率1.0保持。4条完整CAL源守卫通过，随后独立连续32PCAL及32配对CAL全部有效、无削顶和ADC错误；窗口ID3240～3271连续，330～331块/窗，1046～1049ms更新，H2最大圆周误差0.153320°。频率按打印精度正确，H1/H2峰值最大误差0.736633/0.178701mV、RMS0.513250mV在1mV内；总Upp最大1.474152mV仍超1mV。结果D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\phase_window_frozen_C111_phase_candidate_20261206\D125_runtime_result.json，原CSV/JSONL由metadata指向。

D125与D122具有相同40kHz/180mVpp/0°基波，原始H1均值约88.545162与88.427178mV，两种分量组合均出现总Upp超限。这支持偏差不限于三分量组合，但不足以单独确认源或采集链路的物理原因。比较见D122_D125_same_f1_H1_comparison.json。

## 追加后的离线候选仍不应用

使用D116～D125含D117R的11批352条当前原CAL，10个物理配置，在新的独立探索中比较候选；D117/R合组等权，整组同时留出。没有改正式C111拟合、没有把D点计为独立验收或用V点调参。

追加D125后，频率三次联合分量峰值/总Upp/RMS的离线迭代，训练内最大电压误差约0.973953mV，整组留出最坏1.032984mV，仍不能算通过。随后用5变量内点LP及逐次线性化，直接最小化全部逐帧分量峰值/Upp/RMS的最大绝对误差，同时限制整个0～500kHz范围的候选增益0.95～1.10，不放宽1mV标准。直接最大误差候选训练内约0.956070mV，但整组留出最坏1.169779mV，仍不具备应用条件。LP/实际残差均只离线，实际多音重建结果逐帧核验，不把线性化预测值当通过。

输出D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\amplitude_model_probe_after_D125_20261206\joint_voltage_objective.json、D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\docs\calibration16_records\amplitude_model_probe_after_D125_20261206\direct_minimax_voltage.json；可复现脚本docs/calibration16_probe_current_amplitude_models_after_D125.py、docs/calibration16_probe_joint_voltage_after_D125.py、docs/calibration16_probe_minimax_voltage_after_D125.py。训练数据参与过模型选择，不能把这些整组留出叫作未触碰的独立验收；12个V点仍全部未采。当前幅度系数仍原值，没有准备烧录任何新幅度模型。

## 下一步先确认示波器能力

原交接docs/calibration16_handoff_20261205_C065.md第55行记录用户曾用示波器验证滤波器输出与源输出一致，但未给出逐频电压数值或型号。当前幅度候选在留出检验中未全部通过，而且历史同配置原始电压与当前存在差异，不能凭菜单设置值唯一判断是参考量、模拟链路、ADC估计还是补偿函数导致。

已仅询问示波器型号及是否可导出原始采样波形（例如CSV），未要求接入探头、移动线缆、改偏置或供电。确认设备带宽、量程/探头、采样/分辨率及可提供参考精度后，再准备具体可审查的测量方案；任何新接线/硬件动作仍需用户按AGENTS.md明确同意。若仪器不足以分辨目标误差，须如实记录限制，不把显示分辨率当测量准确度。

保持D125源设置及现有接线等待设备信息；不是放弃常规校准，也不把12组V点提前消耗。正式历史102组3264条、98个训练配置不变；当前相位固件后的11批352窗口及352条配对CAL已完整保留，均不计正式覆盖。11批新D记录只在明确标记的离线探索中作为候选训练/留出，默认正式拟合资格未提升。固定剩余V12组不包含诊断和未定的幅度返工。
