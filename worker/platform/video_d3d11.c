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
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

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
    IMFSourceReader *reader;
    wchar_t *last_wurl;

    uint32_t vid_w;
    uint32_t vid_h;
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t stride;
    int is_nv12;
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

static void close_reader_only(SarabVideo *v) {
    if (!v) return;
    if (v->reader) {
        IMFSourceReader_Release(v->reader);
        v->reader = NULL;
    }
    release_vp(v);
    release_upload_tex(v);
    v->vid_w = 0;
    v->vid_h = 0;
    v->fps_num = 30;
    v->fps_den = 1;
    v->stride = 0;
    v->is_nv12 = 0;
    v->active = 0;
    v->has_first_frame = 0;
}

static void close_reader(SarabVideo *v) {
    if (!v) return;
    close_reader_only(v);
    if (v->last_wurl) {
        free(v->last_wurl);
        v->last_wurl = NULL;
    }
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

static int configure_reader_type(SarabVideo *v, const GUID *subtype, int is_nv12) {
    IMFMediaType *mt = NULL;
    if (FAILED(MFCreateMediaType(&mt)) || !mt) return 0;
    IMFMediaType_SetGUID(mt, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(mt, &MF_MT_SUBTYPE, subtype);
    HRESULT hr = IMFSourceReader_SetCurrentMediaType(v->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, mt);
    IMFMediaType_Release(mt);
    if (FAILED(hr)) return 0;

    IMFMediaType *cur = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(v->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur)) || !cur) {
        return 0;
    }
    UINT64 sz = 0;
    if (SUCCEEDED(IMFMediaType_GetUINT64(cur, &MF_MT_FRAME_SIZE, &sz))) {
        v->vid_w = (uint32_t)(sz >> 32);
        v->vid_h = (uint32_t)(sz & 0xFFFFFFFFu);
    }
    UINT64 rate = 0;
    if (SUCCEEDED(IMFMediaType_GetUINT64(cur, &MF_MT_FRAME_RATE, &rate))) {
        uint32_t num = (uint32_t)(rate >> 32);
        uint32_t den = (uint32_t)(rate & 0xFFFFFFFFu);
        if (num > 0 && den > 0) {
            v->fps_num = num;
            v->fps_den = den;
        }
    }
    UINT32 st = 0;
    if (SUCCEEDED(IMFMediaType_GetUINT32(cur, &MF_MT_DEFAULT_STRIDE, &st))) {
        v->stride = st;
    } else {
        v->stride = is_nv12 ? v->vid_w : v->vid_w * 4u;
    }
    v->is_nv12 = is_nv12;
    IMFMediaType_Release(cur);
    return (v->vid_w > 0 && v->vid_h > 0) ? 1 : 0;
}

static int open_reader_wurl(SarabVideo *v, const wchar_t *wpath) {
    close_reader_only(v);
    release_all_targets(v);

    IMFAttributes *attrs = NULL;
    MFCreateAttributes(&attrs, 4);
    if (attrs) {
        IMFAttributes_SetUnknown(attrs, &MF_SOURCE_READER_D3D_MANAGER, (IUnknown *)v->dxgi_mgr);
        IMFAttributes_SetUINT32(attrs, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        IMFAttributes_SetUINT32(attrs, &MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
    }

    HRESULT hr = MFCreateSourceReaderFromURL(wpath, attrs, &v->reader);
    if (attrs) IMFAttributes_Release(attrs);
    if (FAILED(hr) || !v->reader) {
        close_reader_only(v);
        return 0;
    }

    // Prefer NV12 native hardware decoder output; fall back to RGB32 if needed.
    if (!configure_reader_type(v, &MFVideoFormat_NV12, 1) &&
        !configure_reader_type(v, &MFVideoFormat_RGB32, 0)) {
        close_reader_only(v);
        return 0;
    }

    v->active = 1;
    return 1;
}

__declspec(dllexport) int32_t sarab_video_open(int64_t handle, const uint8_t *path_utf8, uint64_t path_len) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !path_utf8 || path_len == 0) return 0;

    SarabVideo *v = ensure_device(h);
    if (!v) return 0;
    close_reader(v);

    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char *)path_utf8, (int)path_len, NULL, 0);
    if (wlen <= 0) return 0;
    wchar_t *wpath = (wchar_t *)calloc((size_t)wlen + 1u, sizeof(wchar_t));
    if (!wpath) return 0;
    MultiByteToWideChar(CP_UTF8, 0, (const char *)path_utf8, (int)path_len, wpath, wlen);
    wpath[wlen] = 0;

    if (!open_reader_wurl(v, wpath)) {
        free(wpath);
        return 0;
    }
    v->last_wurl = wpath;
    return 1;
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
    out[0] = (int32_t)v->vid_w;
    out[1] = (int32_t)v->vid_h;
    out[2] = (int32_t)v->fps_num;
    out[3] = (int32_t)v->fps_den;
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
    if (!ensure_video_processor(v, v->vid_w, v->vid_h, max_w, max_h)) {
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
        int64_t vw = (int64_t)v->vid_w;
        int64_t vh = (int64_t)v->vid_h;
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
    if (!h || !h->video || !h->video->active || !h->video->reader) return -1;
    SarabVideo *v = h->video;

    if (!sarab_host_ensure_embed(h)) return -1;

    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);

    IMFSample *sample = NULL;
    DWORD stream = 0, flags = 0;
    LONGLONG ts = 0;
    HRESULT hr = IMFSourceReader_ReadSample(
        v->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &ts, &sample);

    if (SUCCEEDED(hr) && (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
        if (sample) {
            IMFSample_Release(sample);
            sample = NULL;
        }
        PROPVARIANT pos;
        PropVariantInit(&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = 0;
        hr = IMFSourceReader_SetCurrentPosition(v->reader, &GUID_NULL, &pos);
        PropVariantClear(&pos);
        if (FAILED(hr)) {
            if (!v->last_wurl || !open_reader_wurl(v, v->last_wurl)) {
                return -1;
            }
        }
        flags = 0;
        hr = IMFSourceReader_ReadSample(
            v->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &ts, &sample);
    }

    if (FAILED(hr)) {
        if (sample) IMFSample_Release(sample);
        return -1;
    }
    if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0) {
        IMFMediaType *cur = NULL;
        if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(v->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur)) && cur) {
            UINT64 sz = 0;
            if (SUCCEEDED(IMFMediaType_GetUINT64(cur, &MF_MT_FRAME_SIZE, &sz))) {
                v->vid_w = (uint32_t)(sz >> 32);
                v->vid_h = (uint32_t)(sz & 0xFFFFFFFFu);
            }
            IMFMediaType_Release(cur);
        }
    }
    if (!sample) {
        return 0;
    }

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
            // CPU fallback if a software decoder returned a plain IMFMediaBuffer.
            BYTE *data = NULL;
            DWORD max_len = 0, cur_len = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &data, &max_len, &cur_len)) && data && cur_len > 0) {
                DXGI_FORMAT fmt = v->is_nv12 ? DXGI_FORMAT_NV12 : DXGI_FORMAT_B8G8R8X8_UNORM;
                ID3D11Texture2D *up = ensure_upload_texture(v, v->vid_w, v->vid_h, fmt);
                if (up) {
                    UINT row_pitch = v->stride > 0 ? v->stride : (v->is_nv12 ? v->vid_w : v->vid_w * 4u);
                    ID3D11DeviceContext_UpdateSubresource(v->ctx, (ID3D11Resource *)up, 0, NULL, data, row_pitch, 0);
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
