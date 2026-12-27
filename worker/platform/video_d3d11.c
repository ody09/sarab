// Sarab hardware-accelerated video wallpaper renderer (D3D11 + Media Foundation + DirectComposition).
// Decodes local videos (MP4/MOV/WEBM/MKV/M4V) on the GPU via IMFSourceReader + IMFDXGIDeviceManager,
// scales & center-crops with ID3D11VideoProcessorBlt, and presents via per-monitor DComp swapchains.

#define COBJMACROS
#include "sarab_host.h"

#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <winhttp.h>

// ---------------------------------------------------------------------------
// Pure C23 DirectComposition COM vtables (exact x86_64-pc-windows-msvc layout)
// ---------------------------------------------------------------------------

typedef struct SarabDCompDevice SarabDCompDevice;
typedef struct SarabDCompTarget SarabDCompTarget;
typedef struct SarabDCompVisual SarabDCompVisual;

typedef struct SarabDCompDeviceVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(SarabDCompDevice *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(SarabDCompDevice *);
    ULONG   (STDMETHODCALLTYPE *Release)(SarabDCompDevice *);
    HRESULT (STDMETHODCALLTYPE *Commit)(SarabDCompDevice *);
    HRESULT (STDMETHODCALLTYPE *WaitForCommitCompletion)(SarabDCompDevice *);
    HRESULT (STDMETHODCALLTYPE *GetFrameStatistics)(SarabDCompDevice *, void *);
    HRESULT (STDMETHODCALLTYPE *CreateTargetForHwnd)(SarabDCompDevice *, HWND, BOOL, SarabDCompTarget **);
    HRESULT (STDMETHODCALLTYPE *CreateVisual)(SarabDCompDevice *, SarabDCompVisual **);
} SarabDCompDeviceVtbl;

struct SarabDCompDevice {
    const SarabDCompDeviceVtbl *lpVtbl;
};

typedef struct SarabDCompTargetVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(SarabDCompTarget *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(SarabDCompTarget *);
    ULONG   (STDMETHODCALLTYPE *Release)(SarabDCompTarget *);
    HRESULT (STDMETHODCALLTYPE *SetRoot)(SarabDCompTarget *, SarabDCompVisual *);
} SarabDCompTargetVtbl;

struct SarabDCompTarget {
    const SarabDCompTargetVtbl *lpVtbl;
};

typedef struct SarabDCompVisualVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(SarabDCompVisual *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(SarabDCompVisual *);
    ULONG   (STDMETHODCALLTYPE *Release)(SarabDCompVisual *);
    void   *slot3_set_offset_x_0;
    void   *slot4_set_offset_x_1;
    void   *slot5_set_offset_y_0;
    void   *slot6_set_offset_y_1;
    void   *slot7_set_transform_0;
    void   *slot8_set_transform_1;
    void   *slot9_set_transform_parent;
    void   *slot10_set_effect;
    void   *slot11_set_interp_mode;
    void   *slot12_set_border_mode;
    void   *slot13_set_clip_0;
    void   *slot14_set_clip_1;
    HRESULT (STDMETHODCALLTYPE *SetContent)(SarabDCompVisual *, IUnknown *);
} SarabDCompVisualVtbl;

struct SarabDCompVisual {
    const SarabDCompVisualVtbl *lpVtbl;
};

_Static_assert(offsetof(SarabDCompDeviceVtbl, Commit) == 3u * sizeof(void *), "DCompDevice::Commit slot");
_Static_assert(offsetof(SarabDCompDeviceVtbl, CreateTargetForHwnd) == 6u * sizeof(void *), "DCompDevice::CreateTargetForHwnd slot");
_Static_assert(offsetof(SarabDCompDeviceVtbl, CreateVisual) == 7u * sizeof(void *), "DCompDevice::CreateVisual slot");
_Static_assert(offsetof(SarabDCompTargetVtbl, SetRoot) == 3u * sizeof(void *), "DCompTarget::SetRoot slot");
_Static_assert(offsetof(SarabDCompVisualVtbl, SetContent) == 15u * sizeof(void *), "DCompVisual::SetContent slot");

static const GUID SARAB_IID_DCompDevice =
    { 0xC37EA93Au, 0xE7AAu, 0x450Du, { 0xB1u, 0x6Fu, 0x97u, 0x46u, 0xCBu, 0x04u, 0x07u, 0xF3u } };

STDAPI DCompositionCreateDevice(IUnknown *dxgiDevice, REFIID iid, void **dcompositionDevice);

// ---------------------------------------------------------------------------
// Per-monitor swapchain & D3D11/MF video state
// ---------------------------------------------------------------------------

typedef struct SarabVideoTarget {
    HWND hwnd;
    int width;
    int height;
    IDXGISwapChain1 *swapchain;
    SarabDCompTarget *target;
    SarabDCompVisual *visual;
    ID3D11VideoProcessorOutputView *out_views[2];
    ID3D11Texture2D *out_tex[2];
} SarabVideoTarget;

#define SARAB_DEC_Q_CAP 8
#define SARAB_PRECACHE_MAX_BYTES (150ULL * 1024ULL * 1024ULL)
#define SARAB_PREROLL_LEAD_100NS 45000000LL

typedef struct SarabVideoFormat {
    uint32_t width;
    uint32_t height;
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t stride;
    int is_nv12;
} SarabVideoFormat;

typedef struct SarabDecSlot {
    IMFSample *sample;
    SarabVideoFormat format;
} SarabDecSlot;

typedef struct SarabReader {
    IMFSourceReader *source;
    SarabVideoFormat format;
    LONGLONG duration;
} SarabReader;

struct SarabVideo {
    int com_init;
    int mf_init;

    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    ID3D11VideoDevice *vdev;
    ID3D11VideoContext *vctx;
    IDXGIFactory2 *factory;
    SarabDCompDevice *dcomp;

    UINT dxgi_token;
    IMFDXGIDeviceManager *dxgi_mgr;
    SarabReader reader;
    wchar_t *last_wurl;
    wchar_t *precache_wpath;
    wchar_t *ffmpeg_wpath;

    CRITICAL_SECTION q_lock;
    int q_lock_init;
    HANDLE q_space_ev;
    HANDLE decode_thread;
    volatile LONG stop_decode;
    SarabDecSlot q[SARAB_DEC_Q_CAP];
    int q_head;
    int q_count;

    HANDLE precache_thread;
    volatile LONG stop_precache;
    volatile LONG precache_ready;
    SarabVideoFormat presented_format;
    int active;
    int has_first_frame;

    ID3D11VideoProcessorEnumerator *vp_enum;
    ID3D11VideoProcessor *vp;
    uint32_t vp_in_w;
    uint32_t vp_in_h;
    int vp_out_w;
    int vp_out_h;

