/*
 * Copyright (c) 2006-2023, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2022-06-29     Rbb666       first version
 */

#include <rtthread.h>
#include <rtdevice.h>
#include "drv_gpio.h"

#include <stdio.h>
#include <stdarg.h>

#include "rain.h"
#include "uart_ai.h"
#include "uart_4g.h"
#include "wz_sensor.h"

#define DEBUG 1

#define LED_PIN         GET_PIN(0, 1)
#define WARN_PIN        GET_PIN(11, 2)
#define SOUND_PIN       GET_PIN(11, 5)

#define MIN_UPDATA_TIME     10000U
#define RAIN_MM             2.5f
#define CHA_THRESHOLD       100
#define CHB_THRESHOLD       100
#define CHC_THRESHOLD       100
// 40 60 100
#define AI_THRESHOLD        0.5f

// 定时器句柄
rt_timer_t updata_time = RT_NULL;
rt_timer_t warn_time   = RT_NULL;

// 报警标志位
volatile static uint8_t warn_flag    = 0;
volatile static uint8_t up_time_flag = 0;
volatile static uint8_t sound_flag   = 0;

void updata_timer_callback(void *parameter);
void warn_timer_callback(void *parameter);
void data_judge(void);
int dbg_printf(const char *fmt, ...);

int main(void)
{
    // 配置GPIO模式
    rt_pin_mode(LED_PIN, PIN_MODE_OUTPUT);
    rt_pin_mode(WARN_PIN, PIN_MODE_OUTPUT);
    rt_pin_mode(SOUND_PIN, PIN_MODE_OUTPUT);

    // 关闭报警 关闭语音播放
    rt_pin_write(WARN_PIN, PIN_LOW);
    rt_pin_write(SOUND_PIN,PIN_HIGH);

    /* 初始化数据上传定时器  */
    updata_time = rt_timer_create("updata",
                                    updata_timer_callback,
                                    RT_NULL,
                                    rt_tick_from_millisecond(60000), // 1分钟轮询一次
                                    RT_TIMER_FLAG_PERIODIC);         // 循环
    if (updata_time == RT_NULL)
    {
        rt_kprintf("updata timer create failed\n");
        return RT_ERROR;
    }
    // 开启计时器
    rt_timer_start(updata_time);

    /* 初始化报警定时器   */
    warn_time = rt_timer_create("warn_time",
                                    warn_timer_callback,
                                    RT_NULL,
                                    rt_tick_from_millisecond(60000),
                                    RT_TIMER_FLAG_ONE_SHOT);// 单次
    if (warn_time == RT_NULL)
    {
        rt_kprintf("warn timer create failed\n");
        return RT_ERROR;
    }

    for (;;)
    {
        // 系统运行指示灯
        rt_pin_write(LED_PIN, PIN_HIGH);
        rt_thread_mdelay(500);
        rt_pin_write(LED_PIN, PIN_LOW);
        rt_thread_mdelay(500);

        // 数据接收，融合处理，异常上云
        data_judge();

        // 声光报警
       if (warn_flag != 0)
       {
           warn_flag = 0;
           // 开启或重置定时器
           rt_timer_stop(warn_time);
           rt_timer_start(warn_time);
           // 开启报警
           rt_pin_write(WARN_PIN, PIN_HIGH);
        }

       // 语音播报
       if (sound_flag != 0)
       {
           // 清除标准位
           sound_flag = 0x00;
           close_person_socre();
           // 开启语音报警
           rt_pin_write(SOUND_PIN, PIN_LOW);
           // 延时0.5s后关闭
           rt_thread_mdelay(500);
           rt_pin_write(SOUND_PIN, PIN_HIGH);
       }
    }//for循环

}

// 1分钟数据上传定时器回调函数
void updata_timer_callback(void *parameter)
{
    up_time_flag = 1;
}

// 报警定时器回调函数
void warn_timer_callback(void *parameter)
{
    // 关闭报警
    rt_pin_write(WARN_PIN, PIN_LOW);
}

