#include "sys.h"
#include "stm32f4xx_hal.h"

// 定义向量表地址（F407专用）
#define VECT_TAB_OFFSET  	0x00 				/* 向量表偏移量 */
#define NVIC_VectTab_FLASH ((uint32_t)0x08000000) 	/* FLASH基地址 */
#define NVIC_VectTab_RAM   ((uint32_t)0x20000000) 	/* RAM基地址 */

/**********************************************************
* 函数功能 ---> 读取芯片闪存容量
* 入口参数 ---> *STMCapa：容量字符显示缓存
* 返回数值 ---> 容量（十进制）
**********************************************************/
void STM32_Flash_Capacity(uint8_t *STMCapa)
{
    uint16_t capa;
    
    // F407系列闪存容量寄存器地址
    capa = *((uint16_t*)0x1FFF7A22);
    
    capa = ((capa >> 12) * 4096 + ((capa >> 8) & 0x0f) * 256 + ((capa >> 4) & 0x0f) * 16 + (capa & 0x0f));
    
    STMCapa[0] = 'M'; STMCapa[1] = 'C'; STMCapa[2] = 'U'; 
    STMCapa[3] = 'C'; STMCapa[4] = 'a'; STMCapa[5] = 'p'; 
    STMCapa[6] = ':';
    
    STMCapa[7] = (capa / 1000) ? (capa / 1000 + '0') : ' ';
    STMCapa[8] = capa % 1000 / 100 + '0';
    STMCapa[9] = capa % 100 /10 + '0';
    STMCapa[10] = capa % 10 + '0';
    STMCapa[11] = 'K'; STMCapa[12] = 'b';
}

/**********************************************************
* 函数功能 ---> 读取CPUID
* 入口参数 ---> none
* 返回数值 ---> CPUID（十六进制）
**********************************************************/
void STM32_CPUID(uint8_t *IDbuff)
{
    uint32_t CPUID = HAL_GetDEVID();
    sprintf((char*)IDbuff, "CPU ID:%08X", CPUID); 
}

/**********************************************************
* 函数功能 ---> 设置向量表偏移地址
* 入口参数 ---> NVIC_VectTab：基址
*              Offset：偏移量    
**********************************************************/     
void MY_NVIC_SetVectorTable(uint32_t NVIC_VectTab, uint32_t Offset)
{        
    SCB->VTOR = NVIC_VectTab | (Offset & (uint32_t)0x1FFFFF80);
}

/**********************************************************
* 函数功能 ---> 设置中断分组
* 入口参数 ---> NVIC_PriorityGroup: 中断分组
**********************************************************/
void MY_NVIC_PriorityGroup_Config(uint32_t NVIC_PriorityGroup)
{
    HAL_NVIC_SetPriorityGrouping(NVIC_PriorityGroup);
}

/**********************************************************
* 函数功能 ---> 设置中断分组优先级
* 入口参数 ---> NVIC_PreemptionPriority：抢先优先级
*               NVIC_Subpriority：响应优先级
*               NVIC_Channel：中断编号
*               NVIC_Group: 中断分组
**********************************************************/
void MY_NVIC_Init(uint8_t NVIC_PreemptionPriority, uint8_t NVIC_Subpriority, uint8_t NVIC_Channel, uint32_t NVIC_Group)
{
    MY_NVIC_PriorityGroup_Config(NVIC_Group);
    HAL_NVIC_SetPriority((IRQn_Type)NVIC_Channel, NVIC_PreemptionPriority, NVIC_Subpriority);
    HAL_NVIC_EnableIRQ((IRQn_Type)NVIC_Channel);
}

