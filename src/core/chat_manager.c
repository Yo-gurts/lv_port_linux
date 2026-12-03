#include "core/chat_manager.h"

#include "mapi_acap.h"
#include "mapi_ao.h"
#include "media_init.h"
#include "mlog.h"
#include "voice_chat/voice_chat.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHAT_RECORD_MAX_MS 30000 /* 单次录音上限 */
#define CHAT_RECORD_MIN_MS 1000 /* 太短不送云端 */
#define CHAT_REPLY_MAX_MS 60000 /* 等待回复上限 */
#define CHAT_POLL_INTERVAL_MS 20
#define CHAT_AUDIO_IDLE_MS 1500 /* LLM 已结束且音频静默这么久则收尾 */

typedef enum {
    CHAT_CMD_NONE = 0,
    CHAT_CMD_WARMUP,
    CHAT_CMD_RELOAD, /* 重建云端连接（切换音色） */
    CHAT_CMD_RELEASE,
    CHAT_CMD_START,
} chat_cmd_t;

typedef struct {
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    int thread_started;
    int quit;
    int cmd;

    int stop_record;
    int cancel;
    int session_active;

    chat_manager_state_t state;
    char asr_text[CHAT_MANAGER_TEXT_MAX];
    char llm_text[CHAT_MANAGER_TEXT_MAX];
    char error_text[128];
    int voice_index;

    voice_chat_processor_t* proc;
} chat_ctx_t;

static chat_ctx_t g = {
    .mutex = PTHREAD_MUTEX_INITIALIZER,
    .cond = PTHREAD_COND_INITIALIZER,
    .state = CHAT_MANAGER_IDLE,
    .voice_index = 0,
};

static const char* const g_voice_labels[] = { "女声", "男声" };
static const char* const g_voice_names[] = { "longxiaochun_v2", "longnan_v2" };
#define VOICE_COUNT ((int)(sizeof(g_voice_names) / sizeof(g_voice_names[0])))

static uint64_t now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000U + (uint64_t)ts.tv_nsec / 1000000U;
}

static void set_state(chat_manager_state_t state)
{
    chat_manager_state_t old;

    pthread_mutex_lock(&g.mutex);
    old = g.state;
    g.state = state;
    pthread_mutex_unlock(&g.mutex);
    if (old != state) {
        MLOG_INFO("chat_manager: state %d -> %d", (int)old, (int)state);
    }
}

static void set_error(const char* msg)
{
    char text[sizeof(g.error_text)];

    snprintf(text, sizeof(text), "%s", msg ? msg : "未知错误");
    pthread_mutex_lock(&g.mutex);
    g.state = CHAT_MANAGER_ERROR;
    snprintf(g.error_text, sizeof(g.error_text), "%s", text);
    pthread_mutex_unlock(&g.mutex);
    MLOG_ERR("chat_manager: %s", text);
}

static void append_text(char* dst, size_t dst_size, const char* src, size_t len)
{
    size_t used;

    pthread_mutex_lock(&g.mutex);
    used = strlen(dst);
    if (used + len >= dst_size) {
        len = dst_size - 1 - used;
    }
    if (len > 0) {
        memcpy(dst + used, src, len);
        dst[used + len] = '\0';
    }
    pthread_mutex_unlock(&g.mutex);
}

static void destroy_processor(void)
{
    if (g.proc != NULL) {
        voice_chat_destroy(g.proc);
        g.proc = NULL;
    }
}

static int create_processor(void)
{
    voice_chat_params_t params;
    int voice;
    int ret;

    pthread_mutex_lock(&g.mutex);
    voice = g.voice_index;
    pthread_mutex_unlock(&g.mutex);
    if (voice < 0 || voice >= VOICE_COUNT) {
        voice = 0;
    }

    params = voice_chat_default_params();
    params.asr_params.format = "pcm";
    params.asr_params.sample_rate = 16000;
    params.llm_params.model_name = "Sophcam-llm-v1";
    params.llm_params.prompt = "回答不要超过200字。";
    params.tts_params.voice = g_voice_names[voice];
    /* 服务端只认完整枚举名：传 "pcm" 会回 MP3（喂 AO 就是噪声） */
    params.tts_params.format = "PCM_16000HZ_MONO_16BIT";

    voice_chat_processor_t* proc = NULL;
    ret = voice_chat_create(&proc, &params);
    if (ret != VOICE_CHAT_SUCCESS || proc == NULL) {
        MLOG_ERR("voice_chat_create failed: %d", ret);
        return -1;
    }

    g.proc = proc;
    MLOG_INFO("voice_chat connected (voice=%s)", g_voice_names[voice]);
    return 0;
}

