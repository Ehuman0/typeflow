#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TF_SAMPLE_RATE 44100
#define TF_CHANNELS 2
#define TF_NUM_BUFS 4
#define TF_BUF_FRAMES 1024

typedef struct {
    CRITICAL_SECTION lock;
    HANDLE thread;
    volatile int running;
    volatile int playing;
    volatile int finished;

    int16_t *pcm;
    size_t total_frames;
    double play_pos;

    float cur_vol;
    float target_vol;
    float cur_speed;
    float target_speed;

    HWAVEOUT hwo;
    WAVEHDR hdrs[TF_NUM_BUFS];
    int16_t bufs[TF_NUM_BUFS][TF_BUF_FRAMES * TF_CHANNELS];
    int mf_started;
} TfAudio;

static TfAudio g_audio = {0};

static float clampf(float x, float lo, float hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static void fill_buffer(int16_t *out, size_t frames) {
    EnterCriticalSection(&g_audio.lock);
    if (!g_audio.playing || g_audio.pcm == NULL || g_audio.total_frames == 0) {
        memset(out, 0, frames * TF_CHANNELS * sizeof(int16_t));
        LeaveCriticalSection(&g_audio.lock);
        return;
    }

    for (size_t i = 0; i < frames; i++) {
        // Smooth exponential ramp (~50ms time constant at 44100Hz)
        g_audio.cur_vol += (g_audio.target_vol - g_audio.cur_vol) * 0.0008f;
        g_audio.cur_speed += (g_audio.target_speed - g_audio.cur_speed) * 0.0008f;

        size_t idx0 = (size_t)g_audio.play_pos;
        if (idx0 >= g_audio.total_frames) {
            g_audio.playing = 0;
            g_audio.finished = 1;
            memset(out + i * TF_CHANNELS, 0, (frames - i) * TF_CHANNELS * sizeof(int16_t));
            break;
        }
        size_t idx1 = (idx0 + 1 < g_audio.total_frames) ? (idx0 + 1) : idx0;
        float frac = (float)(g_audio.play_pos - (double)idx0);

        float l0 = (float)g_audio.pcm[idx0 * 2];
        float r0 = (float)g_audio.pcm[idx0 * 2 + 1];
        float l1 = (float)g_audio.pcm[idx1 * 2];
        float r1 = (float)g_audio.pcm[idx1 * 2 + 1];

        float l = (l0 + (l1 - l0) * frac) * g_audio.cur_vol;
        float r = (r0 + (r1 - r0) * frac) * g_audio.cur_vol;

        if (l > 32767.0f) l = 32767.0f;
        if (l < -32768.0f) l = -32768.0f;
        if (r > 32767.0f) r = 32767.0f;
        if (r < -32768.0f) r = -32768.0f;

        out[i * 2] = (int16_t)l;
        out[i * 2 + 1] = (int16_t)r;

        g_audio.play_pos += (double)g_audio.cur_speed;
    }
    LeaveCriticalSection(&g_audio.lock);
}

static DWORD WINAPI audio_thread_proc(LPVOID param) {
    (void)param;
    while (g_audio.running) {
        int any_written = 0;
        for (int i = 0; i < TF_NUM_BUFS; i++) {
            if (g_audio.hdrs[i].dwFlags & WHDR_DONE) {
                fill_buffer(g_audio.bufs[i], TF_BUF_FRAMES);
                g_audio.hdrs[i].dwFlags &= ~WHDR_DONE;
                waveOutWrite(g_audio.hwo, &g_audio.hdrs[i], sizeof(WAVEHDR));
                any_written = 1;
            }
        }
        if (!any_written) {
            Sleep(5);
        }
    }
    return 0;
}

int32_t tf_audio_init(void) {
    if (g_audio.running) return 0;
    InitializeCriticalSection(&g_audio.lock);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) {
        g_audio.mf_started = 1;
    }

    g_audio.cur_vol = 0.85f;
    g_audio.target_vol = 0.85f;
    g_audio.cur_speed = 1.0f;
    g_audio.target_speed = 1.0f;

    WAVEFORMATEX wfx = {0};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = TF_CHANNELS;
    wfx.nSamplesPerSec = TF_SAMPLE_RATE;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = (wfx.nChannels * wfx.wBitsPerSample) / 8;
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    if (waveOutOpen(&g_audio.hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        return -1;
    }

    for (int i = 0; i < TF_NUM_BUFS; i++) {
        memset(&g_audio.hdrs[i], 0, sizeof(WAVEHDR));
        g_audio.hdrs[i].lpData = (LPSTR)g_audio.bufs[i];
        g_audio.hdrs[i].dwBufferLength = TF_BUF_FRAMES * TF_CHANNELS * sizeof(int16_t);
        waveOutPrepareHeader(g_audio.hwo, &g_audio.hdrs[i], sizeof(WAVEHDR));
        memset(g_audio.bufs[i], 0, g_audio.hdrs[i].dwBufferLength);
        waveOutWrite(g_audio.hwo, &g_audio.hdrs[i], sizeof(WAVEHDR));
    }

    g_audio.running = 1;
    g_audio.thread = CreateThread(NULL, 0, audio_thread_proc, NULL, 0, NULL);
    return 0;
}

int32_t tf_audio_load(const char *utf8_path, size_t path_len) {
    if (!g_audio.running && tf_audio_init() != 0) return -1;
    if (!utf8_path || path_len == 0) return -1;

    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8_path, (int)path_len, NULL, 0);
    if (wlen <= 0) return -1;
    wchar_t *wpath = (wchar_t *)malloc((size_t)(wlen + 1) * sizeof(wchar_t));
    if (!wpath) return -1;
    MultiByteToWideChar(CP_UTF8, 0, utf8_path, (int)path_len, wpath, wlen);
    wpath[wlen] = 0;

    IMFSourceReader *reader = NULL;
    HRESULT hr = MFCreateSourceReaderFromURL(wpath, NULL, &reader);
    free(wpath);
    if (FAILED(hr) || !reader) return -2;

    IMFMediaType *pcmType = NULL;
    hr = MFCreateMediaType(&pcmType);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(pcmType, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(pcmType, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(pcmType, &MF_MT_AUDIO_NUM_CHANNELS, TF_CHANNELS);
        IMFMediaType_SetUINT32(pcmType, &MF_MT_AUDIO_SAMPLES_PER_SECOND, TF_SAMPLE_RATE);
        IMFMediaType_SetUINT32(pcmType, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(pcmType, &MF_MT_AUDIO_BLOCK_ALIGNMENT, TF_CHANNELS * 2);
        IMFMediaType_SetUINT32(pcmType, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, TF_SAMPLE_RATE * TF_CHANNELS * 2);
        hr = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, pcmType);
        IMFMediaType_Release(pcmType);
    }
    if (FAILED(hr)) {
        IMFSourceReader_Release(reader);
        return -3;
    }

    size_t cap_bytes = 1024 * 1024 * 4;
    size_t used_bytes = 0;
    uint8_t *buf = (uint8_t *)malloc(cap_bytes);
    if (!buf) {
        IMFSourceReader_Release(reader);
        return -4;
    }

    for (;;) {
        DWORD flags = 0;
        IMFSample *sample = NULL;
        hr = IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &sample);
        if (FAILED(hr)) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            if (sample) IMFSample_Release(sample);
            break;
        }
        if (sample) {
            IMFMediaBuffer *mb = NULL;
            if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(sample, &mb))) {
                BYTE *data = NULL;
                DWORD len = 0;
                if (SUCCEEDED(IMFMediaBuffer_Lock(mb, &data, NULL, &len)) && len > 0) {
                    if (used_bytes + len > cap_bytes) {
                        size_t next_cap = cap_bytes * 2;
                        while (next_cap < used_bytes + len) next_cap *= 2;
                        uint8_t *nb = (uint8_t *)realloc(buf, next_cap);
                        if (!nb) {
                            IMFMediaBuffer_Unlock(mb);
                            IMFMediaBuffer_Release(mb);
                            IMFSample_Release(sample);
                            free(buf);
                            IMFSourceReader_Release(reader);
                            return -4;
                        }
                        buf = nb;
                        cap_bytes = next_cap;
                    }
                    memcpy(buf + used_bytes, data, len);
                    used_bytes += len;
                    IMFMediaBuffer_Unlock(mb);
                }
                IMFMediaBuffer_Release(mb);
            }
            IMFSample_Release(sample);
        }
    }
    IMFSourceReader_Release(reader);

    EnterCriticalSection(&g_audio.lock);
    if (g_audio.pcm) free(g_audio.pcm);
    g_audio.pcm = (int16_t *)buf;
    g_audio.total_frames = used_bytes / (TF_CHANNELS * sizeof(int16_t));
    g_audio.play_pos = 0.0;
    g_audio.finished = 0;
    LeaveCriticalSection(&g_audio.lock);
    return 0;
}

