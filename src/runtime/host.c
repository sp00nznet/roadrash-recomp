/*
 * Road Rash (Papyrus / Electronic Arts, 1996) - static recompilation host.
 *
 * A 32-bit host on pcrecomp's runtime/native32. The game is one exe,
 * ROADRASH.EXE (Visual C++ 4, static CRT), lifted whole. DirectDraw is softdd
 * (softdd.c, from an earlier port), so the desktop's mode never changes and
 * the frame can be shot from its surface.
 *
 * The CD check (docs/STATUS.md): the game looks for a CD-ROM drive that holds
 * \RoadRash\Text\enu.dll. The player's own disc gets a drive letter for
 * the length of the run (DefineDosDevice) that answers as a CD-ROM. Nothing in the
 * binary is patched.
 *
 * Multiplayer is off: TAPI, Winsock and the COM ports answer "not there", so
 * the game never reaches a modem or the network.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "native32.h"
#include "recomp_trace.h"
#include "softdd.h"
#include "softdd_int.h"
#include "avi.h"
#include "window.h"
#include "present/present.h"

#define EXE_BASE 0x00400000u
static BOOL CALLBACK find_window(HWND w, LPARAM out);
/* The window's own style: IsWindowVisible is false for every window of a run
 * started over SSH, whose window station is never on a screen. */
static int shown(HWND w) { return (GetWindowLongA(w, GWL_STYLE) & WS_VISIBLE) != 0; }

/* Input comes from us, not from Windows: from the player's window (window.c),
 * which is on another desktop than the game's, or from a script. */
static int g_synth;

static native32_module_t g_mods[] = {
    { "ROADRASH.EXE", 0x00400000u },
};
#define NMODS ((int)(sizeof g_mods / sizeof g_mods[0]))

static char g_game_dir[MAX_PATH], g_work_dir[MAX_PATH];
static DWORD g_watchdog_s;

#define ARG(n) MEM32(g_esp + 4 + 4 * (n))

/* ---- the game's dialogs: loading and saving, yes or no, the network's -----
 * Windows' own, over the main window; that one is where the player can't see
 * it (window.c). So each runs on a thread of the player's desktop, owned by the
 * player's window and centered on it. The game's thread stands still for it,
 * as good as in the original, whose window a dialog disabled. */
static int g_windowed;
static __declspec(thread) int t_dlg;          /* a dialog's thread: its input is Windows' own */
static __declspec(thread) HHOOK t_dlg_hook;
typedef struct { int kind; void* a; void* b; void* c; UINT d; INT_PTR r; } dlg_job;
enum { DLG_BOX, DLG_MSG };

static BOOL dlg_center(HWND w, int cx, int cy) {
    RECT o;
    GetWindowRect((HWND)present_window(), &o);
    return SetWindowPos(w, NULL, (o.left + o.right - cx) / 2, (o.top + o.bottom - cy) / 2, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
}
static LRESULT CALLBACK dlg_cbt(int code, WPARAM wp, LPARAM lp) {
    static __declspec(thread) HWND done;
    RECT r;
    if (code == HCBT_ACTIVATE && (HWND)wp != done && GetWindow((HWND)wp, GW_OWNER) == (HWND)present_window()) {
        GetWindowRect(done = (HWND)wp, &r);
        dlg_center(done, r.right - r.left, r.bottom - r.top);
    }
    return CallNextHookEx(t_dlg_hook, code, wp, lp);
}
/* The game centers its dialogs on a screen of 640x480. */
static BOOL WINAPI de_MoveWindow(HWND w, int x, int y, int cx, int cy, BOOL paint) {
    if (t_dlg && !(GetWindowLongA(w, GWL_STYLE) & WS_CHILD)) return dlg_center(w, cx, cy);
    return MoveWindow(w, x, y, cx, cy, paint);
}
static void dlg_run(dlg_job* j) {
    HWND own = t_dlg ? (HWND)present_window() : (HWND)(uintptr_t)MEM32(0x4753DC);
    switch (j->kind) {
    case DLG_BOX: j->r = DialogBoxParamA((HINSTANCE)j->a, MAKEINTRESOURCEA(j->d), own, (DLGPROC)j->b, (LPARAM)j->c); break;
    case DLG_MSG: j->r = MessageBoxA(own, (char*)j->a, (char*)j->b, j->d); break;
    }
}
/* Messages sent to the game's windows are taken, posted ones wait their turn. */
static void dlg_wait(HANDLE h) {
    while (MsgWaitForMultipleObjects(1, &h, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1) {
        MSG m;
        PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    CloseHandle(h);
}
static DWORD WINAPI dlg_thread(LPVOID a) {
    HDESK d = OpenDesktopA("Default", 0, FALSE, GENERIC_ALL);
    t_dlg = 1;
    if (!d || !SetThreadDesktop(d)) { fprintf(stderr, "[dialog] no way to the desktop (%lu)\n", GetLastError()); return 0; }
    t_dlg_hook = SetWindowsHookExA(WH_CBT, dlg_cbt, NULL, GetCurrentThreadId());
    dlg_run((dlg_job*)a);
    UnhookWindowsHookEx(t_dlg_hook);
    return 0;
}
static INT_PTR dlg(dlg_job j) {
    if (!g_windowed || !present_window()) { dlg_run(&j); return j.r; }
    HANDLE t = CreateThread(NULL, 0, dlg_thread, &j, 0, NULL);
    if (!t) return j.r;
    dlg_wait(t);
    return j.r;
}
static INT_PTR WINAPI de_DialogBoxParamA(HINSTANCE h, LPCSTR id, HWND own, DLGPROC p, LPARAM l) {
    dlg_job j = { DLG_BOX, h, (void*)p, (void*)l, (UINT)(uintptr_t)id, -1 };
    printf("[dialog] %u\n", j.d);
    return t_dlg ? DialogBoxParamA(h, id, own, p, l) : dlg(j);   /* one over another: on its thread already */
}
/* The file dialogs are the shell's, which starts threads of its own, on this
 * process's desktop, and never hears back from them on another one: picking a
 * file hung. So they run in a process of their own, `roadrash --file-dialog
 * <mapping>`, on the player's desktop, with the request and the answer in the
 * mapping. */
typedef struct { int save, ok; HWND own; DWORD flags; char filter[256], ext[16], dir[MAX_PATH], file[MAX_PATH]; } file_ask;
static int file_dialog(const char* arg) {
    file_ask* k = (file_ask*)MapViewOfFile((HANDLE)(uintptr_t)strtoul(arg, NULL, 16), FILE_MAP_WRITE, 0, 0, sizeof *k);
    if (!k) return 1;
    OPENFILENAMEA f = { sizeof f };
    f.hwndOwner = k->own;
    f.lpstrFilter = k->filter, f.lpstrDefExt = k->ext, f.lpstrFile = k->file, f.nMaxFile = sizeof k->file;
    f.Flags = k->flags;
    f.lpstrInitialDir = k->dir;
    k->ok = k->save ? GetSaveFileNameA(&f) : GetOpenFileNameA(&f);
    return 0;
}
static BOOL ask_file(OPENFILENAMEA* f, int save) {
    char exe[MAX_PATH], cmd[MAX_PATH + 48];
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    if (!g_windowed || !present_window()) {   /* a script has nobody to ask */
        printf("[dialog] file: none, no window\n");
        return FALSE;
    }
    HANDLE m = CreateFileMappingA(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(file_ask), NULL);
    file_ask* k = m ? (file_ask*)MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, sizeof *k) : NULL;
    if (!k) return FALSE;
    k->save = save;
    k->own = (HWND)present_window();
    k->flags = f->Flags & ~(OFN_ENABLEHOOK | OFN_ENABLETEMPLATE | OFN_ENABLETEMPLATEHANDLE);   /* the hook only centers it */
    for (size_t i = 0; f->lpstrFilter && i < sizeof k->filter - 2; i++)
        if (!(k->filter[i] = f->lpstrFilter[i]) && !f->lpstrFilter[i + 1]) break;
    printf("[dialog] %s \"%s\" (%s), flags %lX\n", save ? "save" : "open", k->filter, k->filter + strlen(k->filter) + 1, k->flags);
    if (f->lpstrDefExt) lstrcpynA(k->ext, f->lpstrDefExt, sizeof k->ext);
    lstrcpynA(k->dir, g_game_dir, sizeof k->dir);   /* the current one is the CD's, from the game's disc check */
    lstrcpynA(k->file, f->lpstrFile, sizeof k->file);
    GetModuleFileNameA(NULL, exe, sizeof exe);
    snprintf(cmd, sizeof cmd, "\"%s\" --file-dialog %lx", exe, (unsigned long)(uintptr_t)m);
    si.lpDesktop = "winsta0\\default";
    BOOL ok = CreateProcessA(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    if (ok) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        dlg_wait(pi.hProcess);
        ok = k->ok && strlen(k->file) < f->nMaxFile;
        if (ok) strcpy(f->lpstrFile, k->file);
    }
    printf("[dialog] file: %s\n", ok ? f->lpstrFile : "none");
    UnmapViewOfFile(k);
    CloseHandle(m);
    return ok;
}
static BOOL WINAPI de_GetOpenFileNameA(OPENFILENAMEA* f) { return ask_file(f, 0); }
static BOOL WINAPI de_GetSaveFileNameA(OPENFILENAMEA* f) { return ask_file(f, 1); }

/* Boxes: the player's to answer. In a scripted run logged and answered OK (Yes),
 * as one on the private desktop would wait forever. */
static void shim_MessageBoxA(void) {
    dlg_job j = { DLG_MSG, (void*)(uintptr_t)ARG(1), (void*)(uintptr_t)ARG(2), NULL, ARG(3), IDOK };
    fprintf(stderr, "[messagebox] %s: %s\n", (char*)j.b, (char*)j.a);
    if (!g_windowed) j.r = (j.d & 15) == MB_YESNO || (j.d & 15) == MB_YESNOCANCEL ? IDYES : IDOK;
    else if (t_dlg) j.r = MessageBoxA((HWND)(uintptr_t)ARG(0), (char*)j.a, (char*)j.b, j.d);
    else j.r = dlg(j);
    g_eax = (uint32_t)j.r;
    g_esp += 4 + 4 * 4;
}

/* ---- the frame: what the game presents through DirectDraw ---------------
 * native32_on_present hands over the surface the game flips or blits to the
 * primary: --fps counts them, --shot locks it and writes a BMP (on the
 * private desktop of --headless a GDI copy of the screen is black). An 8-bit
 * surface goes through the palette attached to it. */
static int g_fps;
static volatile LONG g_frames;
static volatile LONG g_shot_due = -1;
static char g_shot_file[16][MAX_PATH];
static PALETTEENTRY g_pal[256];

static void write_bmp(const char* file, int w, int h, const uint8_t* bgr, DWORD stride) {
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + stride * h, 0, 0, sizeof fh + sizeof bh };
    FILE* f = fopen(file, "wb");
    if (!f) return;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bh, sizeof bh, 1, f);
    fwrite(bgr, stride * h, 1, f);
    fclose(f);
    printf("[shot] %dx%d -> %s\n", w, h, file);
}