static int ensure_processor(void)
{
    if (g.proc != NULL) {
        return 0;
    }
    return create_processor();
}

/* ---------------- 播放 ---------------- */

static MAPI_AO_HANDLE_T ensure_ao(void)
{
    MAPI_AO_HANDLE_T hdl = NULL;

    if (MAPI_AO_GetHandle(&hdl) == 0 && hdl != NULL) {
        return hdl;
    }
    if (MEDIA_AoInit() != 0) {
        return NULL;
    }
    if (MAPI_AO_GetHandle(&hdl) != 0) {
        return NULL;
    }
    return hdl;
}

static void playback_start(MAPI_AO_HANDLE_T ao)
{
    MAPI_AO_Unmute(ao);
    MAPI_AO_SetAmplifier(ao, true);
    MAPI_AO_Start(ao, 0);
}

static void playback_stop(MAPI_AO_HANDLE_T ao)
{
    if (ao == NULL) {
        return;
    }
    MAPI_AO_Stop(ao, 0);
    MAPI_AO_SetAmplifier(ao, false);
}

static int playback_write(MAPI_AO_HANDLE_T ao, void* data, size_t size)
{
    AUDIO_FRAME_S frame;

    if (ao == NULL || size == 0) {
        return -1;
    }

    memset(&frame, 0, sizeof(frame));
    frame.u64VirAddr[0] = (CVI_U8*)data;
    frame.u32Len = (CVI_U32)(size / 2); /* 16bit 单声道：样点数 */
    frame.u64TimeStamp = 0;
    frame.enSoundmode = AUDIO_SOUND_MODE_MONO;
    frame.enBitwidth = AUDIO_BIT_WIDTH_16;

    return MAPI_AO_SendFrame(ao, 0, &frame, 1000);
}

/* ---------------- 会话流程 ---------------- */

