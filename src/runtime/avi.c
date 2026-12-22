/*
 * avi.c - the game's cut scenes. ROADRASH.EXE has no video code of its own: it
 * hands each VIDEO\*.AVI (Cinepak video, IMA ADPCM sound) to Windows' MCI
 * "avivideo" driver with mciSendCommandA, which would draw into a child window
 * over the screen: in no DirectDraw frame, and into nothing at all when run
 * --headless. So those MCI commands are answered here: the frames are decoded
 * by the same Windows codec (VfW, iccvid.dll), scaled to the rectangle the game
 * asked for and presented on softdd's primary; the sound goes to waveOut. Any
 * other MCI device goes to Windows.
 */
#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#include <windows.h>
#include <mmsystem.h>
#include <vfw.h>
#include <digitalv.h>
#include <stdio.h>
#include <stdlib.h>
#include "native32.h"
#include "softdd.h"
#include "softdd_int.h"
#include "avi.h"

#define DRIVER_ID 0x5A01   /* the driver, opened first and closed last */
#define MOVIE_ID  0x5A02   /* the open file */

static struct {
    PAVIFILE file;
    PAVISTREAM video, audio;
    AVISTREAMINFOA vi;
    HWND parent, notify;
    RECT dst;              /* x, y, width, height */
    HANDLE thread;
    volatile LONG stop;
} m;

static DWORD frame_ms(LONG f) { return (DWORD)(1000.0 * f * m.vi.dwScale / m.vi.dwRate); }

static void draw(const BITMAPINFOHEADER* b) {
    Surf* s = softdd_dd() ? softdd_dd()->primary : NULL;
    const uint8_t* px = (const uint8_t*)b + b->biSize + b->biClrUsed * 4;
    int stride = (b->biWidth * 3 + 3) & ~3, h = abs(b->biHeight), dw = m.dst.right, dh = m.dst.bottom;
    if (!s || s->bpp != 16 || b->biBitCount != 24) return;
    for (int y = 0; y < dh; y++) {
        int ty = m.dst.top + y, sy = y * h / dh;
        const uint8_t* src = px + (size_t)(b->biHeight > 0 ? h - 1 - sy : sy) * stride;
        uint16_t* d = (uint16_t*)(s->bits + (size_t)ty * s->pitch);
        if (ty < 0 || ty >= s->h) continue;
        for (int x = 0; x < dw; x++) {
            const uint8_t* p = src + x * b->biWidth / dw * 3;
            int tx = m.dst.left + x;
            if (tx >= 0 && tx < s->w) d[tx] = (uint16_t)((p[2] >> 3) << 11 | (p[1] >> 2) << 5 | p[0] >> 3);
        }
    }
    softdd_present_primary();
}

/* The whole sound track in one buffer: the longest film's is 5 MB. */
static HWAVEOUT start_sound(WAVEHDR* hdr) {
    LONG fmtsz = 0, bytes = 0, samples;
    HWAVEOUT out = NULL;
    WAVEFORMATEX* f;
    if (!m.audio || AVIStreamFormatSize(m.audio, 0, &fmtsz) || !(f = calloc(1, fmtsz + sizeof *f))) return NULL;
    samples = AVIStreamLength(m.audio);
    AVIStreamReadFormat(m.audio, 0, f, &fmtsz);
    AVISTREAMINFOA ai;
    AVIStreamInfoA(m.audio, &ai, sizeof ai);
    memset(hdr, 0, sizeof *hdr);
    hdr->lpData = malloc((size_t)samples * ai.dwSampleSize + 1);
    for (LONG at = 0, n, got; hdr->lpData && at < samples; at += got, bytes += n)
        if (AVIStreamRead(m.audio, at, samples - at, hdr->lpData + bytes, (samples - at) * ai.dwSampleSize, &n, &got) || !got) break;
    hdr->dwBufferLength = bytes;
    MMRESULT r = waveOutOpen(&out, WAVE_MAPPER, f, 0, 0, CALLBACK_NULL);
    if (r) { printf("[avi] waveOutOpen %u\n", r); out = NULL; }
    else if (waveOutPrepareHeader(out, hdr, sizeof *hdr) || waveOutWrite(out, hdr, sizeof *hdr)) printf("[avi] no sound\n");
    free(f);
    return out;
}

