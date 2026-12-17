#include "APP.h"
typedef void (*pFunction)(void);
extern volatile  uint8_t  g_in_upgrade;
extern volatile uint32_t g_sys_tick;
volatile uint16_t g_total_pkgs = 1;     // 固件总包数（防止除以 0，初值给 1）
volatile uint16_t g_done_pkgs  = 0;     // 已写入包数
uint32_t g_anim_tick           = 0;     // 动画刷新时间戳
uint8_t  g_anim_frame          = 0;     // 动画帧计数器
void SysTick_Init_1ms(void)
{
    SysTick_Config(SystemCoreClock / 1000); // 72MHz / 1000 = 1ms 中断
}

uint16_t Calc_CRC16(const uint8_t *buf, uint16_t len)
{
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++) 
		{
        crc ^= buf[i];
        for (uint8_t j = 0; j < 8; j++) 
				{
            if (crc & 0x0001) crc = (crc >> 1) ^ 0xA001;
            else              crc >>= 1;
        }
    }
    return crc;
}

void Boot_SendAck(uint8_t cmd, uint8_t status)
{
    uint8_t tx_buf[11];
    tx_buf[0]  = FRAME_HEAD_0;
    tx_buf[1]  = FRAME_HEAD_1;
    tx_buf[2]  = DEV_ADDR;
    tx_buf[3]  = cmd | 0x80;    // 应答功能码：最高位置 1
    tx_buf[4]  = 0x01;          // Len = 1
    tx_buf[5]  = 0x00;
    tx_buf[6]  = status;        // 0x00=成功, 0x01=CRC错, 0x02=Flash错/越界

    uint16_t crc = Calc_CRC16(&tx_buf[2], 5);
    tx_buf[7]  = (uint8_t)(crc & 0xFF);
    tx_buf[8]  = (uint8_t)(crc >> 8);
    tx_buf[9]  = FRAME_TAIL_0;
    tx_buf[10] = FRAME_TAIL_1;

    for (uint8_t i = 0; i < 11; i++) 
		{
        USART_SendData(USART1, tx_buf[i]);
        while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET);
    }
}

/*  安全跳转 App */
void Boot_JumpToApp(uint32_t app_addr)
{
    uint32_t stack_top = *(__IO uint32_t *)app_addr;
    uint32_t reset_vec = *(__IO uint32_t *)(app_addr + 4);

    // 检查 App 栈顶是否落在 STM32F103 的 SRAM 范围内 (0x20000000 ~ 0x20005000)
    if ((stack_top & 0x2FFE0000) == 0x20000000)
    {
        __disable_irq();

        // 彻底清理 Bootloader 开启的外设与中断
        USART_ITConfig(USART1, USART_IT_RXNE, DISABLE);
        USART_Cmd(USART1, DISABLE);
        NVIC_DisableIRQ(USART1_IRQn);

        SysTick->CTRL = 0;
        SysTick->LOAD = 0;
        SysTick->VAL  = 0;

        // 切换主堆栈指针并跳转
        __set_MSP(stack_top);
        pFunction JumpToApp = (pFunction)reset_vec;
        JumpToApp();
    }
}