    ID3D11Texture2D *upload_tex;
    uint32_t upload_w;
    uint32_t upload_h;
    DXGI_FORMAT upload_fmt;

    SarabVideoTarget targets[SARAB_MAX_MONITORS];
    LARGE_INTEGER qpc_freq;
};

static wchar_t *utf8_to_wide_dup(const uint8_t *s, uint64_t n) {
    if (!s || n == 0) return NULL;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char *)s, (int)n, NULL, 0);
    if (wlen <= 0) return NULL;
    wchar_t *w = (wchar_t *)calloc((size_t)wlen + 1u, sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, (const char *)s, (int)n, w, wlen);
    w[wlen] = 0;
    return w;
}

#define SAFE_RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

static void release_target(SarabVideo *v, int i) {
    SarabVideoTarget *t = &v->targets[i];
    for (int b = 0; b < 2; b++) {
        if (t->out_views[b]) {
            ID3D11VideoProcessorOutputView_Release(t->out_views[b]);
            t->out_views[b] = NULL;
        }
        if (t->out_tex[b]) {
            ID3D11Texture2D_Release(t->out_tex[b]);
            t->out_tex[b] = NULL;
        }
    }
    if (t->visual) {
        t->visual->lpVtbl->SetContent(t->visual, NULL);
        t->visual->lpVtbl->Release(t->visual);
        t->visual = NULL;
    }
    if (t->target) {
        t->target->lpVtbl->SetRoot(t->target, NULL);
        t->target->lpVtbl->Release(t->target);
        t->target = NULL;
    }
    if (t->swapchain) {
        IDXGISwapChain1_Release(t->swapchain);
        t->swapchain = NULL;
    }
    t->hwnd = NULL;
    t->width = 0;
    t->height = 0;
}

static void release_all_targets(SarabVideo *v) {
    if (!v) return;
    for (int i = 0; i < SARAB_MAX_MONITORS; i++) {
        release_target(v, i);
    }
    if (v->dcomp) {
        v->dcomp->lpVtbl->Commit(v->dcomp);
    }
}

static void release_vp(SarabVideo *v) {
    if (v->vp) {
        ID3D11VideoProcessor_Release(v->vp);
        v->vp = NULL;
    }
    if (v->vp_enum) {
        ID3D11VideoProcessorEnumerator_Release(v->vp_enum);
        v->vp_enum = NULL;
    }
    v->vp_in_w = 0;
    v->vp_in_h = 0;
    v->vp_out_w = 0;
    v->vp_out_h = 0;
}

static void release_upload_tex(SarabVideo *v) {
    if (v->upload_tex) {
        ID3D11Texture2D_Release(v->upload_tex);
        v->upload_tex = NULL;
    }
    v->upload_w = 0;
    v->upload_h = 0;
    v->upload_fmt = DXGI_FORMAT_UNKNOWN;
}

static void stop_reader_workers(SarabVideo *v) {
    if (!v) return;
    InterlockedExchange(&v->stop_decode, 1);
    InterlockedExchange(&v->stop_precache, 1);
    if (v->q_space_ev) {
        SetEvent(v->q_space_ev);
    }
    if (v->decode_thread) {
        WaitForSingleObject(v->decode_thread, INFINITE);
        CloseHandle(v->decode_thread);
        v->decode_thread = NULL;
    }
    if (v->precache_thread) {
        WaitForSingleObject(v->precache_thread, INFINITE);
        CloseHandle(v->precache_thread);
        v->precache_thread = NULL;
    }
    if (v->q_lock_init) {
        EnterCriticalSection(&v->q_lock);
        while (v->q_count > 0) {
            IMFSample *s = v->q[v->q_head].sample;
            v->q[v->q_head].sample = NULL;
            v->q_head = (v->q_head + 1) % SARAB_DEC_Q_CAP;
            v->q_count--;
            if (s) IMFSample_Release(s);
        }
        LeaveCriticalSection(&v->q_lock);
    }
}

static void close_reader(SarabVideo *v) {
    if (!v) return;
    stop_reader_workers(v);
    SAFE_RELEASE(v->reader.source);
    release_vp(v);
    release_upload_tex(v);
    v->presented_format = (SarabVideoFormat){0};
    v->active = 0;
    v->has_first_frame = 0;
    free(v->last_wurl);
    free(v->precache_wpath);
    free(v->ffmpeg_wpath);
    v->last_wurl = NULL;
    v->precache_wpath = NULL;
    v->ffmpeg_wpath = NULL;
    InterlockedExchange(&v->precache_ready, 0);
}

void sarab_video_on_monitors_rebuilt(SarabHost *h) {
    if (h && h->video) {
        release_all_targets(h->video);
    }
}

void sarab_video_destroy_internal(SarabHost *h) {
    if (!h || !h->video) return;
    SarabVideo *v = h->video;
    h->video = NULL;
    close_reader(v);
    release_all_targets(v);
    if (v->q_space_ev) {
        CloseHandle(v->q_space_ev);
        v->q_space_ev = NULL;
    }
    if (v->q_lock_init) {
        DeleteCriticalSection(&v->q_lock);
        v->q_lock_init = 0;
    }
    if (v->dxgi_mgr) {
        IMFDXGIDeviceManager_Release(v->dxgi_mgr);
        v->dxgi_mgr = NULL;
    }
    if (v->dcomp) {
        v->dcomp->lpVtbl->Release(v->dcomp);
        v->dcomp = NULL;
    }
    if (v->factory) {
        IDXGIFactory2_Release(v->factory);
        v->factory = NULL;
    }
    if (v->vctx) {
        ID3D11VideoContext_Release(v->vctx);
        v->vctx = NULL;
    }
    if (v->vdev) {
        ID3D11VideoDevice_Release(v->vdev);
        v->vdev = NULL;
    }
    if (v->ctx) {
        ID3D11DeviceContext_Release(v->ctx);
        v->ctx = NULL;
    }
    if (v->dev) {
        ID3D11Device_Release(v->dev);
        v->dev = NULL;
    }
    if (v->mf_init) {
        MFShutdown();
        v->mf_init = 0;
    }
    if (v->com_init) {
        CoUninitialize();
        v->com_init = 0;
    }
    free(v);
}

