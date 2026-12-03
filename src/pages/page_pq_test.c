// #############################################################################
// ! #region 1. 头文件与宏定义
// #############################################################################

#include "pages/page_pq_test.h"
#include "config.h"
#include "core/font_manager.h"
#include "core/key_manager.h"
#include "core/media_manager.h"
#include "core/page_manager.h"
#include "core/power_manager.h"
#include "core/style_manager.h"
#include "mlog.h"
#include "ui/top_notice.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PQT_TOP_BAR_HEIGHT 50
#define PQT_BOTTOM_MARGIN 10
#define PQT_SAVE_BTN_WIDTH 140 /* "保存PQBIN" 5 字 + 内边距，110 会左右裁字 */
#define PQT_SAVE_BTN_HEIGHT 40
#define PQT_STATUS_WIDTH_PCT 92 /* 底部状态块宽度占屏比，超长自动换行 */

// #endregion
// #############################################################################
// ! #region 2. 数据结构定义
// #############################################################################

/* 进入/退出流程的在途异步步骤。进入：ENTER_VIDEO -> SET_PQ_MODE；退出：RESTORE_MODE -> EXIT_BOOT。 */
typedef enum {
    PQ_STEP_IDLE = 0,
    PQ_STEP_ENTER_VIDEO, /* 切录像模式（VI_OFFLINE_VPSS_ONLINE） */
    PQ_STEP_SET_PQ_MODE, /* 切 PQ 专用媒体模式：VI->VPSS0CHN0->VENC0(H265)->RTSP，VPSS0CHN1->VPSS1->VO */
    PQ_STEP_RESTORE_MODE, /* 退出：恢复菜单分辨率对应的普通录像媒体模式 */
    PQ_STEP_EXIT_BOOT, /* 退出：切回 boot */
} pq_step_t;

// #endregion
// #############################################################################
// ! #region 3. 全局变量 & 函数声明
// #############################################################################

/* 存活实例指针：异步完成回调与按键回调(e==NULL)经它取 data；create 末尾置本实例、
 * destroy 开头(free 前)置 NULL，回调晚到时空跑，避免解引用已 free 的 data。 */
static page_pq_test_data_t* g_pqt_active = NULL;

static void start_step(page_pq_test_data_t* data, uint8_t step);
static void begin_exit(page_pq_test_data_t* data);
static void back_btn_cb(lv_event_t* e);
static void save_btn_cb(lv_event_t* e);

// #endregion
// #############################################################################
// ! #region 4. 内部工具函数（注意用static修饰）
// #############################################################################

static void set_status(page_pq_test_data_t* data, const char* text)
{
    if (data == NULL || data->status_label == NULL) {
        return;
    }
    lv_label_set_text(data->status_label, text);
}

/* 保存按钮只在预览就绪（ISP 已初始化）且无在途操作时可点，否则导出的是空/旧参数。 */
static void refresh_save_btn(page_pq_test_data_t* data)
{
    if (data == NULL || data->save_btn == NULL) {
        return;
    }
    if (data->preview_ready && !data->waiting) {
        lv_obj_clear_state(data->save_btn, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(data->save_btn, LV_STATE_DISABLED);
    }
}

/* 预览就绪后的状态块（多行）：第 1 行模式，第 2 行 RTSP 地址（已含 RNDIS IP），第 3 行 PQ server。 */
static void refresh_ready_status(page_pq_test_data_t* data, int pq_mode_ok)
{
    char buf[160];
    const char* server;

#ifdef PQ_TEST_ISP_TOOL_DAEMON
    server = data->server_started ? "已启动" : "启动失败";
#else
    server = "未启用(配置关闭)";
#endif
    if (pq_mode_ok) {
        snprintf(buf, sizeof(buf), "PQ 预览中\nRTSP %s\nPQ server(%d): %s",
            PQ_TEST_RTSP_URL, PQ_TEST_ISP_TOOL_DAEMON_PORT, server);
    } else {
        snprintf(buf, sizeof(buf), "普通录像预览(PQ 模式切换失败, 无 RTSP)\nPQ server(%d): %s",
            PQ_TEST_ISP_TOOL_DAEMON_PORT, server);
    }
    set_status(data, buf);
}

/* 启停进程内 isp-tool-daemon server。编译配置关闭时为空操作。幂等。 */
static void pq_server_set(page_pq_test_data_t* data, int enable)
{
#ifdef PQ_TEST_ISP_TOOL_DAEMON
    int ret;

    if (data == NULL || (enable != 0) == (data->server_started != 0U)) {
        return;
    }
    ret = media_manager_execute(MEDIA_OP_SET_PQ_TOOL_SERVER, enable ? 1 : 0);
    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("PQ 测试: %s isp-tool-daemon server 失败 ret=%d", enable ? "启动" : "停止", ret);
        if (enable) {
            top_notice_show("PQ server 启动失败", TOP_NOTICE_TYPE_ERROR);
        }
        return;
    }
    data->server_started = enable ? 1U : 0U;
    MLOG_INFO("PQ 测试: isp-tool-daemon server 已%s", enable ? "启动" : "停止");
#else
    (void)data;
    (void)enable;
#endif
}

