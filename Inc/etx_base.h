/**
 ******************************************************************************
 * @file    etx_base.h
 * @brief   框架基础：临界区、时基、空闲任务钩子实现
 ******************************************************************************
 */

#ifndef ETX_BASE_H
#define ETX_BASE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "stm32g0xx.h"

/* Exported constants --------------------------------------------------------*/

/* 系统时基节拍频率 */
#ifndef ETX_TICK_FREQ_HZ
	#define ETX_TICK_FREQ_HZ        1000		// 系统时钟节拍频率（Hz），典型值1000（1kHz，每tick 1ms）
#endif

/* Exported types ------------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* 全局节拍计数 */
extern volatile uint32_t g_etx_sys_tick;

/* Exported defines ----------------------------------------------------------*/

/**
 * @brief 通用执行结果状态码
 */
typedef enum etx_status
{
    ETX_ERR  = 0,	// 失败
    ETX_OK   = 1	// 成功
} etx_status_t;

/**
 * @brief 布尔类型
 */
typedef enum etx_bool
{
    ETX_FALSE = 0,	// 假
    ETX_TRUE  = 1	// 真
} etx_bool_t;

/**
 * @brief 进入临界区
 * @note 返回进入前保存的中断状态字 key
 */
static inline uint32_t etx_hal_critical_enter(void)
{
    uint32_t key = __get_PRIMASK();
    __disable_irq();
    return key;
}

/**
 * @brief 退出临界区
 * @note 恢复进入临界区前保存的中断状态字 key
 */
static inline void etx_hal_critical_exit(uint32_t key)
{
    __set_PRIMASK(key);
}

/* 原子操作 */
#ifndef ETX_ATOMIC_ADD
	#define ETX_ATOMIC_ADD(ptr, val)             	do { uint32_t _irq_key = etx_hal_critical_enter(); *(ptr) += (val); etx_hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ETX_ATOMIC_SUB
	#define ETX_ATOMIC_SUB(ptr, val)             	do { uint32_t _irq_key = etx_hal_critical_enter(); *(ptr) -= (val); etx_hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ETX_ATOMIC_INC
	#define ETX_ATOMIC_INC(ptr)                  	do { uint32_t _irq_key = etx_hal_critical_enter(); *(ptr) += 1; etx_hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ETX_ATOMIC_DEC
	#define ETX_ATOMIC_DEC(ptr)                  	do { uint32_t _irq_key = etx_hal_critical_enter(); *(ptr) -= 1; etx_hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ETX_ATOMIC_OR
	#define ETX_ATOMIC_OR(ptr, val)              	do { uint32_t _irq_key = etx_hal_critical_enter(); *(ptr) |= (val); etx_hal_critical_exit(_irq_key); } while (0)
#endif
#ifndef ETX_ATOMIC_AND
	#define ETX_ATOMIC_AND(ptr, val)             	do { uint32_t _irq_key = etx_hal_critical_enter(); *(ptr) &= (val); etx_hal_critical_exit(_irq_key); } while (0)
#endif

/* 空闲任务钩子 */
#ifndef ETX_IDLE_HOOK
    #define ETX_IDLE_HOOK()                     do { } while (0)
#endif

/* 获取全局节拍计数 */
#define ETX_TICK_GET()                          (g_etx_sys_tick)

/* 计算两个节拍值之差 */
#define ETX_TICK_DIFF(now, old)                 ((uint32_t)((now) - (old)))

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 硬件定时器初始化
 * @param tick_freq 系统时钟基准频率（Hz），如1000表示1ms时钟基准
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 */
etx_status_t etx_hal_timer_init(uint32_t tick_freq);

/**
 * @brief 硬件定时器退初始化
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 */
etx_status_t etx_hal_timer_deinit(void);

/**
 * @brief 硬件定时器启动
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 */
etx_status_t etx_hal_timer_start(void);

/**
 * @brief 硬件定时器停止
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 */
etx_status_t etx_hal_timer_stop(void);

/**
 * @brief 硬件定时器中断服务函数
 * @note 由 硬件定时器到期 Handler 调用，在中断上下文中执行
 */
void etx_hal_timer_isr(void);

/**
 * @brief 初始化并启动硬件节拍定时器
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note 内部调用 etx_hal_timer_init(ETX_TICK_FREQ_HZ) 与 etx_hal_timer_start()
 * @note 必须在 etx_task_scheduler_start() 之前调用；未调用时 g_etx_sys_tick 不递增，
 *       所有软件定时器都不会到期
 */
etx_status_t etx_base_init(void);

#ifdef __cplusplus
}
#endif

#endif /* ETX_BASE_H */