static void on_present(void* surf, int version) {
    typedef HRESULT (WINAPI *lock_t)(void*, RECT*, void*, DWORD, HANDLE);
    typedef HRESULT (WINAPI *unlock_t)(void*, void*);
    typedef HRESULT (WINAPI *getpal_t)(void*, void**);
    typedef HRESULT (WINAPI *entries_t)(void*, DWORD, DWORD, DWORD, PALETTEENTRY*);
    typedef ULONG (WINAPI *release_t)(void*);
    LONG due = g_shot_due;
    InterlockedIncrement(&g_frames);
    if (due < 0) return;
    void** vt = *(void***)surf;
    void* pal = NULL;
    if (((getpal_t)vt[20])(surf, &pal) == 0 && pal) {      /* IDirectDrawSurface::GetPalette */
        void** pv = *(void***)pal;
        ((entries_t)pv[4])(pal, 0, 0, 256, g_pal);          /* IDirectDrawPalette::GetEntries */
        ((release_t)pv[2])(pal);
    }
    uint8_t d[0x7C] = { 0 };                    /* DDSURFACEDESC (0x6C) or DDSURFACEDESC2 (0x7C) */
    *(DWORD*)d = version == 1 ? 0x6C : 0x7C;
    if (((lock_t)vt[25])(surf, NULL, d, 1 /* DDLOCK_WAIT */, NULL)) return;
    int w = *(int*)(d + 0x0C), h = *(int*)(d + 0x08), pitch = *(int*)(d + 0x10);
    int bits = (int)*(uint32_t*)(d + 0x54);
    uint32_t rmask = *(uint32_t*)(d + 0x58);
    const uint8_t* src = *(const uint8_t**)(d + 0x24);
    DWORD stride = (w * 3 + 3) & ~3u;
    uint8_t* out = (uint8_t*)calloc(stride, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* o = out + (h - 1 - y) * stride + x * 3;
            if (bits == 8) {
                PALETTEENTRY p = g_pal[src[y * pitch + x]];
                o[0] = p.peBlue; o[1] = p.peGreen; o[2] = p.peRed;
            } else if (bits == 16) {
                uint16_t p = ((const uint16_t*)(src + y * pitch))[x];
                int r5 = rmask == 0x7C00 ? (p >> 10) & 31 : p >> 11;
                int g = rmask == 0x7C00 ? ((p >> 5) & 31) << 3 : ((p >> 5) & 63) << 2;
                o[0] = (uint8_t)((p & 31) << 3); o[1] = (uint8_t)g; o[2] = (uint8_t)(r5 << 3);
            } else if (bits == 32) {
                memcpy(o, src + y * pitch + x * 4, 3);
            }
        }
    ((unlock_t)vt[32])(surf, NULL);
    write_bmp(g_shot_file[due], w, h, out, stride);
    free(out);
    printf("[shot] %d bpp\n", bits);
    InterlockedExchange(&g_shot_due, -1);
}

/* ---- sound: kept on in the background, and measured ------------------------
 * The game's DirectSound buffers are is made without DSBCAPS_GLOBALFOCUS, so it
 * goes silent whenever its window isn't the foreground one: alt-tab, or a
 * game started from a script. The host patches dsound's own vtables (shared
 * by every object of a kind, as native32 does for DirectInput) from one
 * device and buffer of its own made at start: CreateSoundBuffer adds the
 * flag to secondary buffers, and Unlock notes the loudest sample the mixer
 * wrote, which --fps prints as "[sound] peak" (0..32767). */
#include <mmreg.h>
#include <dsound.h>
static volatile LONG g_snd_peak = -1;
typedef HRESULT (WINAPI *ds_create_t)(void*, LPCDSBUFFERDESC, void**, void*);
typedef HRESULT (WINAPI *dsb_unlock_t)(void*, void*, DWORD, void*, DWORD);
static ds_create_t g_ds_create;
static dsb_unlock_t g_dsb_unlock;
/* Each buffer's sample size, for the meter: most of the sim's are 8-bit
 * (unsigned, 128 is silence). ponytail: 64 slots, oldest overwritten. */
