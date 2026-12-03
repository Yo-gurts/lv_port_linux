#include "core/media_manager.h"
#include "core/param_manager.h"
#include "lvgl.h"
#include "mlog.h"

typedef int (*media_op_handler_t)(int32_t args);

enum {
    MOCK_WORK_MODE_BOOT = 0,
    MOCK_WORK_MODE_PHOTO = 1,
    MOCK_WORK_MODE_VIDEO = 2,
    MOCK_WORK_MODE_PLAYBACK = 3,
};

static int g_mock_work_mode = MOCK_WORK_MODE_BOOT;

static int media_manager_clamp_volume(int value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 100) {
        return 100;
    }
    return value;
}

static int media_manager_set_param_checked(param_id_t id, int value, const char* what)
{
    int ret = param_manager_set(id, value);
    if (ret != 0) {
        MLOG_ERR("media_manager %s失败: value=%d ret=%d", what, value, ret);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_photo_mode(int32_t args)
{
    (void)args;
    g_mock_work_mode = MOCK_WORK_MODE_PHOTO;
    MLOG_INFO("media_manager 切换拍照模式(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_boot_mode(int32_t args)
{
    (void)args;
    g_mock_work_mode = MOCK_WORK_MODE_BOOT;
    MLOG_INFO("media_manager 切换boot模式(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_video_mode(int32_t args)
{
    (void)args;
    g_mock_work_mode = MOCK_WORK_MODE_VIDEO;
    MLOG_INFO("media_manager 切换录像模式(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_playback_mode(int32_t args)
{
    (void)args;
    g_mock_work_mode = MOCK_WORK_MODE_PLAYBACK;
    MLOG_INFO("media_manager 切换回放模式(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_start_record(int32_t args)
{
    (void)args;
    MLOG_INFO("media_manager 开始录像(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_stop_record(int32_t args)
{
    (void)args;
    MLOG_INFO("media_manager 停止录像(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_take_photo(int32_t args)
{
    (void)args;
    MLOG_INFO("media_manager 拍照(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_focus_once(int32_t args)
{
    (void)args;
    MLOG_INFO("media_manager 对焦(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_set_focus_enable(int32_t args)
{
    MLOG_INFO("media_manager 设置对焦使能(占位实现): enable=%d", (int)args);
    return MEDIA_MANAGER_OK;
}

static int handle_set_system_volume(int32_t args)
{
    int target_volume = media_manager_clamp_volume((int)args);
    return media_manager_set_param_checked(PARAM_ID_VOLUME, target_volume, "设置系统音量");
}

static int handle_adjust_system_volume(int32_t args)
{
    int current_volume = 0;
    int target_volume = 0;
    int ret = MEDIA_MANAGER_OK;

    current_volume = param_manager_get(PARAM_ID_VOLUME);
    if (current_volume < 0) {
        MLOG_ERR("media_manager 获取当前音量失败: ret=%d", current_volume);
        return MEDIA_MANAGER_ESTATE;
    }
    target_volume = media_manager_clamp_volume(current_volume + (int)args);
    ret = media_manager_set_param_checked(PARAM_ID_VOLUME, target_volume, "调整系统音量");
    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("media_manager 调整音量失败: current=%d delta=%d target=%d",
            current_volume, (int)args, target_volume);
    }
    return ret;
}

static int handle_format_storage(int32_t args)
{
    (void)args;
    MLOG_INFO("media_manager 格式化存储(占位实现)");
    return MEDIA_MANAGER_OK;
}

static int handle_factory_reset(int32_t args)
{
    (void)args;
    param_manager_reset_all();
    return MEDIA_MANAGER_OK;
}

static int handle_set_photo_resolution(int32_t args)
{
    int ret = media_manager_set_param_checked(PARAM_ID_RESOLUTION, (int)args, "设置拍照分辨率");
    if (ret == MEDIA_MANAGER_OK) {
        MLOG_INFO("media_manager[mock] 设置拍照分辨率: index=%d", (int)args);
    }
    return ret;
}

static int handle_set_white_balance(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_WHITE_BALANCE, (int)args, "设置白平衡");
}

static int handle_set_iso(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_ISO, (int)args, "设置感光度");
}

static int handle_set_exposure(int32_t args)
{
    int ret = media_manager_set_param_checked(PARAM_ID_EXPOSURE, (int)args, "设置曝光");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }
    MLOG_INFO("media_manager 设置曝光: level=%d", (int)args);
    return MEDIA_MANAGER_OK;
}

static int handle_set_quality(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_QUALITY, (int)args, "设置画质");
}

static int handle_set_face_detection(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_FACE_DETECTION, args ? 1 : 0, "设置人脸检测");
}

static int handle_set_smile_capture(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_SMILE_CAPTURE, args ? 1 : 0, "设置笑脸抓拍");
}

static int handle_set_video_resolution(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_VIDEO_RESOLUTION, (int)args, "设置录像分辨率");
}

static int handle_set_zoom(int32_t args)
{
    MLOG_INFO("media_manager 设置变焦(占位实现): zoom=%d", (int)args);
    return MEDIA_MANAGER_OK;
}

static int handle_set_filter(int32_t args)
{
    return media_manager_set_param_checked(PARAM_ID_FILTER_INDEX, (int)args, "设置滤镜下标");
}

static int handle_set_usb_rndis(int32_t args)
{
    MLOG_INFO("media_manager[mock] USB 切 RNDIS(占位实现): enable=%d", (int)args);
    return MEDIA_MANAGER_OK;
}

int media_manager_save_pq_bin(const char* path, uint32_t* out_size)
{
    if (path == NULL || path[0] == '\0') {
        return MEDIA_MANAGER_EINVAL;
    }
    MLOG_INFO("media_manager[mock] 导出 PQ bin(占位实现): %s", path);
    if (out_size != NULL) {
        *out_size = 0U;
    }
    return MEDIA_MANAGER_OK;
}

static int handle_set_pq_tool_server(int32_t args)
{
    MLOG_INFO("media_manager[mock] isp-tool-daemon server %s(占位实现)", args ? "启动" : "停止");
    return MEDIA_MANAGER_OK;
}

static int handle_set_pq_media_mode(int32_t args)
{
    MLOG_INFO("media_manager[mock] %s PQ 专用媒体模式(占位实现)", args ? "进入" : "退出");
    return MEDIA_MANAGER_OK;
}

static const media_op_handler_t g_media_handlers[MEDIA_OP_BUTT] = {
    [MEDIA_OP_SWITCH_TO_PHOTO_MODE] = handle_switch_to_photo_mode,
    [MEDIA_OP_SWITCH_TO_BOOT_MODE] = handle_switch_to_boot_mode,
    [MEDIA_OP_SWITCH_TO_VIDEO_MODE] = handle_switch_to_video_mode,
    [MEDIA_OP_SWITCH_TO_PLAYBACK_MODE] = handle_switch_to_playback_mode,
    [MEDIA_OP_START_RECORD] = handle_start_record,
    [MEDIA_OP_STOP_RECORD] = handle_stop_record,
    [MEDIA_OP_TAKE_PHOTO] = handle_take_photo,
    [MEDIA_OP_FOCUS_ONCE] = handle_focus_once,
    [MEDIA_OP_SET_FOCUS_ENABLE] = handle_set_focus_enable,
    [MEDIA_OP_SET_SYSTEM_VOLUME] = handle_set_system_volume,
    [MEDIA_OP_ADJUST_SYSTEM_VOLUME] = handle_adjust_system_volume,
    [MEDIA_OP_FORMAT_STORAGE] = handle_format_storage,
    [MEDIA_OP_FACTORY_RESET] = handle_factory_reset,
    [MEDIA_OP_SET_PHOTO_RESOLUTION] = handle_set_photo_resolution,
    [MEDIA_OP_SET_WHITE_BALANCE] = handle_set_white_balance,
    [MEDIA_OP_SET_ISO] = handle_set_iso,
    [MEDIA_OP_SET_EXPOSURE] = handle_set_exposure,
    [MEDIA_OP_SET_QUALITY] = handle_set_quality,
    [MEDIA_OP_SET_FACE_DETECTION] = handle_set_face_detection,
    [MEDIA_OP_SET_SMILE_CAPTURE] = handle_set_smile_capture,
    [MEDIA_OP_SET_VIDEO_RESOLUTION] = handle_set_video_resolution,
    [MEDIA_OP_SET_ZOOM] = handle_set_zoom,
    [MEDIA_OP_SET_FILTER] = handle_set_filter,
    [MEDIA_OP_SET_USB_RNDIS] = handle_set_usb_rndis,
    [MEDIA_OP_SET_PQ_TOOL_SERVER] = handle_set_pq_tool_server,
    [MEDIA_OP_SET_PQ_MEDIA_MODE] = handle_set_pq_media_mode,
};

int media_manager_execute(media_operation_t op, int32_t args)
{
    media_op_handler_t handler = NULL;

    if (op < 0 || op >= MEDIA_OP_BUTT) {
        MLOG_WARN("media_manager 非法操作: %d", op);
        return MEDIA_MANAGER_EINVAL;
    }

    handler = g_media_handlers[op];
    if (handler == NULL) {
        MLOG_WARN("media_manager 不支持的操作: %d", op);
        return MEDIA_MANAGER_EUNSUP;
    }

    return handler(args);
}

/* mock 异步切换：SDL 的 message_manager_send_async 忽略 cb 从不回调，故这里自己模拟完成——
 * 同步切好 g_mock_work_mode，再用单次 lv_timer 延迟 MOCK_SWITCH_DELAY_MS 回调 done_cb(0)，
 * 模拟真实硬件模式切换的几百 ms 时延（否则 SDL 里一瞬间跑完，模式切换测试压根看不出节奏）。 */
#define MOCK_SWITCH_DELAY_MS 300

static media_switch_done_cb_t g_mock_switch_done_cb = NULL;
static media_operation_t g_mock_switch_op = MEDIA_OP_BUTT; /* 记住在途 op，供完成日志打印 */

static void mock_switch_done_timer_cb(lv_timer_t* timer)
{
    media_switch_done_cb_t cb = g_mock_switch_done_cb;
    media_operation_t op = g_mock_switch_op;

    lv_timer_del(timer);
    g_mock_switch_done_cb = NULL;
    g_mock_switch_op = MEDIA_OP_BUTT;
    MLOG_INFO("media_manager[mock] 异步操作完成: op=%d (延迟 %dms)", (int)op, MOCK_SWITCH_DELAY_MS);
    if (cb != NULL) {
        cb(0);
    }
}

/* 异步 handler：与真实版对称，走 handler 表分派。mock 里同步切好状态（模式/param），
 * 再由 execute_async 统一延迟 lv_timer 回调（模拟异步时序）。args 仅分辨率下发使用。 */
typedef int (*media_async_handler_t)(int32_t args);

static int mock_switch_to_photo_mode_async(int32_t args)
{
    (void)args;
    return media_manager_execute(MEDIA_OP_SWITCH_TO_PHOTO_MODE, 0);
}

static int mock_switch_to_boot_mode_async(int32_t args)
{
    (void)args;
    return media_manager_execute(MEDIA_OP_SWITCH_TO_BOOT_MODE, 0);
}

static int mock_switch_to_video_mode_async(int32_t args)
{
    (void)args;
    return media_manager_execute(MEDIA_OP_SWITCH_TO_VIDEO_MODE, 0);
}

static int mock_set_photo_resolution_async(int32_t args)
{
    return media_manager_execute(MEDIA_OP_SET_PHOTO_RESOLUTION, args);
}

static int mock_set_pq_media_mode_async(int32_t args)
{
    return media_manager_execute(MEDIA_OP_SET_PQ_MEDIA_MODE, args);
}

static int mock_set_video_resolution_async(int32_t args)
{
    return media_manager_execute(MEDIA_OP_SET_VIDEO_RESOLUTION, args);
}

static int mock_take_photo_async(int32_t args)
{
    (void)args;
    return media_manager_execute(MEDIA_OP_TAKE_PHOTO, 0);
}

static int mock_start_record_async(int32_t args)
{
    (void)args;
    return media_manager_execute(MEDIA_OP_START_RECORD, 0);
}

static int mock_stop_record_async(int32_t args)
{
    (void)args;
    return media_manager_execute(MEDIA_OP_STOP_RECORD, 0);
}

static const media_async_handler_t g_media_async_handlers[MEDIA_OP_BUTT] = {
    [MEDIA_OP_SWITCH_TO_PHOTO_MODE] = mock_switch_to_photo_mode_async,
    [MEDIA_OP_SWITCH_TO_BOOT_MODE] = mock_switch_to_boot_mode_async,
    [MEDIA_OP_SWITCH_TO_VIDEO_MODE] = mock_switch_to_video_mode_async,
    [MEDIA_OP_SET_PHOTO_RESOLUTION] = mock_set_photo_resolution_async,
    [MEDIA_OP_SET_PQ_MEDIA_MODE] = mock_set_pq_media_mode_async,
    [MEDIA_OP_SET_VIDEO_RESOLUTION] = mock_set_video_resolution_async,
    [MEDIA_OP_TAKE_PHOTO] = mock_take_photo_async,
    [MEDIA_OP_START_RECORD] = mock_start_record_async,
    [MEDIA_OP_STOP_RECORD] = mock_stop_record_async,
};

int media_manager_execute_async(media_operation_t op, int32_t args, media_switch_done_cb_t done_cb)
{
    media_async_handler_t handler = NULL;
    int ret;

    if (op < 0 || op >= MEDIA_OP_BUTT) {
        MLOG_WARN("media_manager 异步操作非法: %d", op);
        return MEDIA_MANAGER_EINVAL;
    }

    handler = g_media_async_handlers[op];
    if (handler == NULL) {
        MLOG_WARN("media_manager 异步操作不支持: %d", op);
        return MEDIA_MANAGER_EUNSUP;
    }

    MLOG_INFO("media_manager[mock] 发起异步操作: op=%d args=%d", (int)op, (int)args);
    ret = handler(args);
    if (ret != MEDIA_MANAGER_OK) {
        MLOG_WARN("media_manager[mock] 异步操作发起失败: op=%d ret=%d", (int)op, ret);
        return ret;
    }

    g_mock_switch_done_cb = done_cb;
    g_mock_switch_op = op;
    (void)lv_timer_create(mock_switch_done_timer_cb, MOCK_SWITCH_DELAY_MS, NULL);
    return MEDIA_MANAGER_OK;
}

/* SDL 仿真单线程：异步完成走单次 lv_timer 延迟回调，poll 无需做事。占位保持与真实实现同签名。 */
void media_manager_poll(void)
{
}

int media_manager_get_current_work_mode(void)
{
    return g_mock_work_mode;
}

int media_manager_is_playback_work_mode(int work_mode)
{
    return work_mode == MOCK_WORK_MODE_PLAYBACK ? 1 : 0;
}

int media_manager_restore_work_mode(int work_mode)
{
    g_mock_work_mode = work_mode;
    MLOG_INFO("media_manager 恢复模式(占位实现): mode=%d", work_mode);
    return MEDIA_MANAGER_OK;
}

int media_manager_set_filter_with_path(int ui_index, const char* isp_bin_path)
{
    int ret = media_manager_set_param_checked(PARAM_ID_FILTER_INDEX, ui_index, "设置滤镜索引");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    MLOG_INFO("media_manager 设置滤镜(占位实现): index=%d path=%s",
        ui_index, (isp_bin_path == NULL) ? "(null)" : isp_bin_path);
    return MEDIA_MANAGER_OK;
}