/* USB 重配为 RNDIS(+ADB) 并配固定 IP。失败只提示，不阻断后续进预览。 */
static void setup_usb_rndis(void)
{
    int ret = media_manager_execute(MEDIA_OP_SET_USB_RNDIS, 1);

    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("PQ 测试: USB 切 RNDIS 失败 ret=%d", ret);
        top_notice_show("USB 切换 RNDIS 失败", TOP_NOTICE_TYPE_ERROR);
        return;
    }
    MLOG_INFO("PQ 测试: USB 已切为 RNDIS, IP %s", PQ_TEST_RNDIS_IP);
}

/* 收尾：真正离开页面。 */
static void finish_exit(void)
{
    page_manager_back();
}

/* 退出异步链路发不出去时的兜底：同步切回 boot 再返回，保证不停留在录像模式。 */
static void exit_fallback_sync(void)
{
    int ret = media_manager_execute(MEDIA_OP_SWITCH_TO_BOOT_MODE, 0);

    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("PQ 测试: 同步切回 boot 失败 ret=%d", ret);
    }
    finish_exit();
}

// #endregion
// #############################################################################
// ! #region 7. 按键、手势、定时器 等事件回调函数
// #############################################################################

/* 异步完成回调（media 层已 hop 到 UI 线程）。按在途步骤推进进入/退出链路。 */
static void on_step_done(int result)
{
    page_pq_test_data_t* data = g_pqt_active;
    uint8_t step;

    if (data == NULL || !data->waiting) {
        return;
    }
    data->waiting = 0U;
    step = data->step;
    data->step = PQ_STEP_IDLE;

    switch (step) {
    case PQ_STEP_ENTER_VIDEO:
        if (result != 0) {
            MLOG_ERR("PQ 测试: 进录像模式失败 result=%d", result);
            set_status(data, "进入录像模式失败");
            top_notice_show("进入录像模式失败", TOP_NOTICE_TYPE_ERROR);
            if (data->back_pending) {
                begin_exit(data);
            }
            return;
        }
        data->preview_ready = 1U;
        if (data->back_pending) {
            begin_exit(data);
            return;
        }
        set_status(data, "正在切换 PQ 媒体模式...");
        start_step(data, PQ_STEP_SET_PQ_MODE);
        refresh_save_btn(data);
        break;

    case PQ_STEP_SET_PQ_MODE:
        if (result != 0) {
            MLOG_ERR("PQ 测试: 切换 PQ 媒体模式失败 result=%d", result);
            top_notice_show("切换 PQ 媒体模式失败", TOP_NOTICE_TYPE_ERROR);
        } else {
            data->pq_mode_on = 1U;
        }
        if (data->back_pending) {
            begin_exit(data);
            return;
        }
        pq_server_set(data, 1);
        refresh_ready_status(data, result == 0);
        refresh_save_btn(data);
        break;

    case PQ_STEP_RESTORE_MODE:
        if (result != 0) {
            MLOG_WARN("PQ 测试: 恢复普通媒体模式失败 result=%d, 继续切回 boot", result);
        }
        data->pq_mode_on = 0U;
        start_step(data, PQ_STEP_EXIT_BOOT);
        break;

    case PQ_STEP_EXIT_BOOT:
        if (result != 0) {
            MLOG_ERR("PQ 测试: 切回 boot 失败 result=%d", result);
        }
        finish_exit();
        break;

    default:
        break;
    }
}

