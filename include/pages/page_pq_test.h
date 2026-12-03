#ifndef __PAGE_PQ_TEST_H__
#define __PAGE_PQ_TEST_H__

#include "core/page_manager.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_obj_t* container;
    lv_obj_t* title_label;
    lv_obj_t* save_btn; /* 右上角：保存 PQBIN（预览就绪前禁用） */
    lv_obj_t* status_label; /* 底部多行状态：进入进度 / RTSP 地址(含 RNDIS IP) / PQ server 状态 */

    uint8_t step; /* 在途步骤 pq_step_t；PQ_STEP_IDLE 表示无在途 */
    uint8_t waiting; /* 1=有一个异步 media 操作在途 */
    uint8_t preview_ready; /* 1=已进入拍照预览（可能仍是原分辨率） */
    uint8_t server_started; /* 1=进程内 isp-tool-daemon server 已启动 */
    uint8_t back_pending; /* 1=已请求返回，待在途操作完成后收尾 */
    uint8_t auto_sleep_disabled;
    uint8_t pq_mode_on; /* 1=已切入 PQ 专用媒体模式（退出时需恢复） */
} page_pq_test_data_t;

void page_pq_test_create(void);
void page_pq_test_destroy(void);
void page_pq_test_show(void);
void page_pq_test_hide(void);
void page_pq_test_update(void);

#ifdef __cplusplus
}
#endif

#endif /* __PAGE_PQ_TEST_H__ */
