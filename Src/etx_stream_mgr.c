/**
 ******************************************************************************
 * @file    etx_stream_mgr.c
 * @brief   字节流管理器实现
 ******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/

#include "etx_stream_mgr.h"
#include "etx_base.h"

/* Private constants ---------------------------------------------------------*/

/* Private types -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Private defines -----------------------------------------------------------*/

/**
 * @brief 索引取模（仅用于 2 的幂容量）
 */
#define STREAM_IDX(s, i)             ((i) & ((s)->capacity - 1U))

/**
 * @brief 检查容量是否为 2 的幂（内部索引计算依赖此约束）
 */
#define STREAM_CAP_IS_POW2(n)        (((n) != 0) && (((n) & ((n) - 1)) == 0))

/**
 * @brief 环形缓冲区地址对齐要求（字节）
 */
#define STREAM_BUF_ALIGN_SIZE        4U

/**
 * @brief 检查缓冲区地址是否满足对齐要求（未对齐会破坏 DMA 访问）
 */
#define STREAM_IS_ADDR_ALIGNED(a)    (((uintptr_t)(a) & (STREAM_BUF_ALIGN_SIZE - 1U)) == 0U)

/* Private function prototypes ----------------------------------------------*/

/* Private functions ---------------------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 初始化字节流（静态创建）
 */
etx_stream_t *etx_stream_init(etx_stream_t *stream,
                      uint8_t *buffer,
                      uint32_t capacity,
                      etx_task_t *notify_task,
                      uint32_t notify_event)
{
    /* 参数检查 */
    if (stream == (etx_stream_t *)NULL || 
		buffer == (uint8_t *)NULL || 
        capacity == 0 || 
		!STREAM_CAP_IS_POW2(capacity) || 
		!STREAM_IS_ADDR_ALIGNED(buffer) || 
		stream->inited != 0)
    {
        return (etx_stream_t *)NULL;
    }

    /* 初始化控制块 */
    stream->buffer 		  = buffer;
    stream->capacity      = capacity;
    stream->head          = 0;
    stream->tail          = 0;
    stream->count         = 0;
    stream->notify_task   = notify_task;
    stream->notify_event  = notify_event;
    stream->inited        = 1;

    return stream;
}

/**
 * @brief 写入字节（部分写入语义）
 */
etx_status_t etx_stream_write(etx_stream_t *stream,
                          const void *data,
                          uint32_t len,
                          uint32_t *written)
{
    const uint8_t *src;
    uint32_t free_size;
    uint32_t first_chunk;
    uint32_t second_chunk;
    uint8_t notify = 0;
	uint32_t idx;
    uint32_t irq_key;

    /* 参数检查 */
    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0 || 
		written == (uint32_t *)NULL || 
		(data == (const void *)NULL && len != 0))
    {
        return ETX_ERR;
    }

    /* 长度为 0 视为合法空操作 */
    if (len == 0)
    {
        *written = 0;
        return ETX_OK;
    }

    src = (const uint8_t *)data;

    irq_key = etx_hal_critical_enter();

    free_size = stream->capacity - stream->count;

    /* 剩余空间不足：截断写入，实际写入量由 written 返回 */
    if (len > free_size)
    {
        len = free_size;
    }

    if (len > 0)
    {
        /* 处理环形回绕 */
        first_chunk  = stream->capacity - STREAM_IDX(stream, stream->tail);
        if (first_chunk > len)
        {
            first_chunk = len;
        }
        second_chunk = len - first_chunk;

        if (first_chunk > 0)
        {
			idx = STREAM_IDX(stream, stream->tail);
            for (uint32_t i = 0; i < first_chunk; i++)
            {
                stream->buffer[idx + i] = src[i];
            }
        }
        if (second_chunk > 0)
        {
            for (uint32_t i = 0; i < second_chunk; i++)
            {
                stream->buffer[i] = src[first_chunk + i];
            }
        }

        stream->tail += len;
        stream->count += len;
        notify = 1;
    }

    etx_hal_critical_exit(irq_key);

    *written = len;

    /* 临界区外触发通知 */
    if (notify && stream->notify_task != (etx_task_t *)NULL)
    {
        etx_task_set_event(stream->notify_task, stream->notify_event);
    }

    return ETX_OK;
}