void tf_audio_play(void) {
    EnterCriticalSection(&g_audio.lock);
    if (g_audio.pcm && g_audio.total_frames > 0) {
        if (g_audio.finished) {
            g_audio.play_pos = 0.0;
            g_audio.finished = 0;
        }
        g_audio.playing = 1;
    }
    LeaveCriticalSection(&g_audio.lock);
}

void tf_audio_pause(void) {
    EnterCriticalSection(&g_audio.lock);
    g_audio.playing = 0;
    LeaveCriticalSection(&g_audio.lock);
}

void tf_audio_stop(void) {
    EnterCriticalSection(&g_audio.lock);
    g_audio.playing = 0;
    g_audio.play_pos = 0.0;
    g_audio.finished = 0;
    LeaveCriticalSection(&g_audio.lock);
}

void tf_audio_set_target(float volume, float speed) {
    EnterCriticalSection(&g_audio.lock);
    g_audio.target_vol = clampf(volume, 0.0f, 1.0f);
    g_audio.target_speed = clampf(speed, 0.4f, 1.5f);
    LeaveCriticalSection(&g_audio.lock);
}

int32_t tf_audio_is_finished(void) {
    EnterCriticalSection(&g_audio.lock);
    int32_t f = g_audio.finished;
    LeaveCriticalSection(&g_audio.lock);
    return f;
}

