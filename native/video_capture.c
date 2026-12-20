#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d10.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <codecapi.h>
#include "video_capture.h"

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif

#define VIDEO_AUDIO_PACKET_COUNT 256
#define VIDEO_OUTPUT_VIEW_COUNT 12
#define VIDEO_PROGRESS_INTERVAL_MS 250

typedef HRESULT (WINAPI *CoInitializeExProc)(LPVOID, DWORD);
typedef void (WINAPI *CoUninitializeProc)(void);
typedef HRESULT (WINAPI *CoCreateInstanceProc)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef void (WINAPI *CoTaskMemFreeProc)(LPVOID);
typedef HRESULT (WINAPI *MFStartupProc)(ULONG, DWORD);
typedef HRESULT (WINAPI *MFShutdownProc)(void);
typedef HRESULT (WINAPI *MFCreateAttributesProc)(IMFAttributes **, UINT32);
typedef HRESULT (WINAPI *MFCreateMediaTypeProc)(IMFMediaType **);
typedef HRESULT (WINAPI *MFCreateSampleProc)(IMFSample **);
typedef HRESULT (WINAPI *MFCreateMemoryBufferProc)(DWORD, IMFMediaBuffer **);
typedef HRESULT (WINAPI *MFCreateDXGIDeviceManagerProc)(UINT *, IMFDXGIDeviceManager **);
typedef HRESULT (WINAPI *MFCreateVideoSampleAllocatorExProc)(REFIID, void **);
typedef HRESULT (WINAPI *MFCreateSinkWriterFromURLProc)(LPCWSTR, IMFByteStream *, IMFAttributes *, IMFSinkWriter **);
typedef HRESULT (WINAPI *MFCreateSourceReaderFromURLProc)(LPCWSTR, IMFAttributes *, IMFSourceReader **);
typedef HRESULT (WINAPI *MFTEnumExProc)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO *, const MFT_REGISTER_TYPE_INFO *, IMFActivate ***, UINT32 *);
typedef HANDLE (WINAPI *AvSetMmThreadCharacteristicsProc)(LPCWSTR, LPDWORD);
typedef BOOL (WINAPI *AvRevertMmThreadCharacteristicsProc)(HANDLE);

typedef struct VIDEO_RUNTIME
{
    HMODULE ole32;
    HMODULE mfplat;
    HMODULE mfreadwrite;
    HMODULE mmdevapi;
    HMODULE avrt;
    CoInitializeExProc coInitializeEx;
    CoUninitializeProc coUninitialize;
    CoCreateInstanceProc coCreateInstance;
    CoTaskMemFreeProc coTaskMemFree;
    MFStartupProc mfStartup;
    MFShutdownProc mfShutdown;
    MFCreateAttributesProc mfCreateAttributes;
    MFCreateMediaTypeProc mfCreateMediaType;
    MFCreateSampleProc mfCreateSample;
    MFCreateMemoryBufferProc mfCreateMemoryBuffer;
    MFCreateDXGIDeviceManagerProc mfCreateDXGIDeviceManager;
    MFCreateVideoSampleAllocatorExProc mfCreateVideoSampleAllocatorEx;
    MFCreateSinkWriterFromURLProc mfCreateSinkWriterFromURL;
    MFCreateSourceReaderFromURLProc mfCreateSourceReaderFromURL;
    MFTEnumExProc mftEnumEx;
    AvSetMmThreadCharacteristicsProc avSetMmThreadCharacteristics;
    AvRevertMmThreadCharacteristicsProc avRevertMmThreadCharacteristics;
    BOOL mediaFoundationStarted;
} VIDEO_RUNTIME;

typedef struct VIDEO_DEVICE_CACHE
{
    RECT outputBounds;
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGIOutput1 *output;
} VIDEO_DEVICE_CACHE;

typedef struct AUDIO_PACKET
{
    DWORD offset;
    DWORD bytes;
    UINT32 frames;
    LONGLONG timestamp100ns;
} AUDIO_PACKET;

typedef struct AUDIO_CAPTURE
{
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    IAudioClient *client;
    IAudioCaptureClient *capture;
    WAVEFORMATEXTENSIBLE format;
    UINT32 formatBytes;
    UINT32 bufferFrames;
    HANDLE event;
    HANDLE thread;
    HANDLE stopEvent;
    CRITICAL_SECTION lock;
    BOOL lockInitialized;
    BYTE *ring;
    BYTE *scratch;
    DWORD ringCapacity;
    DWORD ringUsed;
    DWORD writeOffset;
    AUDIO_PACKET packets[VIDEO_AUDIO_PACKET_COUNT];
    UINT packetRead;
    UINT packetWrite;
    UINT packetCount;
    volatile LONG failed;
    BOOL initialized;
} AUDIO_CAPTURE;

typedef struct OUTPUT_VIEW_ENTRY
{
    ID3D11Texture2D *texture;
    ID3D11VideoProcessorOutputView *view;
} OUTPUT_VIEW_ENTRY;

typedef struct VIDEO_SESSION
{
    VIDEO_RECORD_CONFIG config;
    RECT outputBounds;
    UINT width;
    UINT height;
    UINT fps;
    BOOL hardware;
    BOOL writerBegun;
    BOOL started;
    IDXGIOutputDuplication *duplication;
    ID3D11Texture2D *desktopTexture;
    ID3D11Texture2D *compositeTexture;
    IDXGISurface1 *compositeSurface;
    ID3D11Texture2D *stagingTexture;
    ID3D11VideoDevice *videoDevice;
    ID3D11VideoContext *videoContext;
    ID3D11VideoProcessorEnumerator *videoEnumerator;
    ID3D11VideoProcessor *videoProcessor;
    ID3D11VideoProcessorInputView *desktopInputView;
    ID3D11VideoProcessorInputView *compositeInputView;
    IMFDXGIDeviceManager *dxgiManager;
    IMFVideoSampleAllocatorEx *sampleAllocator;
    IMFMediaType *gpuInputType;
    OUTPUT_VIEW_ENTRY outputViews[VIDEO_OUTPUT_VIEW_COUNT];
    IMFSinkWriter *writer;
    DWORD videoStream;
    DWORD audioStream;
    AUDIO_CAPTURE audio;
    WCHAR partialPath[MAX_PATH];
    WCHAR finalPath[MAX_PATH];
    UINT framesWritten;
    UINT droppedFrames;
    ULONGLONG audioFramesWritten;
    LONGLONG start100ns;
    BOOL audioDeviceLost;
    BOOL haveDesktopFrame;
    HCURSOR cursorHandle;
    POINT cursorHotspot;
} VIDEO_SESSION;

typedef struct VIDEO_RECORDER
{
    HWND notifyWindow;
    VIDEO_RECORD_CONFIG config;
    HANDLE thread;
    HANDLE beginEvent;
    HANDLE stopEvent;
    volatile LONG state;
} VIDEO_RECORDER;

static VIDEO_RUNTIME g_videoRuntime;
static VIDEO_DEVICE_CACHE g_videoDeviceCache;
static VIDEO_RECORDER g_videoRecorder;
static HRESULT g_videoLastHresult;
static UINT g_videoLastStage;

static const GUID g_clsidMMDeviceEnumerator = { 0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e } };
static const GUID g_iidMMDeviceEnumerator = { 0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 } };
static const GUID g_iidAudioClient = { 0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 } };
static const GUID g_iidAudioCaptureClient = { 0xc8adbd64, 0xe71e, 0x48a0, { 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17 } };