static SarabVideo *ensure_device(SarabHost *h) {
    if (!h) return NULL;
    if (h->video && h->video->dev) {
        return h->video;
    }
    SarabVideo *v = h->video ? h->video : (SarabVideo *)calloc(1, sizeof(SarabVideo));
    if (!v) return NULL;
    h->video = v;
    QueryPerformanceFrequency(&v->qpc_freq);

    HRESULT chr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(chr)) {
        v->com_init = 1;
    } else if (chr != RPC_E_CHANGED_MODE) {
        sarab_video_destroy_internal(h);
        return NULL;
    }
    if (SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) {
        v->mf_init = 1;
    } else {
        sarab_video_destroy_internal(h);
        return NULL;
    }

    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(
        NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
        D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        &fl, 1, D3D11_SDK_VERSION, &v->dev, NULL, &v->ctx);
    if (FAILED(hr) || !v->dev || !v->ctx) {
        sarab_video_destroy_internal(h);
        return NULL;
    }

    ID3D10Multithread *mt = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(v->dev, &IID_ID3D10Multithread, (void **)&mt))) {
        ID3D10Multithread_SetMultithreadProtected(mt, TRUE);
        ID3D10Multithread_Release(mt);
    }

    if (FAILED(ID3D11Device_QueryInterface(v->dev, &IID_ID3D11VideoDevice, (void **)&v->vdev)) ||
        FAILED(ID3D11DeviceContext_QueryInterface(v->ctx, &IID_ID3D11VideoContext, (void **)&v->vctx))) {
        sarab_video_destroy_internal(h);
        return NULL;
    }

    IDXGIDevice *dxgi_dev = NULL;
    if (FAILED(ID3D11Device_QueryInterface(v->dev, &IID_IDXGIDevice, (void **)&dxgi_dev))) {
        sarab_video_destroy_internal(h);
        return NULL;
    }

    IDXGIAdapter *adapter = NULL;
    if (SUCCEEDED(IDXGIDevice_GetAdapter(dxgi_dev, &adapter))) {
        IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&v->factory);
        IDXGIAdapter_Release(adapter);
    }

    hr = DCompositionCreateDevice((IUnknown *)dxgi_dev, &SARAB_IID_DCompDevice, (void **)&v->dcomp);
    IDXGIDevice_Release(dxgi_dev);
    if (FAILED(hr) || !v->factory || !v->dcomp) {
        sarab_video_destroy_internal(h);
        return NULL;
    }

    hr = MFCreateDXGIDeviceManager(&v->dxgi_token, &v->dxgi_mgr);
    if (FAILED(hr) || !v->dxgi_mgr) {
        sarab_video_destroy_internal(h);
        return NULL;
    }
    hr = IMFDXGIDeviceManager_ResetDevice(v->dxgi_mgr, (IUnknown *)v->dev, v->dxgi_token);
    if (FAILED(hr)) {
        sarab_video_destroy_internal(h);
        return NULL;
    }
    return v;
}

static int ensure_monitor_target(SarabHost *h, SarabVideo *v, int i) {
    if (i < 0 || i >= h->mon_count) return 0;
    HWND hwnd = h->mons[i].hwnd;
    if (!hwnd || !IsWindow(hwnd)) return 0;

    RECT rc;
    if (!GetClientRect(hwnd, &rc)) return 0;
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return 0;

    SarabVideoTarget *t = &v->targets[i];
    if (t->swapchain && t->hwnd == hwnd && t->width == cw && t->height == ch) {
        return 1;
    }

    release_target(v, i);

    DXGI_SWAP_CHAIN_DESC1 scd;
    memset(&scd, 0, sizeof(scd));
    scd.Width = (UINT)cw;
    scd.Height = (UINT)ch;
    scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.Scaling = DXGI_SCALING_STRETCH;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    HRESULT hr = IDXGIFactory2_CreateSwapChainForComposition(
        v->factory, (IUnknown *)v->dev, &scd, NULL, &t->swapchain);
    if (FAILED(hr) || !t->swapchain) {
        release_target(v, i);
        return 0;
    }

    hr = v->dcomp->lpVtbl->CreateTargetForHwnd(v->dcomp, hwnd, TRUE, &t->target);
    if (FAILED(hr) || !t->target) {
        release_target(v, i);
        return 0;
    }
    hr = v->dcomp->lpVtbl->CreateVisual(v->dcomp, &t->visual);
    if (FAILED(hr) || !t->visual) {
        release_target(v, i);
        return 0;
    }

    t->visual->lpVtbl->SetContent(t->visual, (IUnknown *)t->swapchain);
    t->target->lpVtbl->SetRoot(t->target, t->visual);
    v->dcomp->lpVtbl->Commit(v->dcomp);

    for (UINT b = 0; b < 2; b++) {
        t->out_tex[b] = NULL;
        t->out_views[b] = NULL;
    }

    t->hwnd = hwnd;
    t->width = cw;
    t->height = ch;
    return 1;
}

static int ensure_video_processor(SarabVideo *v, uint32_t in_w, uint32_t in_h, int out_w, int out_h) {
    if (v->vp && v->vp_enum && v->vp_in_w == in_w && v->vp_in_h == in_h &&
        v->vp_out_w == out_w && v->vp_out_h == out_h) {
        return 1;
    }
    release_all_targets(v);
    release_vp(v);

    D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    desc.InputWidth = in_w;
    desc.InputHeight = in_h;
    desc.OutputWidth = (UINT)out_w;
    desc.OutputHeight = (UINT)out_h;
    desc.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;

    HRESULT hr = ID3D11VideoDevice_CreateVideoProcessorEnumerator(v->vdev, &desc, &v->vp_enum);
    if (FAILED(hr) || !v->vp_enum) {
        return 0;
    }
    hr = ID3D11VideoDevice_CreateVideoProcessor(v->vdev, v->vp_enum, 0, &v->vp);
    if (FAILED(hr) || !v->vp) {
        release_vp(v);
        return 0;
    }
    v->vp_in_w = in_w;
    v->vp_in_h = in_h;
    v->vp_out_w = out_w;
    v->vp_out_h = out_h;
    return 1;
}

static int read_reader_format(IMFSourceReader *reader, SarabVideoFormat *format) {
    IMFMediaType *type = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type))) {
        return 0;
    }

    UINT64 size = 0, rate = 0;
    UINT32 stride = 0;
    GUID subtype = GUID_NULL;
    IMFMediaType_GetUINT64(type, &MF_MT_FRAME_SIZE, &size);
    IMFMediaType_GetUINT64(type, &MF_MT_FRAME_RATE, &rate);
    IMFMediaType_GetUINT32(type, &MF_MT_DEFAULT_STRIDE, &stride);
    IMFMediaType_GetGUID(type, &MF_MT_SUBTYPE, &subtype);
    IMFMediaType_Release(type);

    uint32_t width = (uint32_t)(size >> 32);
    uint32_t height = (uint32_t)size;
    if (!width || !height) return 0;

    int nv12 = IsEqualGUID(&subtype, &MFVideoFormat_NV12);
    uint32_t num = (uint32_t)(rate >> 32), den = (uint32_t)rate;
    *format = (SarabVideoFormat){
        width, height, num && den ? num : 30, num && den ? den : 1,
        stride ? stride : (nv12 ? width : width * 4u), nv12
    };
    return 1;
}