/**
 * @brief 从字节流读取字节（消费）
 */
etx_status_t etx_stream_read(etx_stream_t *stream,
                         void *out,
                         uint32_t len,
                         uint32_t *readed)
{
    uint8_t *dst;
    uint32_t avail;
    uint32_t first_chunk;
    uint32_t second_chunk;
    uint32_t idx;
    uint32_t irq_key;

    /* 参数检查 */
    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0 || 
		readed == (uint32_t *)NULL || 
		(out == (void *)NULL && len != 0))
    {
        return ETX_ERR;
    }

    /* 长度为 0 视为合法空操作 */
    if (len == 0)
    {
        *readed = 0;
        return ETX_OK;
    }

    dst = (uint8_t *)out;

    irq_key = etx_hal_critical_enter();

    /* 剩余数据不足：只读取已有部分，实际读取量由 readed 返回 */
    avail = stream->count;
    if (len > avail)
    {
        len = avail;
    }

    if (len > 0)
    {
        /* 处理环形回绕 */
        first_chunk  = stream->capacity - STREAM_IDX(stream, stream->head);
        if (first_chunk > len)
        {
            first_chunk = len;
        }
        second_chunk = len - first_chunk;

        if (first_chunk > 0)
        {
            idx = STREAM_IDX(stream, stream->head);
            for (uint32_t i = 0; i < first_chunk; i++)
            {
                dst[i] = stream->buffer[idx + i];
            }
        }
        if (second_chunk > 0)
        {
            for (uint32_t i = 0; i < second_chunk; i++)
            {
                dst[first_chunk + i] = stream->buffer[i];
            }
        }

        stream->head  += len;
        stream->count -= len;
    }

    etx_hal_critical_exit(irq_key);

    *readed = len;

    return ETX_OK;
}

/**
 * @brief 获取读端连续可读区域指针（零拷贝）
 */
const uint8_t *etx_stream_get_read_ptr(etx_stream_t *stream, uint32_t *contig_len)
{
    const uint8_t *ptr;
    uint32_t first_chunk;
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        if (contig_len != (uint32_t *)NULL)
        {
            *contig_len = 0;
        }
        return (const uint8_t *)NULL;
    }

    irq_key = etx_hal_critical_enter();

    if (stream->count == 0)
    {
        first_chunk = 0;
        ptr         = (const uint8_t *)NULL;
    }
    else
    {
        /* 取 head 到 buffer 末尾的连续长度，受 count 约束 */
        first_chunk = stream->capacity - STREAM_IDX(stream, stream->head);
        if (first_chunk > stream->count)
        {
            first_chunk = stream->count;
        }
        ptr = &stream->buffer[STREAM_IDX(stream, stream->head)];
    }

    etx_hal_critical_exit(irq_key);

    if (contig_len != (uint32_t *)NULL)
    {
        *contig_len = first_chunk;
    }

    return ptr;
}

/**
 * @brief 获取写端连续可写区域指针（零拷贝）
 */
uint8_t *etx_stream_get_write_ptr(etx_stream_t *stream, uint32_t *contig_len)
{
    uint8_t *ptr;
    uint32_t free_size;
    uint32_t irq_key;
    uint32_t first_chunk;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        if (contig_len != (uint32_t *)NULL)
        {
            *contig_len = 0;
        }
        return (uint8_t *)NULL;
    }

    irq_key = etx_hal_critical_enter();

    free_size = stream->capacity - stream->count;
    if (free_size == 0)
    {
        first_chunk = 0;
        ptr         = (uint8_t *)NULL;
    }
    else
    {
        /* 取 tail 到 buffer 末尾的连续长度，受 free_size 约束 */
        first_chunk = stream->capacity - STREAM_IDX(stream, stream->tail);
        if (first_chunk > free_size)
        {
            first_chunk = free_size;
        }
        ptr = &stream->buffer[STREAM_IDX(stream, stream->tail)];
    }

    etx_hal_critical_exit(irq_key);

    if (contig_len != (uint32_t *)NULL)
    {
        *contig_len = first_chunk;
    }

    return ptr;
}