static struct { void* b; int bits; } g_dsb[64];
static volatile LONG g_ndsb;
static HRESULT WINAPI ds_create(void* ds, LPCDSBUFFERDESC d, void** out, void* outer) {
    DSBUFFERDESC c;
    if (d && !(d->dwFlags & DSBCAPS_PRIMARYBUFFER)) {
        static int n;
        c = *d;
        c.dwFlags |= DSBCAPS_GLOBALFOCUS;
        if (n++ < 8 && d->lpwfxFormat)
            printf("[sound] buffer %lu bytes, %u Hz, %u bits, %u ch\n", d->dwBufferBytes, (unsigned)d->lpwfxFormat->nSamplesPerSec,
                   d->lpwfxFormat->wBitsPerSample, d->lpwfxFormat->nChannels);
        d = &c;
    }
    HRESULT r = g_ds_create(ds, d, out, outer);
    if (r == DS_OK && out && *out && d && d->lpwfxFormat) {
        LONG k = InterlockedIncrement(&g_ndsb) & 63;
        g_dsb[k].b = *out, g_dsb[k].bits = d->lpwfxFormat->wBitsPerSample;
    }
    return r;
}
static void peak_of(const void* p, DWORD n, int bits) {
    const short* s = (const short*)p;
    LONG m = 0;
    if (bits == 8)   /* scaled to the 16-bit range */
        for (DWORD i = 0; i < n; i++) { LONG v = ((const uint8_t*)p)[i] - 128; v = (v < 0 ? -v : v) << 8; if (v > m) m = v; }
    else
        for (DWORD i = 0; i < n / 2; i++) { LONG v = s[i] < 0 ? -s[i] : s[i]; if (v > m) m = v; }
    for (LONG o = g_snd_peak; m > o && InterlockedCompareExchange(&g_snd_peak, m, o) != o; o = g_snd_peak) ;
}
static HRESULT WINAPI dsb_unlock(void* b, void* p1, DWORD n1, void* p2, DWORD n2) {
    int bits = 16;
    for (int k = 0; k < 64; k++) if (g_dsb[k].b == b) bits = g_dsb[k].bits;
    if (p1) peak_of(p1, n1, bits);
    if (p2) peak_of(p2, n2, bits);
    return g_dsb_unlock(b, p1, n1, p2, n2);
}
static void patch_slot(void** vt, int i, void* fn, void** old) {
    DWORD pr;
    if (vt[i] == fn) return;
    VirtualProtect(&vt[i], sizeof(void*), PAGE_READWRITE, &pr);
    *old = vt[i];
    vt[i] = fn;
    VirtualProtect(&vt[i], sizeof(void*), pr, &pr);
}
static void sound_hooks(void) {
    typedef HRESULT (WINAPI *dsc_t)(LPCGUID, LPDIRECTSOUND*, void*);
    HMODULE m = LoadLibraryA("dsound.dll");
    dsc_t create = m ? (dsc_t)GetProcAddress(m, "DirectSoundCreate") : NULL;
    LPDIRECTSOUND ds = NULL;
    LPDIRECTSOUNDBUFFER b = NULL;
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, 22050, 22050 * 4, 4, 16, 0 };
    DSBUFFERDESC d = { sizeof d, DSBCAPS_LOCSOFTWARE, 32768, 0, &wf };
    if (!create || create(NULL, &ds, NULL) != DS_OK) { printf("[sound] no DirectSound\n"); return; }
    patch_slot(*(void***)ds, 3, (void*)ds_create, (void**)&g_ds_create);
    if (g_ds_create(ds, &d, (void**)&b, NULL) == DS_OK) {
        patch_slot(*(void***)b, 19, (void*)dsb_unlock, (void**)&g_dsb_unlock);
        IDirectSoundBuffer_Release(b);
    }
    /* ds is kept: the vtables live in dsound.dll, which must stay loaded */
}

/* ---- the product CD -------------------------------------------------------
 * The game wants its disc in a CD-ROM drive (GetDriveTypeA). The host gives
 * the player's own unpacked disc (--disc) a drive letter with
 * DefineDosDevice, for this logon session, gone with the process, and
 * answers that letter as a CD-ROM. Nothing in the binary is patched. */
static char g_cd_letter;
static char g_cd_dev[3], g_cd_target[MAX_PATH];
/* The letter goes with the process: every way out calls this. */
static void undo_cd(void) {
    if (g_cd_dev[0] && DefineDosDeviceA(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, g_cd_dev, g_cd_target))
        g_cd_dev[0] = 0;
}
static void WINAPI de_ExitProcess(UINT code) { undo_cd(); ExitProcess(code); }
static int is_cd(LPCSTR root) { return root && g_cd_letter && (root[0] & ~0x20) == g_cd_letter; }
static UINT WINAPI de_GetDriveTypeA(LPCSTR root) {
    UINT r = is_cd(root) ? DRIVE_CDROM : GetDriveTypeA(root);
    /* The game takes the first CD-ROM from A: up; a real, empty drive before
     * ours would win, so while the disc has a letter it is the only CD-ROM. */
    if (g_cd_letter && r == DRIVE_CDROM && !is_cd(root)) r = DRIVE_NO_ROOT_DIR;
    printf("[drive] %s -> %u\n", root ? root : "(current)", r);
    return r;
}
static BOOL WINAPI de_GetVolumeInformationA(LPCSTR root, LPSTR label, DWORD nlabel, LPDWORD serial, LPDWORD maxlen,
                                            LPDWORD flags, LPSTR fs, DWORD nfs) {
    BOOL r = GetVolumeInformationA(root, label, nlabel, serial, maxlen, flags, fs, nfs);
    if (r && is_cd(root)) {
        if (label && nlabel > 8) strcpy(label, "ROADRASH");
        if (fs && nfs > 4) strcpy(fs, "CDFS");
    }
    printf("[volume] %s -> %d \"%s\"\n", root ? root : "(current)", r, r && label ? label : "");
    return r;
}
static HANDLE WINAPI de_CreateFileA(LPCSTR n, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD fl,
                                    HANDLE t) {
    static int count;
    /* no modem, no serial link, and no Win9x VxD (the memory-locking Lalloc.VXD) */
    if (n && (!_strnicmp(n, "COM", 3) || !strncmp(n, "\\\\.\\", 4))) {
        printf("[open] %s refused\n", n);
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    HANDLE r = CreateFileA(n, acc, share, sa, disp, fl, t);
    if (count++ < 300) printf("[open] %s -> %s\n", n, r == INVALID_HANDLE_VALUE ? "not found" : "ok");
    return r;
}

/* A new compatible bitmap's pixels are undefined, and on today's drivers
 * they are whatever video memory held last, other programs' windows
 * included. The shell creates its back buffers this way and never paints
 * some areas of them: every one is cleared to black here. */
static HBITMAP WINAPI de_CreateCompatibleBitmap(HDC dc, int w, int h) {
    HBITMAP b = CreateCompatibleBitmap(dc, w, h);
    HDC m = b ? CreateCompatibleDC(dc) : NULL;
    if (m) {
        HGDIOBJ o = SelectObject(m, b);
        PatBlt(m, 0, 0, w, h, BLACKNESS);
        SelectObject(m, o);
        DeleteDC(m);
    }
    return b;
}

/* A copy from the screen (the shell keeps what was under its window) would
 * read the desktop's video memory, other programs' pixels on today's
 * drivers: the destination gets black instead. */
static int screen_dc(HDC s) {
    HWND w;
    return s && GetObjectType(s) == OBJ_DC && (!(w = WindowFromDC(s)) || w == GetDesktopWindow());
}
static BOOL WINAPI de_BitBlt(HDC d, int x, int y, int w, int h, HDC s, int sx, int sy, DWORD rop) {
    if (screen_dc(s)) return PatBlt(d, x, y, w, h, BLACKNESS);
    return BitBlt(d, x, y, w, h, s, sx, sy, rop);
}
static BOOL WINAPI de_StretchBlt(HDC d, int x, int y, int w, int h, HDC s, int sx, int sy, int sw, int sh, DWORD rop) {
    if (screen_dc(s)) return PatBlt(d, x, y, w, h, BLACKNESS);
    return StretchBlt(d, x, y, w, h, s, sx, sy, sw, sh, rop);
}

/* --windows S: every window of ours, its children with class, id and rect. */
static BOOL CALLBACK dump_child(HWND c, LPARAM depth) {
    char cls[64] = "", txt[64] = "";
    RECT r;
    GetClassNameA(c, cls, sizeof cls);
    GetWindowTextA(c, txt, sizeof txt);
    GetWindowRect(c, &r);
    printf("[window] %*s%p %s id=%d \"%s\" %ld,%ld-%ld,%ld%s\n", (int)depth * 2, "", (void*)c, cls,
           GetDlgCtrlID(c), txt, r.left, r.top, r.right, r.bottom, shown(c) ? "" : " hidden");
    return TRUE;
}
static DWORD g_windows_s;
static BOOL CALLBACK dump_top(HWND w, LPARAM unused) {
    DWORD pid;
    (void)unused;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) { dump_child(w, 0); EnumChildWindows(w, dump_child, 1); }
    return TRUE;
}
static DWORD WINAPI windows_thread(LPVOID unused) {
    (void)unused;
    Sleep(g_windows_s * 1000);
    printf("[window] EnumWindows %d, error %lu, desktop window %p\n", EnumWindows(dump_top, 0), GetLastError(),
           (void*)(softdd_dd() ? softdd_dd()->hwnd : NULL));
    return 0;
}

