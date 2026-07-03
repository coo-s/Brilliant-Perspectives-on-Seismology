/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-06-12     HZ       the first version
 */
// 逻辑：
// 通过中断检测上升沿，中断中开启10sm定时器，定时器到期后，在定时器中断中检测当前电平
// 若在10m内再次触发中断会重置定时器

#include <rtthread.h>
#include <rtdevice.h>
#include "drv_gpio.h"


// 获取GPIO号
rt_base_t PULSE_PIN_NUM = GET_PIN(5,0);

// 脉冲计数全局变量
volatile rt_uint32_t rain_pulse_count = 0;

// 消抖计数器句柄
rt_timer_t debounce_timer = RT_NULL;
rt_timer_t rain_mm = RT_NULL;

// 雨量计算
static volatile rt_uint32_t last_rain_pulse_count = 0;
static volatile float current_rain_value = 0.0f;

void debounce_timer_callback(void *parameter);
void rain_mm_timer_callback(void *parameter);

// 中断回调函数
void irq_callback(void *args)
{
    // 停止消抖计时器
    rt_timer_stop(debounce_timer);
    // 开启消抖计时器
    rt_timer_start(debounce_timer);
}

// GPIO初始化
int gpio_interrupt_init(void)
{
    rt_err_t ret = RT_EOK;

    // 1.设置引脚模式,配置为输入下拉
    rt_pin_mode(PULSE_PIN_NUM,PIN_MODE_INPUT_PULLDOWN);

    // 2.消抖定时器
    debounce_timer = rt_timer_create("debounce",
                                    debounce_timer_callback,
                                    RT_NULL,
                                    rt_tick_from_millisecond(10),// 10ms
                                    RT_TIMER_FLAG_ONE_SHOT);     // 单次
    if (debounce_timer == RT_NULL)
    {
        rt_kprintf("debounce timer create failed\n");
        return RT_ERROR;
    }

    // 创建雨量测量定时器
    rain_mm = rt_timer_create("rain_mm",
                               rain_mm_timer_callback,
                               RT_NULL,
                               rt_tick_from_millisecond(10000),// 10S
                               RT_TIMER_FLAG_PERIODIC);        // 循环
    if (rain_mm == RT_NULL)
    {
        rt_kprintf("rain_mm timer create failed\n");
        return RT_ERROR;
    }

    // 3.绑定中断回调函数，上升沿触发中断
    rt_pin_attach_irq(PULSE_PIN_NUM,PIN_IRQ_MODE_RISING,irq_callback,RT_NULL);

    // 4.使能中断
    rt_pin_irq_enable(PULSE_PIN_NUM,PIN_IRQ_ENABLE);
    // 启动雨量定时器
    rt_timer_start(rain_mm);
    return RT_EOK;
}

// 消抖定时器回调函数
void debounce_timer_callback(void *parameter)
{
    if (rt_pin_read(PULSE_PIN_NUM) == PIN_HIGH)
    {
        rain_pulse_count++;
    }
}

// 雨量定时器回调函数
void rain_mm_timer_callback(void *parameter)
{
    rt_base_t   level;
    rt_uint32_t current_count;
    rt_uint32_t pulse_diff;

    // 关闭总中断安全读取脉冲数
    level = rt_hw_interrupt_disable();
    current_count = rain_pulse_count;
    rt_hw_interrupt_enable(level);

    pulse_diff = current_count - last_rain_pulse_count;
    last_rain_pulse_count = current_count;

    current_rain_value = pulse_diff * 0.2f;
}

// 获取雨量值
float get_rain_mm(void)
{
    float ret_val;
    rt_base_t level;

    level = rt_hw_interrupt_disable();
    ret_val = current_rain_value;
    rt_hw_interrupt_enable(level);

    return ret_val;
}

INIT_APP_EXPORT(gpio_interrupt_init);