/* 发起一步异步 media 操作。退出链路上发送失败时走同步兜底，进入链路上失败则停在当前状态。 */
static void start_step(page_pq_test_data_t* data, uint8_t step)
{
    media_operation_t op;
    int32_t args = 0;
    int ret;

    switch (step) {
    case PQ_STEP_ENTER_VIDEO:
        op = MEDIA_OP_SWITCH_TO_VIDEO_MODE;
        break;
    case PQ_STEP_SET_PQ_MODE:
        op = MEDIA_OP_SET_PQ_MEDIA_MODE;
        args = 1;
        break;
    case PQ_STEP_RESTORE_MODE:
        op = MEDIA_OP_SET_PQ_MEDIA_MODE;
        args = 0;
        break;
    case PQ_STEP_EXIT_BOOT:
    default:
        op = MEDIA_OP_SWITCH_TO_BOOT_MODE;
        break;
    }

    data->step = step;
    data->waiting = 1U;
    refresh_save_btn(data);
    ret = media_manager_execute_async(op, args, on_step_done);
    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("PQ 测试: 步骤 %u 发起失败 ret=%d", (unsigned)step, ret);
        data->waiting = 0U;
        data->step = PQ_STEP_IDLE;
        refresh_save_btn(data);
        if (step == PQ_STEP_RESTORE_MODE || step == PQ_STEP_EXIT_BOOT) {
            exit_fallback_sync();
        } else {
            set_status(data, "进入 PQ 预览失败");
            top_notice_show("进入 PQ 预览失败", TOP_NOTICE_TYPE_ERROR);
        }
    }
}

/* 开始退出：停 PQ server；已切入 PQ 媒体模式则先恢复普通模式再切回 boot，
 * 只进了录像模式则直接切回 boot，连录像模式都没进则直接返回。 */
static void begin_exit(page_pq_test_data_t* data)
{
    data->back_pending = 0U;
    pq_server_set(data, 0);
    set_status(data, "正在退出...");

    if (!data->preview_ready) {
        finish_exit();
        return;
    }
    data->preview_ready = 0U;
    refresh_save_btn(data);
    if (data->pq_mode_on) {
        start_step(data, PQ_STEP_RESTORE_MODE);
    } else {
        start_step(data, PQ_STEP_EXIT_BOOT);
    }
}

/* 返回：有在途操作则标记待返回，完成回调里收尾；否则立即走退出链路。 */
static void back_btn_cb(lv_event_t* e)
{
    page_pq_test_data_t* data = e ? (page_pq_test_data_t*)lv_event_get_user_data(e) : g_pqt_active;

    if (data == NULL) {
        page_manager_back();
        return;
    }
    if (data->waiting) {
        data->back_pending = 1U;
        set_status(data, "正在退出...");
        return;
    }
    begin_exit(data);
}

/* 保存 PQBIN：把当前 ISP 参数导出到 PQ_TEST_PQBIN_SAVE_PATH。同步执行（百 KB 级，毫秒量级），
 * 结果用顶部 notice 提示。按钮禁用态下（预览未就绪/有在途操作）按键触发也直接忽略。 */
static void save_btn_cb(lv_event_t* e)
{
    page_pq_test_data_t* data = e ? (page_pq_test_data_t*)lv_event_get_user_data(e) : g_pqt_active;
    uint32_t size = 0U;
    char buf[160];
    int ret;

    if (data == NULL || data->save_btn == NULL || lv_obj_has_state(data->save_btn, LV_STATE_DISABLED)) {
        return;
    }
    if (!data->preview_ready || data->waiting) {
        top_notice_show("预览未就绪, 暂不能保存", TOP_NOTICE_TYPE_WARNING);
        return;
    }

    ret = media_manager_save_pq_bin(PQ_TEST_PQBIN_SAVE_PATH, &size);
    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("PQ 测试: 保存 PQBIN 失败 ret=%d", ret);
        snprintf(buf, sizeof(buf), "保存 PQBIN 失败 (%d)", ret);
        top_notice_show(buf, TOP_NOTICE_TYPE_ERROR);
        return;
    }
    MLOG_INFO("PQ 测试: PQBIN 已保存到 %s, %u 字节", PQ_TEST_PQBIN_SAVE_PATH, (unsigned)size);
    snprintf(buf, sizeof(buf), "已保存 %s (%uKB)", PQ_TEST_PQBIN_SAVE_PATH, (unsigned)((size + 1023U) / 1024U));
    top_notice_show(buf, TOP_NOTICE_TYPE_SUCCESS);
}

