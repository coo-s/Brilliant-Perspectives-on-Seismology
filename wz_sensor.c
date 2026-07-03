/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-06-18     HZ       the first version
 */
#include <rtthread.h>
#include <rtdevice.h>

#include <math.h>
#include <cJSON.h>

#include "wz_sensor.h"

#define SAMPLE_UART_NAME                 "uart0"
#define DATA_CMD_END                     '\n'
#define ONE_DATA_MAXLEN                   512

// 数据处理相关程序
//-------------------------------------------------------
#define WINDOW_SIZE   20
#define MIN_COUNT     5
#define EPSILON       0.001f  // 极小值，当标准差小于此值时认为数值几乎不变，Z-score 置0以避免除零

typedef struct{
    float buffer[WINDOW_SIZE];
    int   index;
    int   count;
    float sum;     // 算数和
    float sum_sq;  // 平方和
} channel_stats_t;

static channel_stats_t cha_stats_t;
static channel_stats_t chb_stats_t;
static channel_stats_t chc_stats_t;

static sensor_frame_t sensor_frame_val;

// 前置声明
static void cjson_parse(const char *data);
static void stats_init(channel_stats_t *s);
static float updata_stats(channel_stats_t *s, float new_val);

//-------------------------------------------------------
// 定义互斥锁
static struct rt_mutex wz_data_mutex;

// 初始化配置参数
struct serial_configure config = RT_SERIAL_CONFIG_DEFAULT;

// 定义信号量
static struct rt_semaphore rx_sem_wz;

// 声明设备句柄
static rt_device_t serial_wz;

// 接收回调函数
// size 表示：此时串口硬件接收缓冲区里已缓存、尚未被读走的数据字节数。
static rt_err_t uart_rx_ind(rt_device_t dev, rt_size_t size)
{
    // 缓冲区是否有数据
    if (size > 0)
    {
        // 释放信号量
        rt_sem_release(&rx_sem_wz);
    }
    return RT_EOK;
}

// 获取单字符
static char uart_sample_get_char(void)
{
    char ch;
    // 从串口读取一个字节
    while(rt_device_read(serial_wz,0,&ch,1) == 0)
    {
        // 清零信号量
        rt_sem_control(&rx_sem_wz,RT_IPC_CMD_RESET,RT_NULL);
        // 等待信号量 线程被挂起
        rt_sem_take(&rx_sem_wz,RT_WAITING_FOREVER);
    }
    return ch;
}