static int set_reader_type(IMFSourceReader *reader, const GUID *subtype) {
    IMFMediaType *req = NULL;
    if (FAILED(MFCreateMediaType(&req))) return 0;
    IMFMediaType_SetGUID(req, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(req, &MF_MT_SUBTYPE, subtype);
    HRESULT hr = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, req);
    IMFMediaType_Release(req);
    return SUCCEEDED(hr);
}

static int create_reader(SarabVideo *v, const wchar_t *path, SarabReader *out) {
    IMFAttributes *attrs = NULL;
    MFCreateAttributes(&attrs, 4);
    if (attrs) {
        IMFAttributes_SetUnknown(attrs, &MF_SOURCE_READER_D3D_MANAGER, (IUnknown *)v->dxgi_mgr);
        IMFAttributes_SetUINT32(attrs, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        IMFAttributes_SetUINT32(attrs, &MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
    }
    SarabReader reader = {0};
    HRESULT hr = MFCreateSourceReaderFromURL(path, attrs, &reader.source);
    SAFE_RELEASE(attrs);
    if (FAILED(hr) || !reader.source) return 0;

    if ((!set_reader_type(reader.source, &MFVideoFormat_NV12) && !set_reader_type(reader.source, &MFVideoFormat_RGB32)) ||
        !read_reader_format(reader.source, &reader.format)) {
        SAFE_RELEASE(reader.source);
        return 0;
    }

    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(IMFSourceReader_GetPresentationAttribute(reader.source, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &duration))) {
        if (duration.vt == VT_UI8) reader.duration = (LONGLONG)duration.uhVal.QuadPart;
        else if (duration.vt == VT_I8) reader.duration = duration.hVal.QuadPart;
    }
    PropVariantClear(&duration);
    *out = reader;
    return 1;
}

static HRESULT read_video_sample(SarabReader *reader, IMFSample **sample, DWORD *flags, LONGLONG *time) {
    HRESULT hr = IMFSourceReader_ReadSample(reader->source, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                            0, NULL, flags, time, sample);
    if (SUCCEEDED(hr) && (*flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) {
        if (!read_reader_format(reader->source, &reader->format)) return E_FAIL;
    }
    return hr;
}

static int remux_cache(SarabVideo *v, const wchar_t *input, const wchar_t *output) {
    size_t length = wcslen(v->ffmpeg_wpath) + wcslen(input) + wcslen(output) + 192u;
    wchar_t *command = calloc(length, sizeof(wchar_t));
    if (!command) return 0;
    swprintf(command, length, L"\"%ls\" -nostdin -loglevel quiet -y -protocol_whitelist file -i \"%ls\" "
             L"-map 0:v:0 -map 0:a? -c copy -movflags +faststart -f mp4 \"%ls\"",
             v->ffmpeg_wpath, input, output);
    STARTUPINFOW startup = { .cb = sizeof(startup) };
    PROCESS_INFORMATION process = {0};
    BOOL started = CreateProcessW(v->ffmpeg_wpath, command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                                  NULL, NULL, &startup, &process);
    free(command);
    if (!started) return 0;
    CloseHandle(process.hThread);
    DWORD exit_code = 1;
    ULONGLONG deadline = GetTickCount64() + 15000;
    for (;;) {
        DWORD wait = WaitForSingleObject(process.hProcess, 50);
        if (wait == WAIT_OBJECT_0) {
            GetExitCodeProcess(process.hProcess, &exit_code);
            break;
        }
        if (wait != WAIT_TIMEOUT || GetTickCount64() >= deadline ||
            InterlockedCompareExchange(&v->stop_precache, 0, 0) != 0) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, INFINITE);
            break;
        }
    }
    CloseHandle(process.hProcess);
    return exit_code == 0;
}

static int publish_cache(SarabVideo *v, const wchar_t *raw) {
    const wchar_t *file = raw;
    wchar_t *converted = NULL;
    if (v->ffmpeg_wpath) {
        size_t length = wcslen(v->precache_wpath) + 8u;
        converted = calloc(length, sizeof(wchar_t));
        if (converted) {
            swprintf(converted, length, L"%ls.remux", v->precache_wpath);
            if (remux_cache(v, raw, converted)) file = converted;
        }
    }
    int published = InterlockedCompareExchange(&v->stop_precache, 0, 0) == 0 &&
        MoveFileExW(file, v->precache_wpath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (converted) DeleteFileW(converted);
    free(converted);
    DeleteFileW(raw);
    return published;
}

static DWORD WINAPI precache_thread_proc(LPVOID arg) {
    SarabVideo *v = (SarabVideo *)arg;
    URL_COMPONENTS url = {0};
    url.dwStructSize = sizeof(url);
    url.dwHostNameLength = 1;
    url.dwUrlPathLength = 1;
    url.dwExtraInfoLength = 1;
    if (!WinHttpCrackUrl(v->last_wurl, 0, 0, &url)) return 0;

    wchar_t *host = calloc((size_t)url.dwHostNameLength + 1u, sizeof(wchar_t));
    size_t path_size = (size_t)url.dwUrlPathLength + url.dwExtraInfoLength + 2u;
    wchar_t *path = calloc(path_size, sizeof(wchar_t));
    HINTERNET session = NULL, connection = NULL, request = NULL;
    if (!host || !path) goto done;
    wmemcpy(host, url.lpszHostName, url.dwHostNameLength);

    // Keep the query string, which carries the signature on media URLs.
    swprintf(path, path_size, L"%.*ls%.*ls",
             url.dwUrlPathLength ? (int)url.dwUrlPathLength : 1, url.dwUrlPathLength ? url.lpszUrlPath : L"/",
             (int)url.dwExtraInfoLength, url.lpszExtraInfo ? url.lpszExtraInfo : L"");
    wchar_t *fragment = wcschr(path, L'#');
    if (fragment) *fragment = 0;

    session = WinHttpOpen(L"Sarab/0.3", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session || !WinHttpSetTimeouts(session, 3000, 3000, 3000, 3000)) goto done;
    connection = WinHttpConnect(session, host, url.nPort, 0);
    if (!connection) goto done;
    DWORD flags = url.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    request = WinHttpOpenRequest(connection, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, NULL)) goto done;

    DWORD status = 0, status_size = sizeof(status);
    ULONGLONG length = 0;
    DWORD length_size = sizeof(length);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &status_size, NULL) ||
        status != 200 ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64, NULL, &length, &length_size, NULL) ||
        length == 0 || length > SARAB_PRECACHE_MAX_BYTES) goto done;

    size_t tmp_size = wcslen(v->precache_wpath) + 5u;
    wchar_t *tmp = calloc(tmp_size, sizeof(wchar_t));
    if (!tmp) goto done;
    swprintf(tmp, tmp_size, L"%ls.tmp", v->precache_wpath);
    HANDLE file = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        BYTE buffer[65536];
        ULONGLONG total = 0;
        while (total < length && InterlockedCompareExchange(&v->stop_precache, 0, 0) == 0) {
            DWORD got = 0, written = 0;
            if (!WinHttpReadData(request, buffer, sizeof(buffer), &got) || got == 0 ||
                got > length - total || !WriteFile(file, buffer, got, &written, NULL) || written != got) break;
            total += got;
        }
        CloseHandle(file);
        if (total == length && InterlockedCompareExchange(&v->stop_precache, 0, 0) == 0 && publish_cache(v, tmp)) {
            InterlockedExchange(&v->precache_ready, 1);
        } else {
            DeleteFileW(tmp);
        }
    }
    free(tmp);

