#include "APP.h"
extern volatile uint16_t ADC_Buffer[FFT_LENGTH * 2];

/* 全局状态变量 */
extern QueueHandle_t xAudioCmdQueue;
SystemState_t g_SysState = {
    .volume        = 15,
    .hover_enable  = 1,
    .matrix_bright = 3,
    .eq_mode       = 0,
    .fft_sens      = 1
}; //全局状态

/* 点阵屏显示相关变量 */
// 定义 FFT 需要的工作数组
q15_t fft_input[FFT_LENGTH * 2]; // 交替存实部和虚部 (长度 128)
q15_t fft_mag[FFT_LENGTH / 2];   // 存放算出的 32 个频段的能量幅值 (长度 32)
volatile MatrixMode_t g_MatrixMode = MATRIX_MODE_BAR;		// 当前点阵屏的显示模式

/* NFC任务 */
// 卡片类型和 UID 缓存
uint8_t TagType[2];
uint8_t UID[4];

/* 激光音量控制任务 */
static float current_volume = 15.0f; // 初始音量

/* OLED显示任务 */
typedef enum {
    UI_PAGE_HOME = 0,
    UI_PAGE_POPUP_NFC,
    UI_PAGE_MENU
} UiPage_t;

typedef enum {
    MENU_MATRIX = 0,
    MENU_BRIGHT,
    MENU_HOVER,
    MENU_EQ,
    MENU_SENS,
    MENU_IAP,
    MENU_EXIT
} MenuItemId_t;

typedef struct {
    uint8_t valid;
    int16_t scroll_y;
    int16_t slide_x;
    int16_t box_x;
    int16_t box_y;
    int16_t box_w;
    int16_t sb_y;
} MenuRenderCache_t;

// 像素级行缓存：坐标和字符串内容完全一致时跳过 I2C 刷新
typedef struct {
    uint8_t valid;
    int16_t x1;
    int16_t x2;
    char    s1[17];
    char    s2[17];
} PxLineCache_t;

int16_t home_slide16   = -128 * 16;
int16_t last_vol_slide = -999;
int16_t last_l4_x      = -999;

//static char s_oled_cache[4][17];

/* 辅助函数 */

/* 通用 DFPlayer 控制函数
 * cmd: 指令码 (例如 0x03 是播放指定曲目, 0x09 是指定设备, 0x06 是设置音量)
 * param: 16位参数 (例如 曲目号, 设备号, 音量大小)
 */
void DFPlayer_SendCommand(uint8_t cmd, uint16_t param)
{
    uint8_t buffer[10] = {0x7E, 0xFF, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xEF};
    uint16_t checksum;
    
    // 填入指令与参数
    buffer[3] = cmd;
    buffer[5] = (uint8_t)(param >> 8);  // 参数高字节
    buffer[6] = (uint8_t)(param);       // 参数低字节
    
    // 计算校验和: 0 - (版本 + 长度 + 指令 + 反馈 + 参数高位 + 参数低位)
    checksum = 0 - (buffer[1] + buffer[2] + buffer[3] + buffer[4] + buffer[5] + buffer[6]);
    buffer[7] = (uint8_t)(checksum >> 8);
    buffer[8] = (uint8_t)(checksum);
    
    // 逐字节发送到 USART2
    for(int i = 0; i < 10; i++)
    {
        USART_SendData(USART2, buffer[i]);
        while(USART_GetFlagStatus(USART2, USART_FLAG_TC) == RESET);
    }
}

static void OLED_UpdatePxLine(PxLineCache_t *cache, uint8_t line,
                              int16_t x1, const char *s1,
                              int16_t x2, const char *s2)
{
    const char *ns1 = s1 ? s1 : "";
    const char *ns2 = s2 ? s2 : "";

    if (cache->valid &&
        cache->x1 == x1 && cache->x2 == x2 &&
        strcmp(cache->s1, ns1) == 0 && strcmp(cache->s2, ns2) == 0)
    {
        return;
    }

    cache->valid = 1;
    cache->x1    = x1;
    cache->x2    = x2;
    strncpy(cache->s1, ns1, 16); cache->s1[16] = '\0';
    strncpy(cache->s2, ns2, 16); cache->s2[16] = '\0';

    OLED_ShowPair_Px(line, x1, s1, x2, s2);
}

/* 菜单切回主界面时，屏幕上残留着菜单像素。
 * 这个函数把主界面 4 行的“上次绘制记录”全部写成非法值，
 * 强制下一帧主循环把 4 行全部重绘一遍，覆盖掉残影，同时避免调用 OLED_Clear() 造成整屏黑闪
 */
static void UI_RestoreHomeScreen(int16_t *last_bar_px, int8_t *last_disp_vol,int16_t *last_vol_slide, int16_t *last_l4_x, PxLineCache_t *l2, PxLineCache_t *l3)
{
    *last_bar_px    = -1;    // 破坏第1行进度条像素缓存（正常值 0~72）
    *last_disp_vol  = -1;    // 破坏第1行音量数字缓存（正常值 0~30）
    *last_vol_slide = -999;  // 破坏第1行滑入坐标缓存
    *last_l4_x      = -999;  // 破坏第4行署名坐标缓存
    l2->valid       = 0;     // 标记第2行像素缓存无效
    l3->valid       = 0;     // 标记第3行像素缓存无效
}

