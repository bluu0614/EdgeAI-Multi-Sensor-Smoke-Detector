/*
 * Copyright (c) 2023, Texas Instruments Incorporated - http://www.ti.com
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * *  Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * *  Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * *  Neither the name of Texas Instruments Incorporated nor the names of
 *    its contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 *  ============ ti_msp_dl_config.h =============
 *  Configured MSPM0 DriverLib module declarations
 *
 *  DO NOT EDIT - This file is generated for the MSPM0G518X
 *  by the SysConfig tool.
 */
#ifndef ti_msp_dl_config_h
#define ti_msp_dl_config_h

#define CONFIG_MSPM0G518X
#define CONFIG_MSPM0G5187

#if defined(__ti_version__) || defined(__TI_COMPILER_VERSION__)
#define SYSCONFIG_WEAK __attribute__((weak))
#elif defined(__IAR_SYSTEMS_ICC__)
#define SYSCONFIG_WEAK __weak
#elif defined(__GNUC__)
#define SYSCONFIG_WEAK __attribute__((weak))
#endif

#include <ti/devices/msp/msp.h>
#include <ti/driverlib/driverlib.h>
#include <ti/driverlib/m0p/dl_core.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 *  ======== SYSCFG_DL_init ========
 *  Perform all required MSP DL initialization
 *
 *  This function should be called once at a point before any use of
 *  MSP DL.
 */


/* clang-format off */

#define POWER_STARTUP_DELAY                                                (16)



#define CPUCLK_FREQ                                                     32000000




/* Defines for HDC_I2C */
#define HDC_I2C_INST                                                         UC1
#define HDC_I2C_INST_IRQHandler                                   UC1_IRQHandler
#define HDC_I2C_INST_INT_IRQN                                       UC1_INT_IRQn
#define HDC_I2C_BUS_SPEED_HZ                                              100000
#define GPIO_HDC_I2C_SDA_PORT                                              GPIOA
#define GPIO_HDC_I2C_SDA_PIN                                       DL_GPIO_PIN_8
#define GPIO_HDC_I2C_IOMUX_SDA                                   (IOMUX_PINCM19)
#define GPIO_HDC_I2C_IOMUX_SDA_FUNC                     IOMUX_PINCM19_PF_UC1_SDA
#define GPIO_HDC_I2C_SCL_PORT                                              GPIOA
#define GPIO_HDC_I2C_SCL_PIN                                       DL_GPIO_PIN_9
#define GPIO_HDC_I2C_IOMUX_SCL                                   (IOMUX_PINCM20)
#define GPIO_HDC_I2C_IOMUX_SCL_FUNC                     IOMUX_PINCM20_PF_UC1_SCL


/* Defines for CONSOLE */
#define CONSOLE_INST                                                         UC0
#define CONSOLE_INST_FREQUENCY                                          32000000
#define CONSOLE_INST_IRQHandler                                   UC0_IRQHandler
#define CONSOLE_INST_INT_IRQN                                       UC0_INT_IRQn
#define GPIO_CONSOLE_RX_PORT                                               GPIOA
#define GPIO_CONSOLE_TX_PORT                                               GPIOA
#define GPIO_CONSOLE_RX_PIN                                       DL_GPIO_PIN_11
#define GPIO_CONSOLE_TX_PIN                                       DL_GPIO_PIN_10
#define GPIO_CONSOLE_IOMUX_RX                                    (IOMUX_PINCM22)
#define GPIO_CONSOLE_IOMUX_TX                                    (IOMUX_PINCM21)
#define GPIO_CONSOLE_IOMUX_RX_FUNC                       IOMUX_PINCM22_PF_UC0_RX
#define GPIO_CONSOLE_IOMUX_TX_FUNC                       IOMUX_PINCM21_PF_UC0_TX
#define CONSOLE_BAUD_RATE                                               (115200)
#define CONSOLE_IBRD_32_MHZ_115200_BAUD                                     (17)
#define CONSOLE_FBRD_32_MHZ_115200_BAUD                                     (23)





/* Defines for ADC12_0 */
#define ADC12_0_INST                                                        ADC0
#define ADC12_0_INST_IRQHandler                                  ADC0_IRQHandler
#define ADC12_0_INST_INT_IRQN                                    (ADC0_INT_IRQn)
#define ADC12_0_ADCMEM_0                                      DL_ADC12_MEM_IDX_0
#define ADC12_0_ADCMEM_0_REF              DL_ADC12_REFERENCE_VOLTAGE_INTREF_VSSA
#define ADC12_0_ADCMEM_1                                      DL_ADC12_MEM_IDX_1
#define ADC12_0_ADCMEM_1_REF              DL_ADC12_REFERENCE_VOLTAGE_INTREF_VSSA
#define GPIO_ADC12_0_C5_PORT                                               GPIOB
#define GPIO_ADC12_0_C5_PIN                                       DL_GPIO_PIN_24
#define GPIO_ADC12_0_IOMUX_C5                                    (IOMUX_PINCM52)
#define GPIO_ADC12_0_IOMUX_C5_FUNC                (IOMUX_PINCM52_PF_UNCONNECTED)
#define GPIO_ADC12_0_C2_PORT                                               GPIOA
#define GPIO_ADC12_0_C2_PIN                                       DL_GPIO_PIN_25
#define GPIO_ADC12_0_IOMUX_C2                                    (IOMUX_PINCM55)
#define GPIO_ADC12_0_IOMUX_C2_FUNC                (IOMUX_PINCM55_PF_UNCONNECTED)


/* Defines for VREF */
#define VREF_VOLTAGE_MV                                                     2500
#define VREF_READY_DELAY                                                   (320)




/* Port definition for Pin Group OP_CTRL */
#define OP_CTRL_PORT                                                     (GPIOB)

/* Defines for IR_EN: GPIOB.4 with pinCMx 17 on package pin 52 */
#define OP_CTRL_IR_EN_PIN                                        (DL_GPIO_PIN_4)
#define OP_CTRL_IR_EN_IOMUX                                      (IOMUX_PINCM17)
/* Defines for BLUE_EN: GPIOB.5 with pinCMx 18 on package pin 53 */
#define OP_CTRL_BLUE_EN_PIN                                      (DL_GPIO_PIN_5)
#define OP_CTRL_BLUE_EN_IOMUX                                    (IOMUX_PINCM18)




/* clang-format on */

void SYSCFG_DL_init(void);
void SYSCFG_DL_initPower(void);
void SYSCFG_DL_GPIO_init(void);
void SYSCFG_DL_SYSCTL_init(void);
void SYSCFG_DL_HDC_I2C_init(void);
void SYSCFG_DL_CONSOLE_init(void);
void SYSCFG_DL_ADC12_0_init(void);
void SYSCFG_DL_VREF_init(void);

void SYSCFG_DL_SYSTICK_init(void);

bool SYSCFG_DL_saveConfiguration(void);
bool SYSCFG_DL_restoreConfiguration(void);

#ifdef __cplusplus
}
#endif

#endif /* ti_msp_dl_config_h */
