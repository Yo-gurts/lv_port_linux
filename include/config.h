#ifndef __CONFIG_H__
#define __CONFIG_H__

#ifdef __cplusplus
extern "C" {
#endif

/* =======================
 * 资源路径配置
 * ======================= */
#ifndef PROJECT_PATH
#define PROJECT_PATH "/app"
#endif

#define RES_FONT_PATH PROJECT_PATH "/res/fonts"
#define RES_ICON_PATH PROJECT_PATH "/res/icons"
#define RES_ISP_PATH PROJECT_PATH "/res/isp"

/* AI 风格转换类型配置文件：
 * - RES 版随 res/ 打包进 /app/res，作为出厂基线，启动时读一次
 * - DATA 版位于可写分区，每次进入风格预览页检查，存在则整体覆盖基线 */
#define AI_STYLE_INI_RES_PATH PROJECT_PATH "/res/ai_style.ini"
#define AI_STYLE_INI_DATA_PATH "/mnt/data/param/ai_style.ini"

/* =======================
 * 相册路径配置
 * ======================= */

#define VIDEO_ALBUM_VIDEO_PATH "A:/mnt/sd/DCIM/MOVIE/"
#define PHOTO_ALBUM_IMAGE_PATH "A:/mnt/sd/DCIM/PHOTO/"
#define PHOTO_ALBUM_IMAGE_THUMB_PATH "A:/mnt/sd/.thumb/photo_small/"
#define VIDEO_ALBUM_VIDEO_THUMB_PATH "A:/mnt/sd/.thumb/video_small/"
#define VIDEO_ALBUM_VIDEO_SUBPIC_PATH "A:/mnt/sd/.thumb/video_large/"
#define PHOTO_ALBUM_IMAGE_SUBPIC_PATH "A:/mnt/sd/.thumb/photo_large/"

/* =======================
 * 字体配置
 * ======================= */
#define CHINESE_FONT_PATH RES_FONT_PATH "/HarmonyOS_Sans_SC_Regular.ttf"

/* =======================
 * 分辨率配置
 * ======================= */
#define H_RES 640
#define V_RES 480

/* =======================
 * 屏幕配置
 * ======================= */
#define FB_DEV_NAME "/dev/fb0"
#define TOUCH_PANEL_EVENT_PATH "/dev/input/touchscreen"

/* =======================
 * 电源管理配置
 * ======================= */

/* 屏幕空闲超时时间（毫秒） */
#define POWER_MANAGER_SCREEN_IDLE_TIMEOUT_MS 60000

/* =======================
 * 触控手势配置
 * ======================= */

/* 滑动返回边缘阈值（部分页面可能不吃这个配置） */
#define SWIPE_BACK_EDGE_THRESHOLD_PX 40

/* 按下到手势识别的最大时间窗，超时不触发右滑返回 */
#define SWIPE_BACK_PRESS_GESTURE_MAX_MS 800

/* =======================
 * PQ 测试配置
 * ======================= */

/* RNDIS USB 网口固定 IP（PQ 测试页只显示，不可修改） */
#define PQ_TEST_RNDIS_IP "192.168.0.12"
#define PQ_TEST_RNDIS_NETMASK "255.255.255.0"

/* 进程内 isp-tool-daemon JSON-RPC 端口（PQ 工具连接端口），是否启动由
 * CONFIG_PQ_TEST_ISP_TOOL_DAEMON（默认开）决定 */
#define PQ_TEST_ISP_TOOL_DAEMON_PORT 5566

/* PQ 专用媒体模式下 VENC0 的 RTSP 推流地址（server 在板端，IP 即 usb0 固定 IP） */
#define PQ_TEST_RTSP_PORT 8554
#define PQ_TEST_RTSP_STREAM "stream0"
#define PQ_TEST_RTSP_URL "rtsp://" PQ_TEST_RNDIS_IP ":8554/" PQ_TEST_RTSP_STREAM

/* PQ 测试页「保存PQBIN」导出路径：当前 ISP 参数整包导出为 PQ bin（可写分区 /mnt/data） */
#define PQ_TEST_PQBIN_SAVE_PATH "/mnt/data/cvi_sdr_bin"

#ifdef __cplusplus
}
#endif

#endif /* __CONFIG_H__ */