// 数据解析线程函数 业务逻辑实现
static void data_parsing(void)
{

    char ch;
    char data[ONE_DATA_MAXLEN];
    static uint16_t  i = 0;
    // 初始化数据处理
    stats_init(&cha_stats_t);
    stats_init(&chb_stats_t);
    stats_init(&chc_stats_t);

    while (1)
    {
        // 获取一个字符
        ch =  uart_sample_get_char();
//        rt_kprintf("wz:%s\r\n",ch);
        if (ch == DATA_CMD_END) // 如果收到 \n 换行符
        {
            if (i > 0) // 确保有数据
            {
                data[i] = '\0'; // 添加结束字符串
//                rt_kprintf("Recv wz JSON: %s\n", data);
                cjson_parse(data);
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
            rt_kprintf("wz JSON buffer overflow\r\n");
            i = 0;
            continue;
        }

        data[i++] = ch; // 接收正常数据
    }

}


static int wz_sample(void)
{
    rt_err_t ret = RT_EOK;
    char uart_name[RT_NAME_MAX];

    rt_strncpy(uart_name, SAMPLE_UART_NAME, RT_NAME_MAX);

    serial_wz = rt_device_find(uart_name);
    if (!serial_wz)
    {
        rt_kprintf("find %s failed!\n",uart_name);
        return RT_ERROR;
    }

    // 初始化互斥锁
    rt_mutex_init(&wz_data_mutex,"wz_mtx",RT_IPC_FLAG_FIFO);

    /* 初始化串口接收信号量 */
    rt_sem_init(&rx_sem_wz, "wz_sem", 0, RT_IPC_FLAG_FIFO);

    // 修改波特率
    config.baud_rate = BAUD_RATE_460800;

    // 配置串口参数
    rt_device_control(serial_wz, RT_DEVICE_CTRL_CONFIG, &config);

    /* 以中断接收及轮询发送模式打开串口设备 */
    rt_device_open(serial_wz, RT_DEVICE_FLAG_INT_RX);

    /* 设置接收回调函数 */
    rt_device_set_rx_indicate(serial_wz, uart_rx_ind);

    /* 创建 serial 线程 */
    rt_thread_t thread = rt_thread_create("wz", (void (*)(void *parameter))data_parsing, RT_NULL, 2048, 25, 10);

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

INIT_APP_EXPORT(wz_sample);

//===================================================cjson解析函数================================================

//{"CHA":99.601563,"CHB":15.250000,"CHC":50.039063}

static void cjson_parse(const char *data)
{
    float cha = 0.0f;
    float chb = 0.0f;
    float chc = 0.0f;

    uint8_t rev_flag = 0;

    /* 1.解析json字符串生成根节点*/
   cJSON* root = cJSON_Parse(data);
   if (root == NULL)
   {
       // 解析失败的错误原因
       const char *error_prt = cJSON_GetErrorPtr();
       if (error_prt != NULL)
       {
           rt_kprintf("wz JSON ERROR: %s\r\n", error_prt);
       }
       return;
   }

   /*2. 解析三通道数据 */
   /* CHA */
   cJSON* CHA = cJSON_GetObjectItemCaseSensitive(root, "CHA");
   if (cJSON_IsNumber(CHA))
   {
       cha = (float)CHA->valuedouble;
       rev_flag |= 0x01;
   }

   /* CHB */
   cJSON* CHB = cJSON_GetObjectItemCaseSensitive(root, "CHB");
   if (cJSON_IsNumber(CHB))
   {
       chb = (float)CHB->valuedouble;
       rev_flag |= 0x02;
   }

   /* CHC */
   cJSON* CHC = cJSON_GetObjectItemCaseSensitive(root, "CHC");
   if (cJSON_IsNumber(CHC))
   {
       chc = (float)CHC->valuedouble;
       rev_flag |= 0x04;
   }

//   rt_kprintf("cha:%.2f,chb:%.2f,chc:%.2f\r\n",cha,chb,chc);

   /*3. 释放内存 */
   cJSON_Delete(root);

   if (rev_flag == 0x07  )
   {
       /* 数据处理 */
       // 加锁
       rt_mutex_take(&wz_data_mutex, RT_WAITING_FOREVER);
       // 计算偏差度
       sensor_frame_val.cha_z = updata_stats(&cha_stats_t, cha);
       sensor_frame_val.chb_z = updata_stats(&chb_stats_t, chb);
       sensor_frame_val.chc_z = updata_stats(&chc_stats_t, chc);
       // 保存数据
       sensor_frame_val.cha_raw = cha;
       sensor_frame_val.chb_raw = chb;
       sensor_frame_val.chc_raw = chc;
       // 释放锁
       rt_mutex_release(&wz_data_mutex);
   }

}

//======================================数据处理程序=============================================================
/* 计算流程
 *
 *   sum, sum_sq (增量维护)
 *   ↓
 *   mean = sum / count                     // 均值
 *   variance = (sum_sq / count) - mean²    // 方差
 *   std = sqrtf(variance)                  // 标准差
 *   Z-score = (new_val - mean) / std       // Z-score
 均值：刻画数据集中趋势的指标，代表一组数据的平均水平，是衡量数据位置的基准值。
方差：刻画数据离散 / 波动程度的指标，通过计算各数据与均值偏差的平方的平均值，量化数据整体的分散程度。
标准差：刻画数据离散 / 波动程度的指标，是方差的算术平方根；因单位与原始数据完全一致，是实际应用中最常用的波动量化指标
Z-score描述单个数据点在整组数据中的相对位置：它的数值代表「这个数据点距离均值有多少个标准差」。
 */

// 结构体初始化函数
static void stats_init(channel_stats_t *s)
{
    s->index = 0;
    s->count = 0;
    s->sum   = 0.0f;
    s->sum_sq= 0.0f;
}

// 更新数据统计值
static float updata_stats(channel_stats_t *s,float new_val)
{
    // 窗口未满
    if (s->count < WINDOW_SIZE)
    {
        // 更窗口与统计值
        s->buffer[s->count] = new_val;
        s->sum += new_val;
        s->sum_sq += new_val*new_val;
        // 更新索引
        s->count++;
        s->index = s->count % WINDOW_SIZE;
    } else {
        int   old_idx = s->index;
        float old_val = s->buffer[old_idx];
        // 更窗口与统计值
        s->buffer[old_idx] = new_val;
        s->sum = s->sum - old_val + new_val;
        s->sum_sq = s->sum_sq - old_val * old_val + new_val * new_val;
        // 更新索引
        s->index = (s->index + 1) % WINDOW_SIZE;
    }

    // 数据量不足 MIN_COUNT 时，统计不可靠，直接返回 0
    if (s->count < MIN_COUNT)
    {
        return 0.0f;
    }

    // 计算 均值 方差
    float mean = s->sum / s->count;
    float variance = (s->sum_sq / s->count) - (mean * mean);

    if (variance < 0.0f) variance = 0.0f;

    // 计算 标准差
    float std = sqrtf(variance);

    if (std < EPSILON) return 0.0f;

    // 标准分数计算：Z = (X - μ) / σ
    // 表示当前值偏离近期均值多少个标准差
    // |Z| < 2 通常视为正常波动，2~3 轻度异常，>3 明显异常
    return (new_val - mean) / std;
}

// 获取微震传感器数据
rt_err_t get_wzsensor_data(sensor_frame_t *out_data)
{
    if (out_data == RT_NULL) return -RT_ERROR;

    /* 获取互斥锁 */
    if (rt_mutex_take(&wz_data_mutex, RT_WAITING_FOREVER) == RT_EOK)
    {
        // 拷贝数据
        *out_data = sensor_frame_val;

        /* 释放互斥锁 */
        rt_mutex_release(&wz_data_mutex);
        return RT_EOK;
    }
    return -RT_ERROR;
}