/* The game's DirectDrawCreate import: softdd (softdd.c, from swgb-recomp)
 * answers, so the desktop's mode never changes and every frame is the game's
 * own surface, which --shot writes. */
static void shim_DirectDrawCreate(void) {
    g_eax = (uint32_t)softdd_create((void**)(uintptr_t)ARG(1));
    g_esp += 4 + 3 * 4;
}

/* ---- what the game must not reach ----------------------------------------- */

/* TAPI and Winsock never start, so the game's multiplayer menus say so and no
 * other call of theirs is made. The AWE32 manager (a Win9x thunk to a sound
 * card's 16-bit driver) reports no card: the MIDI music without SoundFonts. */
static void shim_lineInitialize(void) { printf("[tapi] lineInitialize refused\n"); g_eax = 0x80000048u; g_esp += 4 + 5 * 4; }
static void shim_WSAStartup(void) { printf("[winsock] WSAStartup refused\n"); g_eax = 10091; g_esp += 4 + 2 * 4; }   /* WSASYSNOTREADY */
static void shim_awe(void) { g_eax = 1; g_esp += 4 + 4 * 4; }
static BOOL WINAPI de_CreateProcessA(LPCSTR a, LPSTR cmd, LPSECURITY_ATTRIBUTES p, LPSECURITY_ATTRIBUTES t, BOOL in, DWORD fl,
                                     LPVOID env, LPCSTR dir, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi) {
    printf("[process] %s refused\n", cmd ? cmd : a ? a : "");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}
/* High priority class: a 1996 game's guard against its own stutter, and a busy loop
 * at that priority starves today's desktop. */
static BOOL WINAPI de_SetPriorityClass(HANDLE p, DWORD c) { return TRUE; }
/* The screen saver setting is the user's: the game turns it off and back on. */
static BOOL WINAPI de_SystemParametersInfoA(UINT a, UINT b, PVOID c, UINT d) {
    if (a == SPI_SETSCREENSAVEACTIVE) return TRUE;
    return SystemParametersInfoA(a, b, c, d);
}
/* The game's fonts (Text\FUT*.DLL) for this process only, not the session. */
static int WINAPI de_AddFontResourceA(LPCSTR f) {
    int r = AddFontResourceExA(f, FR_PRIVATE, NULL);
    printf("[font] %s -> %d\n", f, r);
    return r;
}
static BOOL WINAPI de_RemoveFontResourceA(LPCSTR f) { return RemoveFontResourceExA(f, FR_PRIVATE, NULL); }

static native32_shim_t g_shims[] = {
    { "lineInitialize", shim_lineInitialize },
    { "WSAStartup", shim_WSAStartup },
    { "AWEMAN32.dll#2", shim_awe },
    { "MessageBoxA", shim_MessageBoxA },
    { "DirectDrawCreate", shim_DirectDrawCreate },
};

/* ---- diagnostics ---------------------------------------------------------- */

void recomp_not_lifted(uint32_t va) {
    fprintf(stderr, "\n[not-lifted] sub_%08X  (called from 0x%08X)\n", va, g_cur_func);
    undo_cd();
    recomp_dump_trace("not-lifted");
    native32_dump_icalls(8);
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 2);
}

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

static const char* module_of(uint32_t va) {
    for (int i = 0; i < NMODS; i++) {
        uint32_t b = g_mods[i].base;
        if (va < b || !native32_in_guest(b)) continue;
        if (va < b + ((IMAGE_NT_HEADERS32*)(uintptr_t)(b + MEM32(b + 0x3C)))->OptionalHeader.SizeOfImage)
            return g_mods[i].name;
    }
    return "";
}

static LONG CALLBACK crash(EXCEPTION_POINTERS* ep) {
    static volatile LONG once;
    EXCEPTION_RECORD* r = ep->ExceptionRecord;
    HMODULE hm;
    if ((r->ExceptionCode & 0xF0000000u) != 0xC0000000u) return EXCEPTION_CONTINUE_SEARCH;
    /* A fault inside a DLL is its own business first (drivers probe with __try). */
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)r->ExceptionAddress, &hm) && hm != GetModuleHandleA(NULL))
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&once, 1)) { Sleep(5000); TerminateProcess(GetCurrentProcess(), 3); }
    fprintf(stderr, "\n=== fault 0x%08lX at %p, thread %lu ===\n", r->ExceptionCode, r->ExceptionAddress,
            GetCurrentThreadId());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        uint32_t at = (uint32_t)r->ExceptionInformation[1];
        fprintf(stderr, "  %s of 0x%08X %s\n", r->ExceptionInformation[0] == 0 ? "read" :
                r->ExceptionInformation[0] == 1 ? "write" : "execute", at, module_of(at));
    }
    fprintf(stderr, "  in lifted sub_%08X (%s), last native call %s\n", g_cur_func, module_of(g_cur_func), g_cur_import);
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    native32_dump_icalls(12);
    recomp_trace_flush();
    undo_cd();
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    Sleep(g_watchdog_s * 1000);
    fprintf(stderr, "\n[watchdog] %lu s: in sub_%08X (%s), last native call %s, %u indirect calls, %ld frames\n",
            g_watchdog_s, g_cur_func, module_of(g_cur_func), g_cur_import, g_icall_count, g_frames);
    native32_dump_icalls(8);
    recomp_trace_flush();
    fflush(stderr);
    undo_cd();
    TerminateProcess(GetCurrentProcess(), 4);
    return 0;
}

/* ---- --shot S FILE: the next frame presented at S seconds (on_present) ---- */
static DWORD g_shot_ms[16];
static int g_shots;

static BOOL CALLBACK find_window(HWND w, LPARAM out) {
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && shown(w)) { *(HWND*)out = w; return FALSE; }
    return TRUE;
}

/* No DirectDraw frame (the shell's menus are GDI windows, the intro is
 * AVIFile): every visible window of ours asked to paint itself
 * (PrintWindow), stacked in z-order onto a screen-sized canvas. */
static HWND g_wins[64];
static int g_nwins;
static BOOL CALLBACK all_windows(HWND w, LPARAM unused) {
    DWORD pid;
    (void)unused;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && shown(w) && g_nwins < 64) g_wins[g_nwins++] = w;
    return TRUE;
}
static void shot_window(const char* file) {
    /* Never under --headless: a desktop that is not the input desktop has no
     * surface of its own, and PrintWindow there reads the physical screen,
     * the user's own windows. GDI shots need a real (test machine) desktop. */
    if (getenv("NATIVE32_HEADLESS")) { printf("[shot] no DirectDraw frame; GDI shots are off under --headless\n"); return; }
    int cw = GetSystemMetrics(SM_CXSCREEN), ch = GetSystemMetrics(SM_CYSCREEN);
    BITMAPINFOHEADER bh = { sizeof bh, cw, ch, 1, 24, BI_RGB };
    void* bits = NULL;
    HDC sdc = GetDC(NULL), dc = CreateCompatibleDC(sdc), wdc = CreateCompatibleDC(sdc);
    HBITMAP bmp = CreateDIBSection(sdc, (BITMAPINFO*)&bh, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bmp);
    g_nwins = 0;
    EnumWindows(all_windows, 0);                     /* top first */
    for (int i = g_nwins - 1; i >= 0; i--) {
        RECT rc;
        char title[128] = "";
        if (!GetWindowRect(g_wins[i], &rc)) continue;
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        HBITMAP wb = CreateCompatibleBitmap(sdc, w, h);
        HGDIOBJ o2 = SelectObject(wdc, wb);
        PatBlt(wdc, 0, 0, w, h, BLACKNESS);   /* a new bitmap holds stale video memory: never let it in a shot */
        BOOL ok = PrintWindow(g_wins[i], wdc, 2 /* PW_RENDERFULLCONTENT */);
        BitBlt(dc, rc.left, rc.top, w, h, wdc, 0, 0, SRCCOPY);
        SelectObject(wdc, o2);
        DeleteObject(wb);
        GetWindowTextA(g_wins[i], title, sizeof title);
        printf("[shot] window \"%s\" %ld,%ld %dx%d, PrintWindow %d\n", title, rc.left, rc.top, w, h, ok);
    }
    GdiFlush();
    if (bits && g_nwins) write_bmp(file, cw, ch, (const uint8_t*)bits, (cw * 3 + 3) & ~3u);
    else printf("[shot] no frame and no window\n");
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    DeleteDC(wdc);
    ReleaseDC(NULL, sdc);
}