/* 协议帧解析与 Flash 操作 */
void Boot_ProcessFrame(uint8_t *buf, uint16_t total_len)
{
    uint8_t  addr = buf[2];
    uint8_t  cmd  = buf[3];
    uint16_t len  = buf[4] | ((uint16_t)buf[5] << 8);

    // 校验地址与帧尾
    if (addr != DEV_ADDR) return;
    if (buf[total_len - 2] != FRAME_TAIL_0 || buf[total_len - 1] != FRAME_TAIL_1) return;

    // 校验 CRC16（范围：Addr ~ Data 末尾，共 len + 4 字节）
    uint16_t recv_crc = buf[total_len - 4] | ((uint16_t)buf[total_len - 3] << 8);
    if (Calc_CRC16(&buf[2], len + 4) != recv_crc) 
		{
        Boot_SendAck(cmd, 0x01); // CRC 错误
        return;
    }

    uint8_t *data = &buf[6];

    switch (cmd)
    {
        case 0x01: // 开始升级：擦除 App 区 Flash
        {
            if (len < 4) { Boot_SendAck(cmd, 0x02); return; }
            uint32_t fw_size = data[0] | ((uint32_t)data[1] << 8) |
                               ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
            if (fw_size == 0 || fw_size > APP_MAX_SIZE) 
						{
                Boot_SendAck(cmd, 0x02); // 固件超 48KB 限制
                return;
            }
						
						g_total_pkgs = (fw_size + PACKET_SIZE - 1) / PACKET_SIZE;
						g_done_pkgs  = 0;
						
            g_in_upgrade = 1; // 锁定升级模式，不再超时跳转
						UI_ShowEraseState(fw_size);
            uint32_t pages = (fw_size + FLASH_PAGE_SIZE - 1) / FLASH_PAGE_SIZE;

            FLASH_Unlock();
            FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
            for (uint32_t i = 0; i < pages; i++) 
						{
                if (FLASH_ErasePage(APP_START_ADDR + i * FLASH_PAGE_SIZE) != FLASH_COMPLETE) 
								{
                    FLASH_Lock();
                    Boot_SendAck(cmd, 0x02);
                    return;
                }
            }
            FLASH_Lock();
            Boot_SendAck(cmd, 0x00);
            break;
        }

        case 0x02: // 写入固件数据包（前 2 字节为包序号）
        {
            if (len < 3) { Boot_SendAck(cmd, 0x02); return; }
            uint16_t pkg_idx = data[0] | ((uint16_t)data[1] << 8);
            uint8_t *fw_data = &data[2];
            uint16_t fw_len  = len - 2;
            uint32_t write_addr = APP_START_ADDR + (uint32_t)pkg_idx * PACKET_SIZE;

            if ((write_addr + fw_len) > (APP_START_ADDR + APP_MAX_SIZE)) 
						{
                Boot_SendAck(cmd, 0x02);
                return;
            }

            FLASH_Unlock();
            FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
            for (uint16_t i = 0; i < fw_len; i += 2) 
						{
                // 处理最后一包可能是奇数个字节的情况，高字节补 0xFF
                uint8_t low  = fw_data[i];
                uint8_t high = (i + 1 < fw_len) ? fw_data[i + 1] : 0xFF;
                uint16_t half_word = low | ((uint16_t)high << 8);

                if (FLASH_ProgramHalfWord(write_addr + i, half_word) != FLASH_COMPLETE) 
								{
                    FLASH_Lock();
                    Boot_SendAck(cmd, 0x02);
                    return;
                }
            }
            FLASH_Lock();
						g_done_pkgs = pkg_idx + 1;
            Boot_SendAck(cmd, 0x00);
            break;
        }

        case 0x03: // 升级完成，回复 ACK 后跳转
            Boot_SendAck(cmd, 0x00);
            Boot_JumpToApp(APP_START_ADDR);
            break;

        default:
            break;
    }
}

// 压缩 16x16 坐标为 1 字节，省 Flash
#define PT(x, y)        ((((x) & 0x0F) << 4) | ((y) & 0x0F))

// 莫比乌斯环一笔画轨迹（共 58 点：外环 40 点 + 内部扭转主副弧 18 点）
static const uint8_t MOBIUS_PATH[] = {
    // 外环顺时针一笔画 (40 点)
    PT(6,15), PT(7,15), PT(8,15), PT(9,15), PT(10,14), PT(11,14), PT(12,13), PT(13,12),
    PT(14,11), PT(14,10), PT(15,9), PT(15,8), PT(15,7), PT(15,6), PT(14,5), PT(14,4),
    PT(13,3), PT(12,2), PT(11,1), PT(10,1), PT(9,0), PT(8,0), PT(7,0), PT(6,0),
    PT(5,1), PT(4,1), PT(3,2), PT(2,3), PT(1,4), PT(1,5), PT(0,6), PT(0,7),
    PT(0,8), PT(0,9), PT(1,10), PT(1,11), PT(2,12), PT(3,13), PT(4,14), PT(5,14),
    //  内部斜向扭转主弧 (10 点)
    PT(4,13), PT(5,12), PT(6,11), PT(7,10), PT(8,9), PT(9,8), PT(10,7), PT(11,6),
    PT(12,5), PT(13,4),
    // 内部交叉立体副弧 (8 点)
    PT(3,4), PT(4,5), PT(5,6), PT(6,7), PT(9,8), PT(10,9), PT(11,10), PT(12,11)
};
#define MOBIUS_LEN      (sizeof(MOBIUS_PATH))
typedef struct 
{
    uint16_t    time_ms; // 触发时间点 (0 ~ 5000ms)
    const char *line1;   // 第 1 行 (固定 16 字符)
    const char *line2;   // 第 2 行 (固定 16 字符)
} OledKeyFrame_t;