/* OK 键：保存 PQBIN（复用保存按钮逻辑）。 */
static void ok_key_cb(key_id_t key, key_event_type_t event_type, void* user_data)
{
    (void)key;
    (void)event_type;
    (void)user_data;
    save_btn_cb(NULL);
}

/* 菜单键（短按/长按）：返回上一级（复用返回按钮逻辑）。 */
static void menu_key_cb(key_id_t key, key_event_type_t event_type, void* user_data)
{
    (void)key;
    (void)event_type;
    (void)user_data;
    back_btn_cb(NULL);
}

// #endregion
// #############################################################################
// ! #region 8. 初始化、去初始化、资源管理
// #############################################################################

void page_pq_test_create(void)
{
    page_pq_test_data_t* data = (page_pq_test_data_t*)malloc(sizeof(page_pq_test_data_t));
    lv_obj_t* top_bar;
    lv_obj_t* back_btn;
    lv_obj_t* back_icon;

    if (data == NULL) {
        return;
    }
    memset(data, 0, sizeof(page_pq_test_data_t));

    /* 页面容器透明：顶栏以下露出底层相机预览。 */
    data->container = lv_obj_create(lv_screen_active());
    lv_obj_set_size(data->container, LV_PCT(100), LV_PCT(100));
    lv_obj_add_style(data->container, &style_page_container, LV_PART_MAIN);
    lv_obj_clear_flag(data->container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_refr_size(data->container);

    /* =======================
     * 1. 顶部导航栏：左上角返回 + 标题
     * ======================= */
    top_bar = lv_obj_create(data->container);
    lv_obj_set_size(top_bar, LV_PCT(100), PQT_TOP_BAR_HEIGHT);
    lv_obj_add_style(top_bar, &style_common_cont_top, LV_PART_MAIN);
    lv_obj_clear_flag(top_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(top_bar, LV_SCROLLBAR_MODE_OFF);

    back_btn = lv_btn_create(top_bar);
    lv_obj_set_size(back_btn, 50, 50);
    lv_obj_add_style(back_btn, &style_noboarder, LV_PART_MAIN);
    lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_add_event_cb(back_btn, back_btn_cb, LV_EVENT_CLICKED, data);
    back_icon = lv_img_create(back_btn);
    lv_img_set_src(back_icon, "A:" RES_ICON_PATH "/back-circle-white.png");
    lv_obj_align(back_icon, LV_ALIGN_CENTER, 0, 0);

    data->title_label = lv_label_create(top_bar);
    lv_label_set_text(data->title_label, "PQ测试");
    lv_obj_add_style(data->title_label, &NORMAL_SIZE, LV_PART_MAIN);
    lv_obj_align(data->title_label, LV_ALIGN_CENTER, 0, 0);

    /* 右上角：保存 PQBIN（绿色文字按钮，禁用态变灰） */
    data->save_btn = lv_btn_create(top_bar);
    lv_obj_set_size(data->save_btn, PQT_SAVE_BTN_WIDTH, PQT_SAVE_BTN_HEIGHT);
    lv_obj_set_style_radius(data->save_btn, 8, LV_PART_MAIN);
    lv_obj_set_style_bg_color(data->save_btn, lv_color_hex(0x27AE60), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(data->save_btn, LV_OPA_80, LV_PART_MAIN);
    lv_obj_set_style_bg_color(data->save_btn, lv_color_hex(0x555555), LV_PART_MAIN | LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(data->save_btn, LV_OPA_50, LV_PART_MAIN | LV_STATE_DISABLED);
    lv_obj_align(data->save_btn, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_add_event_cb(data->save_btn, save_btn_cb, LV_EVENT_CLICKED, data);
    {
        lv_obj_t* save_label = lv_label_create(data->save_btn);
        lv_label_set_text(save_label, "保存PQBIN");
        lv_obj_add_style(save_label, &SMALL_SIZE, LV_PART_MAIN);
        lv_obj_set_style_text_color(save_label, lv_color_white(), LV_PART_MAIN);
        lv_obj_center(save_label);
    }
    refresh_save_btn(data);

    /* =======================
     * 2. 底部状态块（多行、自动换行）：进入进度 / RTSP 地址(含 RNDIS IP) / PQ server 状态。
     *    固定宽度 + LV_LABEL_LONG_WRAP，高度随行数自增并保持贴底。
     * ======================= */
    data->status_label = lv_label_create(data->container);
    lv_obj_set_width(data->status_label, lv_pct(PQT_STATUS_WIDTH_PCT));
    lv_label_set_long_mode(data->status_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(data->status_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_add_style(data->status_label, &SMALL_SIZE, LV_PART_MAIN);
    lv_obj_set_style_text_color(data->status_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_color(data->status_label, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(data->status_label, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_radius(data->status_label, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(data->status_label, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(data->status_label, 4, LV_PART_MAIN);
    lv_obj_align(data->status_label, LV_ALIGN_BOTTOM_MID, 0, -PQT_BOTTOM_MARGIN);
    set_status(data, "");

    page_set_private_data(data);
    g_pqt_active = data;
}

void page_pq_test_destroy(void)
{
    page_pq_test_data_t* data = page_get_private_data();

    if (data == NULL) {
        return;
    }

    g_pqt_active = NULL;
    pq_server_set(data, 0);
    if (data->auto_sleep_disabled) {
        power_manager_enable_auto_sleep();
        data->auto_sleep_disabled = 0U;
    }
    if (data->container != NULL) {
        lv_obj_del(data->container);
        data->container = NULL;
    }
    free(data);
}

/* 进入：禁自动息屏，USB 切 RNDIS，再异步进录像模式 -> 切 PQ 媒体模式(含 RTSP) -> 启 PQ server。 */
void page_pq_test_show(void)
{
    page_pq_test_data_t* data = page_get_private_data();

    if (data == NULL || data->container == NULL) {
        return;
    }

    MLOG_INFO("PQ 测试页 show");
    if (!data->auto_sleep_disabled) {
        power_manager_disable_auto_sleep();
        data->auto_sleep_disabled = 1U;
    }
    key_manager_register_callback(KEY_ID_MENU, KEY_EVENT_CLICK, menu_key_cb, NULL);
    key_manager_register_callback(KEY_ID_MENU, KEY_EVENT_LONG_PRESS, menu_key_cb, NULL);
    key_manager_register_callback(KEY_ID_OK, KEY_EVENT_CLICK, ok_key_cb, NULL);
    lv_obj_clear_flag(data->container, LV_OBJ_FLAG_HIDDEN);

    data->back_pending = 0U;
    data->preview_ready = 0U;
    data->pq_mode_on = 0U;
    refresh_save_btn(data);

    set_status(data, "正在切换 USB 为 RNDIS...");
    setup_usb_rndis();

    set_status(data, "正在进入录像预览...");
    start_step(data, PQ_STEP_ENTER_VIDEO);
}

void page_pq_test_hide(void)
{
    page_pq_test_data_t* data = page_get_private_data();

    if (data == NULL || data->container == NULL) {
        return;
    }

    MLOG_INFO("PQ 测试页 hide");
    key_manager_unregister_callback(KEY_ID_MENU, KEY_EVENT_CLICK, menu_key_cb, NULL);
    key_manager_unregister_callback(KEY_ID_MENU, KEY_EVENT_LONG_PRESS, menu_key_cb, NULL);
    key_manager_unregister_callback(KEY_ID_OK, KEY_EVENT_CLICK, ok_key_cb, NULL);
    pq_server_set(data, 0); /* 兜底：正常退出链路里已停 */
    if (data->auto_sleep_disabled) {
        power_manager_enable_auto_sleep();
        data->auto_sleep_disabled = 0U;
    }
    lv_obj_add_flag(data->container, LV_OBJ_FLAG_HIDDEN);
}

void page_pq_test_update(void)
{
}

// #endregion