static void run_session(void)
{
    MAPI_ACAP_HANDLE_T acap = NULL;
    MAPI_ACAP_ATTR_S attr;
    AUDIO_FRAME_S frame;
    AEC_FRAME_S aec;
    MAPI_AO_HANDLE_T ao = NULL;
    uint64_t t0;
    int ret;
    int frames = 0;
    int canceled = 0;
    int failed = 0;
    int audio_started = 0;
    int llm_done = 0;
    int audio_idle_ms = 0;
    int asr_chunks = 0, llm_chunks = 0, audio_chunks = 0;
    int asr_last_ret = VOICE_CHAT_SUCCESS, llm_last_ret = VOICE_CHAT_SUCCESS;
    int audio_last_ret = VOICE_CHAT_SUCCESS;
    size_t audio_bytes = 0;
    unsigned char abuf[8192];
    char text[1024];

    pthread_mutex_lock(&g.mutex);
    g.session_active = 1;
    pthread_mutex_unlock(&g.mutex);

    if (ensure_processor() != 0) {
        set_error("网络连接失败");
        goto out_session;
    }

    memset(&attr, 0, sizeof(attr));
    attr.channel = 2; /* VQE 要求双声道输入 */
    attr.enSampleRate = AUDIO_SAMPLE_RATE_16000;
    attr.u32PtNumPerFrm = 640; /* 40ms @16k */
    attr.bVqeOn = 1;
    attr.AudioChannel = 1; /* 输出单声道 */
    attr.volume = 24;

    if (MAPI_ACAP_Init(&acap, &attr) != MAPI_SUCCESS) {
        set_error("麦克风打开失败");
        goto out_session;
    }
    if (MAPI_ACAP_Start(acap) != MAPI_SUCCESS) {
        set_error("麦克风启动失败");
        MAPI_ACAP_Deinit(acap);
        acap = NULL;
        goto out_session;
    }

    set_state(CHAT_MANAGER_RECORDING);
    t0 = now_ms();
    while (1) {
        int stop;
        uint64_t elapsed;

        pthread_mutex_lock(&g.mutex);
        stop = g.stop_record || g.cancel;
        pthread_mutex_unlock(&g.mutex);

        elapsed = now_ms() - t0;
        if (stop || elapsed >= CHAT_RECORD_MAX_MS) {
            break;
        }

        if (MAPI_ACAP_GetFrame(acap, &frame, &aec) != MAPI_SUCCESS) {
            usleep(10000);
            continue;
        }

        /* create 返回时 WS 已连接但 chat.update 初始化尚未完成，此时 send 返回
         * NOT_CONNECTED，稍等重试，避免丢掉开头音频。 */
        {
            int tries = 0;
            size_t bytes = (size_t)frame.u32Len * 2; /* 单声道 16bit */
            while ((ret = voice_chat_send_frame(g.proc, frame.u64VirAddr[0], bytes)) == VOICE_CHAT_NOT_CONNECTED && tries++ < 20) {
                usleep(50000);
            }
            if (ret == VOICE_CHAT_SUCCESS) {
                frames++;
                if (frames % 100 == 0) {
                    MLOG_INFO("chat: recording frames=%d", frames);
                }
            }
        }
        MAPI_ACAP_ReleaseFrame(acap, &frame, &aec);
    }

    MAPI_ACAP_Stop(acap);
    MAPI_ACAP_Deinit(acap);
    acap = NULL;

    pthread_mutex_lock(&g.mutex);
    canceled = g.cancel;
    pthread_mutex_unlock(&g.mutex);
    if (canceled) {
        goto out_session;
    }

    if (frames == 0 || now_ms() - t0 < CHAT_RECORD_MIN_MS) {
        set_error("说话时间太短");
        goto out_session;
    }

    ret = voice_chat_send_finish(g.proc);
    if (ret != VOICE_CHAT_SUCCESS) {
        set_error("发送失败，请检查网络");
        goto out_session;
    }

    set_state(CHAT_MANAGER_THINKING);
    t0 = now_ms();
    while (1) {
        size_t size;
        int stop;

        pthread_mutex_lock(&g.mutex);
        stop = g.cancel;
        pthread_mutex_unlock(&g.mutex);
        if (stop || now_ms() - t0 > CHAT_REPLY_MAX_MS) {
            MLOG_INFO("chat: reply loop exit cancel=%d timeout=%d", stop, now_ms() - t0 > CHAT_REPLY_MAX_MS);
            canceled = stop;
            break;
        }

        /* ASR 文本（增量累积） */
        size = sizeof(text) - 1;
        memset(text, 0, sizeof(text));
        ret = voice_chat_get_asr_text(g.proc, text, &size);
        if (ret < 0 && ret != VOICE_CHAT_BUFFER_EMPTY && ret != VOICE_CHAT_BUFFER_TOO_SMALL && ret != asr_last_ret) {
            MLOG_WARN("chat: asr ret=%d", ret);
        }
        asr_last_ret = ret;
        if (ret == VOICE_CHAT_SUCCESS && size > 0) {
            MLOG_INFO("chat: asr +%u: %s", (unsigned)size, text);
            append_text(g.asr_text, sizeof(g.asr_text), text, size);
            asr_chunks++;
        }

        /* LLM 文本（增量累积） */
        size = sizeof(text) - 1;
        memset(text, 0, sizeof(text));
        ret = voice_chat_get_llm_text(g.proc, text, &size);
        if (ret < 0 && ret != VOICE_CHAT_BUFFER_EMPTY && ret != VOICE_CHAT_BUFFER_TOO_SMALL && ret != llm_last_ret) {
            MLOG_WARN("chat: llm ret=%d", ret);
        }
        llm_last_ret = ret;
        if (ret == VOICE_CHAT_SUCCESS && size > 0) {
            MLOG_INFO("chat: llm +%u: %s", (unsigned)size, text);
            append_text(g.llm_text, sizeof(g.llm_text), text, size);
            llm_chunks++;
        } else if (ret == VOICE_CHAT_CHAT_COMPLETED) {
            llm_done = 1;
        }

        /* TTS 音频 */
        size = sizeof(abuf);
        ret = voice_chat_get_audio(g.proc, abuf, &size);
        if (ret == VOICE_CHAT_SUCCESS && size > 0) {
            if (audio_chunks == 0) {
                MLOG_INFO("chat: first audio chunk %u bytes", (unsigned)size);
            }
            audio_chunks++;
            audio_bytes += size;
            if (!audio_started) {
                ao = ensure_ao();
                if (ao != NULL) {
                    playback_start(ao);
                    audio_started = 1;
                    set_state(CHAT_MANAGER_SPEAKING);
                } else {
                    MLOG_ERR("chat_manager: AO open failed");
                }
            }
            if (playback_write(ao, abuf, size) != 0) {
                MLOG_ERR("chat_manager: AO send frame failed (chunk %u bytes)", (unsigned)size);
                break;
            }
            audio_idle_ms = 0;
        } else if (ret == VOICE_CHAT_CHAT_COMPLETED) {
            MLOG_INFO("chat: audio completed (chunks=%d bytes=%u)", audio_chunks, (unsigned)audio_bytes);
            break;
        } else {
            if (ret < 0 && ret != VOICE_CHAT_BUFFER_TOO_SMALL && ret != VOICE_CHAT_BUFFER_EMPTY && ret != audio_last_ret) {
                MLOG_WARN("chat: audio ret=%d", ret);
            }
            audio_last_ret = ret;
            audio_idle_ms += CHAT_POLL_INTERVAL_MS;
            if (llm_done && audio_idle_ms >= CHAT_AUDIO_IDLE_MS) {
                break;
            }
        }

        usleep(CHAT_POLL_INTERVAL_MS * 1000);
    }

out_session:
    if (acap != NULL) {
        MAPI_ACAP_Stop(acap);
        MAPI_ACAP_Deinit(acap);
    }
    if (audio_started) {
        playback_stop(ao);
    }

    if (canceled) {
        /* 被打断：清掉云端残留的 llm/tts，连接也不可复用 */
        if (g.proc != NULL) {
            voice_chat_cancel(g.proc);
        }
        destroy_processor();
    }

    pthread_mutex_lock(&g.mutex);
    g.session_active = 0;
    g.stop_record = 0;
    g.cancel = 0;
    failed = (g.state == CHAT_MANAGER_ERROR);
    if (!failed) {
        g.state = CHAT_MANAGER_IDLE;
    }
    pthread_mutex_unlock(&g.mutex);

    /* 网络/发送异常后连接状态不可信，下次重新建连 */
    if (failed) {
        destroy_processor();
    }

    MLOG_INFO("chat: session end frames=%d asr=%uB/%dch llm=%uB/%dch audio=%uB/%dch state=%d",
        frames, (unsigned)strlen(g.asr_text), asr_chunks, (unsigned)strlen(g.llm_text), llm_chunks, (unsigned)audio_bytes,
        audio_chunks, (int)g.state);
}

