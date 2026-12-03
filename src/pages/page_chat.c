// #############################################################################
// ! #region 1. 头文件与宏定义
// #############################################################################

#include "pages/page_chat.h"
#include "config.h"
#include "core/chat_manager.h"
#include "core/font_manager.h"
#include "core/key_manager.h"
#include "core/page_manager.h"
#include "core/style_manager.h"
#include "mlog.h"
#include "ui/gesture_back.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* 布局常量 */
#define BOTTOM_BAR_HEIGHT 70
#define CHAT_POLL_PERIOD_MS 100
#define CHAT_BUBBLE_WIDTH_PCT 78
#define CHAT_BUBBLE_PAD 10

// #endregion
// #############################################################################
// ! #region 2. 数据结构定义 (见 page_chat.h)
// #############################################################################

// #endregion
// #############################################################################
// ! #region 3. 全局变量 & 函数声明
// #############################################################################

static lv_style_t s_user_bubble_style;
static lv_style_t s_ai_bubble_style;
static bool s_bubble_styles_inited = false;

static void chat_poll_timer_cb(lv_timer_t* timer);

// #endregion
// #############################################################################
// ! #region 4. 内部工具函数（注意用static修饰）
// #############################################################################

static void chat_bubble_styles_init(void)
{
    if (s_bubble_styles_inited) {
        return;
    }

    lv_style_init(&s_user_bubble_style);
    lv_style_set_bg_opa(&s_user_bubble_style, LV_OPA_COVER);
    lv_style_set_bg_color(&s_user_bubble_style, lv_color_hex(0x3A6EA5));
    lv_style_set_radius(&s_user_bubble_style, 14);
    lv_style_set_border_width(&s_user_bubble_style, 0);
    lv_style_set_pad_all(&s_user_bubble_style, CHAT_BUBBLE_PAD);

    lv_style_init(&s_ai_bubble_style);
    lv_style_set_bg_opa(&s_ai_bubble_style, LV_OPA_COVER);
    lv_style_set_bg_color(&s_ai_bubble_style, lv_color_hex(0x2B2B2B));
    lv_style_set_radius(&s_ai_bubble_style, 14);
    lv_style_set_border_width(&s_ai_bubble_style, 0);
    lv_style_set_pad_all(&s_ai_bubble_style, CHAT_BUBBLE_PAD);

    s_bubble_styles_inited = true;
}

/* 气泡内文字的最大宽度（像素）：屏幕宽 78% 再减去气泡左右内边距 */
static int32_t chat_label_max_width(void)
{
    int32_t w = lv_obj_get_width(lv_screen_active()) * CHAT_BUBBLE_WIDTH_PCT / 100 - 2 * CHAT_BUBBLE_PAD;

    return w < 120 ? 120 : w;
}