static DWORD WINAPI play(LPVOID unused) {
    BITMAPINFOHEADER want = { sizeof want, 0, 0, 1, 24, BI_RGB };
    WAVEHDR hdr = { 0 };
    LONG n = AVIStreamLength(m.video), f = 0, drawn = 0;
    (void)unused;
    AVIFileInit();
    want.biWidth = m.vi.rcFrame.right - m.vi.rcFrame.left, want.biHeight = m.vi.rcFrame.bottom - m.vi.rcFrame.top;
    PGETFRAME g = AVIStreamGetFrameOpen(m.video, &want);
    if (!g) printf("[avi] no decoder for the video\n");
    HWAVEOUT snd = g ? start_sound(&hdr) : NULL;
    DWORD t0 = timeGetTime(), end = frame_ms(n);
    while (g && !m.stop && f < n) {
        DWORD now = timeGetTime() - t0;
        if (now < frame_ms(f)) { Sleep(2); continue; }
        while (f + 1 < n && frame_ms(f + 1) <= now) f++;     /* late: skip to the frame that is due */
        BITMAPINFOHEADER* b = AVIStreamGetFrame(g, f++);
        if (b) draw(b), drawn++;
    }
    while (g && !m.stop && timeGetTime() - t0 < end) Sleep(2);
    printf("[avi] %ld of %ld frames in %lu ms%s\n", drawn, n, timeGetTime() - t0, m.stop ? ", stopped" : "");
    if (snd) { waveOutReset(snd); waveOutUnprepareHeader(snd, &hdr, sizeof hdr); waveOutClose(snd); }
    free(hdr.lpData);
    if (g) AVIStreamGetFrameClose(g);
    AVIFileExit();
    if (!m.stop && m.notify) PostMessageA(m.notify, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, MOVIE_ID);
    return 0;
}

static void stop(void) {
    if (!m.thread) return;
    InterlockedExchange(&m.stop, 1);
    WaitForSingleObject(m.thread, 5000);
    CloseHandle(m.thread);
    m.thread = NULL;
}
static void close_movie(void) {
    stop();
    if (m.audio) AVIStreamRelease(m.audio);
    if (m.video) AVIStreamRelease(m.video);
    if (m.file) AVIFileRelease(m.file);
    memset(&m, 0, sizeof m);
}

static MCIERROR WINAPI avi_mciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR parm) {
    static int init;
    if (msg == MCI_OPEN && (flags & MCI_OPEN_TYPE) && !(flags & (MCI_OPEN_TYPE_ID ^ MCI_OPEN_TYPE)) &&
        !lstrcmpiA(((MCI_OPEN_PARMSA*)parm)->lpstrDeviceType, "avivideo")) {
        ((MCI_OPEN_PARMSA*)parm)->wDeviceID = DRIVER_ID;
        return 0;
    }
    if (msg == MCI_OPEN && (flags & MCI_OPEN_ELEMENT) && !(flags & MCI_OPEN_TYPE)) {
        MCI_DGV_OPEN_PARMSA* o = (MCI_DGV_OPEN_PARMSA*)parm;
        if (!init++) AVIFileInit();
        close_movie();
        HRESULT r = AVIFileOpenA(&m.file, o->lpstrElementName, OF_READ | OF_SHARE_DENY_WRITE, NULL);
        if (!r) r = AVIFileGetStream(m.file, &m.video, streamtypeVIDEO, 0);
        if (!r) r = AVIStreamInfoA(m.video, &m.vi, sizeof m.vi);
        printf("[avi] %s -> 0x%08lX\n", o->lpstrElementName, r);
        if (r) { close_movie(); return MCIERR_FILE_NOT_FOUND; }
        AVIFileGetStream(m.file, &m.audio, streamtypeAUDIO, 0);
        m.parent = o->hWndParent;
        m.dst.right = m.vi.rcFrame.right, m.dst.bottom = m.vi.rcFrame.bottom;
        o->wDeviceID = MOVIE_ID;
        return 0;
    }
    if (id == DRIVER_ID) return 0;
    if (id != MOVIE_ID) return mciSendCommandA(id, msg, flags, parm);
    switch (msg) {
    case MCI_WHERE:
        SetRect(&((MCI_DGV_RECT_PARMS*)parm)->rc, 0, 0, m.vi.rcFrame.right, m.vi.rcFrame.bottom);
        break;
    case MCI_PUT:
        if (flags & MCI_DGV_RECT) m.dst = ((MCI_DGV_RECT_PARMS*)parm)->rc;
        break;
    case MCI_STATUS:
        ((MCI_DGV_STATUS_PARMSA*)parm)->dwReturn = (DWORD_PTR)m.parent;   /* asked for its window only */
        break;
    case MCI_PLAY:
        stop();
        m.stop = 0;
        m.notify = (flags & MCI_NOTIFY) ? (HWND)((MCI_GENERIC_PARMS*)parm)->dwCallback : NULL;
        m.thread = CreateThread(NULL, 0, play, NULL, 0, NULL);
        break;
    case MCI_STOP: stop(); break;
    case MCI_CLOSE: close_movie(); break;
    }
    return 0;
}

void avi_install(void) { native32_redirect("mciSendCommandA", (void*)avi_mciSendCommandA); }