static DWORD WINAPI shot_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_shots; i++) {
        DWORD at = t0 + g_shot_ms[i], now = GetTickCount();
        if (at > now) Sleep(at - now);
        if (softdd_frames) { softdd_shot(g_shot_file[i]); Sleep(500); softdd_shot_still(); continue; }
        InterlockedExchange(&g_shot_due, i);
        for (int k = 0; k < 250 && g_shot_due >= 0; k++) Sleep(20);
        if (InterlockedExchange(&g_shot_due, -1) >= 0) shot_window(g_shot_file[i]);
    }
    return 0;
}

/* --fps: frames a second, every 5 s. */
static DWORD WINAPI fps_thread(LPVOID unused) {
    (void)unused;
    DWORD tick0 = 0, ms0 = GetTickCount();
    for (LONG last = 0;;) {
        Sleep(5000);
        LONG now = g_frames;
        now += softdd_frames;
        /* 0x482B6C: the race's ticks so far, 60 a second by the game's own clock */
        DWORD tick = MEM32(0x482B6C), ms = GetTickCount();
        printf("[fps] %.1f, sim %.1f ticks/s\n", (now - last) / 5.0, (int)(tick - tick0) * 1000.0 / (ms - ms0));
        tick0 = tick, ms0 = ms;
        LONG pk = InterlockedExchange(&g_snd_peak, 0);
        if (pk >= 0) printf("[sound] peak %ld\n", pk);
        last = now;
    }
}

/* --fps also logs when a race starts and ends, and what the player does in it
 * (0x4B7ED0, a bit per action: docs/STATUS.md).
 * --autoride: in a race the game's own AI rides the player's bike, as in its
 * attract mode (0x4753C8 is the flag that mode sets). For scripted tests.
 * --speed N: the race's clock (QueryPerformanceCounter) runs N times as fast. */
static int g_autoride;
static DWORD WINAPI race_thread(LPVOID unused) {
    uint32_t did = 0;
    (void)unused;
    for (int was = 0;; Sleep(g_autoride ? 50 : 10)) {
        int race = MEM32(0x466680) != 0;
        if (g_autoride && race) MEM8(0x4753C8) = 1;
        else if (g_autoride && was) MEM8(0x4753C8) = 0;
        if (race && !g_autoride && MEM32(0x4B7ED0) != did) printf("[ride] %05x\n", did = MEM32(0x4B7ED0));
        if (race != was) printf("[race] %s\n", race ? "started" : "ended");
        was = race;
    }
}
static int g_speed = 1;
static BOOL WINAPI de_QueryPerformanceCounter(LARGE_INTEGER* t) {
    static LARGE_INTEGER t0;
    QueryPerformanceCounter(t);
    if (g_speed == 1) return TRUE;
    if (!t0.QuadPart) t0 = *t;
    t->QuadPart = t0.QuadPart + (t->QuadPart - t0.QuadPart) * g_speed;
    return TRUE;
}

/* The input script: what a player does, at set times.
 *   --key VK@S         a key pressed (100 ms) at S seconds
 *   --hold VK@S:D      a key held for D seconds
 *   --look DX,DY@S     the mouse moved by DX,DY counts, over half a second
 *   --fire S:D         the left button held for D seconds
 *   --click X,Y@S      a left click at window X,Y (posted, so no real cursor moves)
 *   --type TEXT@S      characters (WM_CHAR) into the focused control
 *   --button ID@S      the control with that id clicked (BM_CLICK): the shell's
 *                      layout follows the desktop's size, its ids do not
 *   --scroll X,Y@S     the window under X,Y (and its parents) scrolled to the end
 *                      (WM_VSCROLL SB_BOTTOM, then wheel notches down)
 * Keys and clicks are posted to the window; the mouse also goes through
 * native32's synthetic DirectInput device. */
enum { IN_KEY, IN_LOOK, IN_FIRE, IN_CLICK, IN_TYPE, IN_SCROLL, IN_BUTTON };
static char g_text[8][64];
static int g_ntext;
typedef struct { int kind; WORD vk; DWORD at, hold; int dx, dy; } input_t;
static input_t g_in[64];
static int g_nin;
/* Held keys for GetAsyncKeyState/GetKeyState: the sim polls the throttle,
 * brake and wheel there, and a posted message never reaches that state. */
static volatile LONG g_keydown[256];
static SHORT WINAPI de_GetAsyncKeyState(int vk) {
    return (SHORT)((vk >= 0 && vk < 256 && g_keydown[vk]) ? 0x8000 : 0) | (g_synth && !t_dlg ? 0 : GetAsyncKeyState(vk));
}
static SHORT WINAPI de_GetKeyState(int vk) {
    return (SHORT)((vk >= 0 && vk < 256 && g_keydown[vk]) ? 0x8000 : 0) | (g_synth && !t_dlg ? 0 : GetKeyState(vk));
}
static BOOL WINAPI de_GetKeyboardState(PBYTE k) {
    if (!g_synth || t_dlg) return GetKeyboardState(k);
    for (int i = 0; i < 256; i++) k[i] = g_keydown[i] ? 0x80 : 0;
    return TRUE;
}
/* The sim reads a key only while its window has the focus (Driver's Ed did:
 * GetFocus() == its hwnd). On --headless's desktop nothing ever
 * takes the focus, so while an input script runs and the sim is up (softdd
 * presents), no focus is the window's. */
static HWND WINAPI de_GetFocus(void) {
    HWND r = GetFocus();
    static int n;
    if (g_synth && !t_dlg && softdd_frames && softdd_dd()) {   /* the sim only: the shell has its own idea */
        if (n++ < 5) printf("[focus] %p, the sim's window %p\n", (void*)r, (void*)softdd_dd()->hwnd);
        r = softdd_dd()->hwnd;
    }
    return r;
}
/* The sim reads its keys in a WH_KEYBOARD hook (Driver's Ed did), which
 * Windows calls for real keyboard input only, never for the WM_KEYDOWN a
 * script posts. While a script runs, a key message the guest takes from its
 * queue is handed to that hook here, as Windows would for a real key. */
