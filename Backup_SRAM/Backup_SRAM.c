#include "Backup_SRAM.h"
#include <string.h>

volatile Backup_SRAM_FaultRecord_t Backup_SRAM_FaultRecord BACKUP_SRAM_DATA;
bool Backup_SRAM_Ready;

static uint32_t Backup_SRAM_CalculateFaultChecksum(void)
{
    const volatile uint32_t *data =
        (const volatile uint32_t *)&Backup_SRAM_FaultRecord;
    uint32_t checksum = 2166136261UL;
    uint32_t index;
    uint32_t word_count =
        (sizeof(Backup_SRAM_FaultRecord_t) - sizeof(uint32_t)) / sizeof(uint32_t);

    for(index = 0U; index < word_count; index++)
    {
        checksum ^= data[index];
        checksum *= 16777619UL;
    }
    return checksum;
}

static void Backup_SRAM_UpdateFaultChecksum(void)
{
    Backup_SRAM_FaultRecord.checksum = Backup_SRAM_CalculateFaultChecksum();
    __DMB();
}

bool Backup_SRAM_FaultRecordIsValid(void)
{
    if(!Backup_SRAM_Ready ||
       Backup_SRAM_FaultRecord.magic != BACKUP_SRAM_FAULT_MAGIC ||
       Backup_SRAM_FaultRecord.version != BACKUP_SRAM_FAULT_VERSION ||
       Backup_SRAM_FaultRecord.size != sizeof(Backup_SRAM_FaultRecord_t))
    {
        return false;
    }

    return Backup_SRAM_FaultRecord.checksum ==
           Backup_SRAM_CalculateFaultChecksum();
}

void Backup_SRAM_ClearFaultRecord(void)
{
    uint32_t boot_count;
    uint32_t reset_flags;

    if(!Backup_SRAM_Ready) return;

    boot_count = Backup_SRAM_FaultRecord.boot_count;
    reset_flags = Backup_SRAM_FaultRecord.reset_flags;
    memset((void *)&Backup_SRAM_FaultRecord, 0,
           sizeof(Backup_SRAM_FaultRecord));
    Backup_SRAM_FaultRecord.magic = BACKUP_SRAM_FAULT_MAGIC;
    Backup_SRAM_FaultRecord.version = BACKUP_SRAM_FAULT_VERSION;
    Backup_SRAM_FaultRecord.size = sizeof(Backup_SRAM_FaultRecord_t);
    Backup_SRAM_FaultRecord.boot_count = boot_count;
    Backup_SRAM_FaultRecord.reset_flags = reset_flags;
    Backup_SRAM_UpdateFaultChecksum();
}

bool Backup_SRAM_Init(void)
{
    uint32_t reset_flags;

    Backup_SRAM_Ready = false;
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    __HAL_RCC_BKPSRAM_CLK_ENABLE();

    if(HAL_PWREx_EnableBkUpReg() != HAL_OK) return false;

    Backup_SRAM_Ready = true;
    reset_flags = RCC->CSR;
    if(!Backup_SRAM_FaultRecordIsValid())
    {
        memset((void *)&Backup_SRAM_FaultRecord, 0,
               sizeof(Backup_SRAM_FaultRecord));
        Backup_SRAM_FaultRecord.magic = BACKUP_SRAM_FAULT_MAGIC;
        Backup_SRAM_FaultRecord.version = BACKUP_SRAM_FAULT_VERSION;
        Backup_SRAM_FaultRecord.size = sizeof(Backup_SRAM_FaultRecord_t);
    }
    Backup_SRAM_FaultRecord.boot_count++;
    Backup_SRAM_FaultRecord.reset_flags = reset_flags;
    Backup_SRAM_UpdateFaultChecksum();
    __HAL_RCC_CLEAR_RESET_FLAGS();
    return true;
}

