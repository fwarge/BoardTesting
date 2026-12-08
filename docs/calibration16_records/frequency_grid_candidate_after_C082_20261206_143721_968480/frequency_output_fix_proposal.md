执行状态更新（2026-12-06T14:54:16.431729+08:00）：用户已回复“同意”。已备份并应用v2单点修正，35源零警告构建、Flash备份/烧录校验及复位成功，C082 UART8条运行核对通过。新HEX SHA256 dc036d11adcd4553699f804c481d67b567c5918bf11fbc7c894e0c98805f0ede；运行回执D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\EIDE\build\BoardTesting\frequency_output_20261206_144716\runtime_validation.json。31.25/500kHz端点实测和相位1°目标尚未通过。下文保留审批前提案及主机验证历史。

# C083前：常规模式最终频率输出修正提案

当前正式数据已到C082：80组、2560条。五分量弱基波32条完整、无饱和/ADC错误；逐帧1°相位仍未达到。源偏置0V，前级偏置控制保持。

现有最终输出把细化的31.25kHz强制取成31.5kHz，H16变成504kHz。内部幅相拟合已使用连续频率；此次拟仅让常规模式最终报告使用连续细化值，避免取整误差乘以阶次。

拟改FFT/FFT.c的FFT_RefineSelectedFundamental，一处修改。工程当前SHA256：11b8ab00bb0e83ded8f654c409c479e1ad70e5842f38325506e3373140c7b5ce。候选副本SHA256：7b7d7cd46b3811da3e2defe9dd36197d3418da9bf4bb6c0c0ec0a6e08ac69044。

```diff
--- FFT/FFT.c
+++ FFT/FFT.c
@@ -1059,10 +1059,15 @@
     {
         FFT_FittedFundamentalBin = 0.0f;
         return false;
     }
 
+    if(CurrentMeasurementMode == MEASUREMENT_MODE_CONVENTIONAL)
+    {
+        refined_frequency_hz =
+            FFT_FittedFundamentalBin * FFT_SpecAnalyzer_Result.resolution_hz;
+    }
     FFT_SpecAnalyzer_Result.fundamental_freq_hz = refined_frequency_hz;
     return true;
 }
 
 static void FFT_EvaluateReconstructedSignal(float32_t theta,
```

主机完整FFT.c对照58例：51个常规频率用例覆盖常见网格、非网格基频、31.25/500kHz低/高幅、多初相、4mV注入噪声和12位量化，全部符合≤500Hz，最大28.375000Hz；7个抗干扰模式用例结果一致。输入、输出、编译命令保存在host_frequency_regression_v2.json。使用主机double-RFFT/libm适配，不能代替目标CMSIS和实板验收。

当前只生成候选副本、补丁和主机程序；工程FFT.c未改，未构建/烧录目标固件，未访问MCU。频率宏1.000075246及幅相参数的修改不在本提案范围。

用户同意后：备份已有工程源码与来源信息，在现有修改基础上应用单点变更；用已有ARMCC5/EIDE在工程内新目录构建并核对警告、映射和内存；通过XV-Link备份芯片Flash、烧录校验及复位，保持当前C082源设置检查UART。随后才给C083源设置并等用户确认。使用已有工具，无新安装或全局配置变更。

C083已排队：H1/H16=31.25/500kHz、44/7mVpp、0/359°，理想总50.793169014mVpp。现在不要求调源，待修正烧录和运行核对后安排。旧ADC原始帧暂停授权均已用完，不延用作新暂停许可。

该固件更新会短暂中断并复位MCU。主机通过尚不表示实板通过，1°相位波动、新幅相应用及独立实板验收仍未完成。按用户提供的AGENTS.md，须先获本次具体修改/构建/烧录同意。

候选修订v2：保留原有范围判定及选峰逻辑，常规模式通过判定后才替换最终报告值；避免把边界附近带噪细化值直接用于新增范围拒绝。初版候选文件仅保留历史，审批/应用以v2补丁为准。51+7个用例已在v2重跑通过。
