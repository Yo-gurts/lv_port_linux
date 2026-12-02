/* SDL 仿真用的空实现：云端语音链路只在板端可用 */
#include "core/chat_manager.h"

#include <string.h>

int chat_manager_init(void)
{
    return 0;
}

void chat_manager_deinit(void)
{
}

void chat_manager_warmup(void)
{
}

void chat_manager_release(void)
{
}

int chat_manager_start_record(void)
{
    return 0;
}

int chat_manager_stop_record(void)
{
    return 0;
}

void chat_manager_interrupt(void)
{
}

int chat_manager_set_voice(int index)
{
    return index == 0 ? 0 : -1;
}

int chat_manager_voice_count(void)
{
    return 1;
}

const char* chat_manager_voice_label(int index)
{
    (void)index;
    return "女声";
}

void chat_manager_snapshot(chat_manager_snapshot_t* out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->state = CHAT_MANAGER_IDLE;
}