static void* chat_worker(void* arg)
{
    (void)arg;

    while (1) {
        int cmd;

        pthread_mutex_lock(&g.mutex);
        while (!g.quit && g.cmd == CHAT_CMD_NONE) {
            pthread_cond_wait(&g.cond, &g.mutex);
        }
        if (g.quit) {
            pthread_mutex_unlock(&g.mutex);
            break;
        }
        cmd = g.cmd;
        g.cmd = CHAT_CMD_NONE;
        pthread_mutex_unlock(&g.mutex);

        switch (cmd) {
        case CHAT_CMD_WARMUP:
            if (ensure_processor() != 0) {
                set_error("网络连接失败");
            }
            break;
        case CHAT_CMD_RELOAD:
            destroy_processor();
            if (ensure_processor() != 0) {
                set_error("网络连接失败");
            }
            break;
        case CHAT_CMD_RELEASE:
            destroy_processor();
            break;
        case CHAT_CMD_START:
            run_session();
            break;
        default:
            break;
        }
    }

    destroy_processor();
    return NULL;
}

/* ---------------- 对外接口 ---------------- */

int chat_manager_init(void)
{
    pthread_mutex_lock(&g.mutex);
    if (g.thread_started) {
        pthread_mutex_unlock(&g.mutex);
        return 0;
    }
    g.quit = 0;
    g.cmd = CHAT_CMD_NONE;
    pthread_mutex_unlock(&g.mutex);

    if (pthread_create(&g.thread, NULL, chat_worker, NULL) != 0) {
        MLOG_ERR("chat_manager: worker create failed");
        return -1;
    }

    pthread_mutex_lock(&g.mutex);
    g.thread_started = 1;
    pthread_mutex_unlock(&g.mutex);
    return 0;
}