void tf_audio_shutdown(void) {
    if (!g_audio.running) return;
    g_audio.running = 0;
    if (g_audio.thread) {
        WaitForSingleObject(g_audio.thread, 1000);
        CloseHandle(g_audio.thread);
        g_audio.thread = NULL;
    }
    if (g_audio.hwo) {
        waveOutReset(g_audio.hwo);
        for (int i = 0; i < TF_NUM_BUFS; i++) {
            waveOutUnprepareHeader(g_audio.hwo, &g_audio.hdrs[i], sizeof(WAVEHDR));
        }
        waveOutClose(g_audio.hwo);
        g_audio.hwo = NULL;
    }
    EnterCriticalSection(&g_audio.lock);
    if (g_audio.pcm) {
        free(g_audio.pcm);
        g_audio.pcm = NULL;
    }
    LeaveCriticalSection(&g_audio.lock);
    DeleteCriticalSection(&g_audio.lock);
    if (g_audio.mf_started) {
        MFShutdown();
        g_audio.mf_started = 0;
    }
}

// Opens a native Windows file picker. `filter` uses '|' as separator (e.g. "Documents|*.pdf;*.txt;*.md;*.docx|All|*.*|").
// Writes NUL-separated UTF-8 paths into `out_buf` and returns total bytes written (0 if cancelled, <0 on error).
int32_t tf_open_file_dialog(const char *filter_utf8, size_t filter_len, int32_t multi, char *out_buf, size_t out_cap) {
    if (!out_buf || out_cap < 4) return -1;

    wchar_t wfilter[512];
    int wflen = 0;
    if (filter_utf8 && filter_len > 0) {
        wflen = MultiByteToWideChar(CP_UTF8, 0, filter_utf8, (int)filter_len, wfilter, 510);
    }
    if (wflen <= 0) {
        wcscpy(wfilter, L"All Files\0*.*\0");
    } else {
        wfilter[wflen] = 0;
        wfilter[wflen + 1] = 0;
        for (int i = 0; i < wflen; i++) {
            if (wfilter[i] == L'|') wfilter[i] = 0;
        }
    }

    wchar_t wfile[8192];
    memset(wfile, 0, sizeof(wfile));

    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = wfilter;
    ofn.lpstrFile = wfile;
    ofn.nMaxFile = (DWORD)(sizeof(wfile) / sizeof(wchar_t));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (multi) ofn.Flags |= OFN_ALLOWMULTISELECT;

    if (!GetOpenFileNameW(&ofn)) {
        return 0;
    }

    // If multi-select and multiple files selected, wfile is: dir \0 file1 \0 file2 \0 \0
    size_t first_len = wcslen(wfile);
    if (multi && wfile[first_len + 1] != 0) {
        char dir_utf8[1024];
        int dlen = WideCharToMultiByte(CP_UTF8, 0, wfile, (int)first_len, dir_utf8, sizeof(dir_utf8) - 1, NULL, NULL);
        if (dlen <= 0) return -1;
        dir_utf8[dlen] = 0;

        size_t pos = 0;
        const wchar_t *p = wfile + first_len + 1;
        while (*p != 0) {
            size_t flen = wcslen(p);
            char f_utf8[1024];
            int fl_u8 = WideCharToMultiByte(CP_UTF8, 0, p, (int)flen, f_utf8, sizeof(f_utf8) - 1, NULL, NULL);
            if (fl_u8 > 0) {
                f_utf8[fl_u8] = 0;
                size_t needed = (size_t)dlen + 1 + (size_t)fl_u8 + 1;
                if (pos + needed <= out_cap) {
                    memcpy(out_buf + pos, dir_utf8, (size_t)dlen);
                    pos += (size_t)dlen;
                    out_buf[pos++] = '\\';
                    memcpy(out_buf + pos, f_utf8, (size_t)fl_u8);
                    pos += (size_t)fl_u8;
                    out_buf[pos++] = '\n';
                }
            }
            p += flen + 1;
        }
        return (int32_t)pos;
    } else {
        int u8len = WideCharToMultiByte(CP_UTF8, 0, wfile, (int)first_len, out_buf, (int)(out_cap - 1), NULL, NULL);
        if (u8len <= 0) return -1;
        out_buf[u8len] = 0;
        return (int32_t)u8len;
    }
}

