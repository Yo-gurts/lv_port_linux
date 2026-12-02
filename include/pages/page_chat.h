#ifndef __PAGE_CHAT_H__
#define __PAGE_CHAT_H__

#include "core/chat_manager.h"
#include "core/page_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_obj_t* container; /* 页面容器 */
    lv_obj_t* back_btn; /* 返回按钮 */
    lv_obj_t* msg_container; /* 消息列表容器 */
    lv_obj_t* user_row; /* 用户消息行（右对齐） */
    lv_obj_t* user_label; /* 用户消息文字（ASR） */
    lv_obj_t* ai_row; /* 助手消息行（左对齐） */
    lv_obj_t* ai_label; /* 助手消息文字（LLM） */
    lv_obj_t* status_label; /* 状态提示 */
    lv_timer_t* poll_timer; /* 状态轮询定时器 */
    lv_obj_t* bottom_bar; /* 底部工具栏 */
    lv_obj_t* voice_btn; /* 按住说话按钮 */
    lv_obj_t* voice_label; /* 按住说话文字 */
    lv_obj_t* voice_icon; /* 按住说话图标 */
    lv_obj_t* timbre_btn; /* 音色按钮 */
    lv_obj_t* timbre_icon; /* 音色图标 */
    int voice_index; /* 当前音色 */
    chat_manager_state_t shown_state; /* 已显示的状态 */
    char shown_asr[CHAT_MANAGER_TEXT_MAX];
    char shown_llm[CHAT_MANAGER_TEXT_MAX];
    char shown_status[160];
} page_chat_data_t;

void page_chat_create(void);
void page_chat_destroy(void);
void page_chat_show(void);
void page_chat_hide(void);
void page_chat_update(void);

#ifdef __cplusplus
}
#endif

#endif /* __PAGE_CHAT_H__ */