// 5000ms 俏皮分镜：打呼噜 -> 惊醒 -> 左右张望 -> 快速双连眨眼 -> 歪头眨眼
static const OledKeyFrame_t BOOT_OLED_SCRIPT[] = {
    {    0, "          z     ", "    ( -_- )     " }, // 睡着
    {  350, "           zZ   ", "    ( -o- )     " }, // 打个小呼噜
    {  700, "            Zz  ", "    ( -_- )     " }, // 呼噜漂走
    { 1050, "       !        ", "    ( O_O )     " }, // 突然惊醒
    { 1300, "                ", "    ( >_< )     " }, // 揉眼挤眉
    { 1500, "                ", "    ( o_o )     " }, // 清醒回中
    { 1850, "                ", "  ( <_< )       " }, // 往左挪两格偷看
    { 2250, "                ", "    ( o_o )     " }, // 回到中间
    { 2500, "                ", "       ( >_> )  " }, // 往右挪两格偷看
    { 2900, "                ", "    ( o_o )     " }, // 回到中间
    { 3200, "                ", "    ( -_- )     " }, // 快速双连眨眼-闭1 (120ms)
    { 3320, "                ", "    ( o_o )     " }, // 快速双连眨眼-开1
    { 3440, "                ", "    ( -_- )     " }, // 快速双连眨眼-闭2 (120ms)
    { 3560, "                ", "    ( ^_^ )     " }, // 开心笑起来
    { 4050, "                ", "    ( ^w^ )     " }, // 得意微晃
    { 4450, "                ", "    ( ^_~ )     " }  // 结尾俏皮单眼眨
};
#define BOOT_SCRIPT_LEN  (sizeof(BOOT_OLED_SCRIPT) / sizeof(BOOT_OLED_SCRIPT[0]))

static uint8_t g_oled_step     = 0;
static uint8_t g_oled_upg_init = 0;
static int8_t  g_last_pct      = -1; // 记录上次百分比，没变就不刷 OLED 省总线

void UI_ResetBootAnim(void)
{
    g_anim_tick = 0;
    g_oled_step = 0;
}

