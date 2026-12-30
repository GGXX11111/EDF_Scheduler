# ETX — Event-driven Task eXecution

面向嵌入式 MCU 的事件驱动框架。中断只置事件，业务在主循环处理；全静态分配，无动态内存、无独立任务栈。

## 接入

```
Inc/    etx.h（聚合头，只需包含它）、etx_base.h、etx_{task,timer,msg,stream,fsm}_mgr.h
Src/    etx_base.c（HAL 移植层）、etx_{task,timer,msg,stream,fsm}_mgr.c
```

把 `Inc` 加入头文件路径，`Src` 下全部 `.c` 加入编译。

## 快速开始

```c
#include "etx.h"

#define EVT_TIMEOUT     (1U << 0)
#define EVT_UART_RX     (1U << 1)

ETX_TASK_DEFINE(task_app);
ETX_TIMER_DEFINE(timer_tick);
ETX_STREAM_DEFINE(stream_rx);

static uint8_t g_rx_buf[256];

static void app_init(etx_task_t *task, void *data)
{
    (void)task; (void)data;
    /* 外设初始化 */
}

static uint32_t app_handler(etx_task_t *task, uint32_t event, void *data)
{
    (void)task; (void)data;

    if (ETX_TASK_EVENT_CHECK(event, EVT_TIMEOUT))
    {
        ETX_TASK_EVENT_CLEAR(event, EVT_TIMEOUT);
        /* 500ms 周期任务 */
    }

    if (ETX_TASK_EVENT_CHECK(event, EVT_UART_RX))
    {
        uint8_t byte;
        uint32_t readed;

        while ((etx_stream_read(&stream_rx, &byte, 1, &readed) == ETX_OK) && (readed == 1U))
        {
            /* 逐字节处理 */
        }
        ETX_TASK_EVENT_CLEAR(event, EVT_UART_RX);
    }

    return event;   /* 返回未处理的事件位 */
}

int main(void)
{
    if (etx_base_init() != ETX_OK)
    {
        for (;;) { }   /* 硬件定时器未移植成功，禁止在系统时基未运行时启动调度 */
    }

    etx_task_init(&task_app, app_init, app_handler, ETX_TASK_PRIORITY_NORMAL, NULL);
    etx_stream_init(&stream_rx, g_rx_buf, sizeof(g_rx_buf), &task_app, EVT_UART_RX);

    etx_timer_init(&timer_tick, ETX_TIMER_MODE_PERIODIC, ETX_TIMER_MS(500),
               &task_app, EVT_TIMEOUT, (etx_timer_action_func_t)NULL);
    etx_timer_start(&timer_tick);

    etx_task_scheduler_start();   /* 永不返回 */
}
```

中断侧：

```c
void USART1_IRQHandler(void)
{
    uint8_t byte = USART1->DR;
    uint32_t written;
    etx_stream_write(&stream_rx, &byte, 1, &written);
}
```

## API

### 任务

| 函数 | 说明 | 中断可用 |
| --- | --- | :---: |
| `etx_task_init` | 初始化任务，内部立即执行 `init_func` | ✗ |
| `etx_task_set_event` | 置位事件，必要时入就绪队列 | ✓ |
| `etx_task_clear_event` | 清除事件位，清空时出就绪队列 | ✓ |
| `etx_task_check_event` | 查询任务是否已置位指定事件 | ✓ |
| `etx_task_scheduler_start` | 启动调度循环，不返回 | — |

### 定时器

| 函数 | 说明 | 中断可用 |
| --- | --- | :---: |
| `etx_timer_init` | 初始化（单次 / 周期，周期不能为 0） | ✗ |
| `etx_timer_start` | 启动 | ✓ |
| `etx_timer_stop` | 停止 | ✓ |
| `etx_timer_set_mode` | 改单次 / 周期 | ✓ |
| `etx_timer_set_reload` | 改周期，运行中立即重新计时 | ✓ |
| `etx_timer_get_status` | 查询状态（`IDLE` / `RUNNING` / `STOPPED` / `EXPIRED`），句柄无效返回 `IDLE` | ✓ |

### 消息队列

| 函数 | 说明 | 中断可用 |
| --- | --- | :---: |
| `etx_msg_queue_init` | 初始化，`capacity` 必须为 2 的幂，`buffer` 长度 ≥ `msg_size × capacity` | ✗ |
| `etx_msg_queue_send` | 发送定长消息，满则返回 `ETX_ERR`（不覆盖） | ✓ |
| `etx_msg_queue_recv` | 接收，空则返回 `ETX_ERR` | ✓ |
| `etx_msg_queue_peek` | 窥视队首，不消费 | ✓ |
| `etx_msg_queue_get_count` / `etx_msg_queue_get_free` / `etx_msg_queue_flush` | 计数 / 剩余空间 / 清空 | ✓ |