// Runs a command line completely hidden (CREATE_NO_WINDOW) so no CMD window ever flashes.
// Captures stdout into `out_buf` (up to `out_cap - 1` bytes) and returns bytes read (>= 0) on exit code 0,
// or negative error code (-1 spawn failed, -2 non-zero exit code).
int32_t tf_run_hidden(const char *cmd_utf8, size_t cmd_len, char *out_buf, size_t out_cap) {
    if (!cmd_utf8 || cmd_len == 0) return -1;
    if (out_buf && out_cap > 0) out_buf[0] = 0;

    int wlen = MultiByteToWideChar(CP_UTF8, 0, cmd_utf8, (int)cmd_len, NULL, 0);
    if (wlen <= 0) return -1;
    wchar_t *wcmd = (wchar_t *)malloc((size_t)(wlen + 1) * sizeof(wchar_t));
    if (!wcmd) return -1;
    MultiByteToWideChar(CP_UTF8, 0, cmd_utf8, (int)cmd_len, wcmd, wlen);
    wcmd[wlen] = 0;

    SECURITY_ATTRIBUTES sa;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hRead = NULL, hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        free(wcmd);
        return -1;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));

    BOOL ok = CreateProcessW(
        NULL, wcmd, NULL, NULL, TRUE,
        CREATE_NO_WINDOW,
        NULL, NULL, &si, &pi
    );
    free(wcmd);
    CloseHandle(hWrite);

    if (!ok) {
        CloseHandle(hRead);
        return -1;
    }

    size_t total = 0;
    char tmp[2048];
    DWORD nread = 0;
    while (ReadFile(hRead, tmp, sizeof(tmp), &nread, NULL) && nread > 0) {
        if (out_buf && out_cap > 1 && total + 1 < out_cap) {
            size_t room = out_cap - 1 - total;
            size_t copy_n = (size_t)nread < room ? (size_t)nread : room;
            memcpy(out_buf + total, tmp, copy_n);
            total += copy_n;
            out_buf[total] = 0;
        }
    }
    CloseHandle(hRead);

    WaitForSingleObject(pi.hProcess, 60000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (exit_code != 0) return -2;
    return (int32_t)total;
}