done:
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    free(path);
    free(host);
    return 0;
}

typedef struct SarabPreroll {
    SarabVideo *video;
    const wchar_t *path;
    SarabReader reader;
    IMFSample *sample;
    LONGLONG time;
    DWORD flags;
} SarabPreroll;

static DWORD WINAPI preroll_thread_proc(LPVOID arg) {
    SarabPreroll *job = (SarabPreroll *)arg;
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 0;
    if (create_reader(job->video, job->path, &job->reader)) {
        while (InterlockedCompareExchange(&job->video->stop_decode, 0, 0) == 0) {
            HRESULT hr = read_video_sample(&job->reader, &job->sample, &job->flags, &job->time);
            if (FAILED(hr) || (job->flags & MF_SOURCE_READERF_ERROR)) SAFE_RELEASE(job->sample);
            if (job->sample || FAILED(hr) || (job->flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))) break;
        }
    }
    CoUninitialize();
    return 0;
}

static DWORD WINAPI decode_thread_proc(LPVOID arg) {
    SarabVideo *v = (SarabVideo *)arg;
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 0;

    HANDLE preroll = NULL;
    SarabPreroll job = {0};
    const wchar_t *active_path = v->last_wurl;
    const wchar_t *attempted_path = NULL;
    int restart = 0, started = 0;
    LONGLONG last_time = 0;

    while (InterlockedCompareExchange(&v->stop_decode, 0, 0) == 0) {
        EnterCriticalSection(&v->q_lock);
        int full = v->q_count == SARAB_DEC_Q_CAP;
        LeaveCriticalSection(&v->q_lock);
        if (full) {
            WaitForSingleObject(v->q_space_ev, 20);
            continue;
        }

        IMFSample *sample = NULL;
        DWORD flags = 0;
        LONGLONG time = 0;
        HRESULT hr = S_OK;
        const wchar_t *next_path = InterlockedCompareExchange(&v->precache_ready, 0, 0) ?
                                   v->precache_wpath : active_path;

        if (preroll && WaitForSingleObject(preroll, 0) == WAIT_OBJECT_0 && (restart || !job.sample)) {
            CloseHandle(preroll);
            preroll = NULL;
            if (job.sample) {
                SAFE_RELEASE(v->reader.source);
                v->reader = job.reader;
                job.reader.source = NULL;
                active_path = job.path;
                sample = job.sample;
                job.sample = NULL;
                time = job.time;
                flags = job.flags;
            }
            SAFE_RELEASE(job.reader.source);
        }

        if (!preroll && next_path != attempted_path &&
            (next_path != active_path || (started && !restart && v->reader.duration > 0 &&
             last_time >= v->reader.duration - SARAB_PREROLL_LEAD_100NS))) {
            attempted_path = next_path;
            job = (SarabPreroll){ .video = v, .path = next_path };
            // Prepare a cached reader even when the remote container has yielded no frames.
            preroll = CreateThread(NULL, 0, preroll_thread_proc, &job, 0, NULL);
        }

        if (restart) {
            if (started && !preroll) attempted_path = NULL;
            started = 0;
            if (!sample) {
                PROPVARIANT position;
                PropVariantInit(&position);
                position.vt = VT_I8;
                position.hVal.QuadPart = 0;
                hr = IMFSourceReader_SetCurrentPosition(v->reader.source, &GUID_NULL, &position);
                if (FAILED(hr)) {
                    SarabReader reopened;
                    if (create_reader(v, active_path, &reopened)) {
                        SAFE_RELEASE(v->reader.source);
                        v->reader = reopened;
                        hr = S_OK;
                    }
                }
                if (FAILED(hr)) {
                    Sleep(15);
                    continue;
                }
            }
        }

        if (!sample) hr = read_video_sample(&v->reader, &sample, &flags, &time);
        restart = SUCCEEDED(hr) && (flags & MF_SOURCE_READERF_ENDOFSTREAM);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
            restart = next_path != active_path;
            SAFE_RELEASE(sample);
            Sleep(15);
            continue;
        }
        if (!sample) {
            if (restart) Sleep(1);
            continue;
        }

        started = 1;
        last_time = time;
        EnterCriticalSection(&v->q_lock);
        int tail = (v->q_head + v->q_count) % SARAB_DEC_Q_CAP;
        v->q[tail] = (SarabDecSlot){ sample, v->reader.format };
        v->q_count++;
        LeaveCriticalSection(&v->q_lock);
    }

    if (preroll) {
        WaitForSingleObject(preroll, INFINITE);
        CloseHandle(preroll);
        SAFE_RELEASE(job.sample);
        SAFE_RELEASE(job.reader.source);
    }
    CoUninitialize();
    return 0;
}
__declspec(dllexport) int32_t sarab_video_open_stream_with_remux(
    int64_t handle, const uint8_t *path_utf8, uint64_t path_len,
    const uint8_t *cache_utf8, uint64_t cache_len, const uint8_t *ffmpeg_utf8, uint64_t ffmpeg_len) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !path_utf8 || path_len == 0) return 0;

    SarabVideo *v = ensure_device(h);
    if (!v) return 0;
    if (!v->q_lock_init) {
        InitializeCriticalSection(&v->q_lock);
        v->q_lock_init = 1;
    }
    if (!v->q_space_ev) {
        v->q_space_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!v->q_space_ev) return 0;
    }
    close_reader(v);
    release_all_targets(v);

    wchar_t *wpath = utf8_to_wide_dup(path_utf8, path_len);
    if (!wpath) return 0;

    if (!create_reader(v, wpath, &v->reader)) {
        free(wpath);
        return 0;
    }
    v->last_wurl = wpath;
    v->presented_format = v->reader.format;

    if (cache_utf8 && cache_len > 0 &&
        (wcsncmp(wpath, L"http://", 7) == 0 || wcsncmp(wpath, L"https://", 8) == 0)) {
        v->precache_wpath = utf8_to_wide_dup(cache_utf8, cache_len);
        if (v->precache_wpath) {
            v->ffmpeg_wpath = utf8_to_wide_dup(ffmpeg_utf8, ffmpeg_len);
            InterlockedExchange(&v->stop_precache, 0);
            v->precache_thread = CreateThread(NULL, 0, precache_thread_proc, v, 0, NULL);
        }
    }

    InterlockedExchange(&v->stop_decode, 0);
    v->decode_thread = CreateThread(NULL, 0, decode_thread_proc, v, 0, NULL);
    if (!v->decode_thread) {
        close_reader(v);
        return 0;
    }
    v->active = 1;
    return 1;
}

