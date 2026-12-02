#ifndef __CHAT_MANAGER_H__
#define __CHAT_MANAGER_H__

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 语音对讲（AI 对话）管理器：按住说话 → 云端 ASR → LLM → TTS 播报。
 *
 * 线程模型：内部 worker 线程独占 voice_chat / ACAP / AO，UI 线程只通过
 * chat_manager_* 接口下发命令、通过 chat_manager_snapshot() 读取最新状态，
 * 任何 LVGL 操作都留在 UI 线程内完成。 */

typedef enum {
    CHAT_MANAGER_IDLE = 0, /* 空闲 */
    CHAT_MANAGER_RECORDING, /* 录音中 */
    CHAT_MANAGER_THINKING, /* 已发送，等待/接收 ASR、LLM */
    CHAT_MANAGER_SPEAKING, /* 正在播报回复 */
    CHAT_MANAGER_ERROR, /* 出错，等待下次开始 */
} chat_manager_state_t;

#define CHAT_MANAGER_TEXT_MAX 2048

typedef struct {
    chat_manager_state_t state;
    char asr_text[CHAT_MANAGER_TEXT_MAX]; /* 用户问题（ASR 累积） */
    char llm_text[CHAT_MANAGER_TEXT_MAX]; /* 助手回复（流式累积） */
    char error_text[128]; /* 错误提示，state==ERROR 时有效 */
    int voice_index; /* 当前音色索引 */
} chat_manager_snapshot_t;

/* 初始化/销毁管理器（创建、回收 worker 线程）。 */
int chat_manager_init(void);
void chat_manager_deinit(void);

/* 进入/离开对话页：预建云端连接 / 释放连接。 */
void chat_manager_warmup(void);
void chat_manager_release(void);

/* 按住说话：按下开始录音，松开发送并等待回复。
 * 返回 0 表示命令已受理，非 0 表示当前状态不允许。 */
int chat_manager_start_record(void);
int chat_manager_stop_record(void);

/* 打断当前的等待/播报，回到空闲。 */
void chat_manager_interrupt(void);

/* 音色切换（仅空闲时真正重建连接）：0=女声，1=男声。 */
int chat_manager_set_voice(int index);
int chat_manager_voice_count(void);
const char* chat_manager_voice_label(int index);

/* 读取最新状态快照（线程安全）。 */
void chat_manager_snapshot(chat_manager_snapshot_t* out);

#ifdef __cplusplus
}
#endif

#endif /* __CHAT_MANAGER_H__ */