static uint32_t g_kbd_hook;
static HHOOK WINAPI de_SetWindowsHookExA(int id, HOOKPROC fn, HINSTANCE mod, DWORD tid) {
    /* The game asks for a hook on every thread of the system: its own is enough. */
    if (!tid) tid = GetCurrentThreadId();
    if (id == WH_KEYBOARD) g_kbd_hook = (uint32_t)(uintptr_t)fn;
    printf("[hook] SetWindowsHookExA(%d, %p, thread %lu)\n", id, (void*)fn, tid);
    return SetWindowsHookExA(id, fn, mod, tid);
}
static BOOL WINAPI de_UnhookWindowsHookEx(HHOOK h) { g_kbd_hook = 0; return UnhookWindowsHookEx(h); }
static void key_hook(const MSG* m) {
    if (!g_synth || (m->message != WM_KEYDOWN && m->message != WM_KEYUP)) return;
    BYTE k[256];                /* TranslateMessage's Shift, for the names typed at a save */
    de_GetKeyboardState(k);
    SetKeyboardState(k);
    if (g_kbd_hook) {
        uint32_t a[3] = { HC_ACTION, (uint32_t)m->wParam, (uint32_t)m->lParam };
        native32_call_guest(g_kbd_hook, 3, a);
    }
}
static BOOL WINAPI de_PeekMessageA(LPMSG m, HWND w, UINT lo, UINT hi, UINT rm) {
    BOOL r = PeekMessageA(m, w, lo, hi, rm);
    if (r && (rm & PM_REMOVE)) key_hook(m);
    return r;
}
static BOOL WINAPI de_GetMessageA(LPMSG m, HWND w, UINT lo, UINT hi) {
    BOOL r = GetMessageA(m, w, lo, hi);
    if (r > 0) key_hook(m);
    return r;
}
static void post_key(HWND w, WORD vk, int down) {
    /* and DirectInput's keyboard (a DIK_ code is the scan code, 0x80 set
     * for the extended keys: the arrows, Insert..Page Down) */
    UINT dik = MapVirtualKeyA(vk, 0);
    if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE || vk == VK_DIVIDE) dik |= 0x80;
    native32_input_key((int)dik, down);
    UINT sc = MapVirtualKeyA(vk, 0);
    /* bit 30: the key was already down (an auto-repeat, and every key-up);
     * bit 24 for the extended keys */
    LPARAM lp = 1 | ((LPARAM)sc << 16) | ((dik & 0x80) ? 0x01000000 : 0)
              | (down ? (g_keydown[vk & 0xFF] ? 0x40000000 : 0) : 0xC0000000);
    g_keydown[vk & 0xFF] = down;
    if (w) PostMessageA(w, down ? WM_KEYDOWN : WM_KEYUP, vk, lp);
}
static DWORD WINAPI key_thread(LPVOID p) {
    const input_t* k = p;
    HWND kw = (HWND)(INT_PTR)k->dx;
    post_key(kw, k->vk, 1);
    for (DWORD t = 0; t + 100 < k->hold; t += 100) { Sleep(100); post_key(kw, k->vk, 1); }
    Sleep(k->hold < 100 ? k->hold : 100);
    post_key(kw, k->vk, 0);
    printf("[input] key 0x%02X for %lu ms at %d ms -> %p\n", k->vk, k->hold, k->dy, (void*)kw);
    return 0;
}
static DWORD WINAPI input_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_nin; i++) {
        DWORD at = t0 + g_in[i].at, now = GetTickCount();
        if (at > now) Sleep(at - now);
        HWND w = NULL, kw;
        EnumWindows(find_window, (LPARAM)&w);
        /* keys and text go to the control with the focus (an edit box in the
         * shell's dialogs), else the window */
        GUITHREADINFO gi = { sizeof gi };
        kw = w && GetGUIThreadInfo(GetWindowThreadProcessId(w, NULL), &gi) && gi.hwndFocus ? gi.hwndFocus : w;
        {   /* the virtual cursor starts in the window's middle, not at the user's real one */
            static int placed;
            POINT c = { 320, 240 };
            if (!placed && w && ClientToScreen(w, &c)) { native32_input_cursor(c.x, c.y); placed = 1; }
        }
        if (g_in[i].kind == IN_KEY) {
            /* a key runs on its own thread, so a held key (the brake) does
             * not hold up the keys pressed while it is down (shifting needs
             * the brake held through Keypad +) */
            g_in[i].dx = (int)(INT_PTR)kw, g_in[i].dy = (int)(at - t0);
            CloseHandle(CreateThread(NULL, 0, key_thread, &g_in[i], 0, NULL));
        } else if (g_in[i].kind == IN_TYPE) {
            for (const char* c = g_text[g_in[i].vk]; *c; c++) { if (kw) PostMessageA(kw, WM_CHAR, (BYTE)*c, 1); Sleep(30); }
            printf("[input] type \"%s\" into %p at %lu ms\n", g_text[g_in[i].vk], (void*)kw, at - t0);
        } else if (g_in[i].kind == IN_LOOK) {
            for (int k = 0; k < 25; k++) { native32_input_mouse(g_in[i].dx / 25, g_in[i].dy / 25, 0); Sleep(20); }
            printf("[input] look %d,%d at %lu ms\n", g_in[i].dx, g_in[i].dy, at - t0);
        } else if (g_in[i].kind == IN_BUTTON) {
            HWND c = NULL;
            for (HWND h = w ? GetWindow(w, GW_CHILD) : NULL; h && !c; h = GetWindow(h, GW_HWNDNEXT))
                if (GetDlgCtrlID(h) == g_in[i].dx) c = h;
            if (c) PostMessageA(c, BM_CLICK, 0, 0);
            printf("[input] button %d (%p) at %lu ms\n", g_in[i].dx, (void*)c, at - t0);
        } else if (g_in[i].kind == IN_SCROLL) {
            POINT p = { g_in[i].dx, g_in[i].dy }, sp = p;
            HWND c = w ? ChildWindowFromPointEx(w, p, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED) : NULL;
            if (w) ClientToScreen(w, &sp);
            for (HWND h = c; h; h = GetParent(h)) {
                PostMessageA(h, WM_VSCROLL, SB_BOTTOM, 0);
                for (int k = 0; k < 10; k++) PostMessageA(h, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), MAKELPARAM(sp.x, sp.y));
                PostMessageA(h, WM_VSCROLL, SB_ENDSCROLL, 0);
                if (h == w) break;
            }
            printf("[input] scroll %d,%d (window %p) at %lu ms\n", g_in[i].dx, g_in[i].dy, (void*)c, at - t0);
        } else if (g_in[i].kind == IN_CLICK) {
            POINT p = { g_in[i].dx, g_in[i].dy }, sp = p;
            /* the virtual cursor goes there too: the game edge-scrolls from GetCursorPos */
            if (w && ClientToScreen(w, &sp)) native32_input_cursor(sp.x, sp.y);
            HWND c = w ? ChildWindowFromPointEx(w, p, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED) : NULL;
            if (c && c != w) MapWindowPoints(w, c, &p, 1); else c = w;
            LPARAM lp = MAKELPARAM(p.x, p.y);
            if (c) {
                PostMessageA(c, WM_MOUSEMOVE, 0, lp);
                PostMessageA(c, WM_LBUTTONDOWN, MK_LBUTTON, lp);
                Sleep(80);
                PostMessageA(c, WM_LBUTTONUP, 0, lp);
            }
            printf("[input] click %d,%d (window %p) at %lu ms\n", g_in[i].dx, g_in[i].dy, (void*)c, at - t0);
        } else {
            native32_input_button(0, 1);
            if (w) PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, 0);
            Sleep(g_in[i].hold);
            native32_input_button(0, 0);
            if (w) PostMessageA(w, WM_LBUTTONUP, 0, 0);
            printf("[input] fire for %lu ms at %lu ms\n", g_in[i].hold, at - t0);
        }
    }
    return 0;
}

/* ---- the player's window (window.c) ---------------------------------------
 * Its thread is on the player's desktop, and a window can't be sent messages
 * from another desktop: a thread on the game's own hands them on. */