static BOOL SameRect(RECT a, RECT b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

static BOOL SameGuidValue(const GUID *a, const GUID *b)
{
    int i;
    if (a->Data1 != b->Data1 || a->Data2 != b->Data2 || a->Data3 != b->Data3) return FALSE;
    for (i = 0; i < 8; ++i)
    {
        if (a->Data4[i] != b->Data4[i]) return FALSE;
    }
    return TRUE;
}

static BOOL RectInside(RECT inner, RECT outer)
{
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right && inner.bottom <= outer.bottom;
}

static UINT RectWidthU(RECT rect)
{
    return rect.right > rect.left ? (UINT)(rect.right - rect.left) : 0;
}

static UINT RectHeightU(RECT rect)
{
    return rect.bottom > rect.top ? (UINT)(rect.bottom - rect.top) : 0;
}

static ULONGLONG PackRatio(UINT32 high, UINT32 low)
{
    return ((ULONGLONG)high << 32) | low;
}

static BOOL CopyWideString(WCHAR *destination, UINT capacity, const WCHAR *source)
{
    UINT length;
    if (!destination || !capacity || !source) return FALSE;
    length = (UINT)lstrlenW(source);
    if (length >= capacity)
    {
        destination[0] = 0;
        return FALSE;
    }
    CopyMemory(destination, source, (length + 1) * sizeof(WCHAR));
    return TRUE;
}

static BOOL AppendWideString(WCHAR *destination, UINT capacity, const WCHAR *suffix)
{
    UINT length;
    UINT suffixLength;
    if (!destination || !capacity || !suffix) return FALSE;
    length = (UINT)lstrlenW(destination);
    suffixLength = (UINT)lstrlenW(suffix);
    if (length >= capacity || suffixLength >= capacity - length) return FALSE;
    CopyMemory(destination + length, suffix, (suffixLength + 1) * sizeof(WCHAR));
    return TRUE;
}

static void SetRecorderState(VIDEO_RECORD_STATE state)
{
    InterlockedExchange(&g_videoRecorder.state, (LONG)state);
}

static BOOL IsStopRequested(void)
{
    return g_videoRecorder.stopEvent && WaitForSingleObject(g_videoRecorder.stopEvent, 0) == WAIT_OBJECT_0;
}

static BOOL LoadRequiredProc(HMODULE module, const char *name, FARPROC *target)
{
    *target = module ? GetProcAddress(module, name) : 0;
    return *target != 0;
}

// The modules are never freed: devices cached in g_videoDeviceCache and g_dxgiCache can
// outlive any single call. A racing first use only adds a module reference.
static FARPROC volatile g_createDxgiFactory1Proc;
static FARPROC volatile g_d3d11CreateDeviceProc;

static FARPROC ResolveSystemProcOnce(FARPROC volatile *slot, const WCHAR *dll, const char *name)
{
    FARPROC proc = *slot;
    HMODULE module;
    if (proc)
    {
        return proc;
    }
    module = LoadLibraryExW(dll, 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    proc = module ? GetProcAddress(module, name) : 0;
    if (proc)
    {
        *slot = proc;
    }
    return proc;
}

typedef HRESULT (WINAPI *CreateDXGIFactory1Proc)(REFIID, void **);

HRESULT WINAPI LazyCreateDXGIFactory1(REFIID riid, void **factory)
{
    CreateDXGIFactory1Proc proc = (CreateDXGIFactory1Proc)ResolveSystemProcOnce(
        &g_createDxgiFactory1Proc, L"dxgi.dll", "CreateDXGIFactory1");
    if (!proc)
    {
        *factory = 0;
        return E_FAIL;
    }
    return proc(riid, factory);
}

HRESULT WINAPI LazyD3D11CreateDevice(
    IDXGIAdapter *adapter,
    D3D_DRIVER_TYPE driverType,
    HMODULE software,
    UINT flags,
    const D3D_FEATURE_LEVEL *featureLevels,
    UINT featureLevelCount,
    UINT sdkVersion,
    ID3D11Device **device,
    D3D_FEATURE_LEVEL *featureLevel,
    ID3D11DeviceContext **context)
{
    PFN_D3D11_CREATE_DEVICE proc = (PFN_D3D11_CREATE_DEVICE)ResolveSystemProcOnce(
        &g_d3d11CreateDeviceProc, L"d3d11.dll", "D3D11CreateDevice");
    if (!proc)
    {
        if (device) *device = 0;
        if (context) *context = 0;
        return E_FAIL;
    }
    return proc(adapter, driverType, software, flags, featureLevels, featureLevelCount,
        sdkVersion, device, featureLevel, context);
}

static void UnloadVideoRuntime(void)
{
    VIDEO_RUNTIME *runtime = &g_videoRuntime;
    if (runtime->mediaFoundationStarted && runtime->mfShutdown)
    {
        runtime->mfShutdown();
    }
    if (runtime->avrt) FreeLibrary(runtime->avrt);
    if (runtime->mmdevapi) FreeLibrary(runtime->mmdevapi);
    if (runtime->mfreadwrite) FreeLibrary(runtime->mfreadwrite);
    if (runtime->mfplat) FreeLibrary(runtime->mfplat);
    if (runtime->ole32) FreeLibrary(runtime->ole32);
    ZeroMemory(runtime, sizeof(*runtime));
}

static BOOL LoadVideoRuntime(void)
{
    VIDEO_RUNTIME *runtime = &g_videoRuntime;
    if (runtime->mfCreateSinkWriterFromURL)
    {
        return TRUE;
    }

    runtime->ole32 = LoadLibraryExW(L"ole32.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    runtime->mfplat = LoadLibraryExW(L"mfplat.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    runtime->mfreadwrite = LoadLibraryExW(L"mfreadwrite.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    runtime->mmdevapi = LoadLibraryExW(L"mmdevapi.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    runtime->avrt = LoadLibraryExW(L"avrt.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!runtime->ole32 || !runtime->mfplat || !runtime->mfreadwrite || !runtime->mmdevapi)
    {
        goto LoadFailed;
    }

#define LOAD_PROC(module, field, name) \
    if (!LoadRequiredProc((module), (name), (FARPROC *)&runtime->field)) goto LoadFailed
    LOAD_PROC(runtime->ole32, coInitializeEx, "CoInitializeEx");
    LOAD_PROC(runtime->ole32, coUninitialize, "CoUninitialize");
    LOAD_PROC(runtime->ole32, coCreateInstance, "CoCreateInstance");
    LOAD_PROC(runtime->ole32, coTaskMemFree, "CoTaskMemFree");
    LOAD_PROC(runtime->mfplat, mfStartup, "MFStartup");
    LOAD_PROC(runtime->mfplat, mfShutdown, "MFShutdown");
    LOAD_PROC(runtime->mfplat, mfCreateAttributes, "MFCreateAttributes");
    LOAD_PROC(runtime->mfplat, mfCreateMediaType, "MFCreateMediaType");
    LOAD_PROC(runtime->mfplat, mfCreateSample, "MFCreateSample");
    LOAD_PROC(runtime->mfplat, mfCreateMemoryBuffer, "MFCreateMemoryBuffer");
    LOAD_PROC(runtime->mfplat, mfCreateDXGIDeviceManager, "MFCreateDXGIDeviceManager");
    LOAD_PROC(runtime->mfplat, mfCreateVideoSampleAllocatorEx, "MFCreateVideoSampleAllocatorEx");
    LOAD_PROC(runtime->mfplat, mftEnumEx, "MFTEnumEx");
    LOAD_PROC(runtime->mfreadwrite, mfCreateSinkWriterFromURL, "MFCreateSinkWriterFromURL");
    LOAD_PROC(runtime->mfreadwrite, mfCreateSourceReaderFromURL, "MFCreateSourceReaderFromURL");
#undef LOAD_PROC

    if (runtime->avrt)
    {
        runtime->avSetMmThreadCharacteristics = (AvSetMmThreadCharacteristicsProc)GetProcAddress(runtime->avrt, "AvSetMmThreadCharacteristicsW");
        runtime->avRevertMmThreadCharacteristics = (AvRevertMmThreadCharacteristicsProc)GetProcAddress(runtime->avrt, "AvRevertMmThreadCharacteristics");
    }
    return TRUE;

LoadFailed:
    UnloadVideoRuntime();
    return FALSE;
}

static void ReleaseVideoDeviceCache(void)
{
    if (g_videoDeviceCache.output) IDXGIOutput1_Release(g_videoDeviceCache.output);
    if (g_videoDeviceCache.context) ID3D11DeviceContext_Release(g_videoDeviceCache.context);
    if (g_videoDeviceCache.device) ID3D11Device_Release(g_videoDeviceCache.device);
    ZeroMemory(&g_videoDeviceCache, sizeof(g_videoDeviceCache));
}

static VIDEO_RECORD_ERROR EnsureVideoDevice(RECT target, RECT *outputBounds)
{
    IDXGIFactory1 *factory = 0;
    IDXGIAdapter1 *adapter = 0;
    IDXGIOutput *output = 0;
    IDXGIOutput1 *output1 = 0;
    DXGI_OUTPUT_DESC desc;
    D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL createdLevel;
    ID3D11Device *device = 0;
    ID3D11DeviceContext *context = 0;
    ID3D10Multithread *multithread = 0;
    UINT adapterIndex;
    UINT outputIndex;
    HRESULT result;
    BOOL found = FALSE;

    ZeroMemory(&desc, sizeof(desc));

    if (!RectWidthU(target) || !RectHeightU(target))
    {
        return VIDEO_ERROR_INVALID_TARGET;
    }

    result = LazyCreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    if (FAILED(result))
    {
        return VIDEO_ERROR_D3D;
    }

    for (adapterIndex = 0; !found && IDXGIFactory1_EnumAdapters1(factory, adapterIndex, &adapter) != DXGI_ERROR_NOT_FOUND; ++adapterIndex)
    {
        for (outputIndex = 0; !found && IDXGIAdapter1_EnumOutputs(adapter, outputIndex, &output) != DXGI_ERROR_NOT_FOUND; ++outputIndex)
        {
            ZeroMemory(&desc, sizeof(desc));
            if (SUCCEEDED(IDXGIOutput_GetDesc(output, &desc)) && RectInside(target, desc.DesktopCoordinates))
            {
                found = TRUE;
                break;
            }
            IDXGIOutput_Release(output);
            output = 0;
        }
        if (!found)
        {
            IDXGIAdapter1_Release(adapter);
            adapter = 0;
        }
    }

    if (!found || !adapter || !output)
    {
        if (output) IDXGIOutput_Release(output);
        if (adapter) IDXGIAdapter1_Release(adapter);
        IDXGIFactory1_Release(factory);
        return VIDEO_ERROR_CROSS_MONITOR;
    }
    *outputBounds = desc.DesktopCoordinates;
    if (desc.Rotation != DXGI_MODE_ROTATION_IDENTITY)
    {
        IDXGIOutput_Release(output);
        IDXGIAdapter1_Release(adapter);
        IDXGIFactory1_Release(factory);
        return VIDEO_ERROR_ROTATED_DISPLAY;
    }

    if (g_videoDeviceCache.device &&
        SameRect(g_videoDeviceCache.outputBounds, desc.DesktopCoordinates) &&
        SUCCEEDED(ID3D11Device_GetDeviceRemovedReason(g_videoDeviceCache.device)))
    {
        IDXGIOutput_Release(output);
        IDXGIAdapter1_Release(adapter);
        IDXGIFactory1_Release(factory);
        return VIDEO_ERROR_NONE;
    }

    ReleaseVideoDeviceCache();
    result = LazyD3D11CreateDevice(
        (IDXGIAdapter *)adapter,
        D3D_DRIVER_TYPE_UNKNOWN,
        0,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
        levels,
        ARRAYSIZE(levels),
        D3D11_SDK_VERSION,
        &device,
        &createdLevel,
        &context);
    if (SUCCEEDED(result))
    {
        if (SUCCEEDED(ID3D11Device_QueryInterface(device, &IID_ID3D10Multithread, (void **)&multithread)))
        {
            ID3D10Multithread_SetMultithreadProtected(multithread, TRUE);
            ID3D10Multithread_Release(multithread);
            multithread = 0;
        }
        result = IDXGIOutput_QueryInterface(output, &IID_IDXGIOutput1, (void **)&output1);
    }
    if (FAILED(result) || !output1)
    {
        if (context) ID3D11DeviceContext_Release(context);
        if (device) ID3D11Device_Release(device);
        IDXGIOutput_Release(output);
        IDXGIAdapter1_Release(adapter);
        IDXGIFactory1_Release(factory);
        return VIDEO_ERROR_D3D;
    }

    g_videoDeviceCache.outputBounds = desc.DesktopCoordinates;
    g_videoDeviceCache.device = device;
    g_videoDeviceCache.context = context;
    g_videoDeviceCache.output = output1;
    IDXGIOutput_Release(output);
    IDXGIAdapter1_Release(adapter);
    IDXGIFactory1_Release(factory);
    return VIDEO_ERROR_NONE;
}

static BOOL BuildRecordingRoot(WCHAR *root, UINT capacity)
{
    DWORD length;
    if (!root || capacity < 2) return FALSE;
    length = GetTempPathW(capacity, root);
    if (!length || length >= capacity) return FALSE;
    if (root[length - 1] != L'\\' && !AppendWideString(root, capacity, L"\\")) return FALSE;
    if (!AppendWideString(root, capacity, L"WinCapSimple")) return FALSE;
    CreateDirectoryW(root, 0);
    if (!AppendWideString(root, capacity, L"\\Recordings")) return FALSE;
    CreateDirectoryW(root, 0);
    return TRUE;
}

static BOOL CreateRecordingPaths(WCHAR *partialPath, WCHAR *finalPath)
{
    WCHAR root[MAX_PATH];
    WCHAR name[96];
    SYSTEMTIME time;
    DWORD attributes;
    int index;

    if (!BuildRecordingRoot(root, ARRAYSIZE(root))) return FALSE;
    GetLocalTime(&time);
    for (index = 0; index < 100; ++index)
    {
        if (index == 0)
        {
            wsprintfW(name, L"\\recording_%04d%02d%02d_%02d%02d%02d", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
        }
        else
        {
            wsprintfW(name, L"\\recording_%04d%02d%02d_%02d%02d%02d_%02d", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, index);
        }
        if (!CopyWideString(finalPath, MAX_PATH, root) ||
            !AppendWideString(finalPath, MAX_PATH, name) ||
            !AppendWideString(finalPath, MAX_PATH, L".mp4")) return FALSE;
        attributes = GetFileAttributesW(finalPath);
        if (attributes == INVALID_FILE_ATTRIBUTES)
        {
            if (!CopyWideString(partialPath, MAX_PATH, root) ||
                !AppendWideString(partialPath, MAX_PATH, name) ||
                !AppendWideString(partialPath, MAX_PATH, L".partial.mp4")) return FALSE;
            if (GetFileAttributesW(partialPath) == INVALID_FILE_ATTRIBUTES)
            {
                return TRUE;
            }
        }
    }
    return FALSE;
}

static void CleanupOldRecordings(void)
{
    WCHAR root[MAX_PATH];
    WCHAR query[MAX_PATH];
    WCHAR path[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE find;
    FILETIME now;
    ULARGE_INTEGER nowValue;
    ULARGE_INTEGER fileValue;
    ULONGLONG age;
    ULONGLONG limit;

    if (!BuildRecordingRoot(root, ARRAYSIZE(root))) return;
    if (!CopyWideString(query, ARRAYSIZE(query), root) || !AppendWideString(query, ARRAYSIZE(query), L"\\*")) return;
    find = FindFirstFileW(query, &data);
    if (find == INVALID_HANDLE_VALUE) return;
    GetSystemTimeAsFileTime(&now);
    nowValue.LowPart = now.dwLowDateTime;
    nowValue.HighPart = now.dwHighDateTime;
    do
    {
        int length;
        BOOL partial;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        length = lstrlenW(data.cFileName);
        partial = length >= 12 && lstrcmpW(data.cFileName + length - 12, L".partial.mp4") == 0;
        if (!partial && (length < 4 || lstrcmpW(data.cFileName + length - 4, L".mp4") != 0)) continue;
        fileValue.LowPart = data.ftLastWriteTime.dwLowDateTime;
        fileValue.HighPart = data.ftLastWriteTime.dwHighDateTime;
        age = nowValue.QuadPart > fileValue.QuadPart ? nowValue.QuadPart - fileValue.QuadPart : 0;
        limit = (partial ? 1ULL : 7ULL) * 24ULL * 60ULL * 60ULL * 10000000ULL;
        if (age > limit)
        {
            if (!CopyWideString(path, ARRAYSIZE(path), root) ||
                !AppendWideString(path, ARRAYSIZE(path), L"\\") ||
                !AppendWideString(path, ARRAYSIZE(path), data.cFileName)) continue;
            DeleteFileW(path);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

static void AudioRelease(AUDIO_CAPTURE *audio);
static void SessionRelease(VIDEO_SESSION *session);

static void AudioDropOldestLocked(AUDIO_CAPTURE *audio)
{
    AUDIO_PACKET *packet;
    if (!audio->packetCount) return;
    packet = &audio->packets[audio->packetRead];
    if (packet->bytes <= audio->ringUsed) audio->ringUsed -= packet->bytes;
    else audio->ringUsed = 0;
    audio->packetRead = (audio->packetRead + 1) % VIDEO_AUDIO_PACKET_COUNT;
    --audio->packetCount;
}

static void AudioCopyToRing(AUDIO_CAPTURE *audio, DWORD offset, const BYTE *source, DWORD bytes, BOOL silent)
{
    DWORD first = bytes;
    if (offset + first > audio->ringCapacity) first = audio->ringCapacity - offset;
    if (silent)
    {
        ZeroMemory(audio->ring + offset, first);
        if (bytes > first) ZeroMemory(audio->ring, bytes - first);
    }
    else
    {
        CopyMemory(audio->ring + offset, source, first);
        if (bytes > first) CopyMemory(audio->ring, source + first, bytes - first);
    }
}

static void AudioPush(AUDIO_CAPTURE *audio, const BYTE *data, UINT32 frames, DWORD flags, LONGLONG timestamp100ns)
{
    AUDIO_PACKET *packet;
    DWORD bytes;
    BOOL silent;
    if (!audio || !audio->ring || !frames) return;
    bytes = frames * audio->format.Format.nBlockAlign;
    if (!bytes || bytes > audio->ringCapacity)
    {
        return;
    }
    silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data;
    EnterCriticalSection(&audio->lock);
    while (audio->packetCount >= VIDEO_AUDIO_PACKET_COUNT || audio->ringCapacity - audio->ringUsed < bytes)
    {
        AudioDropOldestLocked(audio);
    }
    packet = &audio->packets[audio->packetWrite];
    packet->offset = audio->writeOffset;
    packet->bytes = bytes;
    packet->frames = frames;
    packet->timestamp100ns = timestamp100ns;
    AudioCopyToRing(audio, packet->offset, data, bytes, silent);
    audio->writeOffset = (audio->writeOffset + bytes) % audio->ringCapacity;
    audio->ringUsed += bytes;
    audio->packetWrite = (audio->packetWrite + 1) % VIDEO_AUDIO_PACKET_COUNT;
    ++audio->packetCount;
    LeaveCriticalSection(&audio->lock);
}

static DWORD WINAPI AudioCaptureThread(void *parameter)
{
    AUDIO_CAPTURE *audio = (AUDIO_CAPTURE *)parameter;
    HANDLE waits[2];
    BYTE *data;
    UINT32 frames;
    DWORD flags;
    UINT64 devicePosition;
    UINT64 qpcPosition;
    UINT32 packetFrames;
    HRESULT result;
    DWORD taskIndex = 0;
    HANDLE mmcss = 0;
    BOOL comInitialized = FALSE;

    if (g_videoRuntime.coInitializeEx && SUCCEEDED(g_videoRuntime.coInitializeEx(0, COINIT_MULTITHREADED)))
    {
        comInitialized = TRUE;
    }
    if (g_videoRuntime.avSetMmThreadCharacteristics)
    {
        mmcss = g_videoRuntime.avSetMmThreadCharacteristics(L"Audio", &taskIndex);
    }
    waits[0] = audio->stopEvent;
    waits[1] = audio->event;
    while (WaitForMultipleObjects(2, waits, FALSE, 100) != WAIT_OBJECT_0)
    {
        packetFrames = 0;
        result = IAudioCaptureClient_GetNextPacketSize(audio->capture, &packetFrames);
        if (FAILED(result))
        {
            InterlockedExchange(&audio->failed, 1);
            break;
        }
        while (packetFrames && WaitForSingleObject(audio->stopEvent, 0) != WAIT_OBJECT_0)
        {
            data = 0;
            frames = 0;
            flags = 0;
            devicePosition = 0;
            qpcPosition = 0;
            result = IAudioCaptureClient_GetBuffer(audio->capture, &data, &frames, &flags, &devicePosition, &qpcPosition);
            if (FAILED(result))
            {
                InterlockedExchange(&audio->failed, 1);
                break;
            }
            if (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)
            {
                LARGE_INTEGER now;
                LARGE_INTEGER frequency;
                QueryPerformanceCounter(&now);
                QueryPerformanceFrequency(&frequency);
                qpcPosition = (UINT64)(now.QuadPart / frequency.QuadPart) * 10000000ULL +
                    (UINT64)(now.QuadPart % frequency.QuadPart) * 10000000ULL / frequency.QuadPart;
                qpcPosition -= (UINT64)frames * 10000000ULL / audio->format.Format.nSamplesPerSec;
            }
            AudioPush(audio, data, frames, flags, (LONGLONG)qpcPosition);
            IAudioCaptureClient_ReleaseBuffer(audio->capture, frames);
            result = IAudioCaptureClient_GetNextPacketSize(audio->capture, &packetFrames);
            if (FAILED(result))
            {
                InterlockedExchange(&audio->failed, 1);
                break;
            }
        }
        if (InterlockedCompareExchange(&audio->failed, 0, 0)) break;
    }
    if (mmcss && g_videoRuntime.avRevertMmThreadCharacteristics)
    {
        g_videoRuntime.avRevertMmThreadCharacteristics(mmcss);
    }
    if (comInitialized && g_videoRuntime.coUninitialize)
    {
        g_videoRuntime.coUninitialize();
    }
    return 0;
}

static BOOL AudioInitialize(AUDIO_CAPTURE *audio, HANDLE stopEvent)
{
    WAVEFORMATEX *mixFormat = 0;
    UINT32 formatBytes;
    HRESULT result;
    REFERENCE_TIME bufferDuration = 10000000;

    ZeroMemory(audio, sizeof(*audio));
    audio->stopEvent = stopEvent;
    result = g_videoRuntime.coCreateInstance(
        &g_clsidMMDeviceEnumerator,
        0,
        CLSCTX_INPROC_SERVER,
        &g_iidMMDeviceEnumerator,
        (void **)&audio->enumerator);
    if (SUCCEEDED(result))
    {
        result = IMMDeviceEnumerator_GetDefaultAudioEndpoint(audio->enumerator, eRender, eConsole, &audio->device);
    }
    if (SUCCEEDED(result))
    {
        result = IMMDevice_Activate(audio->device, &g_iidAudioClient, CLSCTX_INPROC_SERVER, 0, (void **)&audio->client);
    }
    if (SUCCEEDED(result))
    {
        result = IAudioClient_GetMixFormat(audio->client, &mixFormat);
    }
    if (FAILED(result) || !mixFormat || !mixFormat->nBlockAlign || !mixFormat->nSamplesPerSec)
    {
        if (mixFormat) g_videoRuntime.coTaskMemFree(mixFormat);
        AudioRelease(audio);
        return FALSE;
    }

    formatBytes = sizeof(WAVEFORMATEX) + mixFormat->cbSize;
    if (formatBytes > sizeof(audio->format))
    {
        g_videoRuntime.coTaskMemFree(mixFormat);
        AudioRelease(audio);
        return FALSE;
    }
    ZeroMemory(&audio->format, sizeof(audio->format));
    CopyMemory(&audio->format, mixFormat, formatBytes);
    audio->formatBytes = formatBytes;
    g_videoRuntime.coTaskMemFree(mixFormat);

    audio->event = CreateEventW(0, FALSE, FALSE, 0);
    if (!audio->event)
    {
        AudioRelease(audio);
        return FALSE;
    }
    result = IAudioClient_Initialize(
        audio->client,
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
        bufferDuration,
        0,
        &audio->format.Format,
        0);
    if (SUCCEEDED(result)) result = IAudioClient_SetEventHandle(audio->client, audio->event);
    if (SUCCEEDED(result)) result = IAudioClient_GetBufferSize(audio->client, &audio->bufferFrames);
    if (SUCCEEDED(result)) result = IAudioClient_GetService(audio->client, &g_iidAudioCaptureClient, (void **)&audio->capture);
    if (FAILED(result))
    {
        AudioRelease(audio);
        return FALSE;
    }

    audio->ringCapacity = audio->format.Format.nAvgBytesPerSec * 2;
    if (audio->ringCapacity < audio->bufferFrames * audio->format.Format.nBlockAlign * 2)
    {
        audio->ringCapacity = audio->bufferFrames * audio->format.Format.nBlockAlign * 2;
    }
    audio->ring = (BYTE *)HeapAlloc(GetProcessHeap(), 0, audio->ringCapacity);
    audio->scratch = (BYTE *)HeapAlloc(GetProcessHeap(), 0, audio->ringCapacity);
    if (!audio->ring || !audio->scratch)
    {
        AudioRelease(audio);
        return FALSE;
    }
    InitializeCriticalSection(&audio->lock);
    audio->lockInitialized = TRUE;
    audio->initialized = TRUE;
    return TRUE;
}

static BOOL AudioBegin(AUDIO_CAPTURE *audio)
{
    HRESULT result;
    if (!audio || !audio->initialized) return FALSE;
    result = IAudioClient_Start(audio->client);
    if (FAILED(result)) return FALSE;
    audio->thread = CreateThread(0, 0, AudioCaptureThread, audio, 0, 0);
    if (!audio->thread)
    {
        IAudioClient_Stop(audio->client);
        return FALSE;
    }
    return TRUE;
}

static void AudioStop(AUDIO_CAPTURE *audio)
{
    if (!audio || !audio->initialized) return;
    if (audio->thread)
    {
        if (audio->stopEvent) SetEvent(audio->stopEvent);
        WaitForSingleObject(audio->thread, INFINITE);
        IAudioClient_Stop(audio->client);
        CloseHandle(audio->thread);
        audio->thread = 0;
    }
    else
    {
        IAudioClient_Stop(audio->client);
    }
}

static BOOL AudioPeekPacket(AUDIO_CAPTURE *audio, AUDIO_PACKET *packet)
{
    BOOL havePacket = FALSE;
    if (!audio || !audio->initialized) return FALSE;
    EnterCriticalSection(&audio->lock);
    if (audio->packetCount)
    {
        *packet = audio->packets[audio->packetRead];
        havePacket = TRUE;
    }
    LeaveCriticalSection(&audio->lock);
    return havePacket;
}

static BOOL AudioPopPacket(AUDIO_CAPTURE *audio, BYTE *destination, DWORD capacity, AUDIO_PACKET *packet)
{
    DWORD first;
    BOOL ok = FALSE;
    if (!audio || !audio->initialized || !destination) return FALSE;
    EnterCriticalSection(&audio->lock);
    if (audio->packetCount)
    {
        *packet = audio->packets[audio->packetRead];
        if (packet->bytes <= capacity)
        {
            first = packet->bytes;
            if (packet->offset + first > audio->ringCapacity) first = audio->ringCapacity - packet->offset;
            CopyMemory(destination, audio->ring + packet->offset, first);
            if (packet->bytes > first) CopyMemory(destination + first, audio->ring, packet->bytes - first);
            if (packet->bytes <= audio->ringUsed) audio->ringUsed -= packet->bytes;
            else audio->ringUsed = 0;
            audio->packetRead = (audio->packetRead + 1) % VIDEO_AUDIO_PACKET_COUNT;
            --audio->packetCount;
            ok = TRUE;
        }
    }
    LeaveCriticalSection(&audio->lock);
    return ok;
}

static void AudioRelease(AUDIO_CAPTURE *audio)
{
    if (!audio) return;
    if (audio->initialized) AudioStop(audio);
    if (audio->capture) IAudioCaptureClient_Release(audio->capture);
    if (audio->client) IAudioClient_Release(audio->client);
    if (audio->device) IMMDevice_Release(audio->device);
    if (audio->enumerator) IMMDeviceEnumerator_Release(audio->enumerator);
    if (audio->event) CloseHandle(audio->event);
    if (audio->ring) HeapFree(GetProcessHeap(), 0, audio->ring);
    if (audio->scratch) HeapFree(GetProcessHeap(), 0, audio->scratch);
    if (audio->lockInitialized) DeleteCriticalSection(&audio->lock);
    ZeroMemory(audio, sizeof(*audio));
}

static HRESULT SetVideoTypeCommon(IMFMediaType *type, UINT width, UINT height, UINT fps)
{
    HRESULT result;
    result = IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT64(type, &MF_MT_FRAME_SIZE, PackRatio(width, height));
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT64(type, &MF_MT_FRAME_RATE, PackRatio(fps, 1));
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT64(type, &MF_MT_PIXEL_ASPECT_RATIO, PackRatio(1, 1));
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    return result;
}

static HRESULT CreateVideoOutputType(VIDEO_SESSION *session, IMFMediaType **typeOut)
{
    IMFMediaType *type = 0;
    ULONGLONG bitsPerSecond;
    HRESULT result = g_videoRuntime.mfCreateMediaType(&type);
    if (FAILED(result)) return result;
    result = SetVideoTypeCommon(type, session->width, session->height, session->fps);
    if (SUCCEEDED(result)) result = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, &MFVideoFormat_H264);
    bitsPerSecond = (ULONGLONG)session->width * session->height * session->fps * 12 / 100;
    if (bitsPerSecond < 4000000ULL) bitsPerSecond = 4000000ULL;
    if (bitsPerSecond > 40000000ULL) bitsPerSecond = 40000000ULL;
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AVG_BITRATE, (UINT32)bitsPerSecond);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_ALL_SAMPLES_INDEPENDENT, FALSE);
    if (FAILED(result))
    {
        IMFMediaType_Release(type);
        return result;
    }
    *typeOut = type;
    return S_OK;
}

static HRESULT CreateVideoInputType(VIDEO_SESSION *session, BOOL hardware, IMFMediaType **typeOut)
{
    IMFMediaType *type = 0;
    HRESULT result = g_videoRuntime.mfCreateMediaType(&type);
    if (FAILED(result)) return result;
    result = SetVideoTypeCommon(type, session->width, session->height, session->fps);
    if (SUCCEEDED(result)) result = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, hardware ? &MFVideoFormat_NV12 : &MFVideoFormat_RGB32);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_FIXED_SIZE_SAMPLES, TRUE);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    if (SUCCEEDED(result))
    {
        UINT32 sampleSize = hardware ? session->width * session->height * 3 / 2 : session->width * session->height * 4;
        result = IMFMediaType_SetUINT32(type, &MF_MT_SAMPLE_SIZE, sampleSize);
    }
    if (SUCCEEDED(result) && !hardware)
    {
        LONG stride = -(LONG)(session->width * 4);
        result = IMFMediaType_SetUINT32(type, &MF_MT_DEFAULT_STRIDE, (UINT32)stride);
    }
    if (FAILED(result))
    {
        IMFMediaType_Release(type);
        return result;
    }
    *typeOut = type;
    return S_OK;
}

static HRESULT CreateAudioOutputType(IMFMediaType **typeOut)
{
    IMFMediaType *type = 0;
    HRESULT result = g_videoRuntime.mfCreateMediaType(&type);
    if (FAILED(result)) return result;
    result = IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    if (SUCCEEDED(result)) result = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, &MFAudioFormat_AAC);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 20000);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AAC_PAYLOAD_TYPE, 0);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
    if (FAILED(result))
    {
        IMFMediaType_Release(type);
        return result;
    }
    *typeOut = type;
    return S_OK;
}

static HRESULT CreateAudioInputType(AUDIO_CAPTURE *audio, IMFMediaType **typeOut)
{
    IMFMediaType *type = 0;
    WAVEFORMATEX *format = &audio->format.Format;
    WAVEFORMATEXTENSIBLE *extensible = &audio->format;
    const GUID *subtype;
    HRESULT result = g_videoRuntime.mfCreateMediaType(&type);
    if (FAILED(result)) return result;

    subtype = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ? &MFAudioFormat_Float : &MFAudioFormat_PCM;
    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        subtype = extensible->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT ? &MFAudioFormat_Float : &MFAudioFormat_PCM;
    }
    result = IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    if (SUCCEEDED(result)) result = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, subtype);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_NUM_CHANNELS, format->nChannels);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, format->nSamplesPerSec);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BITS_PER_SAMPLE, format->wBitsPerSample);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, format->nBlockAlign);
    if (SUCCEEDED(result)) result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, format->nAvgBytesPerSec);
    if (SUCCEEDED(result) && format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        result = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_CHANNEL_MASK, extensible->dwChannelMask);
    }
    if (FAILED(result))
    {
        IMFMediaType_Release(type);
        return result;
    }
    *typeOut = type;
    return S_OK;
}

