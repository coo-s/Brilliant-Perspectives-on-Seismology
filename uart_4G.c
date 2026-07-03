/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-06-12     HZ       the first version
 */

#include <rtthread.h>


#define SAMPLE_UART_NAME                 "uart5"
#define DATA_CMD_END                     '\n'
#define ONE_DATA_MAXLEN                   200

// 定义接收信号量
static struct rt_semaphore rx_4G_sem;

// 声明设备句柄
static rt_device_t serial_4G;

// 接收回调函数
// size 表示：此时串口硬件接收缓冲区里已缓存、尚未被读走的数据字节数。
static rt_err_t uart_rx_ind(rt_device_t dev, rt_size_t size)
{
    // 缓冲区是否有数据
    if (size > 0)
    {
        // 释放信号量
        rt_sem_release(&rx_4G_sem);
    }
    return RT_EOK;
}

// 获取单字符
static char uart_sample_get_char(void)
{
    char ch;
    // 从串口读取一个字节
    while(rt_device_read(serial_4G,0,&ch,1) == 0)
    {
        // 清零信号量
        rt_sem_control(&rx_4G_sem,RT_IPC_CMD_RESET,RT_NULL);
        // 等待信号量 线程被挂起
        rt_sem_take(&rx_4G_sem,RT_WAITING_FOREVER);
    }
    return ch;
}

// 数据解析线程函数 业务逻辑实现
static void data_parsing(void)
{

    char ch;
    char data[ONE_DATA_MAXLEN];
    static uint16_t  i = 0;

    while (1)
    {
        // 获取一个字符
        ch =  uart_sample_get_char();
        // 回显此字符
        rt_device_write(serial_4G,0,&ch,1);

        if (ch == DATA_CMD_END) // 如果收到 \n 换行符
        {
            if (i > 0) // 确保有数据
            {
                data[i] = '\0'; // 添加结束字符串
                rt_kprintf("4g reve data: %s\n", data);
            }
            i = 0; // 索引清零，准备接收下一帧
            continue;
        }
        else if (ch == '\r')
        {
            continue;
        }

        if (i >= ONE_DATA_MAXLEN - 1)
        {
            rt_kprintf("4g JSON buffer overflow\r\n");
            i = 0;
            continue;
        }

        data[i++] = ch; // 接收正常数据
    }

}

// 线程函数
static int uart_4g_data_sample(void)
{
    rt_err_t ret = RT_EOK;
    char uart_name[RT_NAME_MAX];

    rt_strncpy(uart_name, SAMPLE_UART_NAME, RT_NAME_MAX);

    serial_4G = rt_device_find(uart_name);
    if (!serial_4G)
    {
        rt_kprintf("4g find %s failed!\n",uart_name);
        return RT_ERROR;
    }

    /* 初始化信号量 */
    rt_sem_init(&rx_4G_sem, "rx_4G_sem", 0, RT_IPC_FLAG_FIFO);

    /* 以中断接收及轮询发送模式打开串口设备 */
    rt_device_open(serial_4G, RT_DEVICE_FLAG_INT_RX);

    /* 设置接收回调函数 */
    rt_device_set_rx_indicate(serial_4G, uart_rx_ind);

    /* 创建 serial 线程 */
    rt_thread_t thread = rt_thread_create("4G", (void (*)(void *parameter))data_parsing, RT_NULL, 2048, 24, 10);

    /* 创建成功则启动线程 */
    if (thread != RT_NULL)
       {
           rt_thread_startup(thread);
       }
       else
       {
           ret = RT_ERROR;
       }

       return ret;
}

// 数据上传接口
void up_4g_str(const char *str)
{
    if (serial_4G != RT_NULL && str != RT_NULL)
    {
        rt_device_write(serial_4G, 0, str, strlen(str));
    }
    rt_kprintf("data success tx \r\n");
}

INIT_APP_EXPORT(uart_4g_data_sample);