void UI_PlayBootAnim(void)
{
    uint32_t t = g_sys_tick;

    if (g_oled_step == 0) 
		{
       OLED_Clear();
       OLED_ShowChinese(1, 2, 8);   // 灵
			 OLED_ShowChinese(1, 4, 9);   // 动
			 OLED_ShowChinese(1, 6, 10);  // 音
			 OLED_ShowChinese(1, 8, 11);  // 乐
			 OLED_ShowChinese(1, 10, 12); // 播
		   OLED_ShowChinese(1, 12, 13); // 放
			 OLED_ShowChinese(1, 14, 14); // 器
			 
    }
    if (g_oled_step < BOOT_SCRIPT_LEN && t >= BOOT_OLED_SCRIPT[g_oled_step].time_ms) 
		{
        OLED_ShowString(3, 1, (char *)BOOT_OLED_SCRIPT[g_oled_step].line1);
        OLED_ShowString(4, 1, (char *)BOOT_OLED_SCRIPT[g_oled_step].line2);
        g_oled_step++;
    }

    // 点阵屏 40 FPS 莫比乌斯环动画 
    if (t - g_anim_tick < 25) return; // 每 25ms 刷新一帧 (40 FPS)
    g_anim_tick = t;

    MAX7219_ClearCanvas();

    if (t < 500)
    {
        // 、0~500ms：中央小火花 × 展开
        MAX7219_SetBrightness(2);
        MAX7219_DrawPixel(15, 7, 1); MAX7219_DrawPixel(16, 8, 1);
        MAX7219_DrawPixel(15, 8, 1); MAX7219_DrawPixel(16, 7, 1);
        if (t > 220) 
				{
            MAX7219_DrawPixel(14, 6, 1); MAX7219_DrawPixel(17, 9, 1);
            MAX7219_DrawPixel(14, 9, 1); MAX7219_DrawPixel(17, 6, 1);
        }
    }
    else if (t < 2500)
    {
        // 500~2500ms：莫比乌斯环 2 秒丝滑一笔画生长
        MAX7219_SetBrightness(3);
        uint8_t draw_cnt = (uint8_t)((t - 500) * MOBIUS_LEN / 2000);
        if (draw_cnt > MOBIUS_LEN) draw_cnt = MOBIUS_LEN;

        for (uint8_t i = 0; i < draw_cnt; i++) 
				{
            uint8_t x = 8 + (MOBIUS_PATH[i] >> 4);
            uint8_t y = MOBIUS_PATH[i] & 0x0F;
            MAX7219_DrawPixel(x, y, 1);
        }
    }
    else
    {
        // 2500~5000ms：完整莫比乌斯环定格 + 两轮对称流光光翼 + 平滑呼吸
        for (uint8_t i = 0; i < MOBIUS_LEN; i++) {
            uint8_t x = 8 + (MOBIUS_PATH[i] >> 4);
            uint8_t y = MOBIUS_PATH[i] & 0x0F;
            MAX7219_DrawPixel(x, y, 1);
        }

        // 每 1250ms 触发一轮两侧光翼扩散 (分别在 2500ms 和 3750ms 触发)
        uint32_t wing_t = (t - 2500) % 1250;
        uint8_t  wing   = (uint8_t)(wing_t / 75);
        if (wing < 7) {
            for (int8_t k = 0; k < 2; k++) 
						{
                int8_t lx = 6 - wing + k;
                int8_t rx = 25 + wing - k;
                if (lx >= 0 && lx <= 6)  { MAX7219_DrawPixel(lx, 7, 1); MAX7219_DrawPixel(lx, 8, 1); }
                if (rx >= 25 && rx <= 31){ MAX7219_DrawPixel(rx, 7, 1); MAX7219_DrawPixel(rx, 8, 1); }
            }
        }

        // 平滑三角波亮度呼吸：1 -> 2 -> 3 -> 2 循环，无跳变感
        static const uint8_t breath_lut[4] = {1, 2, 3, 2};
        uint8_t idx = (uint8_t)(((t - 2500) / 220) % 4);
        MAX7219_SetBrightness(breath_lut[idx]);
    }

    MAX7219_Refresh();
}

void UI_ShowEraseState(uint32_t fw_size)
{
    g_total_pkgs    = (uint16_t)((fw_size + PACKET_SIZE - 1) / PACKET_SIZE);
    g_done_pkgs     = 0;
    g_oled_upg_init = 0;
    g_last_pct      = -1;

    MAX7219_SetBrightness(1);
    MAX7219_ClearCanvas();
    MAX7219_Refresh();

    OLED_Clear();
    OLED_ShowChinese(1, 3, 0); // 正
		OLED_ShowChinese(1, 5, 1); // 在
		OLED_ShowChinese(1, 7, 2); // 擦
		OLED_ShowChinese(1, 9, 3); // 除
		OLED_ShowString(1, 11, "...   ");
    OLED_ShowString(2, 1, "    ( @_@ )     ");
    // 第 3 行故意留白，画面清爽不拥挤
    OLED_ShowString(4, 1, " Designed by Mei");
}