__declspec(dllexport) int32_t sarab_video_open_stream(
    int64_t handle, const uint8_t *path_utf8, uint64_t path_len,
    const uint8_t *cache_utf8, uint64_t cache_len) {
    return sarab_video_open_stream_with_remux(handle, path_utf8, path_len, cache_utf8, cache_len, NULL, 0);
}

__declspec(dllexport) int32_t sarab_video_open(int64_t handle, const uint8_t *path_utf8, uint64_t path_len) {
    return sarab_video_open_stream(handle, path_utf8, path_len, NULL, 0);
}

__declspec(dllexport) void sarab_video_close(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) return;
    if (h->video) {
        sarab_video_destroy_internal(h);
    }
    if (h->video_mode) {
        h->video_mode = 0;
        sarab_host_reembed((int64_t)(intptr_t)h);
    }
}

__declspec(dllexport) int32_t sarab_video_info(int64_t handle, int32_t *out) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !h->video || !h->video->active || !out) return 0;
    SarabVideo *v = h->video;
    out[0] = (int32_t)v->presented_format.width;
    out[1] = (int32_t)v->presented_format.height;
    out[2] = (int32_t)v->presented_format.fps_num;
    out[3] = (int32_t)v->presented_format.fps_den;
    return 1;
}

static ID3D11Texture2D *ensure_upload_texture(SarabVideo *v, uint32_t w, uint32_t h, DXGI_FORMAT fmt) {
    if (v->upload_tex && v->upload_w == w && v->upload_h == h && v->upload_fmt == fmt) {
        return v->upload_tex;
    }
    release_upload_tex(v);
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof(td));
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(v->dev, &td, NULL, &v->upload_tex))) {
        return NULL;
    }
    v->upload_w = w;
    v->upload_h = h;
    v->upload_fmt = fmt;
    return v->upload_tex;
}