// Spawns a detached background command completely hidden (CREATE_NO_WINDOW | DETACHED_PROCESS).
int32_t tf_spawn_detached_hidden(const char *cmd_utf8, size_t cmd_len) {
    if (!cmd_utf8 || cmd_len == 0) return -1;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, cmd_utf8, (int)cmd_len, NULL, 0);
    if (wlen <= 0) return -1;
    wchar_t *wcmd = (wchar_t *)malloc((size_t)(wlen + 1) * sizeof(wchar_t));
    if (!wcmd) return -1;
    MultiByteToWideChar(CP_UTF8, 0, cmd_utf8, (int)cmd_len, wcmd, wlen);
    wcmd[wlen] = 0;

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));

    BOOL ok = CreateProcessW(
        NULL, wcmd, NULL, NULL, FALSE,
        CREATE_NO_WINDOW | DETACHED_PROCESS,
        NULL, NULL, &si, &pi
    );
    free(wcmd);
    if (!ok) return -1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

static BOOL CALLBACK enum_pid_hwnd(HWND hwnd, LPARAM lparam) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(hwnd)) {
        *(HWND *)lparam = hwnd;
        return FALSE;
    }
    return TRUE;
}

// Draws a simple 32x32 rounded keycap logo with a stylized "T|" glyph and attaches it to the app window.
void tf_set_window_icon(void) {
    HWND target = GetActiveWindow();
    if (!target) {
        EnumWindows(enum_pid_hwnd, (LPARAM)&target);
    }
    if (!target) return;

    const int S = 32;
    uint32_t pixels[32 * 32];
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            // Rounded square SDF (radius 7px, margin 2px)
            float dx = (float)(x < 16 ? (9 - x) : (x - 22));
            float dy = (float)(y < 16 ? (9 - y) : (y - 22));
            float ax = dx > 0.0f ? dx : 0.0f;
            float ay = dy > 0.0f ? dy : 0.0f;
            float dist = ax * ax + ay * ay;
            int in_box = (x >= 2 && x <= 29 && y >= 2 && y <= 29) && (dist <= 49.0f);
            if (!in_box) {
                pixels[y * S + x] = 0x00000000u;
                continue;
            }
            // Stylized 'T' + blinking-bar spark on the right
            int in_t_top = (y >= 8 && y <= 11 && x >= 7 && x <= 19);
            int in_t_stem = (y >= 11 && y <= 23 && x >= 11 && x <= 14);
            int in_cursor = (y >= 8 && y <= 23 && x >= 22 && x <= 24);
            if (in_t_top || in_t_stem) {
                pixels[y * S + x] = 0xFFFFFFFFu;
            } else if (in_cursor) {
                pixels[y * S + x] = 0xFFEAB099u;
            } else {
                pixels[y * S + x] = 0xFF6579BEu;
            }
        }
    }

    HBITMAP hColor = CreateBitmap(S, S, 1, 32, pixels);
    HBITMAP hMask = CreateBitmap(S, S, 1, 1, NULL);
    if (hColor && hMask) {
        ICONINFO ii;
        memset(&ii, 0, sizeof(ii));
        ii.fIcon = TRUE;
        ii.hbmColor = hColor;
        ii.hbmMask = hMask;
        HICON hIcon = CreateIconIndirect(&ii);
        if (hIcon) {
            SendMessageW(target, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            SendMessageW(target, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
        }
    }
    if (hColor) DeleteObject(hColor);
    if (hMask) DeleteObject(hMask);
}