### 字节流

| 函数 | 说明 | 中断可用 |
| --- | --- | :---: |
| `etx_stream_init` | 初始化，`capacity` 为 2 的幂，`buffer` 长度 ≥ `capacity` 且 4 字节对齐 | ✗ |
| `etx_stream_write` / `etx_stream_read` | 拷贝式读写，可部分完成，实际长度由出参返回 | ✓ |
| `etx_stream_peek` | 窥视，不消费 | ✓ |
| `etx_stream_get_write_ptr` + `etx_stream_advance_write` | 零拷贝写（DMA 场景） | ✓ |
| `etx_stream_get_read_ptr` + `etx_stream_advance_read` | 零拷贝读 | ✓ |
| `etx_stream_get_used` / `etx_stream_get_free` / `etx_stream_flush` | 已用 / 剩余空间 / 清空 | ✓ |

#### 零拷贝使用示例 1：DMA 配合任务读（DMA 接收写流 + 任务读取处理）

配合关系：DMA 在后台把收到的字节写入字节流（零拷贝写），一整块到达后触发任务事件；任务 handler 被调度到后从流里读出字节处理。`g_rx_stream` 已通过 `etx_stream_init(&g_rx_stream, buf, size, &task_app, EVT_UART_RX)` 绑定通知任务；任务由 `etx_task_init` 注册下方 `app_rx_handler`；DMA 写端只用这条 DMA，不调用 `etx_stream_write()`。

```c
static etx_stream_t g_rx_stream;              /* 已用 etx_stream_init 绑定 task_app 和 EVT_UART_RX */
static uint32_t g_rx_dma_len = 0U;      /* 本轮 DMA 目标搬运长度，供完成中断提交 */

static etx_status_t rx_dma_start_next(void)
{
    uint32_t contig = 0U;
    uint8_t *dst = etx_stream_get_write_ptr(&g_rx_stream, &contig);

    if ((dst == (uint8_t *)NULL) || (contig == 0U))
    {
        return ETX_ERR;   /* 流已满暂停接收（应用层可按需做溢出计数处理） */
    }

    g_rx_dma_len = contig;   /* DMA 长度不得超过 contig，跨回绕留给下一轮 */

    /* 平台相关：清 DMA 标志，源地址 UART->DR，目标地址 dst，
       长度 contig，然后使能 DMA 通道 */
    return ETX_OK;
}

void UART_RX_DMA_TC_IRQHandler(void)      /* DMA 接收一整块完成中断 */
{
    /* 平台相关：确认并清除 DMA TC 标志，关闭本次 DMA 通道 */

    /* 整块字节提交后任务才可见（内部自动置位 task_app 的 EVT_UART_RX） */
    etx_stream_advance_write(&g_rx_stream, g_rx_dma_len);

    /* 继续取下一段连续写窗口接着收 */
    (void)rx_dma_start_next();
}

/* 任务事件处理函数：被通知任务的事件唤醒后从流里读数据 */
uint32_t app_rx_handler(etx_task_t *task, uint32_t event, void *data)
{
    uint8_t buf[32];
    uint32_t readed = 0U;

    (void)task; (void)data;

    if (ETX_TASK_EVENT_CHECK(event, EVT_UART_RX))
    {
        for (;;)
        {
            etx_stream_read(&g_rx_stream, buf, sizeof(buf), &readed);
            if (readed == 0U)
            {
                break;   /* 流已读空 */
            }
            /* 处理读出的 buf[0] ~ buf[readed - 1] */
        }
        ETX_TASK_EVENT_CLEAR(event, EVT_UART_RX);
    }

    return event;   /* 返回未处理的事件位 */
}
```

- 短帧想及时上报可结合 **UART IDLE 中断**：先关 DMA，读 DMA 剩余计数算出已收 `k = 本次配置长度 - 当前剩余计数`，`etx_stream_advance_write(&g_rx_stream, k)` 提交后重新调 `rx_dma_start_next()`；注意不要让 TC 和 IDLE 对同一段重复提交。
- Normal DMA 提交后重启有极短配置空窗，超高速连续流建议改用硬件双缓冲（Double Buffer）减少漏字节。

#### 零拷贝使用示例 2：DMA 配合任务写（任务写入流 + DMA 读出发送）