static int blit_texture_to_monitors(SarabHost *h, SarabVideo *v, ID3D11Texture2D *src_tex, UINT sub_idx) {
    if (!h->video_mode) {
        h->video_mode = 1;
        sarab_host_reembed((int64_t)(intptr_t)h);
    }
    if (!sarab_host_ensure_embed(h) || h->mon_count <= 0) return 0;

    int max_w = 1, max_h = 1;
    for (int i = 0; i < h->mon_count; i++) {
        int mw = h->mons[i].rect.right - h->mons[i].rect.left;
        int mh = h->mons[i].rect.bottom - h->mons[i].rect.top;
        if (mw > max_w) max_w = mw;
        if (mh > max_h) max_h = mh;
    }
    if (!ensure_video_processor(v, v->presented_format.width, v->presented_format.height, max_w, max_h)) {
        return 0;
    }

    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd;
    memset(&ivd, 0, sizeof(ivd));
    ivd.FourCC = 0;
    ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    ivd.Texture2D.MipSlice = 0;
    ivd.Texture2D.ArraySlice = sub_idx;

    ID3D11VideoProcessorInputView *in_view = NULL;
    HRESULT hr = ID3D11VideoDevice_CreateVideoProcessorInputView(
        v->vdev, (ID3D11Resource *)src_tex, v->vp_enum, &ivd, &in_view);
    if (FAILED(hr) || !in_view) {
        // Some drivers reject VideoProcessorInputView directly on decoder-only surfaces without copy.
        D3D11_TEXTURE2D_DESC sd;
        ID3D11Texture2D_GetDesc(src_tex, &sd);
        ID3D11Texture2D *copy_tex = ensure_upload_texture(v, sd.Width, sd.Height, sd.Format);
        if (!copy_tex) return 0;
        ID3D11DeviceContext_CopySubresourceRegion(v->ctx, (ID3D11Resource *)copy_tex, 0, 0, 0, 0,
                                                  (ID3D11Resource *)src_tex, sub_idx, NULL);
        ivd.Texture2D.ArraySlice = 0;
        hr = ID3D11VideoDevice_CreateVideoProcessorInputView(
            v->vdev, (ID3D11Resource *)copy_tex, v->vp_enum, &ivd, &in_view);
        if (FAILED(hr) || !in_view) return 0;
    }

    int any_ok = 0;
    for (int i = 0; i < h->mon_count; i++) {
        if (!ensure_monitor_target(h, v, i)) continue;
        SarabVideoTarget *t = &v->targets[i];

        // Match the swapchain's current backbuffer (flip-model always exposes current backbuffer at index 0).
        ID3D11Texture2D *back = NULL;
        hr = IDXGISwapChain1_GetBuffer(t->swapchain, 0, &IID_ID3D11Texture2D, (void **)&back);
        if (FAILED(hr) || !back) {
            continue;
        }
        ID3D11VideoProcessorOutputView *ov = NULL;
        int empty_slot = -1;
        for (int b = 0; b < 2; b++) {
            if (t->out_tex[b] == back) {
                ov = t->out_views[b];
                break;
            }
            if (!t->out_tex[b] && empty_slot < 0) {
                empty_slot = b;
            }
        }
        if (!ov) {
            D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd;
            memset(&ovd, 0, sizeof(ovd));
            ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
            ovd.Texture2D.MipSlice = 0;
            hr = ID3D11VideoDevice_CreateVideoProcessorOutputView(
                v->vdev, (ID3D11Resource *)back, v->vp_enum, &ovd, &ov);
            if (SUCCEEDED(hr) && ov) {
                int slot = (empty_slot >= 0) ? empty_slot : 0;
                if (t->out_views[slot]) ID3D11VideoProcessorOutputView_Release(t->out_views[slot]);
                if (t->out_tex[slot]) ID3D11Texture2D_Release(t->out_tex[slot]);
                t->out_tex[slot] = back;
                t->out_views[slot] = ov;
                back = NULL; // ownership transferred to t->out_tex[slot]
            } else {
                ov = NULL;
            }
        }
        if (back) ID3D11Texture2D_Release(back);
        if (!ov) continue;

        // Aspect-preserving center-crop (cover) from video source to monitor rectangle.
        int64_t vw = (int64_t)v->presented_format.width;
        int64_t vh = (int64_t)v->presented_format.height;
        int64_t mw = (int64_t)t->width;
        int64_t mh = (int64_t)t->height;
        RECT src_rc = { 0, 0, (LONG)vw, (LONG)vh };
        if (vw * mh > mw * vh && mh > 0) {
            int64_t cw = (vh * mw) / mh;
            if (cw > 0 && cw <= vw) {
                int64_t cx = (vw - cw) / 2;
                src_rc.left = (LONG)cx;
                src_rc.right = (LONG)(cx + cw);
            }
        } else if (mw > 0) {
            int64_t ch = (vw * mh) / mw;
            if (ch > 0 && ch <= vh) {
                int64_t cy = (vh - ch) / 2;
                src_rc.top = (LONG)cy;
                src_rc.bottom = (LONG)(cy + ch);
            }
        }
        RECT dst_rc = { 0, 0, t->width, t->height };

        ID3D11VideoContext_VideoProcessorSetStreamFrameFormat(v->vctx, v->vp, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        ID3D11VideoContext_VideoProcessorSetStreamSourceRect(v->vctx, v->vp, 0, TRUE, &src_rc);
        ID3D11VideoContext_VideoProcessorSetStreamDestRect(v->vctx, v->vp, 0, TRUE, &dst_rc);
        ID3D11VideoContext_VideoProcessorSetOutputTargetRect(v->vctx, v->vp, TRUE, &dst_rc);
        D3D11_VIDEO_COLOR opaque_bg;
        memset(&opaque_bg, 0, sizeof(opaque_bg));
        opaque_bg.RGBA.A = 1.0f;
        ID3D11VideoContext_VideoProcessorSetOutputBackgroundColor(v->vctx, v->vp, FALSE, &opaque_bg);
        ID3D11VideoContext_VideoProcessorSetOutputAlphaFillMode(v->vctx, v->vp, D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE_OPAQUE, 0);

        D3D11_VIDEO_PROCESSOR_STREAM stream;
        memset(&stream, 0, sizeof(stream));
        stream.Enable = TRUE;
        stream.pInputSurface = in_view;

        hr = ID3D11VideoContext_VideoProcessorBlt(v->vctx, v->vp, ov, 0, 1, &stream);
        if (SUCCEEDED(hr)) {
            IDXGISwapChain1_Present(t->swapchain, 0, 0);
            any_ok = 1;
        }
    }

    ID3D11VideoProcessorInputView_Release(in_view);
    return any_ok;
}

__declspec(dllexport) int64_t sarab_video_step(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !h->video || !h->video->active) return -1;
    SarabVideo *v = h->video;

    if (!sarab_host_ensure_embed(h)) return -1;

    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);

    SarabDecSlot slot;
    memset(&slot, 0, sizeof(slot));
    if (v->q_lock_init) {
        EnterCriticalSection(&v->q_lock);
        if (v->q_count > 0) {
            slot = v->q[v->q_head];
            v->q[v->q_head].sample = NULL;
            v->q_head = (v->q_head + 1) % SARAB_DEC_Q_CAP;
            v->q_count--;
        }
        LeaveCriticalSection(&v->q_lock);
        if (v->q_space_ev) SetEvent(v->q_space_ev);
    }

    if (!slot.sample) {
        return 0;
    }
    v->presented_format = slot.format;

    IMFSample *sample = slot.sample;
    int presented = 0;
    IMFMediaBuffer *buf = NULL;
    if (SUCCEEDED(IMFSample_GetBufferByIndex(sample, 0, &buf)) && buf) {
        IMFDXGIBuffer *dxgi_buf = NULL;
        if (SUCCEEDED(IMFMediaBuffer_QueryInterface(buf, &IID_IMFDXGIBuffer, (void **)&dxgi_buf)) && dxgi_buf) {
            ID3D11Texture2D *src_tex = NULL;
            UINT sub_idx = 0;
            if (SUCCEEDED(IMFDXGIBuffer_GetResource(dxgi_buf, &IID_ID3D11Texture2D, (void **)&src_tex)) && src_tex) {
                IMFDXGIBuffer_GetSubresourceIndex(dxgi_buf, &sub_idx);
                presented = blit_texture_to_monitors(h, v, src_tex, sub_idx);
                ID3D11Texture2D_Release(src_tex);
            }
            IMFDXGIBuffer_Release(dxgi_buf);
        } else {
            BYTE *data = NULL;
            DWORD max_len = 0, cur_len = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &data, &max_len, &cur_len)) && data && cur_len > 0) {
                DXGI_FORMAT fmt = slot.format.is_nv12 ? DXGI_FORMAT_NV12 : DXGI_FORMAT_B8G8R8X8_UNORM;
                ID3D11Texture2D *up = ensure_upload_texture(v, slot.format.width, slot.format.height, fmt);
                if (up) {
                    ID3D11DeviceContext_UpdateSubresource(v->ctx, (ID3D11Resource *)up, 0, NULL, data, slot.format.stride, 0);
                    presented = blit_texture_to_monitors(h, v, up, 0);
                }
                IMFMediaBuffer_Unlock(buf);
            }
        }
        IMFMediaBuffer_Release(buf);
    }
    IMFSample_Release(sample);

    if (presented) {
        v->has_first_frame = 1;
    }
    QueryPerformanceCounter(&t1);
    int64_t us = (v->qpc_freq.QuadPart > 0)
        ? (int64_t)(((t1.QuadPart - t0.QuadPart) * 1000000LL) / v->qpc_freq.QuadPart)
        : 0LL;
    return us >= 0 ? us : 0;
}

