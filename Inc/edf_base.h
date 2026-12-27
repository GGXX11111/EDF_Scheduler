/**
 ******************************************************************************
 * @file    edf_base.h
 * @brief   框架基础：临界区、时基、空闲任务钩子实现
 ******************************************************************************
 */

#ifndef EDF_BASE_H
#define EDF_BASE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* 当前移植层（STM32G0）依赖的 CMSIS / HAL 头 */
#include "stm32g0xx.h"

/* Exported constants --------------------------------------------------------*/

/* 系统时基节拍频率 */
#ifndef EDF_TICK_FREQ_HZ
	#define EDF_TICK_FREQ_HZ        1000		// 系统时钟节拍频率（Hz），典型值1000（1kHz，每tick 1ms）
#endif

/* Exported types ------------------------------------------------------------*/

/* hal_size_t数据类型 */
typedef uint32_t	hal_size_t;

/* Exported variables --------------------------------------------------------*/

/* 全局节拍计数 */
extern volatile uint32_t g_hal_sys_tick;

/* Exported defines ----------------------------------------------------------*/

/**
 * @brief 通用执行结果状态码
 */
typedef enum edf_status
{
    EDF_ERR  = 0,       // 失败
    EDF_OK   = 1        // 成功
} edf_status_t;

/**
 * @brief 布尔类型
 */
typedef enum edf_bool
{
    EDF_FALSE = 0,      // 假
    EDF_TRUE  = 1       // 真
} edf_bool_t;

/**
 * @brief 进入临界区
 * @note 返回进入前保存的中断状态字 key
 * @note STM32G0 移植：保存/恢复 PRIMASK（屏蔽全部可屏蔽中断）
 */
static inline uint32_t hal_critical_enter(void)
{
    uint32_t key = __get_PRIMASK();
    __disable_irq();
    return key;
}

/**
 * @brief 退出临界区
 * @note 恢复进入临界区前保存的中断状态字 key
 * @note STM32G0 移植：保存/恢复 PRIMASK（屏蔽全部可屏蔽中断）
 */
static inline void hal_critical_exit(uint32_t key)
{
    __set_PRIMASK(key);
}

/* 原子操作 */
#ifndef ATOMIC_ADD
	#define ATOMIC_ADD(ptr, val)             	do { uint32_t _irq_key = hal_critical_enter(); *(ptr) += (val); hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ATOMIC_SUB
	#define ATOMIC_SUB(ptr, val)             	do { uint32_t _irq_key = hal_critical_enter(); *(ptr) -= (val); hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ATOMIC_INC
	#define ATOMIC_INC(ptr)                  	do { uint32_t _irq_key = hal_critical_enter(); *(ptr) += 1; hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ATOMIC_DEC
	#define ATOMIC_DEC(ptr)                  	do { uint32_t _irq_key = hal_critical_enter(); *(ptr) -= 1; hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ATOMIC_OR
	#define ATOMIC_OR(ptr, val)              	do { uint32_t _irq_key = hal_critical_enter(); *(ptr) |= (val); hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ATOMIC_AND
	#define ATOMIC_AND(ptr, val)             	do { uint32_t _irq_key = hal_critical_enter(); *(ptr) &= (val); hal_critical_exit(_irq_key); } while (0)
#endif

/* 空闲任务钩子：无就绪任务时进入低功耗等待 */
#ifndef EDF_IDLE_HOOK
    #define EDF_IDLE_HOOK()                     __WFI()
#endif

/* 获取全局节拍计数 */
#define EDF_TICK_GET()                          (g_hal_sys_tick)

/* 计算两个节拍值之差 */
#define EDF_TICK_DIFF(now, old)                 ((uint32_t)((now) - (old)))

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 硬件定时器初始化
 * @param tick_freq 系统时钟基准频率（Hz），如1000表示1ms时钟基准
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 */
edf_status_t hal_timer_init(uint32_t tick_freq);

/**
 * @brief 硬件定时器退初始化
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 */
edf_status_t hal_timer_deinit(void);

/**
 * @brief 硬件定时器启动
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 */
edf_status_t hal_timer_start(void);

/**
 * @brief 硬件定时器停止
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 */
edf_status_t hal_timer_stop(void);

/**
 * @brief 硬件定时器中断服务函数
 * @note 由 硬件定时器到期 Handler 调用，在中断上下文中执行
 */
void hal_timer_isr(void);

/**
 * @brief 初始化并启动硬件节拍定时器
 * @return 成功返回EDF_OK，失败返回EDF_ERR
 * @note 内部调用 hal_timer_init(EDF_TICK_FREQ_HZ) 与 hal_timer_start()
 * @note 必须在 task_scheduler_start() 之前调用；未调用时 g_hal_sys_tick 不递增，
 *       所有软件定时器都不会到期
 */
edf_status_t edf_base_init(void);

#ifdef __cplusplus
}
#endif

#endif /* EDF_BASE_H */