static BOOL HasHardwareH264Encoder(void)
{
    MFT_REGISTER_TYPE_INFO input;
    MFT_REGISTER_TYPE_INFO output;
    IMFActivate **activates = 0;
    UINT32 count = 0;
    UINT32 i;
    HRESULT result;
    input.guidMajorType = MFMediaType_Video;
    input.guidSubtype = MFVideoFormat_NV12;
    output.guidMajorType = MFMediaType_Video;
    output.guidSubtype = MFVideoFormat_H264;
    result = g_videoRuntime.mftEnumEx(
        MFT_CATEGORY_VIDEO_ENCODER,
        MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
        &input,
        &output,
        &activates,
        &count);
    if (activates)
    {
        for (i = 0; i < count; ++i)
        {
            if (activates[i]) IMFActivate_Release(activates[i]);
        }
        g_videoRuntime.coTaskMemFree(activates);
    }
    return SUCCEEDED(result) && count > 0;
}

static HRESULT CreateSinkWriter(VIDEO_SESSION *session, BOOL hardware, BOOL includeAudio)
{
    IMFAttributes *attributes = 0;
    IMFMediaType *outputVideo = 0;
    IMFMediaType *inputVideo = 0;
    IMFMediaType *outputAudio = 0;
    IMFMediaType *inputAudio = 0;
    IMFSinkWriter *writer = 0;
    DWORD videoStream = 0;
    DWORD audioStream = 0;
    HRESULT result;

    result = g_videoRuntime.mfCreateAttributes(&attributes, 4);
    if (SUCCEEDED(result)) result = IMFAttributes_SetUINT32(attributes, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware);
    if (SUCCEEDED(result)) result = IMFAttributes_SetUINT32(attributes, &MF_LOW_LATENCY, TRUE);
    if (SUCCEEDED(result)) result = IMFAttributes_SetUINT32(attributes, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    if (SUCCEEDED(result) && hardware && session->dxgiManager)
    {
        result = IMFAttributes_SetUnknown(attributes, &MF_SINK_WRITER_D3D_MANAGER, (IUnknown *)session->dxgiManager);
    }
    if (SUCCEEDED(result)) result = CreateVideoOutputType(session, &outputVideo);
    if (SUCCEEDED(result)) result = CreateVideoInputType(session, hardware, &inputVideo);
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateSinkWriterFromURL(session->partialPath, 0, attributes, &writer);
    if (SUCCEEDED(result)) result = IMFSinkWriter_AddStream(writer, outputVideo, &videoStream);
    if (SUCCEEDED(result)) result = IMFSinkWriter_SetInputMediaType(writer, videoStream, inputVideo, 0);

    if (SUCCEEDED(result) && includeAudio)
    {
        result = CreateAudioOutputType(&outputAudio);
        if (SUCCEEDED(result)) result = CreateAudioInputType(&session->audio, &inputAudio);
        if (SUCCEEDED(result)) result = IMFSinkWriter_AddStream(writer, outputAudio, &audioStream);
        if (SUCCEEDED(result)) result = IMFSinkWriter_SetInputMediaType(writer, audioStream, inputAudio, 0);
    }
    if (SUCCEEDED(result)) result = IMFSinkWriter_BeginWriting(writer);

    if (attributes) IMFAttributes_Release(attributes);
    if (outputVideo) IMFMediaType_Release(outputVideo);
    if (inputVideo) IMFMediaType_Release(inputVideo);
    if (outputAudio) IMFMediaType_Release(outputAudio);
    if (inputAudio) IMFMediaType_Release(inputAudio);
    if (FAILED(result))
    {
        if (writer) IMFSinkWriter_Release(writer);
        DeleteFileW(session->partialPath);
        return result;
    }
    session->writer = writer;
    session->videoStream = videoStream;
    session->audioStream = audioStream;
    session->writerBegun = TRUE;
    return S_OK;
}

static HRESULT CreateDesktopTextures(VIDEO_SESSION *session)
{
    D3D11_TEXTURE2D_DESC desc;
    HRESULT result;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = session->width;
    desc.Height = session->height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    result = ID3D11Device_CreateTexture2D(g_videoDeviceCache.device, &desc, 0, &session->desktopTexture);
    if (FAILED(result)) return result;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GDI_COMPATIBLE;
    result = ID3D11Device_CreateTexture2D(g_videoDeviceCache.device, &desc, 0, &session->compositeTexture);
    if (SUCCEEDED(result))
    {
        result = ID3D11Texture2D_QueryInterface(session->compositeTexture, &IID_IDXGISurface1, (void **)&session->compositeSurface);
    }
    return result;
}

static HRESULT CreateInputView(
    VIDEO_SESSION *session,
    ID3D11Texture2D *texture,
    ID3D11VideoProcessorInputView **view)
{
    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.FourCC = 0;
    desc.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    desc.Texture2D.MipSlice = 0;
    desc.Texture2D.ArraySlice = 0;
    return ID3D11VideoDevice_CreateVideoProcessorInputView(
        session->videoDevice,
        (ID3D11Resource *)texture,
        session->videoEnumerator,
        &desc,
        view);
}

static HRESULT PrepareGpuEncoding(VIDEO_SESSION *session)
{
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC content;
    D3D11_VIDEO_PROCESSOR_CAPS caps;
    IMFAttributes *allocatorAttributes = 0;
    UINT inputFlags = 0;
    UINT outputFlags = 0;
    UINT resetToken = 0;
    RECT rect;
    HRESULT result;

    result = ID3D11Device_QueryInterface(g_videoDeviceCache.device, &IID_ID3D11VideoDevice, (void **)&session->videoDevice);
    if (SUCCEEDED(result))
    {
        result = ID3D11DeviceContext_QueryInterface(g_videoDeviceCache.context, &IID_ID3D11VideoContext, (void **)&session->videoContext);
    }
    ZeroMemory(&content, sizeof(content));
    content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    content.InputFrameRate.Numerator = session->fps;
    content.InputFrameRate.Denominator = 1;
    content.InputWidth = session->width;
    content.InputHeight = session->height;
    content.OutputFrameRate.Numerator = session->fps;
    content.OutputFrameRate.Denominator = 1;
    content.OutputWidth = session->width;
    content.OutputHeight = session->height;
    content.Usage = D3D11_VIDEO_USAGE_OPTIMAL_SPEED;
    if (SUCCEEDED(result))
    {
        result = ID3D11VideoDevice_CreateVideoProcessorEnumerator(session->videoDevice, &content, &session->videoEnumerator);
    }
    if (SUCCEEDED(result))
    {
        result = ID3D11VideoProcessorEnumerator_CheckVideoProcessorFormat(session->videoEnumerator, DXGI_FORMAT_B8G8R8A8_UNORM, &inputFlags);
    }
    if (SUCCEEDED(result))
    {
        result = ID3D11VideoProcessorEnumerator_CheckVideoProcessorFormat(session->videoEnumerator, DXGI_FORMAT_NV12, &outputFlags);
    }
    if (SUCCEEDED(result) && (!(inputFlags & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_INPUT) || !(outputFlags & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_OUTPUT)))
    {
        result = MF_E_INVALIDMEDIATYPE;
    }
    ZeroMemory(&caps, sizeof(caps));
    if (SUCCEEDED(result)) result = ID3D11VideoProcessorEnumerator_GetVideoProcessorCaps(session->videoEnumerator, &caps);
    if (SUCCEEDED(result) && !caps.RateConversionCapsCount) result = E_FAIL;
    if (SUCCEEDED(result)) result = ID3D11VideoDevice_CreateVideoProcessor(session->videoDevice, session->videoEnumerator, 0, &session->videoProcessor);
    if (SUCCEEDED(result)) result = CreateInputView(session, session->desktopTexture, &session->desktopInputView);
    if (SUCCEEDED(result)) result = CreateInputView(session, session->compositeTexture, &session->compositeInputView);
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateDXGIDeviceManager(&resetToken, &session->dxgiManager);
    if (SUCCEEDED(result)) result = IMFDXGIDeviceManager_ResetDevice(session->dxgiManager, (IUnknown *)g_videoDeviceCache.device, resetToken);
    if (SUCCEEDED(result)) result = CreateVideoInputType(session, TRUE, &session->gpuInputType);
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateVideoSampleAllocatorEx(&IID_IMFVideoSampleAllocatorEx, (void **)&session->sampleAllocator);
    if (SUCCEEDED(result)) result = IMFVideoSampleAllocatorEx_SetDirectXManager(session->sampleAllocator, (IUnknown *)session->dxgiManager);
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateAttributes(&allocatorAttributes, 2);
    if (SUCCEEDED(result)) result = IMFAttributes_SetUINT32(allocatorAttributes, &MF_SA_D3D11_USAGE, D3D11_USAGE_DEFAULT);
    if (SUCCEEDED(result)) result = IMFAttributes_SetUINT32(allocatorAttributes, &MF_SA_D3D11_BINDFLAGS, D3D11_BIND_RENDER_TARGET);
    if (SUCCEEDED(result))
    {
        result = IMFVideoSampleAllocatorEx_InitializeSampleAllocatorEx(session->sampleAllocator, 4, VIDEO_OUTPUT_VIEW_COUNT, allocatorAttributes, session->gpuInputType);
    }
    if (allocatorAttributes) IMFAttributes_Release(allocatorAttributes);
    if (FAILED(result)) return result;

    rect.left = 0;
    rect.top = 0;
    rect.right = (LONG)session->width;
    rect.bottom = (LONG)session->height;
    ID3D11VideoContext_VideoProcessorSetOutputTargetRect(session->videoContext, session->videoProcessor, TRUE, &rect);
    ID3D11VideoContext_VideoProcessorSetStreamFrameFormat(session->videoContext, session->videoProcessor, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
    ID3D11VideoContext_VideoProcessorSetStreamSourceRect(session->videoContext, session->videoProcessor, 0, TRUE, &rect);
    ID3D11VideoContext_VideoProcessorSetStreamDestRect(session->videoContext, session->videoProcessor, 0, TRUE, &rect);
    return S_OK;
}

static HRESULT PrepareSoftwareEncoding(VIDEO_SESSION *session)
{
    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = session->width;
    desc.Height = session->height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    return ID3D11Device_CreateTexture2D(g_videoDeviceCache.device, &desc, 0, &session->stagingTexture);
}

static void ReleaseGpuEncoding(VIDEO_SESSION *session)
{
    UINT i;
    for (i = 0; i < VIDEO_OUTPUT_VIEW_COUNT; ++i)
    {
        if (session->outputViews[i].view) ID3D11VideoProcessorOutputView_Release(session->outputViews[i].view);
        if (session->outputViews[i].texture) ID3D11Texture2D_Release(session->outputViews[i].texture);
        ZeroMemory(&session->outputViews[i], sizeof(session->outputViews[i]));
    }
    if (session->sampleAllocator)
    {
        IMFVideoSampleAllocatorEx_UninitializeSampleAllocator(session->sampleAllocator);
        IMFVideoSampleAllocatorEx_Release(session->sampleAllocator);
        session->sampleAllocator = 0;
    }
    if (session->gpuInputType) { IMFMediaType_Release(session->gpuInputType); session->gpuInputType = 0; }
    if (session->dxgiManager) { IMFDXGIDeviceManager_Release(session->dxgiManager); session->dxgiManager = 0; }
    if (session->desktopInputView) { ID3D11VideoProcessorInputView_Release(session->desktopInputView); session->desktopInputView = 0; }
    if (session->compositeInputView) { ID3D11VideoProcessorInputView_Release(session->compositeInputView); session->compositeInputView = 0; }
    if (session->videoProcessor) { ID3D11VideoProcessor_Release(session->videoProcessor); session->videoProcessor = 0; }
    if (session->videoEnumerator) { ID3D11VideoProcessorEnumerator_Release(session->videoEnumerator); session->videoEnumerator = 0; }
    if (session->videoContext) { ID3D11VideoContext_Release(session->videoContext); session->videoContext = 0; }
    if (session->videoDevice) { ID3D11VideoDevice_Release(session->videoDevice); session->videoDevice = 0; }
}

static HRESULT GetOutputView(VIDEO_SESSION *session, ID3D11Texture2D *texture, ID3D11VideoProcessorOutputView **viewOut)
{
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC desc;
    UINT i;
    UINT emptyIndex = VIDEO_OUTPUT_VIEW_COUNT;
    HRESULT result;
    for (i = 0; i < VIDEO_OUTPUT_VIEW_COUNT; ++i)
    {
        if (session->outputViews[i].texture == texture)
        {
            *viewOut = session->outputViews[i].view;
            return S_OK;
        }
        if (!session->outputViews[i].texture && emptyIndex == VIDEO_OUTPUT_VIEW_COUNT) emptyIndex = i;
    }
    if (emptyIndex == VIDEO_OUTPUT_VIEW_COUNT) return MF_E_SAMPLEALLOCATOR_EMPTY;
    ZeroMemory(&desc, sizeof(desc));
    desc.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    desc.Texture2D.MipSlice = 0;
    result = ID3D11VideoDevice_CreateVideoProcessorOutputView(
        session->videoDevice,
        (ID3D11Resource *)texture,
        session->videoEnumerator,
        &desc,
        viewOut);
    if (SUCCEEDED(result))
    {
        ID3D11Texture2D_AddRef(texture);
        session->outputViews[emptyIndex].texture = texture;
        session->outputViews[emptyIndex].view = *viewOut;
    }
    return result;
}

static HRESULT AcquireDesktopFrame(VIDEO_SESSION *session, DWORD timeout)
{
    DXGI_OUTDUPL_FRAME_INFO frameInfo;
    IDXGIResource *resource = 0;
    ID3D11Texture2D *texture = 0;
    D3D11_BOX sourceBox;
    HRESULT result;
    ZeroMemory(&frameInfo, sizeof(frameInfo));
    result = IDXGIOutputDuplication_AcquireNextFrame(session->duplication, timeout, &frameInfo, &resource);
    if (result == DXGI_ERROR_WAIT_TIMEOUT) return result;
    if (FAILED(result)) return result;
    result = IDXGIResource_QueryInterface(resource, &IID_ID3D11Texture2D, (void **)&texture);
    if (SUCCEEDED(result))
    {
        sourceBox.left = session->config.bounds.left - session->outputBounds.left;
        sourceBox.top = session->config.bounds.top - session->outputBounds.top;
        sourceBox.front = 0;
        sourceBox.right = sourceBox.left + session->width;
        sourceBox.bottom = sourceBox.top + session->height;
        sourceBox.back = 1;
        ID3D11DeviceContext_CopySubresourceRegion(
            g_videoDeviceCache.context,
            (ID3D11Resource *)session->desktopTexture,
            0, 0, 0, 0,
            (ID3D11Resource *)texture,
            0,
            &sourceBox);
        session->haveDesktopFrame = TRUE;
    }
    IDXGIOutputDuplication_ReleaseFrame(session->duplication);
    if (texture) ID3D11Texture2D_Release(texture);
    if (resource) IDXGIResource_Release(resource);
    return result;
}

static HRESULT RecreateDuplication(VIDEO_SESSION *session)
{
    HRESULT result;
    if (session->duplication)
    {
        IDXGIOutputDuplication_Release(session->duplication);
        session->duplication = 0;
    }
    result = IDXGIOutput1_DuplicateOutput(g_videoDeviceCache.output, (IUnknown *)g_videoDeviceCache.device, &session->duplication);
    return result;
}

static HRESULT RecoverDuplication(VIDEO_SESSION *session)
{
    HRESULT result = DXGI_ERROR_ACCESS_LOST;
    UINT attempt;
    for (attempt = 0; attempt < 3; ++attempt)
    {
        if (attempt) Sleep(40);
        result = RecreateDuplication(session);
        if (SUCCEEDED(result)) return result;
    }
    return result;
}

static ID3D11Texture2D *ComposeCursor(VIDEO_SESSION *session)
{
    CURSORINFO cursor;
    ICONINFO icon;
    HDC dc = 0;
    int x;
    int y;
    HRESULT result;
    if (!session->config.includeCursor) return session->desktopTexture;
    ID3D11DeviceContext_CopyResource(g_videoDeviceCache.context, (ID3D11Resource *)session->compositeTexture, (ID3D11Resource *)session->desktopTexture);
    ZeroMemory(&cursor, sizeof(cursor));
    cursor.cbSize = sizeof(cursor);
    if (!GetCursorInfo(&cursor) || !(cursor.flags & CURSOR_SHOWING) || !cursor.hCursor) return session->compositeTexture;
    if (session->cursorHandle != cursor.hCursor)
    {
        ZeroMemory(&icon, sizeof(icon));
        if (!GetIconInfo(cursor.hCursor, &icon)) return session->compositeTexture;
        session->cursorHandle = cursor.hCursor;
        session->cursorHotspot.x = (LONG)icon.xHotspot;
        session->cursorHotspot.y = (LONG)icon.yHotspot;
        if (icon.hbmColor) DeleteObject(icon.hbmColor);
        if (icon.hbmMask) DeleteObject(icon.hbmMask);
    }
    x = cursor.ptScreenPos.x - session->cursorHotspot.x - session->config.bounds.left;
    y = cursor.ptScreenPos.y - session->cursorHotspot.y - session->config.bounds.top;
    result = IDXGISurface1_GetDC(session->compositeSurface, FALSE, &dc);
    if (SUCCEEDED(result))
    {
        DrawIconEx(dc, x, y, cursor.hCursor, 0, 0, 0, 0, DI_NORMAL);
        IDXGISurface1_ReleaseDC(session->compositeSurface, 0);
    }
    return session->compositeTexture;
}

static HRESULT WriteHardwareFrame(VIDEO_SESSION *session, ID3D11Texture2D *inputTexture, LONGLONG sampleTime, LONGLONG sampleDuration)
{
    IMFSample *sample = 0;
    IMFMediaBuffer *buffer = 0;
    IMFDXGIBuffer *dxgiBuffer = 0;
    ID3D11Texture2D *outputTexture = 0;
    ID3D11VideoProcessorOutputView *outputView = 0;
    ID3D11VideoProcessorInputView *inputView;
    D3D11_VIDEO_PROCESSOR_STREAM stream;
    HRESULT result;

    g_videoLastStage = 101;
    result = IMFVideoSampleAllocatorEx_AllocateSample(session->sampleAllocator, &sample);
    if (FAILED(result)) return result;
    g_videoLastStage = 102;
    result = IMFSample_GetBufferByIndex(sample, 0, &buffer);
    if (SUCCEEDED(result)) { g_videoLastStage = 103; result = IMFMediaBuffer_QueryInterface(buffer, &IID_IMFDXGIBuffer, (void **)&dxgiBuffer); }
    if (SUCCEEDED(result)) { g_videoLastStage = 104; result = IMFDXGIBuffer_GetResource(dxgiBuffer, &IID_ID3D11Texture2D, (void **)&outputTexture); }
    if (SUCCEEDED(result)) { g_videoLastStage = 105; result = GetOutputView(session, outputTexture, &outputView); }
    if (SUCCEEDED(result)) { g_videoLastStage = 106; result = IMFMediaBuffer_SetCurrentLength(buffer, session->width * session->height * 3 / 2); }
    inputView = inputTexture == session->compositeTexture ? session->compositeInputView : session->desktopInputView;
    ZeroMemory(&stream, sizeof(stream));
    stream.Enable = TRUE;
    stream.OutputIndex = 0;
    stream.InputFrameOrField = session->framesWritten;
    stream.pInputSurface = inputView;
    if (SUCCEEDED(result))
    {
        g_videoLastStage = 107;
        result = ID3D11VideoContext_VideoProcessorBlt(session->videoContext, session->videoProcessor, outputView, session->framesWritten, 1, &stream);
    }
    if (SUCCEEDED(result)) ID3D11DeviceContext_Flush(g_videoDeviceCache.context);
    if (SUCCEEDED(result)) { g_videoLastStage = 108; result = IMFSample_SetSampleTime(sample, sampleTime); }
    if (SUCCEEDED(result)) { g_videoLastStage = 109; result = IMFSample_SetSampleDuration(sample, sampleDuration); }
    if (SUCCEEDED(result)) { g_videoLastStage = 110; result = IMFSinkWriter_WriteSample(session->writer, session->videoStream, sample); }
    if (outputTexture) ID3D11Texture2D_Release(outputTexture);
    if (dxgiBuffer) IMFDXGIBuffer_Release(dxgiBuffer);
    if (buffer) IMFMediaBuffer_Release(buffer);
    if (sample) IMFSample_Release(sample);
    return result;
}

static HRESULT WriteSoftwareFrame(VIDEO_SESSION *session, ID3D11Texture2D *inputTexture, LONGLONG sampleTime, LONGLONG sampleDuration)
{
    D3D11_MAPPED_SUBRESOURCE mapped;
    IMFSample *sample = 0;
    IMFMediaBuffer *buffer = 0;
    BYTE *destination = 0;
    DWORD maxLength = 0;
    DWORD currentLength = 0;
    DWORD bytes = session->width * session->height * 4;
    UINT y;
    HRESULT result;

    g_videoLastStage = 201;
    ID3D11DeviceContext_CopyResource(g_videoDeviceCache.context, (ID3D11Resource *)session->stagingTexture, (ID3D11Resource *)inputTexture);
    ZeroMemory(&mapped, sizeof(mapped));
    result = ID3D11DeviceContext_Map(g_videoDeviceCache.context, (ID3D11Resource *)session->stagingTexture, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(result)) return result;
    result = g_videoRuntime.mfCreateMemoryBuffer(bytes, &buffer);
    if (SUCCEEDED(result)) result = IMFMediaBuffer_Lock(buffer, &destination, &maxLength, &currentLength);
    if (SUCCEEDED(result))
    {
        for (y = 0; y < session->height; ++y)
        {
            CopyMemory(destination + y * session->width * 4, (BYTE *)mapped.pData + y * mapped.RowPitch, session->width * 4);
        }
        IMFMediaBuffer_Unlock(buffer);
        result = IMFMediaBuffer_SetCurrentLength(buffer, bytes);
    }
    ID3D11DeviceContext_Unmap(g_videoDeviceCache.context, (ID3D11Resource *)session->stagingTexture, 0);
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateSample(&sample);
    if (SUCCEEDED(result)) result = IMFSample_AddBuffer(sample, buffer);
    if (SUCCEEDED(result)) result = IMFSample_SetSampleTime(sample, sampleTime);
    if (SUCCEEDED(result)) result = IMFSample_SetSampleDuration(sample, sampleDuration);
    if (SUCCEEDED(result)) { g_videoLastStage = 209; result = IMFSinkWriter_WriteSample(session->writer, session->videoStream, sample); }
    if (sample) IMFSample_Release(sample);
    if (buffer) IMFMediaBuffer_Release(buffer);
    return result;
}

static HRESULT CheckWriterQueue(VIDEO_SESSION *session, DWORD stream, ULONGLONG limit)
{
    MF_SINK_WRITER_STATISTICS stats;
    HRESULT result;
    ZeroMemory(&stats, sizeof(stats));
    stats.cb = sizeof(stats);
    result = IMFSinkWriter_GetStatistics(session->writer, stream, &stats);
    if (FAILED(result)) return result;
    return stats.dwByteCountQueued < limit ? S_OK : MF_E_NOTACCEPTING;
}

static HRESULT WriteAudioBytes(VIDEO_SESSION *session, const BYTE *bytes, DWORD byteCount, UINT32 frames)
{
    IMFSample *sample = 0;
    IMFMediaBuffer *buffer = 0;
    BYTE *destination = 0;
    DWORD maxLength = 0;
    DWORD currentLength = 0;
    LONGLONG sampleTime;
    LONGLONG sampleDuration;
    UINT32 sampleRate = session->audio.format.Format.nSamplesPerSec;
    HRESULT result;
    if (!frames || !sampleRate) return S_OK;
    result = CheckWriterQueue(session, session->audioStream, session->audio.ringCapacity);
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateMemoryBuffer(byteCount, &buffer);
    if (SUCCEEDED(result)) result = IMFMediaBuffer_Lock(buffer, &destination, &maxLength, &currentLength);
    if (SUCCEEDED(result))
    {
        if (bytes) CopyMemory(destination, bytes, byteCount);
        else ZeroMemory(destination, byteCount);
        IMFMediaBuffer_Unlock(buffer);
        result = IMFMediaBuffer_SetCurrentLength(buffer, byteCount);
    }
    if (SUCCEEDED(result)) result = g_videoRuntime.mfCreateSample(&sample);
    if (SUCCEEDED(result)) result = IMFSample_AddBuffer(sample, buffer);
    sampleTime = (LONGLONG)(session->audioFramesWritten * 10000000ULL / sampleRate);
    sampleDuration = (LONGLONG)((ULONGLONG)frames * 10000000ULL / sampleRate);
    if (SUCCEEDED(result)) result = IMFSample_SetSampleTime(sample, sampleTime);
    if (SUCCEEDED(result)) result = IMFSample_SetSampleDuration(sample, sampleDuration);
    if (SUCCEEDED(result)) { g_videoLastStage = 310; result = IMFSinkWriter_WriteSample(session->writer, session->audioStream, sample); }
    if (SUCCEEDED(result)) session->audioFramesWritten += frames;
    if (sample) IMFSample_Release(sample);
    if (buffer) IMFMediaBuffer_Release(buffer);
    return result;
}

static HRESULT WriteAudioSilence(VIDEO_SESSION *session, ULONGLONG frames)
{
    UINT32 chunkFrames;
    DWORD bytes;
    HRESULT result = S_OK;
    while (frames && SUCCEEDED(result))
    {
        chunkFrames = frames > 2048 ? 2048 : (UINT32)frames;
        bytes = chunkFrames * session->audio.format.Format.nBlockAlign;
        result = WriteAudioBytes(session, 0, bytes, chunkFrames);
        frames -= chunkFrames;
    }
    return result;
}

static HRESULT DrainAudio(VIDEO_SESSION *session, LONGLONG elapsed100ns, BOOL finalDrain)
{
    AUDIO_PACKET packet;
    LONGLONG packetStart;
    LONGLONG packetEnd;
    LONGLONG targetFrames;
    LONGLONG silenceTarget;
    LONGLONG written;
    UINT32 skip;
    UINT32 frames;
    UINT rate = session->audio.format.Format.nSamplesPerSec;
    UINT blockAlign = session->audio.format.Format.nBlockAlign;
    UINT remaining = VIDEO_AUDIO_PACKET_COUNT;
    HRESULT result = S_OK;

    if (!session->audio.initialized) return S_OK;
    // Allow packet delivery latency, then fill genuine silence on the QPC timeline.
    if (!finalDrain) elapsed100ns -= 1000000;
    if (elapsed100ns <= 0) return S_OK;
    targetFrames = elapsed100ns * rate / 10000000LL;
    silenceTarget = targetFrames;
    while (remaining-- && SUCCEEDED(result))
    {
        if (!AudioPeekPacket(&session->audio, &packet)) break;
        packetStart = (packet.timestamp100ns - session->start100ns) * rate / 10000000LL;
        packetEnd = packetStart + packet.frames;
        if (packetEnd > targetFrames && !finalDrain)
        {
            if (packetStart < silenceTarget) silenceTarget = packetStart;
            break;
        }
        if (!AudioPopPacket(&session->audio, session->audio.scratch, session->audio.ringCapacity, &packet)) break;
        // The producer can drop a queued packet between peek and pop.
        packetStart = (packet.timestamp100ns - session->start100ns) * rate / 10000000LL;
        packetEnd = packetStart + packet.frames;
        written = (LONGLONG)session->audioFramesWritten;
        if (packetEnd <= written || packetStart >= targetFrames) continue;
        if (packetStart > written)
        {
            result = WriteAudioSilence(session, (ULONGLONG)(packetStart - written));
            if (FAILED(result)) break;
            written = (LONGLONG)session->audioFramesWritten;
        }
        skip = (UINT32)(written - packetStart);
        if (packetEnd > targetFrames) packetEnd = targetFrames;
        frames = (UINT32)(packetEnd - written);
        result = WriteAudioBytes(session, session->audio.scratch + skip * blockAlign, frames * blockAlign, frames);
    }
    if (SUCCEEDED(result) && silenceTarget > (LONGLONG)session->audioFramesWritten)
        result = WriteAudioSilence(session, (ULONGLONG)silenceTarget - session->audioFramesWritten);
    return result;
}

static BOOL CreatePoster(VIDEO_SESSION *session, VIDEO_RECORD_RESULT *result)
{
    ID3D11Texture2D *source;
    ID3D11Texture2D *staging = 0;
    D3D11_TEXTURE2D_DESC desc;
    D3D11_MAPPED_SUBRESOURCE mapped;
    UINT stride = session->width * 4;
    UINT y;
    HRESULT status;
    source = session->config.includeCursor ? session->compositeTexture : session->desktopTexture;
    if (!source || !session->haveDesktopFrame) return FALSE;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = session->width;
    desc.Height = session->height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    status = ID3D11Device_CreateTexture2D(g_videoDeviceCache.device, &desc, 0, &staging);
    if (FAILED(status)) return FALSE;
    ID3D11DeviceContext_CopyResource(g_videoDeviceCache.context, (ID3D11Resource *)staging, (ID3D11Resource *)source);
    ZeroMemory(&mapped, sizeof(mapped));
    status = ID3D11DeviceContext_Map(g_videoDeviceCache.context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(status))
    {
        ID3D11Texture2D_Release(staging);
        return FALSE;
    }
    result->posterBits = (BYTE *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)stride * session->height);
    if (result->posterBits)
    {
        for (y = 0; y < session->height; ++y)
        {
            CopyMemory(result->posterBits + y * stride, (BYTE *)mapped.pData + y * mapped.RowPitch, stride);
        }
        result->posterStride = stride;
    }
    ID3D11DeviceContext_Unmap(g_videoDeviceCache.context, (ID3D11Resource *)staging, 0);
    ID3D11Texture2D_Release(staging);
    return result->posterBits != 0;
}

static void ReleaseSinkWriter(VIDEO_SESSION *session)
{
    if (session->writer)
    {
        IMFSinkWriter_Release(session->writer);
        session->writer = 0;
    }
    session->writerBegun = FALSE;
}

static void SessionRelease(VIDEO_SESSION *session)
{
    if (!session) return;
    AudioRelease(&session->audio);
    ReleaseSinkWriter(session);
    ReleaseGpuEncoding(session);
    if (session->stagingTexture) ID3D11Texture2D_Release(session->stagingTexture);
    if (session->compositeSurface) IDXGISurface1_Release(session->compositeSurface);
    if (session->compositeTexture) ID3D11Texture2D_Release(session->compositeTexture);
    if (session->desktopTexture) ID3D11Texture2D_Release(session->desktopTexture);
    if (session->duplication) IDXGIOutputDuplication_Release(session->duplication);
    ZeroMemory(session, sizeof(*session));
}

static VIDEO_RECORD_ERROR PrepareSession(VIDEO_SESSION *session)
{
    VIDEO_RECORD_ERROR error;
    HRESULT result;
    BOOL audioRequested;
    BOOL hardwareAvailable;
    int attempts;

    ZeroMemory(session, sizeof(*session));
    session->config = g_videoRecorder.config;
    session->fps = session->config.requestedFps == 60 ? 60 : 30;
    session->config.bounds.right -= (session->config.bounds.right - session->config.bounds.left) & 1;
    session->config.bounds.bottom -= (session->config.bounds.bottom - session->config.bounds.top) & 1;
    session->width = RectWidthU(session->config.bounds);
    session->height = RectHeightU(session->config.bounds);
    if (session->width < 2 || session->height < 2) return VIDEO_ERROR_INVALID_TARGET;

    CleanupOldRecordings();
    if (!CreateRecordingPaths(session->partialPath, session->finalPath)) return VIDEO_ERROR_OUTPUT;
    if (IsStopRequested()) return VIDEO_ERROR_CANCELED;
    error = EnsureVideoDevice(session->config.bounds, &session->outputBounds);
    if (error != VIDEO_ERROR_NONE) return error;
    result = IDXGIOutput1_DuplicateOutput(g_videoDeviceCache.output, (IUnknown *)g_videoDeviceCache.device, &session->duplication);
    if (FAILED(result))
    {
        ReleaseVideoDeviceCache();
        error = EnsureVideoDevice(session->config.bounds, &session->outputBounds);
        if (error != VIDEO_ERROR_NONE) return error;
        result = IDXGIOutput1_DuplicateOutput(g_videoDeviceCache.output, (IUnknown *)g_videoDeviceCache.device, &session->duplication);
        if (FAILED(result)) return VIDEO_ERROR_DUPLICATION;
    }
    result = CreateDesktopTextures(session);
    if (FAILED(result)) return VIDEO_ERROR_D3D;
    for (attempts = 0; attempts < 4 && !session->haveDesktopFrame; ++attempts)
    {
        result = AcquireDesktopFrame(session, 250);
        if (FAILED(result) && result != DXGI_ERROR_WAIT_TIMEOUT) return VIDEO_ERROR_DUPLICATION;
    }
    if (!session->haveDesktopFrame) return VIDEO_ERROR_DUPLICATION;
    if (IsStopRequested()) return VIDEO_ERROR_CANCELED;

    audioRequested = session->config.includeSystemAudio;
    if (audioRequested && !AudioInitialize(&session->audio, g_videoRecorder.stopEvent))
    {
        ZeroMemory(&session->audio, sizeof(session->audio));
    }
    if (IsStopRequested()) return VIDEO_ERROR_CANCELED;

    hardwareAvailable = !session->config.forceSoftwareEncoder && HasHardwareH264Encoder();
    if (hardwareAvailable)
    {
        result = PrepareGpuEncoding(session);
        if (SUCCEEDED(result))
        {
            result = CreateSinkWriter(session, TRUE, session->audio.initialized);
        }
        if (SUCCEEDED(result))
        {
            session->hardware = TRUE;
            return IsStopRequested() ? VIDEO_ERROR_CANCELED : VIDEO_ERROR_NONE;
        }
        ReleaseSinkWriter(session);
        ReleaseGpuEncoding(session);
        DeleteFileW(session->partialPath);
    }

    session->fps = 30;
    result = PrepareSoftwareEncoding(session);
    if (FAILED(result)) return VIDEO_ERROR_D3D;
    result = CreateSinkWriter(session, FALSE, session->audio.initialized);
    if (FAILED(result) && session->audio.initialized)
    {
        AudioRelease(&session->audio);
        DeleteFileW(session->partialPath);
        result = CreateSinkWriter(session, FALSE, FALSE);
    }
    if (FAILED(result)) return VIDEO_ERROR_ENCODER;
    session->hardware = FALSE;
    return IsStopRequested() ? VIDEO_ERROR_CANCELED : VIDEO_ERROR_NONE;
}

static HRESULT WriteScheduledFrame(VIDEO_SESSION *session, LONGLONG frameIndex)
{
    ID3D11Texture2D *inputTexture;
    LONGLONG sampleTime = frameIndex * 10000000LL / session->fps;
    LONGLONG sampleDuration = 10000000LL / session->fps;
    ULONGLONG frameBytes = (ULONGLONG)session->width * session->height;
    frameBytes = session->hardware ? frameBytes * 3 / 2 : frameBytes * 4;
    HRESULT result = CheckWriterQueue(session, session->videoStream, frameBytes * 4);
    if (result == MF_E_NOTACCEPTING) return MF_E_SAMPLEALLOCATOR_EMPTY;
    if (FAILED(result)) return result;
    inputTexture = ComposeCursor(session);
    if (session->hardware)
    {
        return WriteHardwareFrame(session, inputTexture, sampleTime, sampleDuration);
    }
    return WriteSoftwareFrame(session, inputTexture, sampleTime, sampleDuration);
}

static VIDEO_RECORD_ERROR RunRecording(VIDEO_SESSION *session, ULONGLONG *durationOut)
{
    LARGE_INTEGER frequency;
    LARGE_INTEGER start;
    LARGE_INTEGER now;
    LONGLONG frameIndex = 0;
    LONGLONG expectedIndex;
    LONGLONG nextTick;
    LONGLONG elapsed100ns = 0;
    DWORD timeout;
    ULONGLONG lastProgress = 0;
    HRESULT result = S_OK;
    DWORD taskIndex = 0;
    HANDLE mmcss = 0;

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    session->start100ns = start.QuadPart / frequency.QuadPart * 10000000LL +
        start.QuadPart % frequency.QuadPart * 10000000LL / frequency.QuadPart;
    if (session->audio.initialized && !AudioBegin(&session->audio))
    {
        return VIDEO_ERROR_DEVICE_LOST;
    }
    session->started = TRUE;
    if (g_videoRuntime.avSetMmThreadCharacteristics)
    {
        mmcss = g_videoRuntime.avSetMmThreadCharacteristics(L"Capture", &taskIndex);
    }

    while (!IsStopRequested())
    {
        QueryPerformanceCounter(&now);
        nextTick = start.QuadPart + frameIndex * frequency.QuadPart / session->fps;
        if (now.QuadPart < nextTick)
        {
            LONGLONG remainingMs = (nextTick - now.QuadPart) * 1000 / frequency.QuadPart;
            timeout = remainingMs > 8 ? 8 : (DWORD)remainingMs;
            result = AcquireDesktopFrame(session, timeout);
            if (result == DXGI_ERROR_WAIT_TIMEOUT) continue;
            if (result == DXGI_ERROR_ACCESS_LOST)
            {
                result = RecoverDuplication(session);
                if (FAILED(result)) break;
                continue;
            }
            if (FAILED(result)) break;
            continue;
        }

        result = AcquireDesktopFrame(session, 0);
        if (result == DXGI_ERROR_ACCESS_LOST)
        {
            result = RecoverDuplication(session);
            if (FAILED(result)) break;
        }
        else if (FAILED(result) && result != DXGI_ERROR_WAIT_TIMEOUT)
        {
            break;
        }
        QueryPerformanceCounter(&now);
        expectedIndex = (now.QuadPart - start.QuadPart) * session->fps / frequency.QuadPart;
        if (expectedIndex > frameIndex)
        {
            session->droppedFrames += (UINT)(expectedIndex - frameIndex);
            frameIndex = expectedIndex;
        }
        if (IsStopRequested()) break;
        result = WriteScheduledFrame(session, frameIndex);
        if (result == MF_E_SAMPLEALLOCATOR_EMPTY)
        {
            ++session->droppedFrames;
        }
        else if (FAILED(result))
        {
            break;
        }
        else
        {
            ++session->framesWritten;
        }
        ++frameIndex;
        QueryPerformanceCounter(&now);
        elapsed100ns = (now.QuadPart - start.QuadPart) * 10000000LL / frequency.QuadPart;
        if (session->audio.initialized)
        {
            result = DrainAudio(session, elapsed100ns, FALSE);
            if (FAILED(result)) break;
            if (InterlockedCompareExchange(&session->audio.failed, 0, 0))
            {
                session->audioDeviceLost = TRUE;
            }
        }
        QueryPerformanceCounter(&now);
        elapsed100ns = (now.QuadPart - start.QuadPart) * 10000000LL / frequency.QuadPart;
        if (GetTickCount64() - lastProgress >= VIDEO_PROGRESS_INTERVAL_MS)
        {
            lastProgress = GetTickCount64();
            PostMessageW(g_videoRecorder.notifyWindow, WM_APP_VIDEO_PROGRESS, (WPARAM)(elapsed100ns / 10000), (LPARAM)session->droppedFrames);
        }
    }

    QueryPerformanceCounter(&now);
    elapsed100ns = (now.QuadPart - start.QuadPart) * 10000000LL / frequency.QuadPart;
    if (result == DXGI_ERROR_WAIT_TIMEOUT || result == MF_E_SAMPLEALLOCATOR_EMPTY) result = S_OK;
    if (session->audio.initialized)
    {
        g_videoLastStage = 400;
        AudioStop(&session->audio);
        if (SUCCEEDED(result)) result = DrainAudio(session, elapsed100ns, TRUE);
    }
    if (mmcss && g_videoRuntime.avRevertMmThreadCharacteristics)
    {
        g_videoRuntime.avRevertMmThreadCharacteristics(mmcss);
    }
    *durationOut = elapsed100ns > 0 ? (ULONGLONG)elapsed100ns : 0;
    g_videoLastHresult = result;
    return SUCCEEDED(result) || result == DXGI_ERROR_WAIT_TIMEOUT ? VIDEO_ERROR_NONE : VIDEO_ERROR_DEVICE_LOST;
}

static VIDEO_RECORD_RESULT *FinalizeSession(VIDEO_SESSION *session, ULONGLONG duration, VIDEO_RECORD_ERROR *error)
{
    VIDEO_RECORD_RESULT *result;
    HRESULT status;
    SetRecorderState(VIDEO_STATE_FINALIZING);
    g_videoLastStage = 500;
    status = IMFSinkWriter_Finalize(session->writer);
    if (FAILED(status))
    {
        *error = VIDEO_ERROR_OUTPUT;
        DeleteFileW(session->partialPath);
        return 0;
    }
    ReleaseSinkWriter(session);
    if (!MoveFileExW(session->partialPath, session->finalPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        *error = VIDEO_ERROR_OUTPUT;
        DeleteFileW(session->partialPath);
        return 0;
    }
    result = (VIDEO_RECORD_RESULT *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*result));
    if (!result)
    {
        *error = VIDEO_ERROR_OUTPUT;
        return 0;
    }
    if (!CopyWideString(result->path, MAX_PATH, session->finalPath))
    {
        HeapFree(GetProcessHeap(), 0, result);
        *error = VIDEO_ERROR_OUTPUT;
        return 0;
    }
    result->duration100ns = duration;
    result->width = session->width;
    result->height = session->height;
    result->fps = session->fps;
    result->framesWritten = session->framesWritten;
    result->droppedFrames = session->droppedFrames;
    result->usedHardwareEncoder = session->hardware;
    result->capturedSystemAudio = session->audio.initialized;
    result->audioDeviceLost = session->audioDeviceLost || InterlockedCompareExchange(&session->audio.failed, 0, 0);
    CreatePoster(session, result);
    return result;
}

static DWORD WINAPI VideoRecorderThread(void *parameter)
{
    VIDEO_SESSION *session;
    VIDEO_RECORD_ERROR error;
    VIDEO_RECORD_RESULT *result = 0;
    ULONGLONG duration = 0;
    DWORD waitResult;
    BOOL comInitialized = FALSE;
    BOOL resetDeviceCache = FALSE;
    UINT readyFlags;
    (void)parameter;
    g_videoLastHresult = S_OK;
    g_videoLastStage = 0;

    session = (VIDEO_SESSION *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*session));
    if (!session)
    {
        error = VIDEO_ERROR_OUTPUT;
        goto FailedWithoutSession;
    }

    if (!LoadVideoRuntime())
    {
        error = VIDEO_ERROR_UNSUPPORTED_SYSTEM;
        goto FailedWithoutSession;
    }
    if (SUCCEEDED(g_videoRuntime.coInitializeEx(0, COINIT_MULTITHREADED)))
    {
        comInitialized = TRUE;
    }
    if (!g_videoRuntime.mediaFoundationStarted)
    {
        if (FAILED(g_videoRuntime.mfStartup(MF_VERSION, MFSTARTUP_FULL)))
        {
            error = VIDEO_ERROR_MEDIA_FOUNDATION;
            goto FailedWithoutSession;
        }
        g_videoRuntime.mediaFoundationStarted = TRUE;
    }

    error = PrepareSession(session);
    if (error != VIDEO_ERROR_NONE) goto FailedWithSession;
    readyFlags = (session->hardware ? VIDEO_READY_HARDWARE : 0) | (session->audio.initialized ? VIDEO_READY_AUDIO : 0);
    SetRecorderState(VIDEO_STATE_COUNTDOWN);
    PostMessageW(g_videoRecorder.notifyWindow, WM_APP_VIDEO_READY, session->fps, readyFlags);
    {
        HANDLE waits[2];
        waits[0] = g_videoRecorder.stopEvent;
        waits[1] = g_videoRecorder.beginEvent;
        waitResult = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    }
    if (waitResult != WAIT_OBJECT_0 + 1)
    {
        error = VIDEO_ERROR_CANCELED;
        DeleteFileW(session->partialPath);
        goto FailedWithSession;
    }
    SetRecorderState(VIDEO_STATE_RECORDING);
    error = RunRecording(session, &duration);
    if (error != VIDEO_ERROR_NONE) goto FailedWithSession;
    result = FinalizeSession(session, duration, &error);
    if (!result) goto FailedWithSession;
    SetRecorderState(VIDEO_STATE_COMPLETED);
    if (!PostMessageW(g_videoRecorder.notifyWindow, WM_APP_VIDEO_COMPLETE, 0, (LPARAM)result))
    {
        VideoRecorder_FreeResult(result);
    }
    SessionRelease(session);
    HeapFree(GetProcessHeap(), 0, session);
    session = 0;
    if (comInitialized) g_videoRuntime.coUninitialize();
    return 0;

FailedWithSession:
    resetDeviceCache = error == VIDEO_ERROR_D3D || error == VIDEO_ERROR_DUPLICATION || error == VIDEO_ERROR_DEVICE_LOST;
    ReleaseSinkWriter(session);
    DeleteFileW(session->partialPath);
    SessionRelease(session);
    HeapFree(GetProcessHeap(), 0, session);
    session = 0;
    if (resetDeviceCache) ReleaseVideoDeviceCache();
FailedWithoutSession:
    if (session) HeapFree(GetProcessHeap(), 0, session);
    SetRecorderState(VIDEO_STATE_FAILED);
    PostMessageW(g_videoRecorder.notifyWindow, WM_APP_VIDEO_FAILED, (WPARAM)((UINT)error | (g_videoLastStage << 16)), (LPARAM)g_videoLastHresult);
    if (comInitialized) g_videoRuntime.coUninitialize();
    return (DWORD)error;
}