static struct { int kind, a, b, c; } g_hand[256];
static volatile LONG g_hand_in, g_hand_out;
static HANDLE g_hand_ev;
void host_input(int kind, int a, int b, int c) {
    LONG i = g_hand_in;                            /* one writer: the window's thread */
    if (i - g_hand_out >= 256) return;
    g_hand[i & 255].kind = kind, g_hand[i & 255].a = a, g_hand[i & 255].b = b, g_hand[i & 255].c = c;
    InterlockedExchange(&g_hand_in, i + 1);
    SetEvent(g_hand_ev);
}
static void hand_mouse(HWND w, int x, int y, int now) {
    static int was;
    static HWND held;                              /* a drag stays with the window it began in */
    static const struct { int bit; UINT down, up; WPARAM mk; } b[] = {
        { 1, WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON }, { 2, WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON },
        { 4, WM_MBUTTONDOWN, WM_MBUTTONUP, MK_MBUTTON } };
    POINT p = { x, y }, s = p;
    WPARAM mk = 0;
    if (!w) return;
    ClientToScreen(w, &s);
    native32_input_cursor(s.x, s.y);
    HWND c = held ? held : ChildWindowFromPointEx(w, p, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
    if (!c) c = w;
    if (c != w) MapWindowPoints(w, c, &p, 1);
    for (int i = 0; i < 3; i++) if (now & b[i].bit) mk |= b[i].mk;
    PostMessageA(c, WM_MOUSEMOVE, mk, MAKELPARAM(p.x, p.y));
    for (int i = 0; i < 3; i++)
        if ((now ^ was) & b[i].bit) PostMessageA(c, now & b[i].bit ? b[i].down : b[i].up, mk, MAKELPARAM(p.x, p.y));
    if (g_fps && now != was) printf("[mouse] %d,%d buttons %d -> %p (%ld,%ld)\n", x, y, now, (void*)c, p.x, p.y);
    held = now ? c : NULL;
    was = now;
}
static DWORD WINAPI hand_thread(LPVOID unused) {
    (void)unused;
    for (;;) {
        WaitForSingleObject(g_hand_ev, INFINITE);
        for (; g_hand_out != g_hand_in; InterlockedIncrement(&g_hand_out)) {
            int i = g_hand_out & 255;
            HWND w = NULL;
            EnumWindows(find_window, (LPARAM)&w);
            if (g_hand[i].kind == HOST_MOUSE) { hand_mouse(w, g_hand[i].a, g_hand[i].b, g_hand[i].c); continue; }
            GUITHREADINFO gi = { sizeof gi };
            post_key(w && GetGUIThreadInfo(GetWindowThreadProcessId(w, NULL), &gi) && gi.hwndFocus ? gi.hwndFocus : w,
                     (WORD)g_hand[i].a, g_hand[i].b);
        }
    }
}
/* The pointer: the game counts ShowCursor and sets the shapes; Windows shows
 * neither on a desktop nobody sees. */
static volatile LONG g_cursor_count;
static HCURSOR volatile g_cursor_shape;
static int WINAPI de_ShowCursor(BOOL on) { return g_cursor_count = ShowCursor(on); }
static HCURSOR WINAPI de_SetCursor(HCURSOR c) { g_cursor_shape = c; return SetCursor(c); }
void* host_cursor(void) {
    return g_cursor_count < 0 || MEM32(0x466680) ? NULL : g_cursor_shape ? (void*)g_cursor_shape : (void*)LoadCursor(NULL, IDC_ARROW);
}
void host_quit(void) {
    undo_cd();
    fflush(NULL);
    ExitProcess(0);
}

static int add_input(int kind, const char* a) {
    if (g_nin >= 64) return 0;
    double at = 0, d = 0.1;
    int vk = 0, dx = 0, dy = 0;
    if (kind == IN_KEY && sscanf(a, "%i@%lf:%lf", &vk, &at, &d) < 2) return 0;
    if ((kind == IN_LOOK || kind == IN_CLICK || kind == IN_SCROLL) && sscanf(a, "%d,%d@%lf", &dx, &dy, &at) != 3) return 0;
    if (kind == IN_FIRE && sscanf(a, "%lf:%lf", &at, &d) < 1) return 0;
    if (kind == IN_BUTTON && sscanf(a, "%d@%lf", &dx, &at) != 2) return 0;
    if (kind == IN_TYPE) {
        const char* atp = strrchr(a, '@');
        if (!atp || g_ntext >= 8 || atp - a >= 63) return 0;
        memcpy(g_text[g_ntext], a, atp - a);
        vk = g_ntext++;
        at = atof(atp + 1);
    }
    g_in[g_nin].kind = kind, g_in[g_nin].vk = (WORD)vk, g_in[g_nin].dx = dx, g_in[g_nin].dy = dy;
    g_in[g_nin].at = (DWORD)(at * 1000), g_in[g_nin++].hold = (DWORD)(d * 1000);
    return 1;
}
static int by_time(const void* a, const void* b) {
    DWORD x = ((const input_t*)a)->at, y = ((const input_t*)b)->at;
    return x < y ? -1 : x > y;
}

/* The installer's key, HKLM\SOFTWARE\Electronic Arts\RoadRash 95: Path is the
 * folder the game was installed to. The game keeps its options there too, so
 * an existing file keeps every line but Path, which is this run's folder.
 * CheckDialup 0 skips the Win95 dial-up adapter question. */
static void write_registry(const char* reg) {
    static char old[65536];
    size_t n = 0;
    FILE* f = fopen(reg, "r");
    if (f) { n = fread(old, 1, sizeof old - 1, f); fclose(f); }
    old[n] = 0;
    if (!(f = fopen(reg, "w"))) return;
    if (!n) strcpy(old, "REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\SOFTWARE\\Electronic Arts\\RoadRash 95]\n\"CheckDialup\"=hex:00\n");
    for (char* l = strtok(old, "\n"); l; l = strtok(NULL, "\n")) {
        if (!_strnicmp(l, "\"Path\"", 6)) continue;
        fprintf(f, "%s\n", l);
        if (l[0] == '[' && strstr(l, "95]")) {
            fprintf(f, "\"Path\"=\"");
            for (const char* c = g_game_dir; *c; c++) { if (*c == '\\') fputc('\\', f); fputc(*c, f); }
            fprintf(f, "\"\n");
        }
    }
    fclose(f);
}

static int host_main(int argc, char** argv) {
    const char* game = "game";
    const char* work = "work\\rebased";
    const char* disc = "cd\\disc";   /* the player's disc, unpacked (tools/disc.py) */
    char cd_letter = 0;
    char tail[2048] = "";
    if (argc == 3 && !strcmp(argv[1], "--file-dialog")) return file_dialog(argv[2]);
    int run = 0, classic = 0, windowed = 1;
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 1; i < argc; i++) {
        int rc;
        if (!strcmp(argv[i], "--headless")) windowed = 0;
        else if (!strcmp(argv[i], "--classic")) classic = 1;
        /* the game's own windows are on a private desktop either way (window.c) */
        else if (!strcmp(argv[i], "--run") && (rc = native32_headless()) >= 0) return rc;
    }
    window_settings(classic);
    for (int i = 1; i < argc; i++) {
        int n = recomp_trace_arg(argc, argv, i);
        if (n) { i += n - 1; continue; }
        if (present_arg(argc, argv, &i)) continue;
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--classic")) ;   /* above */
        else if (!strcmp(argv[i], "--headless")) softdd_headless = 1;
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--rebased") && i + 1 < argc) work = argv[++i];
        else if (!strcmp(argv[i], "--disc") && i + 1 < argc) disc = argv[++i];
        else if (!strcmp(argv[i], "--cd-drive") && i + 1 < argc) cd_letter = (char)(argv[++i][0] & ~0x20);
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && g_shots < 16) {
            g_shot_ms[g_shots] = (DWORD)(atof(argv[++i]) * 1000);
            GetFullPathNameA(argv[++i], MAX_PATH, g_shot_file[g_shots++], NULL);
        }
        else if ((!strcmp(argv[i], "--key") || !strcmp(argv[i], "--hold")) && i + 1 < argc) {
            if (!add_input(IN_KEY, argv[++i])) { fprintf(stderr, "--key/--hold want VK@S[:D]\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--look") && i + 1 < argc) {
            if (!add_input(IN_LOOK, argv[++i])) { fprintf(stderr, "--look wants DX,DY@S\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--click") && i + 1 < argc) {
            if (!add_input(IN_CLICK, argv[++i])) { fprintf(stderr, "--click wants X,Y@S\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--button") && i + 1 < argc) {
            if (!add_input(IN_BUTTON, argv[++i])) { fprintf(stderr, "--button wants ID@S\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--scroll") && i + 1 < argc) {
            if (!add_input(IN_SCROLL, argv[++i])) { fprintf(stderr, "--scroll wants X,Y@S\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--type") && i + 1 < argc) {
            if (!add_input(IN_TYPE, argv[++i])) { fprintf(stderr, "--type wants TEXT@S\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--fire") && i + 1 < argc) {
            if (!add_input(IN_FIRE, argv[++i])) { fprintf(stderr, "--fire wants S[:D]\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--fps")) g_fps = 1;
        else if (!strcmp(argv[i], "--autoride")) g_autoride = 1;
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) { g_speed = atoi(argv[++i]); if (g_speed < 1) g_speed = 1; }
        else if (!strcmp(argv[i], "--res") && i + 1 < argc) { int k = atoi(argv[++i]); raster_k = k >= 4 ? 4 : k >= 2 ? 2 : 1; }
        else if (!strcmp(argv[i], "--wide") && i + 1 < argc) raster_wide = atoi(argv[++i]) != 0;
        else if (!strcmp(argv[i], "--windows") && i + 1 < argc) g_windows_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--native-trace")) native32_trace_native = 1;
        else if (!strcmp(argv[i], "--callbacks")) native32_trace_callbacks = 1;
        else if (!strcmp(argv[i], "--")) {
            for (i++; i < argc; i++) {
                strcat_s(tail, sizeof tail, " ");
                strcat_s(tail, sizeof tail, argv[i]);
            }
        } else {
            printf("usage: roadrash [--run] [--classic] [--fullscreen] [--windowed] [--scale sharp|smooth|crt|nearest|integer] [--no-pad]\n"
                   "          [--game game] [--rebased work\\rebased] [--disc cd\\disc] [--cd-drive R]\n"
                   "          [--watchdog S] [--headless] [--shot S FILE.bmp] [--fps] [--windows S]\n"
                   "          [--key VK@S] [--hold VK@S:D] [--look DX,DY@S] [--fire S:D] [--click X,Y@S] [--type TEXT@S] [--scroll X,Y@S] [--button ID@S]\n"
                   "          [--res 1|2|4] [--wide 0|1] [--autoride] [--speed N] [--native-trace] [--callbacks] [-- guest arguments]\n");
            recomp_trace_help();
            return argv[i][1] == 'h' || argv[i][2] == 'h' ? 0 : 1;
        }
    }
    char exe_full[MAX_PATH], reg[MAX_PATH];
    GetFullPathNameA(game, MAX_PATH, g_game_dir, NULL);
    GetFullPathNameA(work, MAX_PATH, g_work_dir, NULL);
    GetFullPathNameA("work\\registry.reg", MAX_PATH, reg, NULL);
    _snprintf(exe_full, sizeof exe_full - 1, "%s\\ROADRASH.EXE", g_work_dir);
    native32_hold_image(exe_full, EXE_BASE);

    native32_init();
    sound_hooks();
    {
        char line[3000], disc_full[MAX_PATH], dev[3] = "R:";
        GetFullPathNameA(disc, MAX_PATH, disc_full, NULL);
        if (run && GetFileAttributesA(disc_full) != INVALID_FILE_ATTRIBUTES) {
            DWORD used = GetLogicalDrives();
            if (!cd_letter) for (cd_letter = 'R'; cd_letter < 'Z' && (used >> (cd_letter - 'A') & 1); cd_letter++) ;
            dev[0] = cd_letter;
            if (used >> (cd_letter - 'A') & 1)
                g_cd_letter = cd_letter;   /* a real drive the player named */
            else if (DefineDosDeviceA(0, dev, disc_full)) {
                g_cd_letter = cd_letter;
                memcpy(g_cd_dev, dev, 3);
                _snprintf(g_cd_target, MAX_PATH - 1, "\\??\\%s", disc_full);
            }
            if (g_cd_letter) printf("  disc %s as %s (CD-ROM)\n", disc_full, dev);
        } else if (run) fprintf(stderr, "warning: no disc folder at %s (--disc)\n", disc_full);
        native32_redirect("GetDriveTypeA", (void*)de_GetDriveTypeA);
        native32_redirect("GetVolumeInformationA", (void*)de_GetVolumeInformationA);
        native32_redirect("CreateFileA", (void*)de_CreateFileA);
        native32_redirect("CreateCompatibleBitmap", (void*)de_CreateCompatibleBitmap);
        native32_redirect("BitBlt", (void*)de_BitBlt);
        native32_redirect("StretchBlt", (void*)de_StretchBlt);
        native32_redirect("GetAsyncKeyState", (void*)de_GetAsyncKeyState);
        native32_redirect("GetKeyState", (void*)de_GetKeyState);
        native32_redirect("GetFocus", (void*)de_GetFocus);
        native32_redirect("SetWindowsHookExA", (void*)de_SetWindowsHookExA);
        native32_redirect("UnhookWindowsHookEx", (void*)de_UnhookWindowsHookEx);
        native32_redirect("PeekMessageA", (void*)de_PeekMessageA);
        native32_redirect("GetMessageA", (void*)de_GetMessageA);
        native32_redirect("CreateProcessA", (void*)de_CreateProcessA);
        native32_redirect("SetPriorityClass", (void*)de_SetPriorityClass);
        native32_redirect("SystemParametersInfoA", (void*)de_SystemParametersInfoA);
        native32_redirect("AddFontResourceA", (void*)de_AddFontResourceA);
        native32_redirect("RemoveFontResourceA", (void*)de_RemoveFontResourceA);
        native32_redirect("GetKeyboardState", (void*)de_GetKeyboardState);
        native32_redirect("ShowCursor", (void*)de_ShowCursor);
        native32_redirect("SetCursor", (void*)de_SetCursor);
        native32_redirect("DialogBoxParamA", (void*)de_DialogBoxParamA);
        native32_redirect("MoveWindow", (void*)de_MoveWindow);
        native32_redirect("GetOpenFileNameA", (void*)de_GetOpenFileNameA);
        native32_redirect("GetSaveFileNameA", (void*)de_GetSaveFileNameA);
        if (g_speed > 1) native32_redirect("QueryPerformanceCounter", (void*)de_QueryPerformanceCounter);
        native32_redirect("ExitProcess", (void*)de_ExitProcess);
        /* The installer's keys, served to the game from work\registry.reg:
         * nothing is written to the real registry. */
        write_registry(reg);
        if (GetFileAttributesA(reg) != INVALID_FILE_ATTRIBUTES) native32_registry(reg);
        native32_on_present(on_present);
        avi_install();
        _snprintf(line, sizeof line - 1, "\"%s\\ROADRASH.EXE\"%s", g_game_dir, tail);
        line[sizeof line - 1] = 0;
        native32_set_command_line(line);
        printf("  guest %s\n", line);
    }
    AddVectoredExceptionHandler(0, crash);
    printf("Road Rash recomp host\n  lifted functions in dispatch: %u\n", recomp_dispatch_count);
    if (!native32_modules_map(g_work_dir, g_game_dir, g_mods, NMODS)) {
        fprintf(stderr, "cannot map the modules from %s\n", g_work_dir);
        return 1;
    }
    int missing = native32_modules_bind(g_shims, (int)(sizeof g_shims / sizeof g_shims[0]));
    if (missing) fprintf(stderr, "warning: %d imports unresolved\n", missing);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(uintptr_t)(EXE_BASE + MEM32(EXE_BASE + 0x3C));
    uint32_t entry = EXE_BASE + nt->OptionalHeader.AddressOfEntryPoint;
    if (!run) {
        printf("\n(dry run: mapped and bound; --run enters 0x%08X)\n", entry);
        return missing ? 1 : 0;
    }
    if (!SetCurrentDirectoryA(g_game_dir)) { fprintf(stderr, "cannot enter %s\n", g_game_dir); return 1; }
    if (g_watchdog_s) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    if (g_shots) CloseHandle(CreateThread(NULL, 0, shot_thread, NULL, 0, NULL));
    if (g_autoride || g_fps) CloseHandle(CreateThread(NULL, 0, race_thread, NULL, 0, NULL));
    if (g_fps) CloseHandle(CreateThread(NULL, 0, fps_thread, NULL, 0, NULL));
    if (g_windows_s) CloseHandle(CreateThread(NULL, 0, windows_thread, NULL, 0, NULL));
    g_windowed = windowed;
    g_synth = windowed || g_nin;
    if (g_synth) native32_input_synthetic(1);
    if (windowed) {
        g_hand_ev = CreateEventA(NULL, FALSE, FALSE, NULL);
        CloseHandle(CreateThread(NULL, 0, hand_thread, NULL, 0, NULL));
        window_open();
    }
    if (g_nin) {
        qsort(g_in, g_nin, sizeof g_in[0], by_time);
        CloseHandle(CreateThread(NULL, 0, input_thread, NULL, 0, NULL));
    }
    if (!native32_attach_imports(EXE_BASE)) return 1;
    printf("  entering 0x%08X\n\n", entry);
    native32_call_guest(entry, 0, NULL);
    undo_cd();
    printf("\nentry returned eax=%08X\n", g_eax);
    return (int)g_eax;
}

/* Lifted code runs on the host's C stack and nests deeply, so it gets 16 MB on
 * a thread of its own; the first thread is linked with 256 KB (CMakeLists.txt)
 * so its stack fits below the image (native32_hold_image). */
static int g_argc;
static char** g_argv;
static DWORD WINAPI host_thread(LPVOID unused) { (void)unused; return (DWORD)host_main(g_argc, g_argv); }

int main(int argc, char** argv) {
    DWORD code = 1;
    g_argc = argc;
    g_argv = argv;
    HANDLE t = CreateThread(NULL, 16u << 20, host_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return 1;
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    return (int)code;
}
