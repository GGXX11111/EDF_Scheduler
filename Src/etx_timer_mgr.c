/**
 ******************************************************************************
 * @file    etx_timer_mgr.c
 * @brief   定时器管理器实现
 ******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/

#include "etx_timer_mgr.h"
#include "etx_base.h"

/* Private constants ---------------------------------------------------------*/

/* Private types -------------------------------------------------------------*/

/* 软件定时器双向链表 */
typedef struct timer_list
{
    etx_timer_t * volatile head;    // 链表头指针
    etx_timer_t * volatile tail;    // 链表尾指针
} timer_list_t;

/* Private variables ---------------------------------------------------------*/

/* 全局软件定时器双向链表 */
static timer_list_t g_timer_list = {0};

/* Private defines -----------------------------------------------------------*/

/* Private function prototypes ----------------------------------------------*/

/* 静态函数声明 */
static void dlist_remove(etx_timer_t *timer);
static void dlist_push_back(etx_timer_t *timer);
static void delta_insert(etx_timer_t *timer);
static void delta_splice_out(etx_timer_t *timer);

/* Exported constants --------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

/* 软件定时器管理 */

/**
 * @brief 初始化定时器（静态创建）
 */
etx_timer_t *etx_timer_init(etx_timer_t *timer,
                    etx_timer_mode_t timer_mode,
                    uint32_t timer_reload,
                    etx_task_t *notify_task,
                    uint32_t notify_event,
                    etx_timer_action_func_t real_time_action)
{
    /* 参数检查 */
    if (timer == (etx_timer_t*)NULL || 
		timer_reload == 0 || 
    	(timer_mode != ETX_TIMER_MODE_SINGLE && 
		timer_mode != ETX_TIMER_MODE_PERIODIC) || 
		timer->inited != 0)
    {
        return (etx_timer_t*)NULL;
    }

    /* 初始化定时器块 */
    timer->next 			= (etx_timer_t*)NULL;
    timer->prev 			= (etx_timer_t*)NULL;
    timer->timer_mode 		= timer_mode;
    timer->timer_reload 	= timer_reload;
    timer->delta_ticks 		= 0;
    timer->timer_status 	= ETX_TIMER_STATUS_IDLE;
    timer->notify_task 		= notify_task;
    timer->notify_event 	= notify_event;
    timer->real_time_action = real_time_action;
    timer->inited 			= 1;

    return timer;
}

/**
 * @brief 启动定时器
 */