BOOL VideoRecorder_Prepare(HWND notifyWindow, const VIDEO_RECORD_CONFIG *config)
{
    if (!notifyWindow || !config || RectWidthU(config->bounds) < 2 || RectHeightU(config->bounds) < 2)
    {
        return FALSE;
    }
    if (VideoRecorder_IsActive()) return FALSE;
    if (g_videoRecorder.thread)
    {
        if (WaitForSingleObject(g_videoRecorder.thread, 0) != WAIT_OBJECT_0) return FALSE;
        CloseHandle(g_videoRecorder.thread);
        g_videoRecorder.thread = 0;
    }
    if (g_videoRecorder.beginEvent) CloseHandle(g_videoRecorder.beginEvent);
    if (g_videoRecorder.stopEvent) CloseHandle(g_videoRecorder.stopEvent);
    g_videoRecorder.beginEvent = CreateEventW(0, TRUE, FALSE, 0);
    g_videoRecorder.stopEvent = CreateEventW(0, TRUE, FALSE, 0);
    if (!g_videoRecorder.beginEvent || !g_videoRecorder.stopEvent)
    {
        if (g_videoRecorder.beginEvent) CloseHandle(g_videoRecorder.beginEvent);
        if (g_videoRecorder.stopEvent) CloseHandle(g_videoRecorder.stopEvent);
        g_videoRecorder.beginEvent = 0;
        g_videoRecorder.stopEvent = 0;
        return FALSE;
    }
    g_videoRecorder.notifyWindow = notifyWindow;
    g_videoRecorder.config = *config;
    SetRecorderState(VIDEO_STATE_PREPARING);
    g_videoRecorder.thread = CreateThread(0, 0, VideoRecorderThread, 0, 0, 0);
    if (!g_videoRecorder.thread)
    {
        CloseHandle(g_videoRecorder.beginEvent);
        CloseHandle(g_videoRecorder.stopEvent);
        g_videoRecorder.beginEvent = 0;
        g_videoRecorder.stopEvent = 0;
        SetRecorderState(VIDEO_STATE_FAILED);
        return FALSE;
    }
    return TRUE;
}

