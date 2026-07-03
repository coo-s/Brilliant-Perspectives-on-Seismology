#include <rtthread.h>
#include <cJSON.h>
#include <stdlib.h>

#define SAMPLE_UART_NAME                 "uart1"
#define DATA_CMD_END                     '\n'
#define ONE_DATA_MAXLEN                   200

static void cjson_parse(const char *data);

static float ai_Rocks  = 0;
static float ai_person = 0;

// 定义信号量
static struct rt_semaphore rx_sem;

// 声明设备句柄
static rt_device_t serial;

// 接收回调函数
// size 表示：此时串口硬件接收缓冲区里已缓存、尚未被读走的数据字节数。
static rt_err_t uart_rx_ind(rt_device_t dev, rt_size_t size)
{
    // 缓冲区是否有数据
    if (size > 0)
    {
        // 释放信号量
        rt_sem_release(&rx_sem);
    }
    return RT_EOK;
}

// 获取单字符
static char uart_sample_get_char(void)
{
    char ch;
    // 从串口读取一个字节
    while(rt_device_read(serial,0,&ch,1) == 0)
    {
        // 清零信号量
//        rt_sem_control(&rx_sem,RT_IPC_CMD_RESET,RT_NULL);
        // 等待信号量 线程被挂起
        rt_sem_take(&rx_sem,RT_WAITING_FOREVER);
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

        if (ch == DATA_CMD_END) // 如果收到 \n 换行符
        {
            if (i > 0) // 确保有数据
            {
                data[i] = '\0'; // 添加结束字符串
                rt_kprintf("ai Recv JSON: %s\n", data);
                cjson_parse(data);
                // 进行数据处理，数据异常通知主线程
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
            rt_kprintf("ai JSON buffer overflow\r\n");
            i = 0;
            continue;
        }

        data[i++] = ch; // 接收正常数据
    }

}

// 线程函数
static int uart_data_sample(void)
{
    rt_err_t ret = RT_EOK;
    char uart_name[RT_NAME_MAX];

    rt_strncpy(uart_name, SAMPLE_UART_NAME, RT_NAME_MAX);

    serial = rt_device_find(uart_name);
    if (!serial)
    {
        rt_kprintf("find %s failed!\n",uart_name);
        return RT_ERROR;
    }

    /* 初始化串口接收信号量 */
    rt_sem_init(&rx_sem, "rx_sem", 0, RT_IPC_FLAG_FIFO);

    /* 以中断接收及轮询发送模式打开串口设备 */
    rt_device_open(serial, RT_DEVICE_FLAG_INT_RX);

    /* 设置接收回调函数 */
    rt_device_set_rx_indicate(serial, uart_rx_ind);

    /* 创建 serial 线程 */
    rt_thread_t thread = rt_thread_create("ai", (void (*)(void *parameter))data_parsing, RT_NULL, 2048, 25, 10);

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

INIT_APP_EXPORT(uart_data_sample);

//===================================================cjson解析与数据处理函数================================================

//{"mudslide":0.85,"person":0.65}

static void cjson_parse(const char *data)
{
    /* 1.解析json字符串生成根节点*/
    cJSON* root = cJSON_Parse(data);
    if (root == NULL)
    {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL)
        {
            rt_kprintf("ai JSON ERROR: %s\r\n", error_ptr);
        }
        return;
    }

    /* 解析置信度 */
    cJSON *mudslide = cJSON_GetObjectItemCaseSensitive(root, "mudslide");
    if (cJSON_IsNumber(mudslide))
    {
        ai_Rocks = mudslide->valuedouble;
//        rt_kprintf("Rocks: %.2f\n", ai_Rocks);
    }
    else if (cJSON_IsString(mudslide))
    {
        ai_Rocks = atof(mudslide->valuestring);
    }

    cJSON *person = cJSON_GetObjectItemCaseSensitive(root, "person");
    if (cJSON_IsNumber(person))
    {
        ai_person = person->valuedouble;
//        rt_kprintf("person: %.2f\n", ai_person);
    }
    else if (cJSON_IsString(person))
    {
        ai_person = atof(person->valuestring);
    }

    /* 4. 释放内存 */
    cJSON_Delete(root);
}

float get_ai_rocks_socre(void)
{
    return ai_Rocks;
}

float get_ai_person_socre(void)
{
    return ai_person;
}

void close_rocks_socre(void)
{
    ai_Rocks = 0;
}

void close_person_socre(void)
{
    ai_person = 0;
}


