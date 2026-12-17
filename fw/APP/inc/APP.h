#ifndef __APP_H
#define __APP_H

#include "main.h"

void vTask_NFC(void *pvParameters);
void DFPlayer_SendCommand(uint8_t cmd, uint16_t param);
void vTask_AudioVis(void *pvParameters);
void vTask_AudioCtrl(void *pvParameters);
void vTask_Hover(void *pvParameters);
void vTask_OLED_UI(void *pvParameters);
void vTask_HostCmd(void *pvParameters);

// 定义发送给音频总管的指令类型
typedef enum 
{
    CMD_PLAY_SONG = 0,   // 切歌播放，param = 曲目号 (1, 2, 3...)
    CMD_SET_VOLUME,      // 设置音量，param = 0~30
    CMD_TOGGLE_PLAY,     // 播放/暂停切换，param 不用
		CMD_SET_EQ					 // 设置音效
} AudioCmdType_t;

// 点阵屏显示模式
typedef enum {
    MATRIX_MODE_BAR = 0,    // 经典柱状图
    MATRIX_MODE_MIRROR,     // 中心对称声波
    MATRIX_MODE_OFF         // 点阵息屏
} MatrixMode_t;

typedef struct 
{
    AudioCmdType_t type;
    uint16_t       param;
} AudioCmd_t;



// 全局共享状态（由 AudioCtrl 统一修改，OLED 只读）
typedef struct {
    volatile uint8_t  playing_song;
    volatile uint8_t  volume;
    volatile uint8_t  is_playing;
    volatile uint8_t  bass_energy;
    volatile uint16_t hover_dist;
    volatile uint32_t hover_last_tick;
    volatile uint8_t  nfc_event_flag;
    volatile uint8_t  nfc_event_song;
    volatile uint8_t  hover_locked;
    volatile uint8_t  hover_enable;     // 1=开启手势调音, 0=关闭防误触
    volatile uint8_t  matrix_bright;    // 点阵亮度档位 1~5
    volatile uint8_t  eq_mode;          // DFPlayer EQ: 0~5
    volatile uint8_t  fft_sens;         // FFT 灵敏度: 0=Low, 1=Mid, 2=High
} SystemState_t;

// ==================== 67 字索引宏 ====================
#define HZ_DIAN   "\x80" // 点
#define HZ_ZHEN   "\x81" // 阵
#define HZ_MO     "\x82" // 模
#define HZ_SHI    "\x83" // 式
#define HZ_LIANG  "\x84" // 亮
#define HZ_DU     "\x85" // 度
#define HZ_SHOU   "\x86" // 手
#define HZ_SHI2   "\x87" // 势
#define HZ_TIAO   "\x88" // 调
#define HZ_YIN    "\x89" // 音
#define HZ_XIAO   "\x8A" // 效
#define HZ_LV     "\x8B" // 律
#define HZ_DONG   "\x8C" // 动
#define HZ_LING   "\x8D" // 灵
#define HZ_MIN    "\x8E" // 敏
#define HZ_GU     "\x8F" // 固
#define HZ_JIAN   "\x90" // 件
#define HZ_SHENG  "\x91" // 升
#define HZ_JI     "\x92" // 级
#define HZ_FAN    "\x93" // 返
#define HZ_HUI    "\x94" // 回
#define HZ_ZHU    "\x95" // 主
#define HZ_YE     "\x96" // 页
#define HZ_ZHU2   "\x97" // 柱
#define HZ_ZHUANG "\x98" // 状
#define HZ_DUI    "\x99" // 对
#define HZ_CHENG  "\x9A" // 称
#define HZ_GUAN   "\x9B" // 关
#define HZ_BI     "\x9C" // 闭
#define HZ_DANG   "\x9D" // 档
#define HZ_KAI    "\x9E" // 开
#define HZ_QI     "\x9F" // 启
#define HZ_BIAO   "\xA0" // 标
#define HZ_ZHUN   "\xA1" // 准
#define HZ_LIU    "\xA2" // 流
#define HZ_XING   "\xA3" // 行
#define HZ_YAO    "\xA4" // 摇
#define HZ_GUN    "\xA5" // 滚
#define HZ_JUE    "\xA6" // 爵
#define HZ_SHI3   "\xA7" // 士
#define HZ_GU2    "\xA8" // 古
#define HZ_DIAN2  "\xA9" // 典
#define HZ_ZHONG  "\xAA" // 重
#define HZ_DI     "\xAB" // 低
#define HZ_JIAO   "\xAC" // 较
#define HZ_SHI4   "\xAD" // 适
#define HZ_ZHONG2 "\xAE" // 中
#define HZ_GAO    "\xAF" // 高
#define HZ_JIN    "\xB0" // 进
#define HZ_RU     "\xB1" // 入
#define HZ_QUE    "\xB2" // 确
#define HZ_REN    "\xB3" // 认
#define HZ_QU     "\xB4" // 取
#define HZ_XIAO2  "\xB5" // 消
#define HZ_ZHENG  "\xB6" // 正
#define HZ_ZAI    "\xB7" // 在
#define HZ_YI     "\xB8" // 已
#define HZ_SUO    "\xB9" // 锁
#define HZ_DING   "\xBA" // 定
#define HZ_DI2    "\xBB" // 第
#define HZ_SHOU2  "\xBC" // 首
#define HZ_WAN    "\xBD" // 完
#define HZ_CHENG2 "\xBE" // 成
#define HZ_XUAN   "\xBF" // 悬
#define HZ_FU     "\xC0" // 浮
#define HZ_CHANG  "\xC1" // 唱
#define HZ_JI2    "\xC2" // 机
#define HZ_RU2    "\xC3" // 入
#define HZ_ZHEN2  "\xC4" // 阵
#define HZ_QV     "\xC5" // 曲
#define HZ_REN2   "\xC6" // 人
#define HZ_SHENG2 "\xC7" // 生
#define HZ_HAI    "\xC8" // 海

// 界面常用中文短语
#define STR_FOOTER      HZ_LV HZ_DONG HZ_DIAN HZ_CHANG HZ_JI2 // 律动点唱机 (112px)
#define STR_ENTER_BOOT  HZ_ZHENG HZ_ZAI HZ_JIN HZ_RU HZ_SHENG HZ_JI "..."   // 正在进入升级... (120px)
#define STR_LOCKED      HZ_YI HZ_SUO HZ_DING                                // 已锁定 (48px)
#define STR_DONE        HZ_WAN HZ_CHENG2                                    // 完成 (32px)
#define STR_0           "OAOA"
#define STR_1						HZ_RU2 HZ_ZHEN2 HZ_QV
#define STR_2           HZ_REN2 HZ_SHENG2 HZ_HAI HZ_HAI

#endif