BOOL VideoRecorder_Begin(void)
{
    if (VideoRecorder_GetState() != VIDEO_STATE_COUNTDOWN || !g_videoRecorder.beginEvent) return FALSE;
    return SetEvent(g_videoRecorder.beginEvent);
}

void VideoRecorder_RequestStop(void)
{
    if (g_videoRecorder.stopEvent) SetEvent(g_videoRecorder.stopEvent);
}

BOOL VideoRecorder_IsActive(void)
{
    VIDEO_RECORD_STATE state = VideoRecorder_GetState();
    return state == VIDEO_STATE_PREPARING || state == VIDEO_STATE_COUNTDOWN || state == VIDEO_STATE_RECORDING || state == VIDEO_STATE_FINALIZING;
}

VIDEO_RECORD_STATE VideoRecorder_GetState(void)
{
    return (VIDEO_RECORD_STATE)InterlockedCompareExchange(&g_videoRecorder.state, 0, 0);
}

UINT VideoRecorder_GetDiagnosticStage(void)
{
    return g_videoLastStage;
}

static BOOL VerifyStreamSamples(IMFSourceReader *reader, DWORD stream, ULONGLONG expectedDuration, ULONGLONG tolerance)
{
    PROPVARIANT position;
    IMFSample *sample;
    DWORD flags;
    DWORD bytes;
    LONGLONG time;
    LONGLONG duration;
    ULONGLONG end = 0;
    UINT count = 0;
    UINT attempts = 0;
    HRESULT result;
    ZeroMemory(&position, sizeof(position));
    position.vt = VT_I8;
    result = IMFSourceReader_SetStreamSelection(reader, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (SUCCEEDED(result)) result = IMFSourceReader_SetStreamSelection(reader, stream, TRUE);
    if (SUCCEEDED(result)) result = IMFSourceReader_SetCurrentPosition(reader, &GUID_NULL, &position);
    while (SUCCEEDED(result) && attempts++ < 100000)
    {
        sample = 0;
        flags = 0;
        result = IMFSourceReader_ReadSample(reader, stream, 0, 0, &flags, &time, &sample);
        if (sample)
        {
            duration = 0;
            bytes = 0;
            IMFSample_GetSampleDuration(sample, &duration);
            IMFSample_GetTotalLength(sample, &bytes);
            if (bytes)
            {
                ++count;
                if (time + duration > (LONGLONG)end) end = (ULONGLONG)(time + duration);
            }
            IMFSample_Release(sample);
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
        {
            BOOL valid = SUCCEEDED(result) && count > 0 && end + tolerance >= expectedDuration && end <= expectedDuration + tolerance;
            if (!valid)
            {
                char text[192];
                DWORD written;
                wsprintfA(text, "stream verification: stream=%u samples=%u end_ms=%u expected_ms=%u hr=0x%08x\r\n",
                    stream, count, (UINT)(end / 10000), (UINT)(expectedDuration / 10000), (UINT)result);
                WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, (DWORD)lstrlenA(text), &written, 0);
            }
            return valid;
        }
        if (flags & MF_SOURCE_READERF_ERROR) return FALSE;
    }
    return FALSE;
}

BOOL VideoRecorder_VerifyOutput(const VIDEO_RECORD_RESULT *recording, BOOL requireAudio)
{
    IMFSourceReader *reader = 0;
    IMFMediaType *type = 0;
    GUID subtype;
    HRESULT result;
    BOOL videoOk = FALSE;
    BOOL audioOk = !requireAudio;
    BOOL comInitialized = FALSE;
    ULONGLONG frameSize = 0;
    ULONGLONG frameRate = 0;
    ULONGLONG actualRate = 0;
    ULONGLONG minimumRate = 0;
    ULONGLONG rateTolerance = 0;
    if (!recording || !recording->path[0] || !LoadVideoRuntime()) return FALSE;
    result = g_videoRuntime.coInitializeEx(0, COINIT_MULTITHREADED);
    if (SUCCEEDED(result)) comInitialized = TRUE;
    else if (result != RPC_E_CHANGED_MODE) return FALSE;
    if (!g_videoRuntime.mediaFoundationStarted)
    {
        result = g_videoRuntime.mfStartup(MF_VERSION, MFSTARTUP_FULL);
        if (FAILED(result))
        {
            if (comInitialized) g_videoRuntime.coUninitialize();
            return FALSE;
        }
        g_videoRuntime.mediaFoundationStarted = TRUE;
    }
    result = g_videoRuntime.mfCreateSourceReaderFromURL(recording->path, 0, &reader);
    if (SUCCEEDED(result)) result = IMFSourceReader_GetNativeMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &type);
    if (SUCCEEDED(result) && SUCCEEDED(IMFMediaType_GetGUID(type, &MF_MT_SUBTYPE, &subtype)))
    {
        IMFMediaType_GetUINT64(type, &MF_MT_FRAME_SIZE, &frameSize);
        IMFMediaType_GetUINT64(type, &MF_MT_FRAME_RATE, &frameRate);
        // The MP4 reader reports average frame rate when scheduled frames were dropped.
        if ((UINT32)frameRate && recording->framesWritten)
        {
            actualRate = (frameRate >> 32) * 1000 / (UINT32)frameRate;
            minimumRate = (ULONGLONG)recording->fps * 1000 * recording->framesWritten /
                ((ULONGLONG)recording->framesWritten + recording->droppedFrames);
            rateTolerance = (ULONGLONG)recording->fps * 1000 / recording->framesWritten + 2;
        }
        videoOk = SameGuidValue(&subtype, &MFVideoFormat_H264) &&
            frameSize == PackRatio(recording->width, recording->height) &&
            actualRate && actualRate + rateTolerance >= minimumRate &&
            actualRate <= (ULONGLONG)recording->fps * 1000 + rateTolerance;
        if (!videoOk)
        {
            char text[192];
            DWORD written;
            wsprintfA(text, "video media type: fps=%u/%u expected=%u size=%ux%u expected=%ux%u\r\n",
                (UINT)(frameRate >> 32), (UINT)frameRate, recording->fps,
                (UINT)(frameSize >> 32), (UINT)frameSize, recording->width, recording->height);
            WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, (DWORD)lstrlenA(text), &written, 0);
        }
    }
    if (type) { IMFMediaType_Release(type); type = 0; }
    if (reader && requireAudio)
    {
        result = IMFSourceReader_GetNativeMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &type);
        if (SUCCEEDED(result) && SUCCEEDED(IMFMediaType_GetGUID(type, &MF_MT_SUBTYPE, &subtype)))
        {
            audioOk = SameGuidValue(&subtype, &MFAudioFormat_AAC) || SameGuidValue(&subtype, &MFAudioFormat_ADTS);
        }
    }
    if (type) IMFMediaType_Release(type);
    if (videoOk) videoOk = VerifyStreamSamples(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, recording->duration100ns, 2500000);
    if (audioOk && requireAudio) audioOk = VerifyStreamSamples(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, recording->duration100ns, 800000);
    if (reader) IMFSourceReader_Release(reader);
    if (comInitialized) g_videoRuntime.coUninitialize();
    return videoOk && audioOk;
}