etx_status_t etx_timer_start(etx_timer_t *timer)
{
    uint32_t irq_key;

    /* 参数检查 */
    if (timer == (etx_timer_t*)NULL || 
		timer->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    if (timer->timer_status != ETX_TIMER_STATUS_RUNNING)
    {
        /* 设置运行参数并插入 delta 链表 */
        timer->timer_status = ETX_TIMER_STATUS_RUNNING;
        timer->delta_ticks = timer->timer_reload;
        delta_insert(timer);
    }

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 停止定时器
 */
etx_status_t etx_timer_stop(etx_timer_t *timer)
{
    uint32_t irq_key;

    /* 参数检查 */
    if (timer == (etx_timer_t*)NULL || 
		timer->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    if (timer->timer_status == ETX_TIMER_STATUS_RUNNING)
    {
        /* 从链表中摘除定时器（自动补偿后继delta） */
        delta_splice_out(timer);

        timer->timer_status = ETX_TIMER_STATUS_STOPPED;
        timer->delta_ticks = 0;
    }
    else if (timer->timer_status == ETX_TIMER_STATUS_EXPIRED)
    {
        /* 显式停止已到期定时器，统一为 STOPPED */
        timer->timer_status = ETX_TIMER_STATUS_STOPPED;
        timer->delta_ticks = 0;
    }
	else
	{
		/* timer->timer_status == ETX_TIMER_STATUS_IDLE 
		   timer->timer_status == ETX_TIMER_STATUS_STOPPED
		   无需处理 */
	}

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 修改定时器模式
 */
etx_status_t etx_timer_set_mode(etx_timer_t *timer, etx_timer_mode_t timer_mode)
{
    uint32_t irq_key;

    /* 参数检查 */
    if (timer == (etx_timer_t*)NULL || 
		timer->inited == 0 || 
    	(timer_mode != ETX_TIMER_MODE_SINGLE && 
		timer_mode != ETX_TIMER_MODE_PERIODIC))
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    timer->timer_mode = timer_mode;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 修改定时器重载值
 */
etx_status_t etx_timer_set_reload(etx_timer_t *timer, uint32_t timer_reload)
{
    uint32_t irq_key;

    /* 参数检查 */
    if (timer == (etx_timer_t*)NULL || 
		timer->inited == 0 || 
		timer_reload == 0U)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    timer->timer_reload = timer_reload;

    /* 运行中：摘除后按新周期重新插入，旧周期的剩余节拍作废 */
    if (timer->timer_status == ETX_TIMER_STATUS_RUNNING)
    {
        delta_splice_out(timer);
        timer->delta_ticks = timer_reload;
        delta_insert(timer);
    }

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 获取定时器状态
 */
etx_timer_status_t etx_timer_get_status(const etx_timer_t *timer)
{
    etx_timer_status_t status;
    uint32_t irq_key;

    if (timer == (const etx_timer_t*)NULL || timer->inited == 0)
    {
        return ETX_TIMER_STATUS_IDLE;
    }

    irq_key = etx_hal_critical_enter();

    status = timer->timer_status;

    etx_hal_critical_exit(irq_key);

    return status;
}

/**
 * @brief 定时器更新函数，应该在系统时钟中断服务程序中调用
 *
 * 处理流程：
 *   1. 在临界区内将头节点 delta_ticks 递减一次
 *   2. 循环处理所有 delta_ticks==0 的到期定时器：临界区内维护链表，临界区外执行回调与事件通知
 */
void etx_timer_update(void)
{
    etx_timer_t *head;
    etx_task_t *notify_task = (etx_task_t*)NULL;
    uint32_t notify_event = ETX_EVENT_NULL;
    uint32_t irq_key;

    /* 1. 每个 tick 只对当前头节点递减一次 delta */
    irq_key = etx_hal_critical_enter();
    if ((g_timer_list.head != (etx_timer_t*)NULL) &&
        (g_timer_list.head->delta_ticks > 0U))
    {
        g_timer_list.head->delta_ticks--;
    }
    etx_hal_critical_exit(irq_key);

    /* 2. 逐个处理本拍到期的定时器：锁内维护链表，锁外执行回调与通知 */
	for (;;)
    {
        irq_key = etx_hal_critical_enter();

        head = g_timer_list.head;
        if ((head == (etx_timer_t*)NULL) ||
            (head->timer_status != ETX_TIMER_STATUS_RUNNING) ||
            (head->delta_ticks != 0U))
        {
            etx_hal_critical_exit(irq_key);
            break;
        }

        notify_task  = head->notify_task;
        notify_event = head->notify_event;

        if ((head->timer_mode == ETX_TIMER_MODE_PERIODIC) &&
            (head->timer_reload > 0U))
        {
            /* 周期定时器：摘除后重新插入 */
            delta_splice_out(head);
            head->delta_ticks = head->timer_reload;
            delta_insert(head);
        }
        else
        {
            /* 单次定时器，或周期定时器 reload 为 0（异常情况）：
               摘除并置 EXPIRED，避免 delta_ticks 恒为 0 导致死循环 */
            delta_splice_out(head);
            head->timer_status = ETX_TIMER_STATUS_EXPIRED;
        }

        etx_hal_critical_exit(irq_key);

        /* 实时动作在临界区外执行（仍处于定时器中断上下文），务必简短 */
        if (head->real_time_action != (etx_timer_action_func_t)NULL)
        {
            head->real_time_action(head);
        }

        /* 回调中若显式调用 etx_timer_stop() 停掉本定时器，不再发送本次超时事件 */
        if (head->timer_status != ETX_TIMER_STATUS_STOPPED)
        {
            etx_task_set_event(notify_task, notify_event);
        }
    }
}

/* Private functions --------------------------------------------------------*/

/**
 * @brief 将定时器追加到双向链表尾部
 * @param timer 待追加的定时器
 */
static void dlist_push_back(etx_timer_t *timer)
{
    timer->next = (etx_timer_t*)NULL;

    if (g_timer_list.head == (etx_timer_t*)NULL)
    {
        /* 空链表 */
        timer->prev = (etx_timer_t*)NULL;
        g_timer_list.head = timer;
    }
    else
    {
        /* 接到尾节点后 */
        g_timer_list.tail->next = timer;
        timer->prev = g_timer_list.tail;
    }

    g_timer_list.tail = timer;
}

/**
 * @brief 从双向链表中移除指定定时器（不处理 delta 补偿）
 * @param timer 待移除的定时器
 */
static void dlist_remove(etx_timer_t *timer)
{
    /* 处理前驱节点 */
    if (timer->prev != (etx_timer_t*)NULL)
    {
        timer->prev->next = timer->next;
    }
    else
    {
        /* timer 是头节点 */
        g_timer_list.head = timer->next;
    }

    /* 处理后继节点 */
    if (timer->next != (etx_timer_t*)NULL)
    {
        timer->next->prev = timer->prev;
    }
    else
    {
        /* timer 是尾节点 */
        g_timer_list.tail = timer->prev;
    }

    timer->next = (etx_timer_t*)NULL;
    timer->prev = (etx_timer_t*)NULL;
}

/**
 * @brief 将定时器按 delta 值插入链表（有序插入，维护 delta 链）
 * @param timer 待插入的定时器（delta_ticks 已设为期望值）
 * @note 插入后自动调整后继节点的 delta 偏移
 */
static void delta_insert(etx_timer_t *timer)
{
    etx_timer_t *pos;
    uint32_t remaining = timer->delta_ticks;

    /* 遍历RUNNING区，找到插入位置（按绝对到期时间递增） */
    pos = g_timer_list.head;
    while (pos != (etx_timer_t*)NULL &&
           pos->timer_status == ETX_TIMER_STATUS_RUNNING)
    {
        if (remaining < pos->delta_ticks)
        {
            break;
        }
        remaining -= pos->delta_ticks;
        pos = pos->next;
    }

    /* 在 pos 之前插入 timer */
    timer->delta_ticks = remaining;
    timer->next = pos;

    if (pos != (etx_timer_t*)NULL)
    {
        /* 插入到 pos 之前 */
        timer->prev = pos->prev;
        if (timer->prev != (etx_timer_t*)NULL)
        {
            timer->prev->next = timer;
        }
        else
        {
            /* pos 是头节点，timer 成为新头节点 */
            g_timer_list.head = timer;
        }
        pos->prev = timer;
        /* 调整后继节点的 delta 偏移（仅RUNNING节点需要补偿） */
        if (pos->timer_status == ETX_TIMER_STATUS_RUNNING)
        {
            pos->delta_ticks -= remaining;
        }
    }
    else
    {
        /* 插入到链表尾部（pos == NULL，到期时间最晚） */
        dlist_push_back(timer);
    }
}

/**
 * @brief 从 delta 链表中摘除定时器，自动补偿后继节点的 delta
 * @param timer 待摘除的定时器
 */
static void delta_splice_out(etx_timer_t *timer)
{
    /* delta 补偿给后继 RUNNING 节点（IDLE节点不参与delta链） */
    if (timer->next != (etx_timer_t*)NULL &&
        timer->next->timer_status == ETX_TIMER_STATUS_RUNNING)
    {
        timer->next->delta_ticks += timer->delta_ticks;
    }

    dlist_remove(timer);
    timer->delta_ticks = 0;
}