void chat_manager_deinit(void)
{
    int join = 0;

    pthread_mutex_lock(&g.mutex);
    if (g.thread_started) {
        g.quit = 1;
        g.cancel = 1;
        g.stop_record = 1;
        pthread_cond_signal(&g.cond);
        join = 1;
    }
    pthread_mutex_unlock(&g.mutex);

    if (join) {
        pthread_join(g.thread, NULL);
    }

    pthread_mutex_lock(&g.mutex);
    g.thread_started = 0;
    g.state = CHAT_MANAGER_IDLE;
    pthread_mutex_unlock(&g.mutex);
}

void chat_manager_warmup(void)
{
    pthread_mutex_lock(&g.mutex);
    if (g.cmd == CHAT_CMD_NONE) {
        g.cmd = CHAT_CMD_WARMUP;
        pthread_cond_signal(&g.cond);
    }
    pthread_mutex_unlock(&g.mutex);
}

void chat_manager_release(void)
{
    pthread_mutex_lock(&g.mutex);
    g.cmd = CHAT_CMD_RELEASE;
    pthread_cond_signal(&g.cond);
    pthread_mutex_unlock(&g.mutex);
}

int chat_manager_start_record(void)
{
    pthread_mutex_lock(&g.mutex);
    if (g.state == CHAT_MANAGER_RECORDING || g.state == CHAT_MANAGER_THINKING || g.state == CHAT_MANAGER_SPEAKING) {
        pthread_mutex_unlock(&g.mutex);
        return -1;
    }
    g.asr_text[0] = '\0';
    g.llm_text[0] = '\0';
    g.error_text[0] = '\0';
    g.state = CHAT_MANAGER_RECORDING;
    g.stop_record = 0;
    g.cancel = 0;
    g.cmd = CHAT_CMD_START;
    pthread_cond_signal(&g.cond);
    pthread_mutex_unlock(&g.mutex);
    return 0;
}

int chat_manager_stop_record(void)
{
    pthread_mutex_lock(&g.mutex);
    if (g.state != CHAT_MANAGER_RECORDING) {
        pthread_mutex_unlock(&g.mutex);
        return -1;
    }
    g.stop_record = 1;
    pthread_cond_signal(&g.cond);
    pthread_mutex_unlock(&g.mutex);
    return 0;
}

void chat_manager_interrupt(void)
{
    pthread_mutex_lock(&g.mutex);
    g.cancel = 1;
    pthread_cond_signal(&g.cond);
    pthread_mutex_unlock(&g.mutex);
}

int chat_manager_set_voice(int index)
{
    if (index < 0 || index >= VOICE_COUNT) {
        return -1;
    }

    pthread_mutex_lock(&g.mutex);
    if (g.state == CHAT_MANAGER_RECORDING || g.state == CHAT_MANAGER_THINKING || g.state == CHAT_MANAGER_SPEAKING) {
        pthread_mutex_unlock(&g.mutex);
        return -1;
    }
    if (g.voice_index != index) {
        g.voice_index = index;
        g.cmd = CHAT_CMD_RELOAD;
        pthread_cond_signal(&g.cond);
    }
    pthread_mutex_unlock(&g.mutex);
    return 0;
}

int chat_manager_voice_count(void)
{
    return VOICE_COUNT;
}

const char* chat_manager_voice_label(int index)
{
    if (index < 0 || index >= VOICE_COUNT) {
        return "";
    }
    return g_voice_labels[index];
}

void chat_manager_snapshot(chat_manager_snapshot_t* out)
{
    if (out == NULL) {
        return;
    }

    pthread_mutex_lock(&g.mutex);
    out->state = g.state;
    snprintf(out->asr_text, sizeof(out->asr_text), "%s", g.asr_text);
    snprintf(out->llm_text, sizeof(out->llm_text), "%s", g.llm_text);
    snprintf(out->error_text, sizeof(out->error_text), "%s", g.error_text);
    out->voice_index = g.voice_index;
    pthread_mutex_unlock(&g.mutex);
}
