# D083：频率输出修正后的C082运行核对

用户同意修正/构建/烧录后，保持C082五分量设置、源偏置0V、源50Ω、滤波器输入端51Ω和原前级偏置控制。此次仅作程序恢复运行核对，诊断另计。

新固件：D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\EIDE\build\BoardTesting\frequency_output_20261206_144716\BoardTesting.hex  
HEX SHA256：dc036d11adcd4553699f804c481d67b567c5918bf11fbc7c894e0c98805f0ede  
ARMCC5完整35源构建零警告，五个内存区均未超限；代码区比之前增加24字节，CCM/SRAM区域大小保持。所有编译输入相对已记录版本只有FFT/FFT.c变化。

芯片Flash备份524288字节，SHA256 3246c6bfd082ce51df9c5a744384a9b403c5cf43eb3810d146085c166557aeef。备份中与旧记录HEX对应的182228个数据字节全部一致。OpenOCD记录Programming Finished / Verified OK / Resetting Target，备份和烧录回执D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting\EIDE\build\BoardTesting\frequency_output_20261206_144716\flash_receipt.json。无额外原始ADC暂停采集。

CSV：D083_FREQUENCY_FIX_C082_RUNNING_20261206_145004_467.csv  
SHA256：d850183766b5b3c6ca72127f918b1e144a29d1d9d9650c60ac7d862a1c1ffb9d  
8/8条CAL/schema2、76列、mode1、倍率1.0；H1/H2/H5/H9/H16全部检出，无饱和或ADC错误，UART丢弃0行。各分量频率在此C082设置下均满足500Hz检查；这不能代替31.25/500kHz端点实测。相位1°没有在本次8条运行核对中验收，历史相位波动仍待解决。

ADC有限帧均值172.573473mV；总AC RMS均值24.206903mV，不计直流。DMA计数在本次有记录的烧录复位后重新起算，不解释成未知重启。

正式覆盖仍80组2560条，诊断8条不加入拟合或正式配置。下一点C083：H1/H16=31.25/500kHz、44/7mVpp、0/359°；理想总50.793169014mVpp。等用户调好并确认后采32条，逐帧500Hz/1°等门限保持；尚未采集。

旧ADC暂停脚本绑定旧构建/地址检查且旧授权已用完；将来如需新快照，须按新构建map重新核对并另获具体暂停同意。