/* NFC接收任务 */
void vTask_NFC(void *pvParameters)
{
    RC522_SPI_Init();
    PcdReset();                    
    PcdAntennaOn();                 
    // 防重入/防抖状态机变量
    uint32_t current_uid = 0;
    uint32_t last_uid = 0;
    uint8_t missing_count = 0; // 用于检测卡片离开
    while(1)
    {     				
        if (PcdRequest(0x52, TagType) == 0) 
        {
          printf("NFC Dectecting......\r\n");
						
          if (PcdAnticoll(UID) == 0)
          {
                
            current_uid = (UID[0] << 24) | (UID[1] << 16) | (UID[2] << 8) | UID[3];
            missing_count = 0;                              
            if (current_uid != last_uid)
						{
								printf("NFC Card Detected! UID: %08X\r\n", current_uid);
								AudioCmd_t cmd = { 
																	.type = CMD_PLAY_SONG, 
																	.param = 1 
																 };

								if (current_uid == 0x70AEE35C)      cmd.param = 1; // 替换成你实测的卡号 1
								else if (current_uid == 0x7054B95C) cmd.param = 2; // 替换成你实测的卡号 2
								else if (current_uid == 0x60B3825C) cmd.param = 3; // 替换成你实测的卡号 2
								else if (current_uid == 0x88043217) cmd.param = 4; // 替换成你实测的卡号 2
								else if (current_uid == 0x880436F8) cmd.param = 5; // 替换成你实测的卡号 2
								else                                cmd.param = 1; // 未知卡默认播第 1 首
								printf("cmd: %d\r\n",cmd.param);
								xQueueSend(xAudioCmdQueue, &cmd, 0);
								last_uid = current_uid;
						}
          }
        }
        else
        {
            if (last_uid != 0) 
            {
                missing_count++;               
                if (missing_count > 3) 
                {
                    printf("Card Removed.\r\n");
                    last_uid = 0; 
                    missing_count = 0;
                }
            }
        }
        
        // 释放 CPU，任务挂起 100 毫秒（扫描频率 10Hz，完美兼顾响应速度与性能）
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
// 静音判定阈值（原始 ADC 偏离直流的最大 LSB 数；暂停时若偶发跳动可调大到 6~8）
#define ADC_SILENCE_THRESH  10
/* 点阵屏显示任务 */
void vTask_AudioVis(void *pvParameters)
{
    uint32_t ulNotifiedValue;
    uint16_t *pBuf = NULL;
    static uint8_t is_screen_cleared = 0;

    arm_cfft_radix4_instance_q15 scfft;
    arm_cfft_radix4_init_q15(&scfft, FFT_LENGTH, 0, 1);
    printf("[DEBUG] 音频 FFT 任务已就绪，等待 DMA 中断...\r\n");

    static const uint8_t bin_map[32] = {
        17, 16, 15, 14, 13, 12, 11, 10,
         9,  8,  7,  6,  5,  4,  2,  1,
         3,  4,  5, 18, 20, 21, 22, 23,
        24, 25, 26, 27, 28, 29, 30, 31
    };

    static uint8_t  bar_smooth[32] = {0};
    static uint8_t  peak_dot[32]   = {0};
    static uint8_t  peak_delay[32] = {0};
    static uint8_t  global_tick    = 0;
    static uint8_t  last_bright    = 0;
    static const uint8_t bright_lut[6] = { 0, 0, 2, 5, 9, 14 };

    // 软件 AGC 状态与分档参数（已按 arm_cmplx_mag_q15 的实际幅值范围标定）
    static uint32_t band_val[32];
    static uint32_t agc_peak16 = 400 * 16;

    // 菜单“律动灵敏”：0=较低, 1=适中, 2=较高
    static const uint16_t noise_gate_lut[3] = {   45,   28,   16 };
    static const uint32_t agc_min_lut[3]    = { 3200, 1800, 1000 };

    while (1)
    {
        xTaskNotifyWait(0x00, 0xFFFFFFFF, &ulNotifiedValue, portMAX_DELAY);

        // 亮度同步
        if (g_SysState.matrix_bright != last_bright && g_SysState.matrix_bright <= 5)
        {
            last_bright = g_SysState.matrix_bright;
            MAX7219_SetBrightness(bright_lut[last_bright]);
        }

        // 息屏处理
        if (g_MatrixMode == MATRIX_MODE_OFF)
        {
            if (!is_screen_cleared)
            {
                for (int i = 0; i < 32; i++)
                {
                    MAX7219_DrawColumn_WithPeak(i, 0, 0);
                }
                MAX7219_Refresh();
                memset(bar_smooth, 0, sizeof(bar_smooth));
                memset(peak_dot,   0, sizeof(peak_dot));
                memset(peak_delay, 0, sizeof(peak_delay));
                is_screen_cleared      = 1;
                g_SysState.bass_energy = 0;
            }
            continue;
        }

        is_screen_cleared = 0;

        // Ping-Pong 缓冲路由
        if (ulNotifiedValue == 1)
        {
            pBuf = (uint16_t *)&ADC_Buffer[0];
        }
        else if (ulNotifiedValue == 2)
        {
            pBuf = (uint16_t *)&ADC_Buffer[FFT_LENGTH];
        }
        else
        {
            continue;
        }

        // 1. 四舍五入计算动态直流偏置
        uint32_t dc_sum = 0;
        for (int i = 0; i < FFT_LENGTH; i++)
        {
            dc_sum += pBuf[i];
        }
        int32_t dc_offset = (int32_t)((dc_sum + (FFT_LENGTH / 2)) >> 6);

        // 2. 扫描本帧最大交流幅值，动态决定 FFT 前置放大倍数
        int32_t max_ac = 0;
        for (int i = 0; i < FFT_LENGTH; i++)
        {
            int32_t ac     = (int32_t)pBuf[i] - dc_offset;
            int32_t abs_ac = (ac < 0) ? -ac : ac;
            if (abs_ac > max_ac) max_ac = abs_ac;
        }

        // 前置放大限制在 <<4 ~ <<7 (16倍 ~ 128倍)，避免把微弱白噪声放大成满屏假信号
        uint8_t pre_shift = 4;
        if (max_ac > ADC_SILENCE_THRESH)
        {
            while (pre_shift < 7 && (max_ac << (pre_shift + 1)) <= 24000)
            {
                pre_shift++;
            }
        }

        // 3. 预放大并组装复数输入（带饱和限幅）
        for (int i = 0; i < FFT_LENGTH; i++)
        {
            int32_t wave = ((int32_t)pBuf[i] - dc_offset) << pre_shift;
            if (wave >  32767) wave =  32767;
            if (wave < -32768) wave = -32768;

            fft_input[2 * i]     = (q15_t)wave;
            fft_input[2 * i + 1] = 0;
        }

        // 4. 执行 64 点 Q15 FFT 与求模
        arm_cfft_radix4_q15(&scfft, fft_input);
        arm_cmplx_mag_q15(fft_input, fft_mag, FFT_LENGTH / 2);

        // 5. 第一遍扫描：动态噪声门限 + 频段均衡加权 + 找本帧峰值
        uint8_t  sens_idx   = (g_SysState.fft_sens <= 2) ? g_SysState.fft_sens : 1;
        // 关键：前级每多左移 1 位，底噪幅值翻 2 倍，门限必须同步乘以 shift_gain
        uint32_t shift_gain = 1U << (pre_shift - 4);
        uint32_t dyn_gate   = (uint32_t)noise_gate_lut[sens_idx] * shift_gain;
        uint32_t frame_max  = 0;

        for (int i = 0; i < 32; i++)
        {
            uint8_t  bin    = bin_map[i];
            uint32_t energy = (uint32_t)fft_mag[bin];

            if (energy <= dyn_gate)
            {
                band_val[i] = 0;
            }
            else
            {
                uint32_t clean = energy - dyn_gate;
                uint32_t val;

                // 适度收敛高频权重 (1.0 : 1.8 : 2.4)，防止高频白噪声把右半屏铺满
                if      (bin < 8)  val = clean * 10;
                else if (bin < 24) val = clean * 18;
                else               val = clean * 24;

                band_val[i] = val;
                if (val > frame_max) frame_max = val;
            }
        }

        // 6. 快攻慢放软件 AGC
        uint32_t frame_max16 = frame_max << 4;
        if (frame_max16 > agc_peak16)
        {
            agc_peak16 = (agc_peak16 * 3 + frame_max16) >> 2;
        }
        else
        {
            agc_peak16 = (agc_peak16 * 31 + frame_max16) >> 5;
        }

        uint32_t min_peak16 = agc_min_lut[sens_idx] << 4;
        if (agc_peak16 < min_peak16) agc_peak16 = min_peak16;

        uint32_t denom = agc_peak16 >> 4;

        // 6. 第二遍扫描：归一化映射到 1~16 格 + 阻尼下落 + 点阵绘图
        global_tick++;
        uint8_t bass_peak = 0;

        for (int i = 0; i < 32; i++)
        {
            uint8_t  bin = bin_map[i];
            uint32_t target_height = 1; // 地平线常亮 1 格

            if (band_val[i] > 0)
            {
                // 乘 16 保证主峰干脆打满 16 格，不再用 int8_t 防止溢出
                target_height = 1 + (band_val[i] * 16) / denom;
                if (target_height > 16) target_height = 16;
            }

            // 核心阻尼引擎
            if (target_height >= bar_smooth[i])
            {
                bar_smooth[i] = (uint8_t)target_height;
            }
            else
            {
                if (bar_smooth[i] > 1 && (global_tick % 4 == 0))
                {
                    bar_smooth[i] -= 1;
                }
            }

            if (bar_smooth[i] >= peak_dot[i])
            {
                peak_dot[i]   = bar_smooth[i];
                peak_delay[i] = 8;
            }
            else
            {
                if (peak_delay[i] > 0)
                {
                    peak_delay[i]--;
                }
                else if (peak_dot[i] > 1 && (global_tick % 5 == 0))
                {
                    peak_dot[i] -= 1;
                }
            }

            if (bin < 8 && bar_smooth[i] > bass_peak)
            {
                bass_peak = bar_smooth[i];
            }

            if (g_MatrixMode == MATRIX_MODE_MIRROR)
            {
                if (i < 16)
                {
                    MAX7219_DrawColumn_WithPeak(15 - i, bar_smooth[i], peak_dot[i]);
                    MAX7219_DrawColumn_WithPeak(16 + i, bar_smooth[i], peak_dot[i]);
                }
            }
            else
            {
                MAX7219_DrawColumn_WithPeak(31 - i, bar_smooth[i], peak_dot[i]);
            }
        }

        MAX7219_Refresh();
        g_SysState.bass_energy = bass_peak;
    }
}

/* 音量控制任务 */
#define HOVER_STABLE_TOL_MM   15    // 判稳容差 (±15mm，容忍手掌轻微抖动)
#define HOVER_DWELL_LOCK_MS   700   // 停留满 700ms 触发音量锁定
#define HOVER_LOCK_TIME_MS    800  // 手一直不拿开时的最长锁定时长 (1.5s)

typedef enum {
    HOVER_IDLE = 0,     // 无手 / 等待起手防抖
    HOVER_TRACKING,     // 正常跟手调音，并实时监测是否静止停留
    HOVER_LOCKED        // 音量锁定，忽略抽手经过高区时的距离突变
} HoverState_t;

void vTask_Hover(void *pvParameters)
{
    VL53L0X_Init();

    HoverState_t state              = HOVER_IDLE;
    uint16_t     dist               = 0;
    uint16_t     stable_anchor_dist = 0;
    uint32_t     stable_start_tick  = 0;
    uint32_t     lock_start_tick    = 0;
    uint8_t      in_ticks           = 0;
    uint8_t      out_ticks          = 0;

    while (1)
    {
        if (!g_SysState.hover_enable)
				{
						state                   = HOVER_IDLE;
						g_SysState.hover_locked = 0;
						in_ticks = out_ticks    = 0;
						vTaskDelay(pdMS_TO_TICKS(50));
						continue;
				}
				dist = VL53L0X_ReadDistance();
        uint32_t now      = xTaskGetTickCount();
        uint8_t  in_range = (dist >= 50 && dist <= 350);

        switch (state)
        {
            case HOVER_IDLE:
                if (in_range)
                {
                    if (++in_ticks >= 2) // 2 帧防抖 (~80ms)
                    {
                        state                   = HOVER_TRACKING;
                        g_SysState.hover_locked = 0;
                        stable_anchor_dist      = dist;
                        stable_start_tick       = now;
                        out_ticks               = 0;
                        current_volume          = (float)g_SysState.volume;
                    }
                }
                else
                {
                    in_ticks       = 0;
                    current_volume = (float)g_SysState.volume;
                }
                break;

            case HOVER_TRACKING:
                if (in_range)
                {
                    out_ticks                  = 0;
                    g_SysState.hover_dist      = dist;
                    g_SysState.hover_last_tick = now;

                    // 实时计算并写入目标音量
                    float mapped_vol = ((float)(dist - 50) / 300.0f) * 30.0f;
                    current_volume   = current_volume * 0.3f + mapped_vol * 0.7f;
                    uint8_t target_vol = (uint8_t)(current_volume + 0.5f);
                    if (target_vol > 30) target_vol = 30;
                    g_SysState.volume = target_vol;

                    // 锚点静止监测（对比锚点而非上一帧，防止慢速微调误锁）
                    int16_t diff = (int16_t)dist - (int16_t)stable_anchor_dist;
                    if (diff < 0) diff = -diff;

                    if (diff <= HOVER_STABLE_TOL_MM)
                    {
                        if ((now - stable_start_tick) >= pdMS_TO_TICKS(HOVER_DWELL_LOCK_MS))
                        {
                            state                   = HOVER_LOCKED;
                            lock_start_tick         = now;
                            g_SysState.hover_locked = 1;
                        }
                    }
                    else
                    {
                        // 手在明显移动，刷新锚点和计时
                        stable_anchor_dist = dist;
                        stable_start_tick  = now;
                    }
                }
                else
                {
                    // 未锁定直接移开手，连续 2 帧确认离开
                    if (++out_ticks >= 2)
                    {
                        state    = HOVER_IDLE;
                        in_ticks = 0;
                    }
                }
                break;

            case HOVER_LOCKED:
                if (in_range)
                {
                    out_ticks                  = 0;
                    g_SysState.hover_last_tick = now; // 保持 OLED 显示锁定提示，但不改音量

                    // 如果手一直不移开且超过锁定时长，解锁允许继续微调
                    if ((now - lock_start_tick) >= pdMS_TO_TICKS(HOVER_LOCK_TIME_MS))
                    {
                        state                   = HOVER_TRACKING;
                        g_SysState.hover_locked = 0;
                        stable_anchor_dist      = dist;
                        stable_start_tick       = now;
                        current_volume          = (float)g_SysState.volume;
                    }
                }
                else
                {
                    // 连续 5 帧 (~200ms) 完全离开感应区再复位，防止 350mm 边缘杂波误重入
                    if (++out_ticks >= 5)
                    {
                        state    = HOVER_IDLE;
                        in_ticks = 0;
                        // 这里故意不立刻清 hover_locked，让 OLED 尾段平滑展示完 [LOCK] 再退回主屏
                        // 下次手进入 HOVER_TRACKING 时会自动清零
                    }
                }
                break;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
/* OLED显示任务 */
// 定点指数缓动：每帧向目标推进 1/div，靠近目标时自动吸附
static int16_t Ease_Toward(int16_t cur16, int16_t target16, int16_t div)
{
    int16_t diff = target16 - cur16;
    if (diff > -16 && diff < 16) return target16;
    int16_t step = diff / div;
    if (step == 0) step = (diff > 0) ? 16 : -16;
    return cur16 + step;
}

void vTask_OLED_UI(void *pvParameters)
{
    OLED_Init();
    Encoder_Init();
    OLED_Clear();

    UiPage_t page           = UI_PAGE_HOME;  // 当前页面：主页 / NFC过场 / 菜单
    uint32_t anim_tick      = 0;						 // 全局帧计数器，每 25ms 自增 1，驱动所有周期动画
    uint8_t  beat_hold      = 0;						 // 重低音爆发表情倒计时帧数（防止鼓点一闪而过）
    uint16_t idle_ticks     = 0;			       // 空闲计时帧数，满 800 帧 (20s) 进午睡屏保

    /* EC11 按键短按/长按状态机 */
    uint16_t btn_hold_ticks = 0;						 // EC11 按键持续按下的帧数
    uint8_t  btn_long_done  = 0;							// 长按已触发锁存标志，防止长按松手时误判成短按

    /* 第 1 行音量组件缓动缓存 */
		//注： 名字带有16的都是Q12.4定点数，12位整数加4位小数
    uint8_t  init_vol       = (g_SysState.volume > 30) ? 30 : g_SysState.volume;
	
		/* 
		 *	把音量(0~30)映射到 72px×16
		 *  强转 int32_t 极其关键：30*72*16 = 34560，超出了 int16_t 上限(32767)
		 *  "+ 15" 是半个分母，用来实现整数四舍五入
     */ 
    int16_t  bar_px16       = (int16_t)(((int32_t)init_vol * VOL_BAR_MAX_PX * 16 + 15) / 30);
		
    int16_t  last_bar_px    = -1;		// 上次刷新的进度条长度，初始化为 -1 强制首帧绘制
    int8_t   last_disp_vol  = -1;		// 上次刷新的音量数字

    /* 主界面左滑入状态 */
    int16_t  home_slide16   = -128 * 16; 	// 起点在屏幕最左侧外 (-128px)，每帧缓动趋近 0
    int16_t  last_vol_slide = -999;				// 上次刷新的第 1 行滑入偏移
    int16_t  last_l4_x      = -999;				// 上次刷新的第 4 行署名 X 坐标

    /* NFC 吃碟过场状态 */
    uint32_t nfc_start_tick = 0;					// 过场开始时的 FreeRTOS 系统节拍
    uint8_t  nfc_song_cache = 0;					// 锁存本次切入的曲目号
    int16_t  nfc_disc_x16   = 128 * 16;		// 唱片 [O] 初始在屏幕最右侧外 (+128px)
    int16_t  nfc_ok_x16     = 112 * 16;		// "完成" 文字滑入起点

    /* 第 2/3 行缓存与小人位置 */
    PxLineCache_t line2_cache = {0};			// 第 2 行像素缓存（valid=0 表示未画过）
    PxLineCache_t line3_cache = {0};			// 第 3 行像素缓存
    int16_t       pet_x16     = 36 * 16;	// 小人水平位置（居中约 36px）

    /* 丝滑菜单状态与缓动变量 (全部 ×16 定点) */
    uint8_t  menu_sel      = 0;        		// 当前选中项索引 (0~6)
    uint8_t  menu_top      = 0;        		// 当前屏幕顶行对应的菜单项索引 (视窗顶部)
    uint8_t  menu_edit     = 0;        		// 0=浏览选行态，1=编辑调参态
    uint8_t  menu_exiting  = 0;        		// 1=正在播放向右抽屉滑出动画
    uint8_t  iap_confirm   = 0;        		// 固件升级二次确认：0=取消，1=确认
    uint8_t  menu_dirty    = 1;        		// 1=文本内容有变，强制重绘一帧
    int16_t  menu_scroll16 = 0;        		// 列表纵向滚动偏移 (像素×16)
    int16_t  menu_slide16  = 128 * 16; 		// 菜单整体水平抽屉偏移 (128px -> 0)
    int16_t  box_x16       = 3 * 16;   		// 反色圆角指示框左上角 X
    int16_t  box_y16       = 0;        		// 反色圆角指示框左上角 Y
    int16_t  box_w16       = 70 * 16;  		// 反色圆角指示框宽度 (4汉字64px + 左右各3px边距)
    int16_t  sb_y16        = 0;        		// 右侧滚动条滑块 Y 坐标
    MenuRenderCache_t menu_cache = {0};		// 菜单六轴缓存，全静止时跳过 1024B 软件 I2C 刷新

    static const int8_t sway_lut[16] = { 	//16 点离散正弦表（幅值 +-10 像素），让听歌摇摆和午睡飘移呈自然钟摆曲线，避免三角函数运算。
         0,  4,  7,  9, 10,  9,  7,  4,
         0, -4, -7, -9,-10, -9, -7, -4
    };
    static const int8_t recoil_lut[8] = { -7, -6, -4, -2, 1, 2, 1, 0 };		//8 帧（200ms）欠阻尼弹簧轨迹，接住唱片瞬间先向左后坐 7px、再轻微向右过冲 2px 弹回原位

    static const char * const s_matrix_str[3] = {
        HZ_ZHU2 HZ_ZHUANG, // 柱状
        HZ_DUI  HZ_CHENG,  // 对称
        HZ_GUAN HZ_BI      // 关闭
    };
    static const char * const s_bright_str[6] = {
        "1" HZ_DANG, "1" HZ_DANG, "2" HZ_DANG, "3" HZ_DANG, "4" HZ_DANG, "5" HZ_DANG
    };
    static const char * const s_eq_str[6] = {
        HZ_BIAO  HZ_ZHUN,  // 标准
        HZ_LIU   HZ_XING,  // 流行
        HZ_YAO   HZ_GUN,   // 摇滚
        HZ_JUE   HZ_SHI3,  // 爵士
        HZ_GU2   HZ_DIAN2, // 古典
        HZ_ZHONG HZ_DI     // 重低
    };
    static const char * const s_sens_str[3] = {
        HZ_JIAO HZ_DI,     // 较低
        HZ_SHI4 HZ_ZHONG2, // 适中
        HZ_JIAO HZ_GAO     // 较高
    };

    OLED_MenuRow_t menu_rows[MENU_ITEM_COUNT] = {
        { HZ_DIAN  HZ_ZHEN HZ_MO    HZ_SHI,  HZ_ZHU2 HZ_ZHUANG }, // 点阵模式 | 柱状
        { HZ_DIAN  HZ_ZHEN HZ_LIANG HZ_DU,   "3" HZ_DANG       }, // 点阵亮度 | 3档
        { HZ_SHOU  HZ_SHI2 HZ_TIAO  HZ_YIN,  HZ_KAI  HZ_QI     }, // 手势调音 | 开启
        { HZ_YIN   HZ_XIAO HZ_MO    HZ_SHI,  HZ_BIAO HZ_ZHUN   }, // 音效模式 | 标准
        { HZ_LV    HZ_DONG HZ_LING  HZ_MIN,  HZ_SHI4 HZ_ZHONG2 }, // 律动灵敏 | 适中
        { HZ_GU    HZ_JIAN HZ_SHENG HZ_JI,   HZ_JIN  HZ_RU     }, // 固件升级 | 进入
        { HZ_FAN   HZ_HUI  HZ_ZHU   HZ_YE,   ""                }  // 返回主页 |
    };

    char track_badge[6]; 				//拼 "第01首\0" 用的局部缓冲区

    while (1)
    {
        uint32_t now = xTaskGetTickCount();				// 取当前系统节拍 (1 tick = 1ms)
        anim_tick++;															// 帧号递增

        //  EC11 输入采集（旋转 + 短按/长按）
        int16_t enc_raw  = Encoder_GetDelta();
        int8_t  enc_step = (enc_raw > 0) ? 1 : (enc_raw < 0) ? -1 : 0;				// 归一化为 -1/0/+1，防止拧太快跳多层
        uint8_t ev_short = 0;											// 本帧短按事件脉冲
        uint8_t ev_long  = 0;											// 本帧长按事件脉冲

        if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_5) == Bit_RESET)
        {
            if (btn_hold_ticks < 1000) btn_hold_ticks++;
            if (btn_hold_ticks == 20 && !btn_long_done) 					// 按满 500ms 触发长按
            {
                ev_long       = 1;
                btn_long_done = 1;																// 锁存，按住不放不会二次触发
            }
        }
        else
        {
            if (btn_hold_ticks >= 2 && !btn_long_done) 						// 按下 50~500ms 且没触发过长按 -> 判为短按
            {
                ev_short = 1;																			// 既完成 50ms 消抖，又实现松手触发
            }
            btn_hold_ticks = 0;
            btn_long_done  = 0;
        }

        if (enc_step != 0 || ev_short || ev_long) idle_ticks = 0;	// 任何交互立刻唤醒午睡屏保

        //  音量像素始终后台追踪目标值 
				/*
				 * 放在页面判断之前执行：
				 * 即便当前停在设置菜单里，如果用手势或上位机调了音量，bar_px16 也会在后台静默追上目标，退出菜单时音量条已经同步到位。		
				 */
        uint8_t cur_vol = g_SysState.volume;
        if (cur_vol > 30) cur_vol = 30;
        int16_t target_bar16 = (int16_t)(((int32_t)cur_vol * VOL_BAR_MAX_PX * 16 + 15) / 30);
        bar_px16 = Ease_Toward(bar_px16, target_bar16, 3);

        //  NFC 刷卡高优先级打断
        if (g_SysState.nfc_event_flag)
        {
            g_SysState.nfc_event_flag = 0;            // 清空事件标志
						nfc_song_cache = g_SysState.nfc_event_song;
						nfc_start_tick = now;                     // 记录过场起始时间戳
						nfc_disc_x16   = 128 * 16;                // 唱片归位到最右侧准备飞入
						nfc_ok_x16     = 112 * 16;                // "完成" 归位到右侧准备滑入
						home_slide16   = 0;                       // 清零主屏左滑偏移，防止与唱片飞入打架
						idle_ticks     = 0;

						if (page == UI_PAGE_MENU)                 // 若正在菜单中刷卡，失效主屏缓存以彻底覆盖菜单画面
						{
								UI_RestoreHomeScreen(&last_bar_px, &last_disp_vol,
																		 &last_vol_slide, &last_l4_x,
																		 &line2_cache, &line3_cache);
						}
						page = UI_PAGE_POPUP_NFC;                 // 强制切到 NFC 吃碟过场页
        }

        // 菜单交互与渲染 
        if (page == UI_PAGE_MENU)
        {
            if (!menu_exiting)
            {
                if (ev_long)
                {
                    menu_edit    = 0;
                    iap_confirm  = 0;
                    menu_exiting = 1;
                }
                else if (ev_short)
                {
                    if (menu_sel == MENU_EXIT)
                    {
                        menu_exiting = 1;
                    }
                    else if (menu_sel == MENU_IAP)
                    {
                        if (!menu_edit)
                        {
                            menu_edit   = 1;
                            iap_confirm = 0;
                        }
                        else if (iap_confirm)
                        {
                            OLED_Clear();
                            OLED_ShowPair_Px(2, 4, STR_ENTER_BOOT, 0, NULL);
                            vTaskDelay(pdMS_TO_TICKS(50));
                            RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
                            PWR_BackupAccessCmd(ENABLE);
                            BKP_WriteBackupRegister(BKP_DR1, 0x5AA5);
                            taskENTER_CRITICAL();
                            NVIC_SystemReset();
                        }
                        else
                        {
                            menu_edit = 0;
                        }
                    }
                    else
                    {
                        menu_edit = !menu_edit;
                    }
                    menu_dirty = 1;
                }
								/*
								 * 浏览态 (!menu_edit)：menu_sel 上下限幅移动（0 ~ 6）；
								 * 若光标超出 4 行视窗（menu_sel < menu_top 或 >= menu_top + 4），同步拉动 menu_top 触发列表纵向滚动。
								 *
								 * 调参态 (menu_edit)：按 menu_sel 分别修改对应状态——Matrix 与 EQ 支持首尾循环
								 * EQ 通过 xAudioCmdQueue 发给音频任务写 DFPlayer，Bright（1~5）与 Sens（0~2）做边界限幅，Hover 与 IAP 直接取反				
								 */
                if (enc_step != 0)
                {
                    if (!menu_edit)
                    {
                        int8_t next = (int8_t)menu_sel + enc_step;
                        if (next < 0)                next = 0;
                        if (next >= MENU_ITEM_COUNT) next = MENU_ITEM_COUNT - 1;
                        menu_sel = (uint8_t)next;

                        if (menu_sel < menu_top)      menu_top = menu_sel;
                        if (menu_sel >= menu_top + 4) menu_top = menu_sel - 3;
                    }
                    else
                    {
                        switch (menu_sel)
                        {
                            case MENU_MATRIX:
                            {
                                int8_t m = (int8_t)g_MatrixMode + enc_step;
                                if (m < 0) m = 2; else if (m > 2) m = 0;
                                g_MatrixMode = (MatrixMode_t)m;
                                break;
                            }
                            case MENU_BRIGHT:
                            {
                                int8_t b = (int8_t)g_SysState.matrix_bright + enc_step;
                                if (b < 1) b = 1; else if (b > 5) b = 5;
                                g_SysState.matrix_bright = (uint8_t)b;
                                break;
                            }
                            case MENU_HOVER:
                                g_SysState.hover_enable = !g_SysState.hover_enable;
                                break;

                            case MENU_EQ:
                            {
                                int8_t eq = (int8_t)g_SysState.eq_mode + enc_step;
                                if (eq < 0) eq = 5; else if (eq > 5) eq = 0;
                                g_SysState.eq_mode = (uint8_t)eq;
                                AudioCmd_t acmd = { .type = CMD_SET_EQ, .param = g_SysState.eq_mode };
                                xQueueSend(xAudioCmdQueue, &acmd, 0);
                                break;
                            }
                            case MENU_SENS:
                            {
                                int8_t s = (int8_t)g_SysState.fft_sens + enc_step;
                                if (s < 0) s = 0; else if (s > 2) s = 2;
                                g_SysState.fft_sens = (uint8_t)s;
                                break;
                            }
                            case MENU_IAP:
                                iap_confirm = !iap_confirm;
                                break;

                            default:
                                break;
                        }
                    }
                    menu_dirty = 1;
                }
            }
						
						// 把最新状态同步到 7 行的 value 字符串指针（带越界保护）
            menu_rows[MENU_MATRIX].value = s_matrix_str[(g_MatrixMode <= 2) ? g_MatrixMode : 0];
            menu_rows[MENU_BRIGHT].value = s_bright_str[(g_SysState.matrix_bright <= 5) ? g_SysState.matrix_bright : 3];
            menu_rows[MENU_HOVER].value  = g_SysState.hover_enable ? (HZ_KAI HZ_QI) : (HZ_GUAN HZ_BI);
            menu_rows[MENU_EQ].value     = s_eq_str[(g_SysState.eq_mode <= 5) ? g_SysState.eq_mode : 0];
            menu_rows[MENU_SENS].value   = s_sens_str[(g_SysState.fft_sens <= 2) ? g_SysState.fft_sens : 1];
            menu_rows[MENU_IAP].value    = (menu_edit && menu_sel == MENU_IAP)
                                           ? (iap_confirm ? (HZ_QUE HZ_REN) : (HZ_QU HZ_XIAO2))
                                           : (HZ_JIN HZ_RU);
						
						// 计算 6 个动画轴的目标值 (×16 定点)
            int16_t tgt_slide16  = menu_exiting ? (128 * 16) : 0;
            int16_t tgt_scroll16 = (int16_t)menu_top * 16 * 16;
            int16_t tgt_box_y16  = (int16_t)(menu_sel - menu_top) * 16 * 16;
            int16_t tgt_sb_y16   = (int16_t)(((int32_t)menu_sel * (64 - 16) * 16) / (MENU_ITEM_COUNT - 1));
						
						// 按实际像素宽度计算指示框 X 和宽度（汉字 16px、ASCII 8px）
            int16_t lbl_px = (int16_t)OLED_StrPixelWidth(menu_rows[menu_sel].label);
            int16_t val_px = (int16_t)OLED_StrPixelWidth(menu_rows[menu_sel].value);
            int16_t tgt_box_x16, tgt_box_w16;
            if (menu_edit && val_px > 0)
            {
                tgt_box_x16 = (120 - val_px - 3) * 16;
                tgt_box_w16 = (val_px + 6) * 16;
            }
            else
            {
                tgt_box_x16 = 3 * 16;
                tgt_box_w16 = (lbl_px + 6) * 16;
            }
						
						// 退出菜单用 div=2 干脆抽走，进场和其他 5 个轴用 div=3 保留阻尼质感
            menu_slide16  = Ease_Toward(menu_slide16,  tgt_slide16,  menu_exiting ? 2 : 3);
            menu_scroll16 = Ease_Toward(menu_scroll16, tgt_scroll16, 3);
            box_x16       = Ease_Toward(box_x16,       tgt_box_x16,  3);
            box_y16       = Ease_Toward(box_y16,       tgt_box_y16,  3);
            box_w16       = Ease_Toward(box_w16,       tgt_box_w16,  3);
            sb_y16        = Ease_Toward(sb_y16,        tgt_sb_y16,   3);
						
						// 全部右移 4 位转回物理像素坐标
            int16_t cur_slide  = menu_slide16  >> 4;
            int16_t cur_scroll = menu_scroll16 >> 4;
            int16_t cur_bx     = box_x16       >> 4;
            int16_t cur_by     = box_y16       >> 4;
            int16_t cur_bw     = box_w16       >> 4;
            int16_t cur_sby    = sb_y16        >> 4;

            // 抽屉滑出完毕 -> 触发主界面从左向右滑入
            if (menu_exiting && cur_slide >= 126)				// 抽屉已基本滑出右边界（留 2px 提前切换，衔接更紧凑）
            {
                menu_exiting = 0;
                page         = UI_PAGE_HOME;
                home_slide16 = -128 * 16;								// 装填主界面从左向右滑入动画
                UI_RestoreHomeScreen(&last_bar_px, &last_disp_vol,				// 失效主屏 4 行缓存
                                     &last_vol_slide, &last_l4_x,
                                     &line2_cache, &line3_cache);
            }
            else if (menu_dirty || !menu_cache.valid ||
                     cur_slide  != menu_cache.slide_x  || cur_scroll != menu_cache.scroll_y ||
                     cur_bx     != menu_cache.box_x    || cur_by     != menu_cache.box_y    ||
                     cur_bw     != menu_cache.box_w    || cur_sby    != menu_cache.sb_y)						// 只有脏标志置位、首帧、或 6 个物理坐标中任意一个发生变化时，才调用全屏菜单渲染
            {
                OLED_RenderSmoothMenu(menu_rows, MENU_ITEM_COUNT,
                                      cur_scroll, cur_slide,
                                      cur_bx, cur_by, cur_bw,
                                      cur_sby, 16);
                menu_cache.valid    = 1;
                menu_cache.slide_x  = cur_slide;
                menu_cache.scroll_y = cur_scroll;
                menu_cache.box_x    = cur_bx;
                menu_cache.box_y    = cur_by;
                menu_cache.box_w    = cur_bw;
                menu_cache.sb_y     = cur_sby;
                menu_dirty          = 0;
            }

            vTaskDelay(pdMS_TO_TICKS(25));
            continue;											// 结束本帧，不执行下方主屏逻辑
        }

        //  主界面显示逻辑
        if (ev_long && page == UI_PAGE_HOME)
        {
            page             = UI_PAGE_MENU;
            menu_edit        = 0;
            menu_exiting     = 0;
            iap_confirm      = 0;
            menu_slide16     = 128 * 16;			// 菜单从最右侧滑入
            menu_cache.valid = 0;
            menu_dirty       = 1;
            continue;
        }

        if (ev_short)													// 短按 -> 队列发暂停/播放切换指令
        {
            AudioCmd_t acmd = { .type = CMD_TOGGLE_PLAY, .param = 0 };
            xQueueSend(xAudioCmdQueue, &acmd, 0);
        }

        if (enc_step != 0)										// 主页拧旋钮 -> 步进 ±1 微调音量并限幅 0~30
        {
            int8_t nv = (int8_t)g_SysState.volume + enc_step;
            if (nv < 0) nv = 0; else if (nv > 30) nv = 30;
            g_SysState.volume = (uint8_t)nv;
            cur_vol           = (uint8_t)nv;
        }

        //  主界面从左向右错落滑入缓动 
        home_slide16 = Ease_Toward(home_slide16, 0, 3);				// -128*16 平滑归零
        int16_t hs = home_slide16 >> 4; 											// 当前基础偏移 (-128 ~ 0)

        int16_t s1 = hs;														// 4 行按 1.0 / 1.125 / 1.25 / 1.375 倍拉开距离，产生从上到下的错落进场感；
																										// 当 hs == 0 时，四行偏移严格同时归零对齐
        int16_t s2 = (hs * 9)  / 8;
        int16_t s3 = (hs * 5)  / 4;
        int16_t s4 = (hs * 11) / 8;

        // 第 1 行：动态小喇叭 + 缓动胶囊条（带滑入偏移 s1）
        uint8_t bar_px   = (uint8_t)(bar_px16 >> 4);
        uint8_t disp_vol = (bar_px16 == target_bar16)					// 滑行中按进度条像素反推同步滚动的数字(带四舍五入)，到达终点时直接锁死精确 cur_vol
                           ? cur_vol
                           : (uint8_t)(((int32_t)bar_px16 * 30 + (VOL_BAR_MAX_PX * 8)) / (VOL_BAR_MAX_PX * 16));

        if ((int16_t)bar_px != last_bar_px || (int8_t)disp_vol != last_disp_vol || s1 != last_vol_slide)					// 进度条长度、显示数字、或滑入偏移三者任一变化时重绘第 1 行，否则跳过省 I2C
        {
            OLED_DrawVolumeWidget(1, bar_px, disp_vol, s1);
            last_bar_px    = (int16_t)bar_px;
            last_disp_vol  = (int8_t)disp_vol;
            last_vol_slide = s1;
            idle_ticks     = 0;
        }

        //  第 2 行(特效) & 第 3 行(常驻小人) 
        uint8_t hover_active = (g_SysState.hover_last_tick != 0 &&
                                (now - g_SysState.hover_last_tick) < pdMS_TO_TICKS(1000));
        if (hover_active) idle_ticks = 0;

        if (page == UI_PAGE_POPUP_NFC && (now - nfc_start_tick) >= pdMS_TO_TICKS(1150))
        {
            page = UI_PAGE_HOME;
        }

        int16_t     l2_x1 = 0, l2_x2 = 0, l3_x1 = 0, l3_x2 = 0;
        const char *l2_s1 = NULL, *l2_s2 = NULL;
        const char *l3_s1 = NULL, *l3_s2 = NULL;

        if (page == UI_PAGE_POPUP_NFC)
        {
            uint32_t dt = now - nfc_start_tick;
            if (dt < pdMS_TO_TICKS(450))
            {
                nfc_disc_x16 = Ease_Toward(nfc_disc_x16, 74 * 16, 4);
                l3_x1 = 20;
                l3_x2 = nfc_disc_x16 >> 4;
                l3_s2 = "[O]";
                if      (l3_x2 > 100) l3_s1 = "( o_o )";
                else if (l3_x2 > 84)  l3_s1 = "( o_O )";
                else                  l3_s1 = "( O_O )";
            }
            else if (dt < pdMS_TO_TICKS(650))
            {
                uint8_t idx = (uint8_t)((dt - pdMS_TO_TICKS(450)) / pdMS_TO_TICKS(25));
                if (idx > 7) idx = 7;
                l3_x1 = 20 + recoil_lut[idx];
                l3_s1 = "( >w< )";
            }
            else
            {
                // 第 2 行显示 "第01首" (居中 x=40)；想保留 "#01" 可改回原来的写法
//                track_badge[0] = (char)0xBB; // 第
//                track_badge[1] = '0' + (nfc_song_cache / 10) % 10;
//                track_badge[2] = '0' + (nfc_song_cache % 10);
//                track_badge[3] = (char)0xBC; // 首
//                track_badge[4] = '\0';
                
								if(nfc_song_cache == 1)
								{
									track_badge[0] = 'O';
									track_badge[1] = 'A';
									track_badge[2] = 'O';
									track_badge[3] = 'A';
									track_badge[4] = '\0';
								}
								else if(nfc_song_cache == 2)
								{
									track_badge[0] = (char)0xC3;	// 入
									track_badge[1] = (char)0xC4;	// 阵
									track_badge[2] = (char)0xC5;	// 曲
									track_badge[3] = '\0';
								}
								else if(nfc_song_cache == 3)
								{
									track_badge[0] = (char)0xC6;	// 人
									track_badge[1] = (char)0xC7;	// 生
									track_badge[2] = (char)0xC8;	// 海
									track_badge[3] = (char)0xC8;	// 海
									track_badge[4] = '\0';
								}
								l2_x1 = 40;
                l2_s1 = track_badge;
							
							
                nfc_ok_x16 = Ease_Toward(nfc_ok_x16, 84 * 16, 3);
                l3_x1 = 20;
                l3_s1 = "( ^_^ )";
                l3_x2 = nfc_ok_x16 >> 4;
                l3_s2 = STR_DONE;
            }
        }
        else // UI_PAGE_HOME
        {
            if (g_SysState.is_playing)
            {
                idle_ticks = 0;
                if (g_SysState.bass_energy >= 10) beat_hold = 6;

                if (beat_hold > 0)
                {
                    beat_hold--;
                    l2_x1 = 44 + ((beat_hold & 1) ? 2 : -2);
                    l2_s1 = "* ~ *";
                    l3_x1 = 12 + ((beat_hold & 1) ? 2 : -2);
                    l3_s1 = "~ d( >w< )b ~";
                    pet_x16 = 28 * 16;
                }
                else
                {
                    int16_t target_x = 28 + sway_lut[(anim_tick >> 1) & 0x0F];
                    pet_x16 = Ease_Toward(pet_x16, target_x * 16, 2);
                    l3_x1   = pet_x16 >> 4;

                    if ((anim_tick % 160) < 6)               l3_s1 = "d( -_- )b";
                    else if (((anim_tick >> 4) & 0x03) == 2) l3_s1 = "d( ^w^ )b";
                    else                                     l3_s1 = "d( ^_^ )b";
                }
            }
            else
            {
                if (idle_ticks < 60000) idle_ticks++;

                if (idle_ticks >= 800)
                {
                    int8_t drift = sway_lut[(anim_tick >> 4) & 0x0F] / 2;
                    l3_x1 = 36 + drift;
                    l3_s1 = ((anim_tick / 32) % 2) ? "( -o- )" : "( -_- )";

                    l2_x1 = l3_x1 + 42 + (int16_t)((anim_tick / 8) % 10);
                    l2_s1 = ((anim_tick / 32) % 2) ? "Zz" : "zZz";
                }
                else
                {
                    uint8_t phase    = (uint8_t)(anim_tick % 240);
                    int16_t target_x = 36;
                    if (phase < 6)                          l3_s1 = "( -_- )";
                    else if (phase >= 80 && phase < 115)  { l3_s1 = "( <_< )"; target_x = 18; }
                    else if (phase >= 150 && phase < 185) { l3_s1 = "( >_> )"; target_x = 54; }
                    else                                    l3_s1 = "( o_o )";

                    pet_x16 = Ease_Toward(pet_x16, target_x * 16, 4);
                    l3_x1   = pet_x16 >> 4;
                }
            }

            
        }

        /* 
				 * l2_s1 为 NULL（留白）时直接传坐标 0 而不加 s2，
				 * 避免滑入期间 s2 每帧变化触发空行重复刷新 256 字节零数据
				 */
        OLED_UpdatePxLine(&line2_cache, 2,
                          l2_s1 ? (l2_x1 + s2) : 0, l2_s1,
                          l2_s2 ? (l2_x2 + s2) : 0, l2_s2);
        OLED_UpdatePxLine(&line3_cache, 3,
                          l3_s1 ? (l3_x1 + s3) : 0, l3_s1,
                          l3_s2 ? (l3_x2 + s3) : 0, l3_s2);

        // 第 4 行居中滑入（"Designed by Mei" 宽 120px -> 居中 x=4；）
        int16_t cur_l4_x = 4 + s4;
        if (cur_l4_x != last_l4_x)
        {
            OLED_ShowPair_Px(4, cur_l4_x, "Designed by Mei", 0, NULL);
            last_l4_x = cur_l4_x;
        }

        vTaskDelay(pdMS_TO_TICKS(25)); // 40 FPS 挂起任务 25ms
    }
}

/* 总任务状态机 */

void vTask_AudioCtrl(void *pvParameters)
{
    AudioCmd_t cmd;
    uint8_t last_hw_vol = g_SysState.volume;
    uint8_t led_cnt     = 0;

    // 上电初始化 DFPlayer
    vTaskDelay(pdMS_TO_TICKS(1000));
    DFPlayer_SendCommand(0x09, 0x02);
    vTaskDelay(pdMS_TO_TICKS(500));
    DFPlayer_SendCommand(0x06, last_hw_vol);
    vTaskDelay(pdMS_TO_TICKS(200));

    while (1)
    {
        // 优先响应离散控制事件（50ms 超时兼作硬件音量轮询周期）
        if (xQueueReceive(xAudioCmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdPASS)
        {
            switch (cmd.type)
            {
                case CMD_PLAY_SONG:
                    DFPlayer_SendCommand(0x12, cmd.param);
                    g_SysState.playing_song   = (uint8_t)cmd.param;
                    g_SysState.is_playing     = 1;
                    g_SysState.nfc_event_song = (uint8_t)cmd.param;
                    g_SysState.nfc_event_flag = 1;
                    printf("[AUDIO] Play Track %d\r\n", cmd.param);
                    vTaskDelay(pdMS_TO_TICKS(60));
                    break;

                case CMD_SET_VOLUME:
                    // 上位机调音也统一改目标值，交由下方同步到硬件
                    g_SysState.volume = (uint8_t)cmd.param;
                    break;

                case CMD_TOGGLE_PLAY:
                    if (g_SysState.playing_song > 0)
                    {
                        g_SysState.is_playing = !g_SysState.is_playing;
                        DFPlayer_SendCommand(g_SysState.is_playing ? 0x0D : 0x0E, 0);
                        printf("[AUDIO] %s\r\n", g_SysState.is_playing ? "Resume" : "Pause");
                        vTaskDelay(pdMS_TO_TICKS(60));
                    }
                    break;
								case CMD_SET_EQ:
										DFPlayer_SendCommand(0x07, cmd.param); // 0:Normal 1:Pop 2:Rock 3:Jazz 4:Classic 5:Bass
										vTaskDelay(pdMS_TO_TICKS(60));
										break;
            }
        }
        else
        {
            // 50ms × 10 = 500ms 闪一次心跳灯
            if (++led_cnt >= 10)
            {
                led_cnt = 0;
                LED_Turn();
            }
        }

        // 硬件音量同步：永远只发当前最新值，彻底无积压
        uint8_t target_vol = g_SysState.volume;
        if (target_vol != last_hw_vol)
        {
            DFPlayer_SendCommand(0x06, target_vol);
            last_hw_vol = target_vol;
            vTaskDelay(pdMS_TO_TICKS(60));
        }
    }
}

/* 串口任务 */

extern volatile uint8_t  g_host_rx_buf[];
extern volatile uint16_t g_host_rx_len;
extern volatile uint8_t g_host_rx_busy;

// CRC16-Modbus
static uint16_t Host_CalcCRC16(uint8_t *buf, uint16_t len)
{
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++) 
		{
        crc ^= buf[i];
        for (uint8_t j = 0; j < 8; j++) 
				{
            crc = (crc & 0x0001) ? ((crc >> 1) ^ 0xA001) : (crc >> 1);
        }
    }
    return crc;
}

void vTask_HostCmd(void *pvParameters)
{
    while (1)
    {
        // 平时死等中断唤醒，不占任何 CPU
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        uint16_t total_len = g_host_rx_len;
        uint8_t  addr      = g_host_rx_buf[2];
        uint8_t  cmd       = g_host_rx_buf[3];
        uint16_t len       = g_host_rx_buf[4] | ((uint16_t)g_host_rx_buf[5] << 8);
        uint8_t *data      = (uint8_t *)&g_host_rx_buf[6];

        // 校验地址、帧尾与 CRC16
        uint8_t frame_ok = 1;
        if (addr != HOST_DEV_ADDR) frame_ok = 0;
        if (g_host_rx_buf[total_len - 2] != 0x0D || g_host_rx_buf[total_len - 1] != 0x0A) frame_ok = 0;

        if (frame_ok) 
				{
            uint16_t recv_crc = g_host_rx_buf[total_len - 4] | ((uint16_t)g_host_rx_buf[total_len - 3] << 8);
            if (Host_CalcCRC16((uint8_t *)&g_host_rx_buf[2], len + 4) != recv_crc) 
						{
                frame_ok = 0;
            }
        }

        // 校验通过，按功能码分发处理
        if (frame_ok)
        {
            switch (cmd)
            {
                case 0x01: // 上位机发起 IAP 升级 -> 写 BKP 标志并软复位进 Bootloader
								{
										printf("[HOST] Enter Bootloader...\r\n");
										vTaskDelay(pdMS_TO_TICKS(20)); // 等串口日志发完

										// 开启 PWR 和 BKP 外设时钟，允许访问后备寄存器
										RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
										PWR_BackupAccessCmd(ENABLE);

										// 写入约定的升级魔数（软复位期间数据保持不丢失）
										BKP_WriteBackupRegister(BKP_DR1, 0x5AA5);

										// 关中断并执行软件复位
										taskENTER_CRITICAL();
										NVIC_SystemReset();
										break;
								}

                case 0x10: // 扩展指令示例：上位机点歌 (Data[0] = 曲目号)
                    if (len >= 1) 
										{
                        AudioCmd_t acmd = { .type = CMD_PLAY_SONG, .param = data[0] };
                        xQueueSend(xAudioCmdQueue, &acmd, 0);
                    }
                    break;

                case 0x11: // 扩展指令示例：上位机调音量 (Data[0] = 0~30)
                    if (len >= 1 && data[0] <= 30) 
										{
                        AudioCmd_t acmd = { .type = CMD_SET_VOLUME, .param = data[0] };
                        xQueueSend(xAudioCmdQueue, &acmd, 0);
                    }
                    break;

                case 0x12: // 扩展指令示例：播放/暂停切换
                {
                    AudioCmd_t acmd = { .type = CMD_TOGGLE_PLAY, .param = 0 };
                    xQueueSend(xAudioCmdQueue, &acmd, 0);
                    break;
                }

                case 0x13: // 扩展指令示例：切换点阵屏模式 (0=柱状图, 1=息屏)
                    if (len >= 1 && data[0] <= 1) 
										{
                        g_MatrixMode = (MatrixMode_t)data[0];
                    }
                    break;

                default:
                    break;
            }
        }

        // 处理完毕，解锁接收缓冲区，允许中断接收下一帧
        g_host_rx_busy = 0;
    }
}