/*升级中动画（点阵进度条 + OLED 吃包表情） */
void UI_PlayUpgradeAnim(void)
{
    // 每 40ms 刷新一次点阵屏 (25 FPS)，让粒子飞行和流动条纹非常丝滑
    if (g_sys_tick - g_anim_tick < 40) return;
    g_anim_tick = g_sys_tick;
    g_anim_frame++;

    // 首次进入升级界面：初始化固定行
    // 首次进入升级阶段：清屏并画好底行（第 3 行保持空白）
    if (!g_oled_upg_init) {
        MAX7219_SetBrightness(2);
        OLED_Clear();
        OLED_ShowString(4, 1, " Designed by Mei");
        g_oled_upg_init = 1;
        g_last_pct      = -1;
    }

    uint8_t pct = (uint8_t)((uint32_t)g_done_pkgs * 100 / g_total_pkgs);
    if (pct > 100) pct = 100;

    // 点阵屏：能量胶囊 + 流动条纹 + 吸收粒子 
    MAX7219_ClearCanvas();

    // 绘制圆角胶囊外框 (x: 1~30, y: 3~12)
    for (int8_t x = 2; x <= 29; x++) 
		{
        MAX7219_DrawPixel(x, 3, 1);
        MAX7219_DrawPixel(x, 12, 1);
    }
    for (int8_t y = 4; y <= 11; y++) 
		{
        MAX7219_DrawPixel(1, y, 1);
        MAX7219_DrawPixel(30, y, 1);
    }

    // 内部进度填充区 (x: 3~28 共 26 列, y: 5~10 共 6 行)
    uint8_t fill_w = (uint8_t)((uint32_t)pct * 26 / 100);
    for (uint8_t i = 0; i < fill_w; i++) 
		{
        int8_t x = 3 + i;
        for (int8_t y = 5; y <= 10; y++) 
				{
            // 100% 时全亮，升级中用斜向流动条纹营造“能量灌注”感
            if (pct >= 100 || ((x + y - (g_anim_frame / 2)) & 0x03) != 0) {
                MAX7219_DrawPixel(x, y, 1);
            }
        }
    }

    // 右侧空白区：数据包粒子从右向左飞入进度条前沿并被吸收
    if (fill_w < 25) 
		{
        uint8_t gap = 26 - fill_w;                         // 剩余空白宽度
        int8_t  px  = 28 - (int8_t)((g_anim_frame / 2) % gap);   // 粒子 X 坐标从 28 飞向 3+fill_w
        if (px > (3 + fill_w)) {
            // 画一个 2x2 的小方块代表飞来的数据包
            MAX7219_DrawPixel(px,     7, 1);
            MAX7219_DrawPixel(px,     8, 1);
            MAX7219_DrawPixel(px - 1, 7, 1);
            MAX7219_DrawPixel(px - 1, 8, 1);
        }
    }

    MAX7219_Refresh();

    // OLED 吃豆动画 (每 120ms 切一帧) 
    if (g_anim_frame % 3 == 0) {
        // 仅在百分比变化时刷新，防止频繁占软件 I2C
        if ((int8_t)pct != g_last_pct) 
				{
					g_last_pct = (int8_t)pct;
					if (pct >= 95) 
					{
							OLED_ShowChinese(1, 2, 4); // 升
							OLED_ShowChinese(1, 4, 5); // 级
							OLED_ShowChinese(1, 6, 6); // 完
							OLED_ShowChinese(1, 8, 7); // 成
							OLED_ShowString(1, 10, " 100% ");
							OLED_ShowString(4, 1, " Designed by Mei");
					} 
					else 
					{
							OLED_ShowChinese(1, 2, 0); // 正
							OLED_ShowChinese(1, 4, 1); // 在
							OLED_ShowChinese(1, 6, 4); // 升
							OLED_ShowChinese(1, 8, 5); // 级
							char pct_str[7] = "    % ";
							pct_str[1] = ' ';
							pct_str[2] = (pct >= 10) ? ('0' + (pct / 10) % 10) : ' ';
							pct_str[3] = '0' + (pct % 10);
							OLED_ShowString(1, 10, pct_str);
							OLED_ShowString(4, 1, " Designed by Mei");
					}
			}

        if (pct >= 95) 
				{
            OLED_ShowString(2, 1, "    ( ^_~ )     ");
						OLED_ShowString(4, 1, " Designed by Mei");
        } 
				else 
				{
            static const char *eat_frames[6] = {
                "   ( o_o )    . ",  // 小点出现
                "   ( o_o )  .   ",  // 平滑靠近
                "   ( o_O ) .    ",  // 盯住准备吃
                "   ( >O< ).     ",  // 一口咬住
                "   ( ^w^ )      ",  // 开心咀嚼
                "   ( ^_^ )      "   // 满足微笑
            };
            OLED_ShowString(2, 1, (char *)eat_frames[(g_anim_frame / 3) % 6]);
						OLED_ShowString(4, 1, " Designed by Mei");
        }
    }
}
