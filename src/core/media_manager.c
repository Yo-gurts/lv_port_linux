#include "core/media_manager.h"
#include "config.h"
#include "core/file_manager.h"
#include "core/key_manager.h"
#include "core/message_manager.h"
#include "core/param_manager.h"
#include "cvi_bin.h"
#include "lvgl.h"
#include "mlog.h"
#include "mode.h"
#include "osal.h"
#include "param.h"
#include "ui/top_notice.h"
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef PQ_TEST_ISP_TOOL_DAEMON
#include "cvi_ispd2.h"
#endif

#define USB_GADGET_FUNC_DIR "/tmp/usb/usb_gadget/cvitek/functions"

#define MEDIA_MANAGER_TAKE_PHOTO_TIMEOUT_MS 5000U
#define MEDIA_MANAGER_MODE_SWITCH_TIMEOUT_MS 3000U
#define MEDIA_MANAGER_SETTING_TIMEOUT_MS 3000U
#define MEDIA_MANAGER_FORMAT_TIMEOUT_MS 20000U

typedef int (*media_op_handler_t)(int32_t args);
static int media_manager_set_filter_impl(int ui_index, const char* isp_bin_path);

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
        MLOG_ERR("%s失败: value=%d ret=%d", what, value, ret);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

static int media_manager_can_format_storage(void)
{
    switch (MODEMNG_GetCardState()) {
    case CARD_STATE_AVAILABLE:
    case CARD_STATE_FORMATED:
    case CARD_STATE_FULL_SPACE:
        return 1;
    default:
        return 0;
    }
}