/**
 * @brief 推进读索引（消费若干字节）
 */
etx_status_t etx_stream_advance_read(etx_stream_t *stream, uint32_t len)
{
    uint32_t avail;
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    avail = stream->count;
    if (len > avail)
    {
        len = avail;
    }

    stream->head  += len;
    stream->count -= len;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/**
 * @brief 推进写索引（提交若干字节）
 */
etx_status_t etx_stream_advance_write(etx_stream_t *stream, uint32_t len)
{
    uint32_t free_size;
    uint8_t notify = 0;
    etx_status_t ret = ETX_OK;
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    free_size = stream->capacity - stream->count;

    /* 剩余空间不足：只提交能容纳的部分，并用返回值告知发生截断 */
    if (len > free_size)
    {
        len = free_size;
        ret = ETX_ERR;
    }

    if (len > 0)
    {
        stream->tail  += len;
        stream->count += len;
        notify = 1;
    }

    etx_hal_critical_exit(irq_key);

    /* 临界区外触发通知 */
    if (notify && stream->notify_task != (etx_task_t *)NULL)
    {
        etx_task_set_event(stream->notify_task, stream->notify_event);
    }

    return ret;
}

/**
 * @brief 窥视字节（不消费）
 */
etx_status_t etx_stream_peek(etx_stream_t *stream,
                         void *out,
                         uint32_t len,
                         uint32_t *peeked)
{
    uint8_t *dst;
    uint32_t avail;
    uint32_t first_chunk;
    uint32_t second_chunk;
	uint32_t idx;
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0 || 
		peeked == (uint32_t *)NULL || 
		(out == (void *)NULL && len != 0))
    {
        return ETX_ERR;
    }

    if (len == 0)
    {
        *peeked = 0;
        return ETX_OK;
    }

    dst = (uint8_t *)out;

    irq_key = etx_hal_critical_enter();

    avail = stream->count;
    if (len > avail)
    {
        len = avail;
    }

    if (len > 0)
    {
        /* 处理环形回绕 */
        first_chunk  = stream->capacity - STREAM_IDX(stream, stream->head);
        if (first_chunk > len)
        {
            first_chunk = len;
        }
        second_chunk = len - first_chunk;

        if (first_chunk > 0)
        {
            idx = STREAM_IDX(stream, stream->head);
            for (uint32_t i = 0; i < first_chunk; i++)
            {
                dst[i] = stream->buffer[idx + i];
            }
        }
        if (second_chunk > 0)
        {
            for (uint32_t i = 0; i < second_chunk; i++)
            {
                dst[first_chunk + i] = stream->buffer[i];
            }
        }
    }

    etx_hal_critical_exit(irq_key);

    *peeked = len;

    return ETX_OK;
}

/**
 * @brief 获取已用字节数
 */
uint32_t etx_stream_get_used(etx_stream_t *stream)
{
	uint32_t used;
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        return 0;
    }

	irq_key = etx_hal_critical_enter();

	used = stream->count;

	etx_hal_critical_exit(irq_key);

    return used;
}

/**
 * @brief 获取剩余可写字节数
 */
uint32_t etx_stream_get_free(etx_stream_t *stream)
{
    uint32_t free_size;
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        return 0;
    }

    irq_key = etx_hal_critical_enter();

    free_size = stream->capacity - stream->count;

    etx_hal_critical_exit(irq_key);

    return free_size;
}

/**
 * @brief 清空字节流
 */
etx_status_t etx_stream_flush(etx_stream_t *stream)
{
    uint32_t irq_key;

    if (stream == (etx_stream_t *)NULL || 
		stream->inited == 0)
    {
        return ETX_ERR;
    }

    irq_key = etx_hal_critical_enter();

    stream->head  = 0;
    stream->tail  = 0;
    stream->count = 0;

    etx_hal_critical_exit(irq_key);

    return ETX_OK;
}

/* Private functions --------------------------------------------------------*/