// 1,设定阈值判断数据是否处于正常范围进行处理，非正常发送传感器异常
// 2，限制数据异常发送频率
void data_judge(void)
{

    static char send_buf[512];
    int offset = 0;
    uint8_t need_upload = 0;
    static rt_tick_t last_updata_time = 0;

    // 1. 获取当前数据
    float ai_rocks  = get_ai_rocks_socre();
    float ai_person = get_ai_person_socre();
    float rain_data = get_rain_mm();

    sensor_frame_t wz_data;
    get_wzsensor_data(&wz_data);

    // 2.判断数据是否有效

    // 3. 根据阈值判断状态
    if (ai_rocks >= AI_THRESHOLD)  warn_flag  |= 0x01;
    if (ai_person >= AI_THRESHOLD) sound_flag |= 0x01;
    if (rain_data > RAIN_MM)       warn_flag  |= 0x02;

    if (wz_data.cha_z >= 1 || wz_data.chb_z >= 1 ||  wz_data.chc_z >= 1)
    {
        // 判断原始异常数据
        if (wz_data.cha_raw >= CHA_THRESHOLD || wz_data.chb_raw >= CHB_THRESHOLD || wz_data.chc_raw >= CHB_THRESHOLD)
        {
            warn_flag  |= 0x04;
        }
    }

#ifdef DEBUG
//   rt_kprintf("rocks:%f;person:%f\r\n",ai_rocks,ai_person);
//   rt_kprintf("rain:%f\r\n",rain_data);
   rt_kprintf("z:%f;%f;%f\r\n",wz_data.cha_z,wz_data.chb_z,wz_data.chc_z);
   rt_kprintf("raw:%f;%f;%f\r\n",wz_data.cha_raw,wz_data.chb_raw,wz_data.chc_raw);
#endif

    // 4. 数据上传
    if (warn_flag != 0)
    {
        if ((rt_tick_get() - last_updata_time) > MIN_UPDATA_TIME)
        {
            need_upload = 0x01;
            last_updata_time = rt_tick_get();
        }

    }
    if (up_time_flag != 0)
    {
        need_upload = 1; // 定时触发上传
        up_time_flag = 0;
    }
    if (need_upload != 0)
    {
        const char *rain_state = (rain_data >= RAIN_MM) ? "abnormal" : "normal";

        const char *ai_state   = (ai_rocks >= AI_THRESHOLD) ? "abnormal" : "normal";

        const char *wz_state   = (wz_data.cha_raw >= CHA_THRESHOLD || wz_data.chb_raw >= CHB_THRESHOLD || wz_data.chc_raw >= CHB_THRESHOLD) ? "abnormal" : "normal";

        offset += rt_snprintf(send_buf, sizeof(send_buf), "{");

        offset += rt_snprintf(send_buf + offset, sizeof(send_buf) - offset,
                              "\"rain\":{\"state\":\"%s\",\"data\":%.1f},", rain_state, rain_data);

        offset += rt_snprintf(send_buf + offset, sizeof(send_buf) - offset,
                              "\"ai\":{\"state\":\"%s\",\"data\":%.2f},", ai_state, ai_rocks);
        if (warn_flag != 0)
        {
            offset += rt_snprintf(send_buf + offset, sizeof(send_buf) - offset,
                                  "\"wz\":{\"state\":\"%s\",\"data\":{\"cha\":%.2f,\"chb\":%.2f,\"chc\":%.2f}}",
                                  wz_state, wz_data.cha_raw, wz_data.chb_raw, wz_data.chc_raw);
        }
        else
        {
            offset += rt_snprintf(send_buf + offset, sizeof(send_buf) - offset,
                                  "\"wz\":{\"state\":\"normal\",\"data\":{\"cha\":%.2f,\"chb\":%.2f,\"chc\":%.2f}}",
                                  wz_data.cha_raw, wz_data.chb_raw, wz_data.chc_raw);
        }


        offset += rt_snprintf(send_buf + offset, sizeof(send_buf) - offset, "}\r\n");

        //  发送数
        up_4g_str(send_buf);

        // 清除数据防止重复报警
        if ((warn_flag & 0x01) != 0) close_rocks_socre();
    }
}