static int handle_switch_to_photo_mode(int32_t args)
{
    (void)args;
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;
    uint8_t blocked_prev = 0;

    msg.topic = EVENT_MODEMNG_MODESWITCH;
    msg.arg1 = WORK_MODE_PHOTO;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_MODE_SWITCH_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("切换到拍照模式失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求切换到拍照模式");
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_boot_mode(int32_t args)
{
    (void)args;
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;
    uint8_t blocked_prev = 0;

    msg.topic = EVENT_MODEMNG_MODESWITCH;
    msg.arg1 = WORK_MODE_BOOT;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_MODE_SWITCH_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("切换到boot模式失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求切换到boot模式");
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_video_mode(int32_t args)
{
    (void)args;
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;
    uint8_t blocked_prev = 0;

    msg.topic = EVENT_MODEMNG_MODESWITCH;
    msg.arg1 = WORK_MODE_MOVIE;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_MODE_SWITCH_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("切换到录像模式失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求切换到录像模式");
    return MEDIA_MANAGER_OK;
}

static int handle_switch_to_playback_mode(int32_t args)
{
    (void)args;
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;
    uint8_t blocked_prev = 0;

    msg.topic = EVENT_MODEMNG_MODESWITCH;
    msg.arg1 = WORK_MODE_PLAYBACK;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_MODE_SWITCH_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("切换到回放模式失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求切换到回放模式");
    return MEDIA_MANAGER_OK;
}

static int handle_start_record(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    (void)args;
    msg.topic = EVENT_MODEMNG_START_REC;
    ret = MODEMNG_SendMessage(&msg);
    if (ret != 0) {
        MLOG_ERR("开始录像消息发送失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求开始录像");
    return MEDIA_MANAGER_OK;
}

static int handle_stop_record(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    (void)args;
    msg.topic = EVENT_MODEMNG_STOP_REC;
    ret = MODEMNG_SendMessage(&msg);
    if (ret != 0) {
        MLOG_ERR("停止录像消息发送失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求停止录像");
    return MEDIA_MANAGER_OK;
}

static int handle_take_photo(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;
    uint8_t blocked_prev = 0;
    char latest_name[FILE_MANAGER_MAX_NAME_LEN] = { 0 };
    char notice_text[96] = { 0 };

    (void)args;

    if (param_manager_get(PARAM_ID_SD_READY) != SD_READY_TRUE) {
        top_notice_show_for("SD卡未就绪", TOP_NOTICE_TYPE_WARNING, 2000);
        MLOG_WARN("拍照失败: SD卡未就绪");
        return MEDIA_MANAGER_ESTATE;
    }

    msg.topic = EVENT_MODEMNG_START_PIV;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_topics_timeout(
        &msg, EVENT_MODEMNG_PHOTO_INDEXED, EVENT_MODEMNG_PHOTO_INDEX_FAILED, MEDIA_MANAGER_TAKE_PHOTO_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("拍照失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    if (file_manager_get_photo_name(0, latest_name, sizeof(latest_name)) == 0 && latest_name[0] != '\0') {
        snprintf(notice_text, sizeof(notice_text), "已拍摄：%s", latest_name);
        top_notice_show_for(notice_text, TOP_NOTICE_TYPE_SUCCESS, 2000);
        MLOG_INFO("拍照成功，最新文件：%s", latest_name);
    }

    return MEDIA_MANAGER_OK;
}

static int handle_focus_once(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    (void)args;

    /* 对齐 dc309：对焦键触发时发送 EVENT_MODEMNG_FOCUS。 */
    msg.topic = EVENT_MODEMNG_FOCUS;
    msg.arg1 = MODEMNG_FOCUS_CMD_ONCE;
    ret = MODEMNG_SendMessage(&msg);
    if (ret != 0) {
        MLOG_ERR("对焦消息发送失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    MLOG_INFO("已触发对焦");
    return MEDIA_MANAGER_OK;
}

static int handle_set_focus_enable(int32_t args)
{
    int enable = (int)args;
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    if (enable != 0 && enable != 1) {
        MLOG_ERR("设置对焦使能参数非法: args=%d", enable);
        return MEDIA_MANAGER_EINVAL;
    }

    msg.topic = EVENT_MODEMNG_FOCUS;
    msg.arg1 = MODEMNG_FOCUS_CMD_SET_ENABLE;
    msg.arg2 = (uint32_t)enable;
    ret = MODEMNG_SendMessage(&msg);
    if (ret != 0) {
        MLOG_ERR("设置对焦使能消息发送失败: enable=%d ret=%d", enable, (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求设置对焦使能: enable=%d", enable);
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
        MLOG_ERR("获取当前音量失败: ret=%d", current_volume);
        return MEDIA_MANAGER_ESTATE;
    }
    target_volume = media_manager_clamp_volume(current_volume + (int)args);
    ret = media_manager_set_param_checked(PARAM_ID_VOLUME, target_volume, "调整系统音量");
    if (ret != MEDIA_MANAGER_OK) {
        MLOG_ERR("调整音量失败: current=%d delta=%d target=%d",
            current_volume, (int)args, target_volume);
    }
    return ret;
}

static int handle_format_storage(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;
    uint8_t blocked_prev = 0;

    (void)args;

    if (!media_manager_can_format_storage()) {
        MLOG_ERR("格式化存储失败: 当前存储状态不允许格式化 card_state=%u", MODEMNG_GetCardState());
        return MEDIA_MANAGER_ESTATE;
    }

    msg.topic = EVENT_MODEMNG_CARD_FORMAT;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_topics_timeout(
        &msg, EVENT_MODEMNG_CARD_FORMAT_SUCCESSED, EVENT_MODEMNG_CARD_FORMAT_FAILED, MEDIA_MANAGER_FORMAT_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("格式化存储失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已完成存储格式化");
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
    int value = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_RESOLUTION, value, "设置拍照分辨率");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_PHOTO_SIZE;
    msg.arg2 = (uint32_t)value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置拍照分辨率消息发送失败: value=%d ret=%d", value, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置拍照分辨率: index=%d", value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_white_balance(int32_t args)
{
    int value = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_WHITE_BALANCE, value, "设置白平衡");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SET_WHITE_BALANCE;
    msg.arg1 = (uint32_t)value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置白平衡消息发送失败: value=%d ret=%d", value, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置白平衡: index=%d", value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_iso(int32_t args)
{
    int value = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_ISO, value, "设置感光度");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SET_ISO;
    msg.arg1 = (uint32_t)value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置感光度消息发送失败: value=%d ret=%d", value, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置感光度: index=%d", value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_exposure(int32_t args)
{
    int value = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_EXPOSURE, value, "设置曝光");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SET_EXPOSURE;
    msg.arg1 = (uint32_t)value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置曝光消息发送失败: value=%d ret=%d", value, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置曝光: index=%d", value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_quality(int32_t args)
{
    int value = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_QUALITY, value, "设置画质");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_PHOTO_QUALITY;
    msg.arg2 = (uint32_t)value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置画质消息发送失败: value=%d ret=%d", value, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置画质: index=%d", value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_face_detection(int32_t args)
{
    int enable = args ? 1 : 0;
    int mode_value = enable; /* 统一语义: 1=开, 0=关 */
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_FACE_DETECTION, enable, "设置人脸检测");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_FACE_DET;
    msg.arg2 = (uint32_t)mode_value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置人脸检测消息发送失败: enable=%d ret=%d", enable, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置人脸检测: enable=%d mode_value=%d", enable, mode_value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_smile_capture(int32_t args)
{
    int enable = args ? 1 : 0;
    int mode_value = enable; /* 统一语义: 1=开, 0=关 */
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_SMILE_CAPTURE, enable, "设置笑脸抓拍");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_FACE_SMILE;
    msg.arg2 = (uint32_t)mode_value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置笑脸抓拍消息发送失败: enable=%d ret=%d", enable, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置笑脸抓拍: enable=%d mode_value=%d", enable, mode_value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_video_resolution(int32_t args)
{
    int value = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_VIDEO_RESOLUTION, value, "设置录像分辨率");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_VIDEO_SIZE;
    msg.arg2 = (uint32_t)value;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置录像分辨率消息发送失败: value=%d ret=%d", value, ret);
        return MEDIA_MANAGER_ESTATE;
    }
    MLOG_INFO("已设置录像分辨率: index=%d", value);
    return MEDIA_MANAGER_OK;
}

static int handle_set_zoom(int32_t args)
{
    int zoom = (int)args;
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };

    ret = media_manager_set_param_checked(PARAM_ID_ZOOM, zoom, "设置变焦倍率");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_LIVEVIEW_ADJUSTFOCUS;
    msg.arg1 = 0;
    snprintf((char*)msg.aszPayload, sizeof(msg.aszPayload), "%d", zoom);
    ret = MODEMNG_SendMessage(&msg);
    if (ret != 0) {
        MLOG_ERR("设置变焦消息发送失败: zoom=%d ret=%d", zoom, (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已请求设置变焦: zoom=%d", zoom);
    return MEDIA_MANAGER_OK;
}

static int handle_set_filter(int32_t args)
{
    return media_manager_set_filter_impl((int)args, NULL);
}

/* PQ 测试：把 USB gadget 重配为 RNDIS+ADB 复合设备并给 usb0 配固定 IP。
 * run_usb.sh stop 会 killall adbd 并拆掉现有 gadget，再按 rndis -> adb 顺序 probe 后 start，
 * Windows 侧既能枚举 RNDIS 网卡又保住 adb。整个过程含脚本内 sleep 1，约 1~2s，
 * 在 UI 线程同步执行（测试页可接受）。已有 rndis 功能时只重配 IP，避免反复重枚举。 */
static int handle_set_usb_rndis(int32_t args)
{
    char cmd[128];
    int32_t ret;

    if (args == 0) {
        MLOG_INFO("PQ 测试: 保留当前 USB 配置");
        return MEDIA_MANAGER_OK;
    }

    if (access(USB_GADGET_FUNC_DIR "/rndis.usb0", F_OK) != 0) {
        MLOG_INFO("PQ 测试: 重配 USB gadget 为 RNDIS+ADB");
        (void)OSAL_FS_System("/etc/run_usb.sh stop");
        (void)OSAL_FS_System("/etc/run_usb.sh probe rndis");
        (void)OSAL_FS_System("/etc/run_usb.sh probe adb");
        ret = OSAL_FS_System("/etc/run_usb.sh start");
        if (ret != 0) {
            MLOG_ERR("PQ 测试: run_usb.sh start 失败 ret=%d", (int)ret);
            return MEDIA_MANAGER_ESTATE;
        }
    }

    snprintf(cmd, sizeof(cmd), "ifconfig usb0 %s netmask %s up", PQ_TEST_RNDIS_IP, PQ_TEST_RNDIS_NETMASK);
    ret = OSAL_FS_System(cmd);
    if (ret != 0) {
        MLOG_ERR("PQ 测试: 配置 usb0 IP 失败 ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    MLOG_INFO("PQ 测试: usb0 已配置 %s", PQ_TEST_RNDIS_IP);
    return MEDIA_MANAGER_OK;
}

/* PQ 测试：导出当前 PQ bin。头部构造与 isp-daemon2 的 WriteISPRegToBinBuffer 一致：
 * 整包长度由 CVI_BIN_GetBinTotalLen 给出，缓冲前 sizeof(CVI_BIN_HEADER) 填 extraInfo，
 * CVI_BIN_ExportBinData 再填各模块数据与 size 表。先写 <path>.tmp 再 rename，避免半截文件。 */
int media_manager_save_pq_bin(const char* path, uint32_t* out_size)
{
    CVI_BIN_HEADER header;
    CVI_U8* buf = NULL;
    CVI_U32 len = 0;
    CVI_S32 ret = 0;
    FILE* fp = NULL;
    char tmp_path[160];
    time_t now;
    struct tm tm_now;

    if (path == NULL || path[0] == '\0') {
        return MEDIA_MANAGER_EINVAL;
    }

    len = CVI_BIN_GetBinTotalLen();
    if (len <= sizeof(CVI_BIN_HEADER)) {
        MLOG_ERR("导出 PQ bin: 总长度异常 %u, ISP 可能未初始化", (unsigned)len);
        return MEDIA_MANAGER_ESTATE;
    }
    buf = (CVI_U8*)calloc(1, len);
    if (buf == NULL) {
        MLOG_ERR("导出 PQ bin: 分配 %u 字节失败", (unsigned)len);
        return MEDIA_MANAGER_ESTATE;
    }

    memset(&header, 0, sizeof(header));
    snprintf((char*)header.extraInfo.Author, sizeof(header.extraInfo.Author), "sophcam");
    snprintf((char*)header.extraInfo.Desc, sizeof(header.extraInfo.Desc), "exported from PQ test page");
    now = time(NULL);
    if (localtime_r(&now, &tm_now) != NULL) {
        strftime((char*)header.extraInfo.Time, sizeof(header.extraInfo.Time), "%Y-%m-%d %H:%M:%S", &tm_now);
    }
    memcpy(buf, &header, sizeof(header));

    ret = CVI_BIN_ExportBinData(buf, len);
    if (ret != 0) {
        MLOG_ERR("导出 PQ bin: CVI_BIN_ExportBinData 失败 ret=0x%x", (unsigned)ret);
        free(buf);
        return MEDIA_MANAGER_ESTATE;
    }

    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    fp = fopen(tmp_path, "wb");
    if (fp == NULL) {
        MLOG_ERR("导出 PQ bin: 打开 %s 失败: %s", tmp_path, strerror(errno));
        free(buf);
        return MEDIA_MANAGER_ESTATE;
    }
    if (fwrite(buf, 1, len, fp) != len) {
        MLOG_ERR("导出 PQ bin: 写入 %s 失败: %s", tmp_path, strerror(errno));
        fclose(fp);
        unlink(tmp_path);
        free(buf);
        return MEDIA_MANAGER_ESTATE;
    }
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    free(buf);

    if (rename(tmp_path, path) != 0) {
        MLOG_ERR("导出 PQ bin: rename 到 %s 失败: %s", path, strerror(errno));
        unlink(tmp_path);
        return MEDIA_MANAGER_ESTATE;
    }
    (void)OSAL_FS_System("sync");

    if (out_size != NULL) {
        *out_size = (uint32_t)len;
    }
    MLOG_INFO("导出 PQ bin: %s (%u 字节)", path, (unsigned)len);
    return MEDIA_MANAGER_OK;
}

/* PQ 测试：同步切换 PQ 专用媒体模式（录像模式下）。走 EVENT_MODEMNG_SETTING/PARAM_MENU_VIDEO_PQ_MODE，
 * 底层重建 VPSS/VENC 管线（约 1s），期间屏蔽 TP 与按键，与 handle_set_photo_resolution 一致。 */
static int handle_set_pq_media_mode(int32_t args)
{
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;
    int32_t ret = 0;

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_VIDEO_PQ_MODE;
    msg.arg2 = (args != 0) ? 1U : 0U;
    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("切换 PQ 媒体模式消息发送失败: enable=%d ret=%d", (int)args, (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    MLOG_INFO("已%s PQ 专用媒体模式", args ? "进入" : "退出");
    return MEDIA_MANAGER_OK;
}

/* PQ 测试：启停进程内 isp-tool-daemon JSON-RPC server（libcvi_ispd2），需在 ISP 已初始化
 * (已进拍照/录像模式) 后启动。幂等；CONFIG_PQ_TEST_ISP_TOOL_DAEMON 关闭时返回不支持。 */
static int handle_set_pq_tool_server(int32_t args)
{
#ifdef PQ_TEST_ISP_TOOL_DAEMON
    static bool started = false;

    if (args != 0) {
        if (!started) {
            isp_daemon2_init(PQ_TEST_ISP_TOOL_DAEMON_PORT);
            started = true;
            MLOG_INFO("PQ 测试: isp-tool-daemon server 已启动, 端口 %d", PQ_TEST_ISP_TOOL_DAEMON_PORT);
        }
    } else if (started) {
        isp_daemon2_uninit();
        started = false;
        MLOG_INFO("PQ 测试: isp-tool-daemon server 已停止");
    }
    return MEDIA_MANAGER_OK;
#else
    (void)args;
    MLOG_WARN("PQ 测试: CONFIG_PQ_TEST_ISP_TOOL_DAEMON 未开, 不启动 isp-tool-daemon server");
    return MEDIA_MANAGER_EUNSUP;
#endif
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
        MLOG_WARN("非法操作: %d", op);
        return MEDIA_MANAGER_EINVAL;
    }

    handler = g_media_handlers[op];
    if (handler == NULL) {
        MLOG_WARN("不支持的操作: %d", op);
        return MEDIA_MANAGER_EUNSUP;
    }

    return handler(args);
}

/* 异步模式切换：把「EventHub 线程回包 -> UI 线程回调」的跨线程 hop 收在本层，
 * 对上层只暴露模式无关的 media_switch_done_cb_t。msg_processed 门保证同一时刻仅一个
 * 在途请求，故单槽 static 存 done_cb/result 足够。
 * LVGL 单线程：EventHub 线程绝不能碰 lv_async_call（会与 UI 线程 lv_timer_handler
 * 并发操作 LVGL 内存池/timer 链表致崩）。改为 EventHub 线程持锁置 pending，
 * UI 线程 media_manager_poll() 消费并在 UI 上下文回调，仿 param_manager 既有范式。 */
static pthread_mutex_t g_switch_mutex = PTHREAD_MUTEX_INITIALIZER;
static media_switch_done_cb_t g_switch_done_cb = NULL;
static int g_switch_result = 0;
static bool g_switch_pending = false;

/* EventHub 线程：回包到达，持锁记录结果并置 pending（不碰任何 LVGL）。 */
static int32_t mm_switch_result_cb(EVENT_S* evt)
{
    int result = (evt != NULL) ? evt->s32Result : MEDIA_MANAGER_ESTATE;

    pthread_mutex_lock(&g_switch_mutex);
    g_switch_result = result;
    g_switch_pending = true;
    pthread_mutex_unlock(&g_switch_mutex);
    return result;
}

/* 发起一次异步模式切换：组 msg 后 send_async，回包走 mm_switch_result_cb。
 * 不屏蔽 TP（异步切换正是为了 UI 全程可响应）。 */
static int media_manager_send_switch_async(int32_t work_mode)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    msg.topic = EVENT_MODEMNG_MODESWITCH;
    msg.arg1 = work_mode;
    ret = message_manager_send_async(&msg, mm_switch_result_cb);
    if (ret != 0) {
        MLOG_ERR("异步切换发送失败: work_mode=%d ret=%d", (int)work_mode, (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

/* 异步设置拍照分辨率：先设 param，再走与模式切换同一套回包->poll 机制（EVENT_MODEMNG_SETTING），
 * 完成时经 mm_switch_result_cb 置 pending，UI 线程 poll 回调。args 为分辨率档位下标。
 * 与同步 handle_set_photo_resolution 的区别仅在于用 send_async 且不屏蔽 TP。 */
static int media_manager_send_set_photo_resolution_async(int32_t index)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    ret = media_manager_set_param_checked(PARAM_ID_RESOLUTION, (int)index, "设置拍照分辨率");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_PHOTO_SIZE;
    msg.arg2 = (uint32_t)index;
    ret = message_manager_send_async(&msg, mm_switch_result_cb);
    if (ret != 0) {
        MLOG_ERR("异步设置拍照分辨率发送失败: index=%d ret=%d", (int)index, (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

/* 异步 handler：与同步 handle_switch_to_*_mode 并行，op->WORK_MODE 映射同样收在各自 handler 里。
 * args 仅分辨率下发使用（模式切换忽略）。 */
typedef int (*media_async_handler_t)(int32_t args);

static int handle_switch_to_photo_mode_async(int32_t args)
{
    (void)args;
    return media_manager_send_switch_async(WORK_MODE_PHOTO);
}

static int handle_switch_to_boot_mode_async(int32_t args)
{
    (void)args;
    return media_manager_send_switch_async(WORK_MODE_BOOT);
}

static int handle_switch_to_video_mode_async(int32_t args)
{
    (void)args;
    return media_manager_send_switch_async(WORK_MODE_MOVIE);
}

static int handle_set_photo_resolution_async(int32_t args)
{
    return media_manager_send_set_photo_resolution_async(args);
}

/* 异步切换 PQ 专用媒体模式：与分辨率切换同一套 EVENT_MODEMNG_SETTING 回包->poll 机制，不屏蔽 TP。 */
static int handle_set_pq_media_mode_async(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_VIDEO_PQ_MODE;
    msg.arg2 = (args != 0) ? 1U : 0U;
    ret = message_manager_send_async(&msg, mm_switch_result_cb);
    if (ret != 0) {
        MLOG_ERR("异步切换 PQ 媒体模式发送失败: enable=%d ret=%d", (int)args, (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

/* 标记一次「立即完成」：给 fire-and-forget 操作用。发完消息后置 pending，
 * media_manager_poll 下一帧即在 UI 线程回调 done_cb 推进。result 恒 0（成功）。 */
static void mm_mark_done_immediately(void)
{
    pthread_mutex_lock(&g_switch_mutex);
    g_switch_result = 0;
    g_switch_pending = true;
    pthread_mutex_unlock(&g_switch_mutex);
}

/* 异步开始/停止录像：底层 fire-and-forget，不回完成 topic（同产品 page_video 用同步 execute、
 * 发完即认为完成）。故发完消息立即标记完成，由 poll 回调推进，不等任何回包。 */
static int handle_start_record_async(int32_t args)
{
    MESSAGE_S msg = { 0 };

    (void)args;
    msg.topic = EVENT_MODEMNG_START_REC;
    if (MODEMNG_SendMessage(&msg) != 0) {
        MLOG_ERR("异步开始录像发送失败");
        return MEDIA_MANAGER_ESTATE;
    }
    mm_mark_done_immediately();
    return MEDIA_MANAGER_OK;
}

static int handle_stop_record_async(int32_t args)
{
    MESSAGE_S msg = { 0 };

    (void)args;
    msg.topic = EVENT_MODEMNG_STOP_REC;
    if (MODEMNG_SendMessage(&msg) != 0) {
        MLOG_ERR("异步停止录像发送失败");
        return MEDIA_MANAGER_ESTATE;
    }
    mm_mark_done_immediately();
    return MEDIA_MANAGER_OK;
}

/* 异步设置录像分辨率：先设 param，再走与拍照分辨率同一套 EVENT_MODEMNG_SETTING 回包->poll 机制。 */
static int handle_set_video_resolution_async(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret;

    ret = media_manager_set_param_checked(PARAM_ID_VIDEO_RESOLUTION, (int)args, "设置录像分辨率");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_VIDEO_SIZE;
    msg.arg2 = (uint32_t)args;
    if (message_manager_send_async(&msg, mm_switch_result_cb) != 0) {
        MLOG_ERR("异步设置录像分辨率发送失败: index=%d", (int)args);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

/* 前后摄切换：请求 EVENT_MODEMNG_SETTING(arg1=PARAM_MENU_SENSOR_SWITCH)，mode 层在同一个
 * 消息处理里关闭-交换 sensor/vcap 参数-重开 pipeline，回包经 mm_switch_result_cb -> poll。 */
static int handle_switch_sensor_async(int32_t args)
{
    MESSAGE_S msg = { 0 };
    int32_t ret = 0;

    (void)args;
    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = PARAM_MENU_SENSOR_SWITCH;
    ret = message_manager_send_async(&msg, mm_switch_result_cb);
    if (ret != 0) {
        MLOG_ERR("异步切换前后摄发送失败: ret=%d", (int)ret);
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

/* 异步拍照：请求 topic=START_PIV，完成回包 topic=PHOTO_INDEXED/FAILED（异于请求 topic），
 * 故须用 send_async_topics 按结果 topic 匹配。回包经 mm_switch_result_cb 记 s32Result
 * （PHOTO_INDEXED=0 成功 / FAILED 非0）-> poll 回调。不阻塞 UI，也不 block TP。 */
static int handle_take_photo_async(int32_t args)
{
    MESSAGE_S msg = { 0 };

    (void)args;

    if (param_manager_get(PARAM_ID_SD_READY) != SD_READY_TRUE) {
        top_notice_show_for("SD卡未就绪", TOP_NOTICE_TYPE_WARNING, 2000);
        MLOG_WARN("异步拍照失败: SD卡未就绪");
        return MEDIA_MANAGER_ESTATE;
    }

    msg.topic = EVENT_MODEMNG_START_PIV;
    if (message_manager_send_async_topics(
            &msg, EVENT_MODEMNG_PHOTO_INDEXED, EVENT_MODEMNG_PHOTO_INDEX_FAILED, mm_switch_result_cb)
        != 0) {
        MLOG_ERR("异步拍照发送失败");
        return MEDIA_MANAGER_ESTATE;
    }
    return MEDIA_MANAGER_OK;
}

static const media_async_handler_t g_media_async_handlers[MEDIA_OP_BUTT] = {
    [MEDIA_OP_SWITCH_TO_PHOTO_MODE] = handle_switch_to_photo_mode_async,
    [MEDIA_OP_SWITCH_TO_BOOT_MODE] = handle_switch_to_boot_mode_async,
    [MEDIA_OP_SWITCH_TO_VIDEO_MODE] = handle_switch_to_video_mode_async,
    [MEDIA_OP_SET_PHOTO_RESOLUTION] = handle_set_photo_resolution_async,
    [MEDIA_OP_SET_PQ_MEDIA_MODE] = handle_set_pq_media_mode_async,
    [MEDIA_OP_SET_VIDEO_RESOLUTION] = handle_set_video_resolution_async,
    [MEDIA_OP_START_RECORD] = handle_start_record_async,
    [MEDIA_OP_STOP_RECORD] = handle_stop_record_async,
    [MEDIA_OP_TAKE_PHOTO] = handle_take_photo_async,
    [MEDIA_OP_SWITCH_SENSOR] = handle_switch_sensor_async,
};

int media_manager_execute_async(media_operation_t op, int32_t args, media_switch_done_cb_t done_cb)
{
    media_async_handler_t handler = NULL;
    int ret = 0;

    if (op < 0 || op >= MEDIA_OP_BUTT) {
        MLOG_WARN("异步操作非法: %d", op);
        return MEDIA_MANAGER_EINVAL;
    }

    handler = g_media_async_handlers[op];
    if (handler == NULL) {
        MLOG_WARN("异步操作不支持: %d", op);
        return MEDIA_MANAGER_EUNSUP;
    }

    pthread_mutex_lock(&g_switch_mutex);
    g_switch_done_cb = done_cb;
    g_switch_pending = false; /* 清掉可能残留的上一次 pending */
    pthread_mutex_unlock(&g_switch_mutex);

    ret = handler(args);
    if (ret != MEDIA_MANAGER_OK) {
        pthread_mutex_lock(&g_switch_mutex);
        g_switch_done_cb = NULL; /* 发起失败：清回单槽，避免残留 cb 被下次误触发 */
        pthread_mutex_unlock(&g_switch_mutex);
        return ret;
    }

    MLOG_INFO("已异步请求操作: op=%d", op);
    return MEDIA_MANAGER_OK;
}

/* UI 线程：消费 EventHub 线程置的完成信号并在 UI 上下文回调。仿 param_manager_poll
 * 的「锁内快照+清标志、锁外回调」，回调里可安全调 LVGL。 */
void media_manager_poll(void)
{
    media_switch_done_cb_t cb = NULL;
    int result = 0;

    pthread_mutex_lock(&g_switch_mutex);
    if (g_switch_pending) {
        cb = g_switch_done_cb;
        result = g_switch_result;
        g_switch_pending = false;
        g_switch_done_cb = NULL;
    }
    pthread_mutex_unlock(&g_switch_mutex);

    if (cb != NULL) {
        cb(result);
    }
}

int media_manager_get_current_work_mode(void)
{
    return MODEMNG_GetCurWorkMode();
}

int media_manager_get_sensor_position(void)
{
    PARAM_MEDIA_SNS_ATTR_S sns_attr = { 0 };

    if (PARAM_GetSensorParam(0, &sns_attr) != 0) {
        MLOG_ERR("读取 sensor 参数失败");
        return -1;
    }
    if (sns_attr.SnsChnAttr.u32LaneSwitchPinPol > 1) {
        MLOG_WARN("非法 lane switch 极性: %u", sns_attr.SnsChnAttr.u32LaneSwitchPinPol);
        return -1;
    }

    return (int)sns_attr.SnsChnAttr.u32LaneSwitchPinPol;
}

int media_manager_is_playback_work_mode(int work_mode)
{
    return work_mode == WORK_MODE_PLAYBACK ? 1 : 0;
}

int media_manager_restore_work_mode(int work_mode)
{
    switch (work_mode) {
    case WORK_MODE_BOOT:
        return media_manager_execute(MEDIA_OP_SWITCH_TO_BOOT_MODE, 0);
    case WORK_MODE_PHOTO:
        return media_manager_execute(MEDIA_OP_SWITCH_TO_PHOTO_MODE, 0);
    case WORK_MODE_MOVIE:
        return media_manager_execute(MEDIA_OP_SWITCH_TO_VIDEO_MODE, 0);
    case WORK_MODE_PLAYBACK:
    case WORK_MODE_BUTT:
        return MEDIA_MANAGER_OK;
    default:
        MLOG_WARN("不支持恢复到该模式: %d", work_mode);
        return MEDIA_MANAGER_EUNSUP;
    }
}

static int media_manager_set_filter_impl(int ui_index, const char* isp_bin_path)
{
    int ret = MEDIA_MANAGER_OK;
    MESSAGE_S msg = { 0 };
    uint8_t blocked_prev = 0;

    ret = media_manager_set_param_checked(PARAM_ID_FILTER_INDEX, ui_index, "设置滤镜索引");
    if (ret != MEDIA_MANAGER_OK) {
        return ret;
    }

    msg.topic = EVENT_MODEMNG_SETTING;
    msg.arg1 = (MODEMNG_GetCurWorkMode() == WORK_MODE_MOVIE) ? PARAM_MENU_VIDEO_EFFECT : PARAM_MENU_PHOTO_EFFECT;
    msg.arg2 = (uint32_t)ui_index;
    if (isp_bin_path != NULL) {
        snprintf((char*)msg.aszPayload, sizeof(msg.aszPayload), "%s", isp_bin_path);
    }

    blocked_prev = key_manager_get_block_non_power();
    key_manager_set_block_non_power((uint8_t)(blocked_prev | KEY_INPUT_BLOCK_TP | KEY_INPUT_BLOCK_ADC_KEY2));
    ret = message_manager_send_sync_timeout(&msg, MEDIA_MANAGER_SETTING_TIMEOUT_MS);
    key_manager_set_block_non_power(blocked_prev);
    if (ret != 0) {
        MLOG_ERR("设置滤镜消息发送失败: index=%d path=%s ret=%d",
            ui_index, (isp_bin_path == NULL) ? "(null)" : isp_bin_path, ret);
        return MEDIA_MANAGER_ESTATE;
    }

    MLOG_INFO("已设置滤镜: index=%d path=%s",
        ui_index, (isp_bin_path == NULL) ? "(null)" : isp_bin_path);
    return MEDIA_MANAGER_OK;
}

int media_manager_set_filter_with_path(int ui_index, const char* isp_bin_path)
{
    return media_manager_set_filter_impl(ui_index, isp_bin_path);
}