/**********************************************************
* 函数功能 ---> 所有时钟寄存器复位
* 入口参数 ---> none
* 返回数值 ---> none
**********************************************************/
void MY_RCC_DeInit(void)
{
    /* 1. 复位APB1和APB2外设 */
    __HAL_RCC_APB1_FORCE_RESET();
    __HAL_RCC_APB2_FORCE_RESET();
    __HAL_RCC_APB1_RELEASE_RESET();
    __HAL_RCC_APB2_RELEASE_RESET();

    /* 2. 配置时钟使能 (F4系列使用AHB1而不是AHB) */
    RCC->AHB1ENR = 0x00100000 | 0x00000014;  /* 使能FLASH和SRAM时钟，保留bit20(CRC) */
    RCC->AHB2ENR = 0x00000000;
    RCC->AHB3ENR = 0x00000000;
    RCC->APB1ENR = 0x00000000;
    RCC->APB2ENR = 0x00000000;

    /* 3. 使能内部高速时钟HSI */
    __HAL_RCC_HSI_ENABLE();
    while(__HAL_RCC_GET_FLAG(RCC_FLAG_HSIRDY) == RESET);

    /* 4. 复位时钟配置寄存器 */
    RCC->CFGR = 0x00000000;  /* 复位所有时钟配置 */
    
    /* 5. 复位CR寄存器 (保留HSION位) */
    RCC->CR &= (uint32_t)0x00000001;  /* 只保留HSION */
    
    /* 6. 禁用所有中断 */
    RCC->CIR = 0x00000000;
    
    /* 7. 配置向量表 */
#ifdef VECT_TAB_RAM
    MY_NVIC_SetVectorTable(NVIC_VectTab_RAM, 0x0);
#else   
    MY_NVIC_SetVectorTable(NVIC_VectTab_FLASH, 0x0);
#endif
}

/**********************************************************
* 函数功能 ---> 设置芯片进入待机模式
* 入口参数 ---> none
**********************************************************/
void SYS_Standby(void)
{
    HAL_PWR_EnableWakeUpPin(PWR_WAKEUP_PIN1);
    HAL_PWR_EnterSTANDBYMode();
}

/**********************************************************
* 函数功能 ---> 系统软复位
* 入口参数 ---> none
**********************************************************/
void SYS_SoftReset(void)
{
    HAL_NVIC_SystemReset();
}

/**********************************************************
* 函数功能 ---> JTAG模式设置(此函数移植后暂时用不上，所有没有优化好，用不了，暂时注释着先，不用管)
* 入口参数 ---> mode：模式参数
*                    000：JTAG-DP + SW-DP（复位状态）
*                    001：JTAG-DP + SW-DP（除了JNTRST引脚，释放JRST引脚）
*                    010：JTAG-DP接口禁止，SW-DP接口允许
*                    100：JTAG-DP接口和SW-DP接口都禁止
*                    xxx：其他值，禁止
* 返回数值 ---> none
* 功能说明 ---> none
**********************************************************/
//void STM_JTAG_Set(uint32_t mode)
//{
//    // 使能AFIO时钟
//    __HAL_RCC_AFIO_CLK_ENABLE();

//    // 清除SWJ_CFG[2:0]位，即【26:24】
//    MODIFY_REG(AFIO->MAPR, (0x7 << 24), (mode << 24)); // 直接使用宏来修改寄存器的特定位
//}

/**********************************************************
* 函数功能 ---> 系统时钟初始化
* 入口参数 ---> pll：倍频数。取值范围：2 ~ 16
**********************************************************/
void STM_Clock_Init(uint8_t pll)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
    
    MY_RCC_DeInit();
    
    // 配置主PLL (假设使用8MHz外部晶振)
    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState = RCC_HSE_ON;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM = 8;        // 8MHz / 8 = 1MHz
    RCC_OscInitStruct.PLL.PLLN = pll * 8;  // 倍频系数 (16-168)
    RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;  // 主时钟输出分频
    RCC_OscInitStruct.PLL.PLLQ = 4;        // USB等时钟分频
    
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        while(1); // 时钟初始化失败
    }
    
    // 配置时钟树
    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                                |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;   // HCLK = SYSCLK
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;    // APB1 = HCLK/4
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;    // APB2 = HCLK/2
    
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK) {
        while(1); // 时钟配置失败
    }
}

/**********************************************************
* 其他工具函数保持不变
**********************************************************/
uint8_t BCD_to_HEX(uint8_t BCD_Data) {
    return ((BCD_Data / 10) << 4 | (BCD_Data % 10));
}

uint8_t HEX_to_BCD(uint8_t HEX_Data) {
    return ((HEX_Data >> 4) * 10 + (HEX_Data & 0x0f));
}

uint16_t DX_to_HX(uint16_t DX_Data) {
    return (((DX_Data/1000)<<12) | ((DX_Data%1000/100)<<8) | 
           ((DX_Data%100/10)<<4) | (DX_Data%10));
}

uint16_t HX_to_DX(uint16_t HX_Data) {
    return ((HX_Data>>12)*1000 + ((HX_Data&0x0F00)>>8)*100 + 
           ((HX_Data&0x00F0)>>4)*10 + (HX_Data&0x000F));
}
