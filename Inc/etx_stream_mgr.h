/**
 ******************************************************************************
 * @file    etx_stream_mgr.h
 * @brief   字节流管理器接口
 ******************************************************************************
 */

#ifndef ETX_STREAM_MGR_H
#define ETX_STREAM_MGR_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/

#include "etx_base.h"
#include "etx_task_mgr.h"

/* Exported types ------------------------------------------------------------*/

/* 字节流句柄类型 */
typedef struct etx_stream etx_stream_t;

/**
 * @brief 字节流控制块
 */
struct etx_stream
{
    uint8_t *buffer;			// 环形缓冲（由调用者提供，长度 >= capacity）
    uint32_t capacity;			// 最大可容纳的字节数（必须为 2 的幂）
    volatile uint32_t head;		// 读索引
    volatile uint32_t tail;		// 写索引
    volatile uint32_t count;	// 当前已用字节数
    uint8_t inited;				// 初始化标志
    uint8_t reserved0[3];
    etx_task_t *notify_task;	// 数据到达时通知的任务
    uint32_t notify_event;		// 数据到达时触发的事件标志
} ;

/* Exported defines ----------------------------------------------------------*/

/**
 * @brief 定义字节流控制块，零初始化
 */
#define ETX_STREAM_DEFINE(stream)	etx_stream_t stream = {0}

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 初始化字节流（静态创建）
 * @param stream       调用者提供的字节流控制块，必须零初始化
 * @param buffer       调用者提供的环形缓冲，长度必须 >= capacity，必须 4 字节对齐
 * @param capacity     容量（字节），必须为 2 的幂
 * @param notify_task  数据到达时通知的任务句柄，可为NULL
 * @param notify_event 数据到达时触发的事件标志，仅在 notify_task 不为NULL时有效
 * @return 成功返回 stream，参数无效或重复初始化返回NULL
 * @note 初始化后长期存在，没有对应的销毁接口；
 * @note 禁止在中断上下文调用
 */
etx_stream_t *etx_stream_init(etx_stream_t *stream,
                      uint8_t *buffer,
                      uint32_t capacity,
                      etx_task_t *notify_task,
                      uint32_t notify_event);

/**
 * @brief 写入字节到字节流
 * @param stream  字节流句柄
 * @param data    待写入数据指针
 * @param len     请求写入字节数
 * @param written 实际写入字节数（输出）
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note 剩余空间不足时只写入能容纳的部分，实际写入量由 written 返回
 * @note len == 0 时为合法空操作，返回 ETX_OK 且 *written = 0
 * @note 写入成功后若绑定了通知任务，会设置该任务的 notify_event
 * @note 允许在中断上下文调用
 */
etx_status_t etx_stream_write(etx_stream_t *stream,
                          const void *data,
                          uint32_t len,
                          uint32_t *written);

/**
 * @brief 从字节流读取字节
 * @param stream 字节流句柄
 * @param out    数据输出缓冲区
 * @param len    请求读取字节数
 * @param readed 实际读取字节数（输出）
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note 缓冲不足时只读取已有部分，实际读取量由 readed 返回
 * @note len == 0 时为合法空操作，返回 ETX_OK 且 *readed = 0
 * @note 允许在中断上下文调用
 */
etx_status_t etx_stream_read(etx_stream_t *stream,
                         void *out,
                         uint32_t len,
                         uint32_t *readed);

/**
 * @brief 获取写端当前连续可写区域指针（零拷贝）
 * @param stream     字节流句柄
 * @param contig_len 连续可写字节数（输出），字节流已满时为 0
 * @return 连续可写区域起始指针；字节流已满或参数无效返回 NULL
 * @note 当剩余空间跨越 buffer 末尾时，仅返回 tail 到 buffer 末尾的一段
 * @note 若需要写入 wrap 之后的空间，请先 etx_stream_advance_write()，再调用本函数
 * @note 零拷贝写须写端单一写者独占（固定一个 DMA 流程或一个 ISR），不可与 etx_stream_write() 并发混用
 * @note 提交前写入的数据对读者不可见，实际写入/DMA 长度不得超过 *contig_len
 * @note 允许在中断上下文调用
 */
uint8_t *etx_stream_get_write_ptr(etx_stream_t *stream, uint32_t *contig_len);

/**
 * @brief 获取读端当前连续可读区域指针（零拷贝）
 * @param stream     字节流句柄
 * @param contig_len 连续可读字节数（输出），字节流为空时为 0
 * @return 连续可读区域起始指针；字节流为空或参数无效返回 NULL
 * @note 当数据跨越 buffer 末尾时，仅返回 head 到 buffer 末尾的一段
 * @note 返回指针指向内部缓冲区，调用 etx_stream_advance_read() / etx_stream_flush() 后即失效，不得继续使用
 * @note 若需要读取 wrap 之后的数据，请先 etx_stream_advance_read()，再调用本函数
 * @note 允许在中断上下文调用
 */
const uint8_t *etx_stream_get_read_ptr(etx_stream_t *stream, uint32_t *contig_len);

/**
 * @brief 推进写索引（提交若干字节）
 * @param stream 字节流句柄
 * @param len    请求推进字节数
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note len 大于剩余空间时仅提交能容纳的部分，并返回 ETX_ERR
 * @note 配合 etx_stream_get_write_ptr() 使用
 * @note 推进后若绑定了通知任务，会设置该任务的 notify_event
 * @note 允许在中断上下文调用
 */
etx_status_t etx_stream_advance_write(etx_stream_t *stream, uint32_t len);

/**
 * @brief 推进读索引（消费若干字节）
 * @param stream 字节流句柄
 * @param len    请求推进字节数
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note len 大于已用字节数时仅推进到读完当前所有字节（count 减为 0），返回 ETX_OK
 * @note 配合 etx_stream_get_read_ptr() 使用
 * @note 允许在中断上下文调用
 */
etx_status_t etx_stream_advance_read(etx_stream_t *stream, uint32_t len);

/**
 * @brief 从字节流窥视字节（不消费）
 * @param stream 字节流句柄
 * @param out    数据输出缓冲区
 * @param len    请求窥视字节数
 * @param peeked 实际窥视字节数（输出）
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note 与 etx_stream_read 行为一致，但不移动读索引、不更新计数
 * @note 允许在中断上下文调用
 */
etx_status_t etx_stream_peek(etx_stream_t *stream,
                         void *out,
                         uint32_t len,
                         uint32_t *peeked);

/**
 * @brief 获取已用字节数
 * @param stream 字节流句柄
 * @return 当前已用字节数，参数无效返回 0
 * @note 允许在中断上下文调用
 */
uint32_t etx_stream_get_used(etx_stream_t *stream);

/**
 * @brief 获取剩余可写字节数
 * @param stream 字节流句柄
 * @return 当前剩余可写字节数（capacity - count），参数无效返回 0
 * @note 允许在中断上下文调用
 * @note 该值仅供判断，实际写入量仍以 etx_stream_write() 的出参为准
 */
uint32_t etx_stream_get_free(etx_stream_t *stream);

/**
 * @brief 清空字节流
 * @param stream 字节流句柄
 * @return 成功返回ETX_OK，失败返回ETX_ERR
 * @note 允许在中断上下文调用
 */
etx_status_t etx_stream_flush(etx_stream_t *stream);

#ifdef __cplusplus
}
#endif

#endif /* ETX_STREAM_MGR_H */