void Backup_SRAM_SaveSoftwareFault(uint32_t fault_type)
{
    if(!Backup_SRAM_Ready) return;

    Backup_SRAM_FaultRecord.fault_count++;
    Backup_SRAM_FaultRecord.fault_type = fault_type;
    Backup_SRAM_FaultRecord.exception_return = 0U;
    Backup_SRAM_FaultRecord.stack_pointer = 0U;
    Backup_SRAM_FaultRecord.stacked_r0 = 0U;
    Backup_SRAM_FaultRecord.stacked_r1 = 0U;
    Backup_SRAM_FaultRecord.stacked_r2 = 0U;
    Backup_SRAM_FaultRecord.stacked_r3 = 0U;
    Backup_SRAM_FaultRecord.stacked_r12 = 0U;
    Backup_SRAM_FaultRecord.stacked_lr = 0U;
    Backup_SRAM_FaultRecord.stacked_pc = 0U;
    Backup_SRAM_FaultRecord.stacked_xpsr = 0U;
    Backup_SRAM_FaultRecord.cfsr = SCB->CFSR;
    Backup_SRAM_FaultRecord.hfsr = SCB->HFSR;
    Backup_SRAM_FaultRecord.dfsr = SCB->DFSR;
    Backup_SRAM_FaultRecord.afsr = SCB->AFSR;
    Backup_SRAM_FaultRecord.mmfar = SCB->MMFAR;
    Backup_SRAM_FaultRecord.bfar = SCB->BFAR;
    Backup_SRAM_FaultRecord.shcsr = SCB->SHCSR;
    Backup_SRAM_UpdateFaultChecksum();
}

void Backup_SRAM_SaveHardFault(const uint32_t *stack_pointer,
                               uint32_t exception_return)
{
    uint32_t stack_address = (uint32_t)stack_pointer;
    bool stack_valid = stack_address >= 0x20000000UL &&
                       stack_address <= 0x2001FFE0UL;

    if(Backup_SRAM_Ready)
    {
        Backup_SRAM_FaultRecord.fault_count++;
        Backup_SRAM_FaultRecord.fault_type = BACKUP_SRAM_FAULT_HARDFAULT;
        Backup_SRAM_FaultRecord.exception_return = exception_return;
        Backup_SRAM_FaultRecord.stack_pointer = stack_address;
        Backup_SRAM_FaultRecord.stacked_r0 = 0U;
        Backup_SRAM_FaultRecord.stacked_r1 = 0U;
        Backup_SRAM_FaultRecord.stacked_r2 = 0U;
        Backup_SRAM_FaultRecord.stacked_r3 = 0U;
        Backup_SRAM_FaultRecord.stacked_r12 = 0U;
        Backup_SRAM_FaultRecord.stacked_lr = 0U;
        Backup_SRAM_FaultRecord.stacked_pc = 0U;
        Backup_SRAM_FaultRecord.stacked_xpsr = 0U;
        if(stack_valid)
        {
            Backup_SRAM_FaultRecord.stacked_r0 = stack_pointer[0];
            Backup_SRAM_FaultRecord.stacked_r1 = stack_pointer[1];
            Backup_SRAM_FaultRecord.stacked_r2 = stack_pointer[2];
            Backup_SRAM_FaultRecord.stacked_r3 = stack_pointer[3];
            Backup_SRAM_FaultRecord.stacked_r12 = stack_pointer[4];
            Backup_SRAM_FaultRecord.stacked_lr = stack_pointer[5];
            Backup_SRAM_FaultRecord.stacked_pc = stack_pointer[6];
            Backup_SRAM_FaultRecord.stacked_xpsr = stack_pointer[7];
        }
        Backup_SRAM_FaultRecord.cfsr = SCB->CFSR;
        Backup_SRAM_FaultRecord.hfsr = SCB->HFSR;
        Backup_SRAM_FaultRecord.dfsr = SCB->DFSR;
        Backup_SRAM_FaultRecord.afsr = SCB->AFSR;
        Backup_SRAM_FaultRecord.mmfar = SCB->MMFAR;
        Backup_SRAM_FaultRecord.bfar = SCB->BFAR;
        Backup_SRAM_FaultRecord.shcsr = SCB->SHCSR;
        Backup_SRAM_UpdateFaultChecksum();
    }

    __DSB();
    NVIC_SystemReset();
    while(1)
    {
    }
}
