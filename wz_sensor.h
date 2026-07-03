/*
 * Copyright (c) 2006-2021, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2026-06-21     HZ       the first version
 */
#ifndef APPLICATIONS_WZ_SENSOR_H_
#define APPLICATIONS_WZ_SENSOR_H_

typedef struct {
    float cha_raw, chb_raw, chc_raw;
    float cha_z,   chb_z,   chc_z;
} sensor_frame_t;

rt_err_t get_wzsensor_data(sensor_frame_t *out_data);


#endif /* APPLICATIONS_WZ_SENSOR_H_ */
