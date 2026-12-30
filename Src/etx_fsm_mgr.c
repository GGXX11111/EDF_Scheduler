/**
 ******************************************************************************
 * @file    etx_fsm_mgr.c
 * @brief   有限状态机管理器实现
 ******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/

#include "etx_fsm_mgr.h"
#include "etx_base.h"

/* Private constants ---------------------------------------------------------*/

/* Private types -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Private defines -----------------------------------------------------------*/

/* Private function prototypes ----------------------------------------------*/

static const etx_fsm_transition_t *fsm_find_transition(const etx_fsm_t *fsm, uint32_t event);

/* Exported constants --------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 初始化状态机（静态创建）
 */
etx_fsm_t *etx_fsm_init(etx_fsm_t *fsm,
                uint8_t initial_state,
                const etx_fsm_transition_t *table,
                uint16_t table_size,
                void *user_data)
{
    uint16_t i;

    /* 参数检查 */
    if (fsm == (etx_fsm_t*)NULL ||
        table == (const etx_fsm_transition_t*)NULL ||
        table_size == 0U ||
        initial_state >= ETX_FSM_STATE_SELF ||
        fsm->inited != 0)
    {
        return (etx_fsm_t*)NULL;
    }

    /* 校验转移表 */
    for (i = 0U; i < table_size; i++)
    {
        if ((table[i].from >= ETX_FSM_STATE_SELF) ||
            (table[i].to == ETX_FSM_STATE_NONE) ||
            (table[i].event == ETX_FSM_EVENT_NULL))
        {
            return (etx_fsm_t*)NULL;
        }
    }

    /* 初始化状态机块 */
    fsm->table          = table;
    fsm->table_size     = table_size;
    fsm->initial_state  = initial_state;
    fsm->current_state  = initial_state;
    fsm->user_data      = user_data;
    fsm->busy           = 0;
    fsm->inited         = 1;

    return fsm;
}

/**
 * @brief 派发一个事件
 */
etx_status_t etx_fsm_dispatch(etx_fsm_t *fsm, uint32_t event)
{
    const etx_fsm_transition_t *transition;
    uint32_t irq_key;

    /* 参数检查 */
    if (fsm == (etx_fsm_t*)NULL || 
		fsm->inited == 0 || 
		event == ETX_FSM_EVENT_NULL)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    /* 转移动作内部再次派发，直接拒绝，避免状态被破坏 */
    if (fsm->busy != 0)
    {
        etx_hal_critical_exit(irq_key);

        return ETX_ERR;
    }

    /* 按表顺序查找第一条匹配的转移 */
    transition = fsm_find_transition(fsm, event);

    if (transition == (const etx_fsm_transition_t*)NULL)
    {
        /* 当前状态不响应此事件，状态保持不变 */
        etx_hal_critical_exit(irq_key);

        return ETX_ERR;
    }

    fsm->busy = 1;

    /* 先更新状态，再执行动作，保证动作内查询到的是目标状态 */
    if (transition->to != ETX_FSM_STATE_SELF)
    {
        fsm->current_state = transition->to;
    }

    etx_hal_critical_exit(irq_key);

    /* 动作在临界区外执行 */
    if (transition->action != (etx_fsm_action_t)NULL)
    {
        transition->action(fsm, event);
    }

    irq_key = etx_hal_critical_enter();

    fsm->busy = 0;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 复位状态机到初始状态
 */
etx_status_t etx_fsm_reset(etx_fsm_t *fsm)
{
    uint32_t irq_key;

    /* 参数检查 */
    if (fsm == (etx_fsm_t*)NULL || 
		fsm->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    /* 转移动作执行中不允许复位，避免状态被动作覆盖 */
    if (fsm->busy != 0)
    {
        etx_hal_critical_exit(irq_key);

        return ETX_ERR;
    }

    /* 只恢复状态，不执行任何转移动作 */
    fsm->current_state = fsm->initial_state;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 获取当前状态
 */
uint8_t etx_fsm_get_state(const etx_fsm_t *fsm)
{
    if (fsm == (const etx_fsm_t*)NULL || fsm->inited == 0)
    {
        return ETX_FSM_STATE_NONE;
    }

    return fsm->current_state;
}

/**
 * @brief 判断当前状态
 */
etx_bool_t etx_fsm_is_state(const etx_fsm_t *fsm, uint8_t state)
{
    if (fsm == (const etx_fsm_t*)NULL || fsm->inited == 0)
    {
        return ETX_FALSE;
    }

    return (fsm->current_state == state) ? ETX_TRUE : ETX_FALSE;
}

/* Private functions --------------------------------------------------------*/

/**
 * @brief 查找匹配的转移表项
 * @param fsm   状态机句柄
 * @param event 事件标志
 * @return 找到返回表项指针，未找到返回NULL
 * @note 按表顺序首次匹配，调用者可把高频转移放在表的前部
 */
static const etx_fsm_transition_t *fsm_find_transition(const etx_fsm_t *fsm, uint32_t event)
{
    uint16_t i;

    for (i = 0U; i < fsm->table_size; i++)
    {
        if ((fsm->table[i].from == fsm->current_state) &&
            ((fsm->table[i].event & event) != 0U))
        {
            return &fsm->table[i];
        }
    }

    return (const etx_fsm_transition_t*)NULL;
}