配合关系：任务把要发送的数据写入发送流，并启动 DMA；DMA 直接从流缓冲里搬数据发给外设（零拷贝读），一块发完后在 TC 中断里提交读索引并无缝接力下一块，直到发送流为空自动停止。`g_tx_stream` 用 `etx_stream_init(&g_tx_stream, buf, size, NULL, ETX_EVENT_NULL)` 初始化（发送侧靠 DMA TC 中断自接力，不需要任务通知）。写端固定由任务 `etx_stream_write()`，读端固定由 DMA 零拷贝读，方向不同互不冲突。

```c
static etx_stream_t g_tx_stream;                /* 已用 etx_stream_init 初始化（notify_task 为 NULL） */
static uint32_t g_tx_dma_len = 0U;        /* 当前在途 DMA 正在发送的字节数 */
static volatile uint8_t g_tx_dma_busy = 0U; /* 防止在途 DMA 未结束时被重复启动 */

static void tx_dma_kick(void)
{
    const uint8_t *src;
    uint32_t contig = 0U;

    if (g_tx_dma_busy != 0U)
    {
        return;   /* 有 DMA 正在发，等它的 TC 中断来接力 */
    }

    src = etx_stream_get_read_ptr(&g_tx_stream, &contig);
    if ((src == (const uint8_t *)NULL) || (contig == 0U))
    {
        return;   /* 发送流已空，等下次任务写入后再启动 */
    }

    g_tx_dma_busy = 1U;
    g_tx_dma_len = contig;   /* 长度天然 <= contig，不跨回绕、不越界 */

    /* 平台相关：清 DMA 标志，源地址 src（内存自增），目标地址 &UART->DR，
       长度 contig，使能 DMA 通道与 UART 发送 DMA 请求 */
}

/* 任务侧写入入口：在任务 handler 收到发送请求事件时调用（调用后立即返回，发送由 DMA 后台完成） */
void app_task_tx(const uint8_t *data, uint32_t len)
{
    uint32_t written = 0U;

    etx_stream_write(&g_tx_stream, data, len, &written);
    (void)written;   /* 流满时 written 可能小于 len，应用层可自行处理 */
    tx_dma_kick();
}

void UART_TX_DMA_TC_IRQHandler(void)      /* DMA 发送一整块完成中断 */
{
    /* 平台相关：确认并清除 DMA TC 标志，关闭本次 DMA 通道 */

    /* DMA 已搬走全部字节，现在才允许推进读索引释放这段内存 */
    etx_stream_advance_read(&g_tx_stream, g_tx_dma_len);
    g_tx_dma_busy = 0U;

    /* 流里还有剩余数据则直接接力下一段（含跨回绕的下一段） */
    tx_dma_kick();
}
```

- **为什么 `etx_stream_advance_read` 必须放在 DMA 完成之后**：`advance_read` 后这段内存就对任务写端开放，提前调用会让下一次 `etx_stream_write` 覆盖 DMA 还没读走的字节。
- 非阻塞任务写法：任务调用 `app_task_tx()` 把数据拷入流并启动 DMA 后**立即返回去做别的事**，真正外发由 DMA 后台完成；若发送流太小一次写不下全部数据，可等发送流腾出空间（任务里查询 `etx_stream_get_free()`）再补写剩余部分。

### 状态机

| 函数 | 说明 | 中断可用 |
| --- | --- | :---: |
| `etx_fsm_init` | 初始化，绑定初始状态与转移表（校验表项） | ✗ |
| `etx_fsm_dispatch` | 派发一个事件，发生转移返回 `ETX_OK` | ✓ |
| `etx_fsm_reset` | 恢复初始状态，不执行转移动作 | ✓ |
| `etx_fsm_get_state` / `etx_fsm_is_state` | 读取当前状态 | ✓ |

## 移植

**1. 临界区**：框架通过 `etx_hal_critical_enter()` / `etx_hal_critical_exit(key)` 进出临界区。

`etx_base.h` 中这两个函数已内置基于 PRIMASK 的 `static inline` 实现（保存 / 恢复 PRIMASK，屏蔽所有可屏蔽中断），STM32 平台可直接使用；移植到其他平台时修改 `etx_base.h` 中这两个函数即可。当前实现如下：

```c
static inline uint32_t etx_hal_critical_enter(void)
{
    uint32_t key = __get_PRIMASK();
    __disable_irq();
    return key;
}

static inline void etx_hal_critical_exit(uint32_t key)
{
    __set_PRIMASK(key);
}
```