/* 创建一条消息行（整行占满宽度，气泡按 user 左右对齐） */
static void chat_create_message_row(lv_obj_t* parent, bool user, lv_obj_t** row_out, lv_obj_t** label_out)
{
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(row, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
    lv_obj_set_layout(row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, user ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
        LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* bubble = lv_obj_create(row);
    lv_obj_set_size(bubble, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(bubble, chat_label_max_width() + 2 * CHAT_BUBBLE_PAD, LV_PART_MAIN);
    lv_obj_add_style(bubble, user ? &s_user_bubble_style : &s_ai_bubble_style, LV_PART_MAIN);
    lv_obj_set_layout(bubble, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(bubble, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(bubble, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* label = lv_label_create(bubble);
    /* 不能用 lv_pct(100)：bubble 宽度是 LV_SIZE_CONTENT，label 的百分比宽度会解析为 0，
     * 文字被压成一字一行、气泡只剩内边距（屏幕上就是一条竖线）。用像素 max_width 让 label
     * 自适应宽度并在超限时换行。 */
    lv_obj_set_style_max_width(label, chat_label_max_width(), LV_PART_MAIN);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_label_set_text(label, "");
    lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_add_style(label, &NORMAL_SIZE, LV_PART_MAIN);

    lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
    *row_out = row;
    *label_out = label;
}

static const char* chat_state_text(chat_manager_state_t state, const char* error)
{
    switch (state) {
    case CHAT_MANAGER_RECORDING:
        return "正在聆听…";
    case CHAT_MANAGER_THINKING:
        return "正在思考…";
    case CHAT_MANAGER_SPEAKING:
        return "正在回答…";
    case CHAT_MANAGER_ERROR:
        return (error && error[0]) ? error : "出错了，请重试";
    case CHAT_MANAGER_IDLE:
    default:
        return "按住说话，向我提问";
    }
}

static void chat_update_label_text(lv_obj_t* row, lv_obj_t* label, const char* text)
{
    if (text[0] == '\0') {
        lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(label, "");
        return;
    }

    lv_label_set_text(label, text);
    if (lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
    }
}

static void chat_poll_timer_cb(lv_timer_t* timer)
{
    page_chat_data_t* data = (page_chat_data_t*)lv_timer_get_user_data(timer);
    chat_manager_snapshot_t snap;
    const char* status;

    if (!data) {
        return;
    }

    chat_manager_snapshot(&snap);

    if (strcmp(snap.asr_text, data->shown_asr) != 0) {
        MLOG_INFO("chat page: asr bubble %u chars", (unsigned)strlen(snap.asr_text));
        snprintf(data->shown_asr, sizeof(data->shown_asr), "%s", snap.asr_text);
        chat_update_label_text(data->user_row, data->user_label, data->shown_asr);
    }

    if (strcmp(snap.llm_text, data->shown_llm) != 0) {
        MLOG_INFO("chat page: llm bubble %u chars", (unsigned)strlen(snap.llm_text));
        snprintf(data->shown_llm, sizeof(data->shown_llm), "%s", snap.llm_text);
        chat_update_label_text(data->ai_row, data->ai_label, data->shown_llm);
        lv_obj_scroll_to_view(data->ai_row, LV_ANIM_OFF);
    }

    status = chat_state_text(snap.state, snap.error_text);
    if (snap.state != data->shown_state || strcmp(status, data->shown_status) != 0) {
        data->shown_state = snap.state;
        snprintf(data->shown_status, sizeof(data->shown_status), "%s", status);
        lv_label_set_text(data->status_label, data->shown_status);
    }

    if (snap.voice_index != data->voice_index) {
        data->voice_index = snap.voice_index;
        lv_img_set_src(data->timbre_icon,
            data->voice_index == 0 ? "A:" RES_ICON_PATH "/gender-female.png"
                                   : "A:" RES_ICON_PATH "/gender-male.png");
    }
}

// #endregion
// #############################################################################
// ! #region 5. 对外接口函数
// #############################################################################

// #endregion
// #############################################################################
// ! #region 6. 线程处理函数
// #############################################################################

// #endregion
// #############################################################################
// ! #region 7. 按键、手势、定时器 等事件回调函数
// #############################################################################

static void menu_key_cb(key_id_t key, key_event_type_t event_type, void* user_data)
{
    (void)key;
    (void)event_type;
    (void)user_data;
    page_manager_back();
}

static void menu_key_long_press_cb(key_id_t key, key_event_type_t event_type, void* user_data)
{
    (void)key;
    (void)event_type;
    (void)user_data;
    page_manager_back();
}

/* 按住说话按钮回调 */
static void voice_btn_cb(lv_event_t* e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_PRESSED) {
        if (chat_manager_start_record() != 0) {
            MLOG_WARN("Chat busy, ignore press");
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (chat_manager_stop_record() != 0) {
            MLOG_WARN("Chat not recording, ignore release");
        }
    }
}

/* 音色按钮回调：女声 / 男声 切换 */
static void timbre_btn_cb(lv_event_t* e)
{
    page_chat_data_t* data = page_get_private_data();
    int next;

    LV_UNUSED(e);
    if (!data) {
        return;
    }

    next = (data->voice_index + 1) % chat_manager_voice_count();
    if (chat_manager_set_voice(next) != 0) {
        MLOG_WARN("Switch voice while busy, ignored");
        return;
    }

    data->voice_index = next;
    lv_img_set_src(data->timbre_icon,
        next == 0 ? "A:" RES_ICON_PATH "/gender-female.png"
                  : "A:" RES_ICON_PATH "/gender-male.png");
    lv_label_set_text_fmt(data->status_label, "音色：%s", chat_manager_voice_label(next));
}

// #endregion
// #############################################################################
// ! #region 8. 初始化、去初始化、资源管理
// #############################################################################

void page_chat_create(void)
{
    page_chat_data_t* data = (page_chat_data_t*)malloc(sizeof(page_chat_data_t));
    if (!data) {
        return;
    }

    memset(data, 0, sizeof(page_chat_data_t));
    chat_bubble_styles_init();

    /* 创建页面容器 */
    data->container = lv_obj_create(lv_screen_active());
    lv_obj_set_width(data->container, LV_PCT(100));
    lv_obj_set_height(data->container, LV_PCT(100));
    lv_obj_add_style(data->container, &style_page_container, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(data->container, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(data->container, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_layout(data->container, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(data->container, LV_FLEX_FLOW_COLUMN);
    lv_obj_refr_size(data->container);

    /* 启用滑动手势检测，不将 GESTURE 事件传递给父控件 */
    lv_obj_clear_flag(data->container, LV_OBJ_FLAG_GESTURE_BUBBLE);

    /* 添加滑动手势回调：从左往右滑返回上一页 */
    gesture_back_register_events(data->container);
    gesture_back_set_left_edge_swipe_cb(data->container, page_manager_back_cb);

    /* =======================
     * 消息列表区域 - 占满中间空间
     * ======================= */
    data->msg_container = lv_obj_create(data->container);
    lv_obj_set_width(data->msg_container, lv_pct(100));
    lv_obj_set_flex_grow(data->msg_container, 1);
    lv_obj_set_style_bg_opa(data->msg_container, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(data->msg_container, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_layout(data->msg_container, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(data->msg_container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(data->msg_container, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(data->msg_container, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_right(data->msg_container, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_top(data->msg_container, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(data->msg_container, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_row(data->msg_container, 8, LV_PART_MAIN);
    lv_obj_set_style_border_width(data->msg_container, 0, LV_PART_MAIN);
    lv_obj_set_scroll_dir(data->msg_container, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(data->msg_container, LV_SCROLLBAR_MODE_OFF);

    /* 用户 / 助手消息气泡（初始隐藏，有内容时显示） */
    chat_create_message_row(data->msg_container, true, &data->user_row, &data->user_label);
    chat_create_message_row(data->msg_container, false, &data->ai_row, &data->ai_label);

    /* 状态提示行 */
    data->status_label = lv_label_create(data->container);
    lv_obj_set_width(data->status_label, lv_pct(100));
    lv_obj_set_style_text_align(data->status_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(data->status_label, lv_color_hex(0xAAAAAA), LV_PART_MAIN);
    lv_obj_add_style(data->status_label, &SMALL_SIZE, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(data->status_label, 6, LV_PART_MAIN);
    lv_label_set_text(data->status_label, "按住说话，向我提问");

    /* =======================
     * 底部工具栏
     * ======================= */
    data->bottom_bar = lv_obj_create(data->container);
    lv_obj_set_width(data->bottom_bar, lv_pct(100));
    lv_obj_set_height(data->bottom_bar, BOTTOM_BAR_HEIGHT);
    lv_obj_clear_flag(data->bottom_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(data->bottom_bar, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_style(data->bottom_bar, &style_noboarder, LV_PART_MAIN);

    /* 返回按钮 - 左下角 */
    data->back_btn = lv_btn_create(data->bottom_bar);
    lv_obj_set_size(data->back_btn, 50, 50);
    lv_obj_add_style(data->back_btn, &style_noboarder, LV_PART_MAIN);
    lv_obj_add_event_cb(data->back_btn, page_manager_back_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_align(data->back_btn, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_t* back_icon = lv_img_create(data->back_btn);
    lv_img_set_src(back_icon, "A:" RES_ICON_PATH "/back-circle-white.png");
    lv_obj_align(back_icon, LV_ALIGN_CENTER, 0, 0);

    /* 按住说话按钮 - 居中，大尺寸，圆角 */
    data->voice_btn = lv_btn_create(data->bottom_bar);
    lv_obj_set_size(data->voice_btn, 320, 60);
    lv_obj_add_style(data->voice_btn, &style_common_btn_back, LV_PART_MAIN);
    lv_obj_set_style_radius(data->voice_btn, 30, LV_PART_MAIN);
    /* LVGL 事件 filter 是等值匹配而非位掩码，必须分三次注册 */
    lv_obj_add_event_cb(data->voice_btn, voice_btn_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(data->voice_btn, voice_btn_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(data->voice_btn, voice_btn_cb, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_align(data->voice_btn, LV_ALIGN_CENTER, 0, 0);

    /* 按住说话图标 */
    data->voice_icon = lv_img_create(data->voice_btn);
    lv_img_set_src(data->voice_icon, "A:" RES_ICON_PATH "/microphone.png");
    lv_obj_align(data->voice_icon, LV_ALIGN_LEFT_MID, 50, 0);

    /* 按住说话文字 */
    data->voice_label = lv_label_create(data->voice_btn);
    lv_label_set_text(data->voice_label, "按住说话");
    lv_obj_add_style(data->voice_label, &NORMAL_SIZE, LV_PART_MAIN);
    lv_obj_align(data->voice_label, LV_ALIGN_CENTER, 20, 0);

    /* 音色按钮 - 右侧 */
    data->timbre_btn = lv_btn_create(data->bottom_bar);
    lv_obj_set_size(data->timbre_btn, 50, 50);
    lv_obj_add_style(data->timbre_btn, &style_noboarder, LV_PART_MAIN);
    lv_obj_add_event_cb(data->timbre_btn, timbre_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_align(data->timbre_btn, LV_ALIGN_RIGHT_MID, -20, 0);
    data->timbre_icon = lv_img_create(data->timbre_btn);
    lv_img_set_src(data->timbre_icon, "A:" RES_ICON_PATH "/gender-female.png");
    lv_obj_align(data->timbre_icon, LV_ALIGN_CENTER, 0, 0);

    /* 状态轮询定时器（UI 线程内消费 chat_manager 状态） */
    data->poll_timer = lv_timer_create(chat_poll_timer_cb, CHAT_POLL_PERIOD_MS, data);

    /* 启用整页事件冒泡，确保子对象按压事件传递到父容器。 */
    gesture_back_enable_event_bubble_recursive(data->container);

    /* 保存 private_data */
    page_set_private_data(data);
}

void page_chat_destroy(void)
{
    page_chat_data_t* data = page_get_private_data();
    if (!data) {
        return;
    }

    if (data->poll_timer) {
        lv_timer_delete(data->poll_timer);
        data->poll_timer = NULL;
    }

    if (data->container) {
        lv_obj_del(data->container);
        data->container = NULL;
    }

    free(data);
}

void page_chat_show(void)
{
    page_chat_data_t* data = page_get_private_data();
    if (!data || !data->container) {
        return;
    }

    gesture_back_set_left_edge_swipe_cb(data->container, page_manager_back_cb);
    key_manager_register_callback(KEY_ID_MENU, KEY_EVENT_CLICK, menu_key_cb, NULL);
    key_manager_register_callback(KEY_ID_MENU, KEY_EVENT_LONG_PRESS, menu_key_long_press_cb, NULL);

    /* 预建云端连接，缩短首次对话等待 */
    chat_manager_warmup();

    MLOG_INFO("Chat page show");
    lv_obj_clear_flag(data->container, LV_OBJ_FLAG_HIDDEN);
}

void page_chat_hide(void)
{
    page_chat_data_t* data = page_get_private_data();
    if (!data || !data->container) {
        return;
    }

    key_manager_unregister_callback(KEY_ID_MENU, KEY_EVENT_CLICK, menu_key_cb, NULL);
    key_manager_unregister_callback(KEY_ID_MENU, KEY_EVENT_LONG_PRESS, menu_key_long_press_cb, NULL);

    /* 离开页面：中断当前对话并释放连接 */
    chat_manager_interrupt();
    chat_manager_release();

    MLOG_INFO("Chat page hide");
    lv_obj_add_flag(data->container, LV_OBJ_FLAG_HIDDEN);
}

void page_chat_update(void)
{
    page_chat_data_t* data = page_get_private_data();
    if (!data || !data->poll_timer) {
        return;
    }
    chat_poll_timer_cb(data->poll_timer);
}

// #endregion
// #############################################################################
// ! #region 9. 调试与测试
// #############################################################################

// #endregion
