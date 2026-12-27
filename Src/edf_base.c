/**
 ******************************************************************************
 * @file    edf_base.c
 * @brief   框架基础实现：全局时基计数与硬件定时器移植层
 ******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/

#include "edf_base.h"

/* Private constants ---------------------------------------------------------*/

/* Private types -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Private defines -----------------------------------------------------------*/

/* Private function prototypes ----------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* 全局节拍计数 */
volatile uint32_t g_hal_sys_tick = 0;

/* Exported functions --------------------------------------------------------*/

/* 软件定时器更新函数（由timer_mgr模块提供） */
extern void timer_update(void);

/**
 * @brief 硬件定时器初始化
 * @param tick_freq 系统时钟基准频率（Hz），如1000表示1ms时钟基准
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 * @note 更换 MCU 时需重写此函数
 */
edf_status_t hal_timer_init(uint32_t tick_freq)
{
	(void)tick_freq;
	return EDF_ERR;
}

/**
 * @brief 硬件定时器退初始化
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 * @note 更换 MCU 时需重写此函数
 */
edf_status_t hal_timer_deinit(void)
{
	return EDF_OK;
}

/**
 * @brief 硬件定时器启动
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 * @note 更换 MCU 时需重写此函数
 */
edf_status_t hal_timer_start(void)
{
	return EDF_ERR;
}

/**
 * @brief 硬件定时器停止
 * @return EDF_OK
 * @note 更换 MCU 时需重写此函数
 */
edf_status_t hal_timer_stop(void)
{
	return EDF_OK;
}

/**
 * @brief 硬件定时器中断服务函数
 * @note 由 硬件定时器到期 Handler 调用，在中断上下文中执行
 */
void hal_timer_isr(void)
{
    g_hal_sys_tick++;
    timer_update();
}

/**
 * @brief 初始化并启动硬件节拍定时器
 */
edf_status_t edf_base_init(void)
{
    if (hal_timer_init(EDF_TICK_FREQ_HZ) != EDF_OK)
    {
        return EDF_ERR;
    }

    if (hal_timer_start() != EDF_OK)
    {
        return EDF_ERR;
    }

    return EDF_OK;
}

/* Private functions --------------------------------------------------------*/