也可用 BASEPRI 替代 PRIMASK（`enter` 改为 `__get_BASEPRI()` + `__set_BASEPRI(阈值 << (8U - __NVIC_PRIO_BITS))`，`exit` 改为 `__set_BASEPRI(key)`），只屏蔽优先级数值 ≥ 阈值的中断；此时调用框架 API 的中断优先级数值必须 ≥ 阈值，更高优先级中断不得访问框架数据。不建议「退出时直接 `__enable_irq()`」的开关中断/计数写法，容易把原本已关闭的中断误打开。

使用注意：
- 用户自己加锁时用局部变量保存返回值，提前 `return` 前先调 `etx_hal_critical_exit(key)`，如 `uint32_t key = etx_hal_critical_enter(); ... etx_hal_critical_exit(key);`。嵌套时内外层用不同变量名；同一函数内不重叠的多段临界区可复用同一变量。

**2. 硬件定时器**：在 `Src/etx_base.c` 实现 `etx_hal_timer_init/start/stop`。
`etx_hal_timer_isr()` 已由框架实现（递增 `g_etx_sys_tick` 并调用 `etx_timer_update()`），移植时在硬件定时器中断入口调用它：

```c
void TIMx_IRQHandler(void)
{
    /* 平台相关：清除硬件定时器更新中断标志 */
    etx_hal_timer_isr();
}
```

`etx_base_init()` 会调用 `etx_hal_timer_init(ETX_TICK_FREQ_HZ)` 与 `etx_hal_timer_start()`，必须在 `etx_task_scheduler_start()` 之前调用；否则 `g_etx_sys_tick` 不递增，所有软件定时器都不会到期。

**3. 配置宏**：`ETX_TICK_FREQ_HZ`（默认 1000）、`ETX_IDLE_HOOK()`（无就绪任务时调用，可放低功耗）。

**4. 节拍计数**：`g_etx_sys_tick` 由 `etx_hal_timer_isr()` 每个节拍递增；`ETX_TICK_GET()` 读取当前值，`ETX_TICK_DIFF(now, old)` 计算差值（自动处理 32 位回绕）。

## 注意

1. `handler` 非抢占，必须快速返回；禁止死循环、忙等、阻塞调用。
2. `handler` 返回**未处理的事件位**，调度器合并回任务并重新入队。禁止返回 `ETX_EVENT_FULL`。
3. `*_init` 类函数禁止在中断中调用，其余运行期接口均中断安全。
4. 控制块必须零初始化，用 `ETX_TASK_DEFINE` / `ETX_TIMER_DEFINE` / `ETX_MSGQ_DEFINE` / `ETX_STREAM_DEFINE` / `ETX_FSM_DEFINE`。
5. 控制块创建后长期存在，没有销毁接口。
6. 定时器 tick 为相对递减：关中断超过一个 tick 周期会丢 tick 且不会自愈，需控制临界区时长。
7. 软件定时器到期先在临界区内维护链表，再在临界区外依次执行 `real_time_action`（若有，定时器中断上下文、中断开启，须极短、禁止阻塞）和 `etx_task_set_event()` 置位事件；回调内调用 `etx_timer_stop()` 停掉本定时器则不发事件。不需要中断内回调时可将 `real_time_action` 置 `NULL`；`notify_task` 为 `NULL` 时不发送事件。单次定时器到期后停在 `EXPIRED`，需 `etx_timer_start()` 复用。`ETX_TIMER_MS()` / `ETX_TIMER_SEC()` 用于换算 tick。
8. `etx_task_init` 内部会立即执行 `init_func`，此时其余组件尚未初始化，`init_func` 里不能假设它们已就绪。需要绑定任务句柄的组件（stream / msg_queue / timer / fsm）可以在 `init_func` 内初始化（那里 `task` 参数已可用），也可以在 `etx_task_init()` 返回后于 `main` 里按序初始化。
9. `etx_fsm_init` 只设置 `current_state`，不执行任何转移动作；需要上电初始化动作时，在 `etx_fsm_init()` 之后自行调用。
10. `etx_fsm_dispatch()` 允许在中断中调用，但此时转移动作必须中断安全：不得阻塞、不得长时间循环、不得调用 `*_init`。建议中断侧只做状态迁移，耗时处理通过 `etx_task_set_event()` 抛给任务。
11.  转移表按顺序首次匹配；`etx_fsm_dispatch` 先更新 `current_state` 再执行转移动作；动作内禁止再次 `etx_fsm_dispatch`（`busy` 期间返回 `ETX_ERR`，事件不重发）；`to == ETX_FSM_STATE_SELF` 表示内部转移，只执行动作、不改状态。
12.  同一个 `etx_fsm_t` 实例只能由一个执行上下文派发；任务与中断需要共享时，建议中断侧用 `etx_task_set_event()` 交给任务 handler 派发。