__declspec(dllexport) int32_t sarab_video_thumb(
    const uint8_t *video_utf8, uint64_t video_len,
    const uint8_t *out_utf8, uint64_t out_len,
    int32_t dst_w, int32_t dst_h) {
    if (!video_utf8 || video_len == 0 || !out_utf8 || out_len == 0 || dst_w <= 0 || dst_h <= 0) {
        return 0;
    }
    wchar_t *wvid = utf8_to_wide_dup(video_utf8, video_len);
    wchar_t *wout = utf8_to_wide_dup(out_utf8, out_len);
    if (!wvid || !wout) {
        free(wvid);
        free(wout);
        return 0;
    }

    int com_init = 0, mf_init = 0;
    HRESULT chr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(chr)) com_init = 1;
    if (SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) mf_init = 1;

    int ok = 0;
    IMFSourceReader *reader = NULL;
    IMFAttributes *attrs = NULL;
    if (mf_init) {
        MFCreateAttributes(&attrs, 2);
        if (attrs) {
            IMFAttributes_SetUINT32(attrs, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
            IMFAttributes_SetUINT32(attrs, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        }
        HRESULT hr = MFCreateSourceReaderFromURL(wvid, attrs, &reader);
        if (attrs) IMFAttributes_Release(attrs);
        if (SUCCEEDED(hr) && reader) {
            IMFMediaType *req = NULL;
            if (SUCCEEDED(MFCreateMediaType(&req)) && req) {
                IMFMediaType_SetGUID(req, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
                IMFMediaType_SetGUID(req, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
                hr = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, req);
                IMFMediaType_Release(req);
            }
            if (SUCCEEDED(hr)) {
                PROPVARIANT pos;
                PropVariantInit(&pos);
                pos.vt = VT_I8;
                pos.hVal.QuadPart = 10000000LL; // ~1.0s to skip black intro fades when seekable
                IMFSourceReader_SetCurrentPosition(reader, &GUID_NULL, &pos);
                PropVariantClear(&pos);

                IMFMediaType *cur = NULL;
                uint32_t sw = 0, sh = 0;
                int32_t stride = 0;
                if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur)) && cur) {
                    UINT64 sz = 0;
                    if (SUCCEEDED(IMFMediaType_GetUINT64(cur, &MF_MT_FRAME_SIZE, &sz))) {
                        sw = (uint32_t)(sz >> 32);
                        sh = (uint32_t)(sz & 0xFFFFFFFFu);
                    }
                    UINT32 def_stride = 0;
                    if (SUCCEEDED(IMFMediaType_GetUINT32(cur, &MF_MT_DEFAULT_STRIDE, &def_stride))) {
                        stride = (int32_t)def_stride;
                    }
                    IMFMediaType_Release(cur);
                }
                if (stride == 0 && sw > 0) stride = (int32_t)(sw * 4u);

                IMFSample *sample = NULL;
                for (int tries = 0; tries < 6; tries++) {
                    DWORD st = 0, fl = 0;
                    LONGLONG ts = 0;
                    IMFSample *cand = NULL;
                    HRESULT rhr = IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &st, &fl, &ts, &cand);
                    if (FAILED(rhr) || (fl & MF_SOURCE_READERF_ENDOFSTREAM)) {
                        if (cand) IMFSample_Release(cand);
                        break;
                    }
                    if (cand) {
                        if (sample) IMFSample_Release(sample);
                        sample = cand;
                        if (tries >= 2) break;
                    }
                }
                if (sample && sw > 0 && sh > 0) {
                    IMFMediaBuffer *buf = NULL;
                    if (SUCCEEDED(IMFSample_GetBufferByIndex(sample, 0, &buf)) && buf) {
                        BYTE *px = NULL;
                        DWORD max_l = 0, cur_l = 0;
                        if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &px, &max_l, &cur_l)) && px && cur_l >= (DWORD)(sw * 4u)) {
                            int abs_stride = stride < 0 ? -stride : stride;
                            BYTE *base = stride < 0 ? (px + (size_t)(sh - 1u) * (size_t)abs_stride) : px;
                            int row_step = stride;

                            // Aspect-preserving center-crop from sw x sh -> dst_w x dst_h.
                            int64_t vw = (int64_t)sw, vh = (int64_t)sh;
                            int64_t dw = (int64_t)dst_w, dh = (int64_t)dst_h;
                            int64_t crop_x = 0, crop_y = 0, crop_w = vw, crop_h = vh;
                            if (vw * dh > dw * vh && dh > 0) {
                                crop_w = (vh * dw) / dh;
                                if (crop_w > 0 && crop_w <= vw) crop_x = (vw - crop_w) / 2;
                                else crop_w = vw;
                            } else if (dw > 0) {
                                crop_h = (vw * dh) / dw;
                                if (crop_h > 0 && crop_h <= vh) crop_y = (vh - crop_h) / 2;
                                else crop_h = vh;
                            }

                            size_t out_bytes = (size_t)dst_w * (size_t)dst_h * 4u;
                            uint8_t *rgba = (uint8_t *)malloc(out_bytes);
                            if (rgba) {
                                for (int y = 0; y < dst_h; y++) {
                                    int sy = (int)(crop_y + ((int64_t)y * crop_h + crop_h / 2 / dst_h) / dh);
                                    if (sy < 0) sy = 0;
                                    if ((uint32_t)sy >= sh) sy = (int)sh - 1;
                                    const BYTE *src_row = base + (ptrdiff_t)sy * (ptrdiff_t)row_step;
                                    for (int x = 0; x < dst_w; x++) {
                                        int sx = (int)(crop_x + ((int64_t)x * crop_w) / dw);
                                        if (sx < 0) sx = 0;
                                        if ((uint32_t)sx >= sw) sx = (int)sw - 1;
                                        const BYTE *p = src_row + (size_t)sx * 4u;
                                        size_t o = ((size_t)y * (size_t)dst_w + (size_t)x) * 4u;
                                        rgba[o + 0] = p[2];
                                        rgba[o + 1] = p[1];
                                        rgba[o + 2] = p[0];
                                        rgba[o + 3] = 255u;
                                    }
                                }
                                size_t wout_len = wcslen(wout);
                                wchar_t *wtmp = (wchar_t *)calloc(wout_len + 8u, sizeof(wchar_t));
                                if (wtmp) {
                                    swprintf(wtmp, wout_len + 8u, L"%ls.tmp", wout);
                                    HANDLE hf = CreateFileW(wtmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                                    if (hf != INVALID_HANDLE_VALUE) {
                                        DWORD written = 0;
                                        if (WriteFile(hf, rgba, (DWORD)out_bytes, &written, NULL) && written == (DWORD)out_bytes) {
                                            CloseHandle(hf);
                                            if (MoveFileExW(wtmp, wout, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                                                ok = 1;
                                            }
                                        } else {
                                            CloseHandle(hf);
                                        }
                                        if (!ok) DeleteFileW(wtmp);
                                    }
                                    free(wtmp);
                                }
                                free(rgba);
                            }
                        }
                        IMFMediaBuffer_Unlock(buf);
                        IMFMediaBuffer_Release(buf);
                    }
                    IMFSample_Release(sample);
                }
            }
            IMFSourceReader_Release(reader);
        }
    }
    if (mf_init) MFShutdown();
    if (com_init) CoUninitialize();
    free(wvid);
    free(wout);
    return ok ? 1 : 0;
}