void VideoRecorder_Shutdown(void)
{
    DWORD waitResult;
    VideoRecorder_RequestStop();
    if (g_videoRecorder.thread)
    {
        waitResult = WaitForSingleObject(g_videoRecorder.thread, 10000);
        if (waitResult != WAIT_OBJECT_0)
        {
            return;
        }
        CloseHandle(g_videoRecorder.thread);
    }
    if (g_videoRecorder.beginEvent) CloseHandle(g_videoRecorder.beginEvent);
    if (g_videoRecorder.stopEvent) CloseHandle(g_videoRecorder.stopEvent);
    ZeroMemory(&g_videoRecorder, sizeof(g_videoRecorder));
    ReleaseVideoDeviceCache();
    UnloadVideoRuntime();
}

const WCHAR *VideoRecorder_GetErrorText(VIDEO_RECORD_ERROR error)
{
    switch (error)
    {
    case VIDEO_ERROR_BUSY: return L"A recording is already active.";
    case VIDEO_ERROR_INVALID_TARGET: return L"Choose a recording area at least 2 x 2 pixels.";
    case VIDEO_ERROR_CROSS_MONITOR: return L"The recording area must stay inside one display.";
    case VIDEO_ERROR_ROTATED_DISPLAY: return L"Video recording does not yet support rotated displays.";
    case VIDEO_ERROR_UNSUPPORTED_SYSTEM: return L"Required Windows video components are unavailable.";
    case VIDEO_ERROR_D3D: return L"The D3D11 recording device could not be created.";
    case VIDEO_ERROR_DUPLICATION: return L"Desktop duplication could not start.";
    case VIDEO_ERROR_MEDIA_FOUNDATION: return L"Media Foundation could not start.";
    case VIDEO_ERROR_ENCODER: return L"No compatible H.264 encoder is available.";
    case VIDEO_ERROR_OUTPUT: return L"The MP4 file could not be finalized.";
    case VIDEO_ERROR_DEVICE_LOST: return L"The display or encoder device was lost.";
    case VIDEO_ERROR_CANCELED: return L"Recording canceled.";
    default: return L"Video recording failed.";
    }
}

void VideoRecorder_FreeResult(VIDEO_RECORD_RESULT *result)
{
    if (!result) return;
    if (result->posterBits) HeapFree(GetProcessHeap(), 0, result->posterBits);
    HeapFree(GetProcessHeap(), 0, result);
}
