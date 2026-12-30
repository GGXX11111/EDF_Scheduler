/**
 ******************************************************************************
 * @file    etx_fsm_mgr.h
 * @brief   有限状态机管理器接口
 ******************************************************************************
 */

#ifndef ETX_FSM_MGR_H
#define ETX_FSM_MGR_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/

#include "etx_base.h"

/* Exported constants --------------------------------------------------------*/

/* 保留状态值，用户状态编号不得占用 */
#define ETX_FSM_STATE_NONE		0xFFU	// 无效状态
#define ETX_FSM_STATE_SELF		0xFEU	// 内部转移：保持当前状态

/* 事件空值 */
#define ETX_FSM_EVENT_NULL		0x00000000

/* Exported types ------------------------------------------------------------*/

/* 状态机句柄类型 */
typedef struct etx_fsm etx_fsm_t;

/**
 * @brief 转移动作
 * @param fsm   状态机句柄
 * @param event 触发本次转移的事件
 * @note 在 etx_fsm_dispatch() 内同步执行，执行时 fsm->current_state 已经是目标状态
 * @note 禁止阻塞、禁止耗时循环、禁止在内部再次调用 etx_fsm_dispatch()
 * @note 若本次派发发生在中断上下文，本动作必须是中断安全的
 */
typedef void (*etx_fsm_action_t)(etx_fsm_t *fsm, uint32_t event);

/**
 * @brief 转移表项
 */
typedef struct
{
    uint8_t   from;				// 源状态
    uint32_t   event;			// 触发事件
    uint8_t   to;				// 目标状态，ETX_FSM_STATE_SELF 表示内部转移
    etx_fsm_action_t action;	// 转移动作，可为 NULL
} etx_fsm_transition_t;

/**
 * @brief 状态机控制块
 */
struct etx_fsm
{
    const etx_fsm_transition_t *table;	// 转移表（const，可放入 flash）
    uint16_t table_size;				// 转移表条目数
    volatile uint8_t current_state;		// 当前状态
    uint8_t initial_state;				// 初始状态
    void *user_data;					// 用户上下文，透传给转移动作
    uint8_t inited;						// 初始化标志
    volatile uint8_t busy;				// 重入保护
    uint8_t reserved[2];
};

/* Exported defines ----------------------------------------------------------*/

/**
 * @brief 定义状态机控制块，零初始化
 */
#define ETX_FSM_DEFINE(fsm)			etx_fsm_t fsm = {0}

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 初始化状态机（静态创建）
 * @param fsm           调用者提供的控制块，必须零初始化
 * @param initial_state 初始状态
 * @param table         转移表，必须为 const 静态数组
 * @param table_size    转移表条目数
 * @param user_data     用户上下文指针，可为 NULL
 * @return 成功返回 fsm，参数无效、转移表非法或重复初始化返回 NULL
 * @note initial_state 必须是有效状态（0x00 ~ 0xFD），不能为 ETX_FSM_STATE_SELF / ETX_FSM_STATE_NONE
 * @note 初始化时逐条校验转移表：from 必须为有效状态，to 不得为 ETX_FSM_STATE_NONE，
 *       event 不得为 ETX_FSM_EVENT_NULL，否则返回 NULL
 * @note 初始化后fsm处于 initial_state，但不执行任何动作；
 *       需要进入初始状态的初始化动作时，由调用者在 etx_fsm_init() 之后自行完成
 * @note 初始化后长期存在，没有对应的销毁接口
 * @note 禁止在中断上下文调用
 */
etx_fsm_t *etx_fsm_init(etx_fsm_t *fsm,
                uint8_t initial_state,
                const etx_fsm_transition_t *table,
                uint16_t table_size,
                void *user_data);

/**
 * @brief 派发一个事件
 * @param fsm   状态机句柄
 * @param event 事件标志，一次只应包含一个事件位
 * @return 发生转移返回 ETX_OK；无匹配转移、busy 重入或参数无效返回 ETX_ERR
 * @note 按转移表顺序查找第一条 from 与当前状态匹配、且 event 位与运算非零的条目
 * @note 先更新 current_state，再执行转移动作
 * @note 转移动作为 NULL 时只改变状态
 * @note 允许在中断上下文调用，此时要求转移动作同样中断安全
 * @note 执行上下文独占：控制块中的 busy 只是重入保护，不提供跨上下文互斥。
 *       同一个 etx_fsm_t 实例只允许由一个执行上下文调用本函数——任务 handler、
 *       某一个固定 ISR，或某一组不会相互抢占的同优先级 ISR，三者只可选其一。
 * @note 转移动作在本函数内同步执行，外层临界区包住本函数时也会包住动作；
 *       任务与中断共享实例时，推荐中断侧用 etx_task_set_event() 交给任务统一派发
 * @note 单事件位与不重入的约定由调用者保证，框架内部不做断言或检查
 */
etx_status_t etx_fsm_dispatch(etx_fsm_t *fsm, uint32_t event);

/**
 * @brief 复位状态机到初始状态
 * @param fsm 状态机句柄
 * @return 成功返回 ETX_OK；参数无效、未初始化或 busy 重入返回 ETX_ERR
 * @note 只修改 current_state 为 initial_state，不执行任何转移动作；
 *       需要恢复初始状态的初始化动作时由调用者自行完成
 * @note 与 etx_fsm_dispatch() 必须处于同一执行上下文，不可在转移动作内调用
 */
etx_status_t etx_fsm_reset(etx_fsm_t *fsm);

/**
 * @brief 获取当前状态
 * @param fsm 状态机句柄
 * @return 当前状态，参数无效返回 ETX_FSM_STATE_NONE
 * @note 允许在中断上下文调用
 */
uint8_t etx_fsm_get_state(const etx_fsm_t *fsm);

/**
 * @brief 判断当前状态
 * @param fsm   状态机句柄
 * @param state 待比较的状态
 * @return 相等返回 ETX_TRUE，否则返回 ETX_FALSE
 * @note 允许在中断上下文调用
 */
etx_bool_t etx_fsm_is_state(const etx_fsm_t *fsm, uint8_t state);

#ifdef __cplusplus
}
#endif

#endif /* ETX_FSM_MGR_H */
