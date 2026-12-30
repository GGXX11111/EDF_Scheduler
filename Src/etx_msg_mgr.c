/**
 ******************************************************************************
 * @file    etx_msg_mgr.c
 * @brief   消息管理器实现
 ******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/

#include "etx_msg_mgr.h"
#include "etx_base.h"

/* Private constants ---------------------------------------------------------*/

/* Private types -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Private defines -----------------------------------------------------------*/

/**
 * @brief 检查队列容量是否为 2 的幂（内部索引取模依赖此约束）
 */
#define QUEUE_CAP_IS_POW2(n)    (((n) != 0) && (((n) & ((n) - 1U)) == 0U))

/* Private function prototypes ----------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 初始化消息队列（静态创建）
 */
etx_msg_queue_t *etx_msg_queue_init(etx_msg_queue_t *queue,
                            uint8_t *buffer,
                            uint16_t msg_size,
                            uint16_t capacity,
                            etx_task_t *notify_task,
                            uint32_t notify_event)
{
    /* 参数检查 */
    if (queue == (etx_msg_queue_t*)NULL || 
		buffer == (uint8_t*)NULL || 
        msg_size == 0 || 
		capacity == 0 || 
		!QUEUE_CAP_IS_POW2(capacity) || 
		queue->inited != 0)
    {
        return (etx_msg_queue_t*)NULL;
    }

    /* 初始化消息队列 */
    queue->buffer 		= buffer;
    queue->msg_size     = msg_size;
    queue->capacity     = capacity;
    queue->head         = 0;
    queue->tail         = 0;
    queue->count        = 0;
    queue->notify_task  = notify_task;
    queue->notify_event = notify_event;
    queue->inited       = 1;

    return queue;
}

/**
 * @brief 发送消息到队列（拷贝固定长度数据）
 */
etx_status_t etx_msg_queue_send(etx_msg_queue_t *queue, const void *data)
{
    uint16_t i;
    uint32_t base;
    uint32_t irq_key;

    /* 参数检查 */
    if (queue == (etx_msg_queue_t*)NULL || 
		queue->inited == 0 || 
		data == (const void*)NULL)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    /* 队列满 */
    if (queue->count >= queue->capacity)
    {
        etx_hal_critical_exit(irq_key);

        return ETX_ERR;
    }

    /* 拷贝固定长度数据到写指针位置 */
    base = (uint32_t)queue->tail * queue->msg_size;
    for (i = 0; i < queue->msg_size; i++)
    {
        queue->buffer[base + i] = ((const uint8_t*)data)[i];
    }

    /* 移动写指针 */
    queue->tail = ((queue->tail + 1U) & (queue->capacity - 1U));
    queue->count++;

    etx_hal_critical_exit(irq_key);

    /* 触发绑定任务的消息事件 */
    if (queue->notify_task != (etx_task_t*)NULL)
    {
        etx_task_set_event(queue->notify_task, queue->notify_event);
    }

    return ETX_OK;
}

/**
 * @brief 从队列接收消息（拷贝固定长度数据）
 */
etx_status_t etx_msg_queue_recv(etx_msg_queue_t *queue, void *out)
{
    uint16_t i;
    uint32_t base;
    uint32_t irq_key;

    /* 参数检查 */
    if (queue == (etx_msg_queue_t*)NULL || 
		queue->inited == 0 || 
		out == (void*)NULL)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    /* 队列空 */
    if (queue->count == 0)
    {
        etx_hal_critical_exit(irq_key);

        return ETX_ERR;
    }

    /* 从读指针位置拷贝固定长度数据 */
    base = (uint32_t)queue->head * queue->msg_size;
    for (i = 0; i < queue->msg_size; i++)
    {
        ((uint8_t*)out)[i] = queue->buffer[base + i];
    }

    /* 移动读指针 */
    queue->head = ((queue->head + 1U) & (queue->capacity - 1U));
    queue->count--;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 窥视队首消息
 */
etx_status_t etx_msg_queue_peek(etx_msg_queue_t *queue, void *out)
{
    uint16_t i;
    uint32_t base;
    uint32_t irq_key;

    if (queue == (etx_msg_queue_t*)NULL || 
		queue->inited == 0 || 
		out == (void*)NULL)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    /* 队列空 */
    if (queue->count == 0)
    {
        etx_hal_critical_exit(irq_key);

        return ETX_ERR;
    }

    /* 从读指针位置拷贝固定长度数据 */
    base = (uint32_t)queue->head * queue->msg_size;
    for (i = 0; i < queue->msg_size; i++)
    {
        ((uint8_t*)out)[i] = queue->buffer[base + i];
    }

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 获取队列当前消息数
 */
uint16_t etx_msg_queue_get_count(etx_msg_queue_t *queue)
{
	uint16_t count;
    uint32_t irq_key;

    if (queue == (etx_msg_queue_t*)NULL || 
		queue->inited == 0)
    {
        return 0;
    }

	irq_key = etx_hal_critical_enter();

	count = queue->count;

	etx_hal_critical_exit(irq_key);

    return count;
}

/**
 * @brief 获取队列剩余可容纳的消息数
 */
uint16_t etx_msg_queue_get_free(etx_msg_queue_t *queue)
{
    uint16_t free_count;
    uint32_t irq_key;

    if (queue == (etx_msg_queue_t*)NULL || 
		queue->inited == 0)
    {
        return 0;
    }

    irq_key = etx_hal_critical_enter();

    free_count = (uint16_t)(queue->capacity - queue->count);

    etx_hal_critical_exit(irq_key);

    return free_count;
}

/**
 * @brief 清空队列中的所有消息
 */
etx_status_t etx_msg_queue_flush(etx_msg_queue_t *queue)
{
    uint32_t irq_key;

    if (queue == (etx_msg_queue_t*)NULL || 
		queue->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    queue->head  = 0;
	queue->tail  = 0;
    queue->count = 0;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/* Private functions --------------------------------------------------------*/
