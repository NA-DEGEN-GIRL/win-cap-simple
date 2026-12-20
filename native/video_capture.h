#ifndef WINCAP_VIDEO_CAPTURE_H
#define WINCAP_VIDEO_CAPTURE_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define WM_APP_VIDEO_READY    (WM_APP + 41)
#define WM_APP_VIDEO_PROGRESS (WM_APP + 42)
#define WM_APP_VIDEO_COMPLETE (WM_APP + 43)
#define WM_APP_VIDEO_FAILED   (WM_APP + 44)

#define VIDEO_READY_HARDWARE 0x0001u
#define VIDEO_READY_AUDIO    0x0002u

typedef enum VIDEO_RECORD_STATE
{
    VIDEO_STATE_IDLE = 0,
    VIDEO_STATE_PREPARING,
    VIDEO_STATE_COUNTDOWN,
    VIDEO_STATE_RECORDING,
    VIDEO_STATE_FINALIZING,
    VIDEO_STATE_COMPLETED,
    VIDEO_STATE_FAILED
} VIDEO_RECORD_STATE;

typedef enum VIDEO_RECORD_ERROR
{
    VIDEO_ERROR_NONE = 0,
    VIDEO_ERROR_BUSY,
    VIDEO_ERROR_INVALID_TARGET,
    VIDEO_ERROR_CROSS_MONITOR,
    VIDEO_ERROR_ROTATED_DISPLAY,
    VIDEO_ERROR_UNSUPPORTED_SYSTEM,
    VIDEO_ERROR_D3D,
    VIDEO_ERROR_DUPLICATION,
    VIDEO_ERROR_MEDIA_FOUNDATION,
    VIDEO_ERROR_ENCODER,
    VIDEO_ERROR_OUTPUT,
    VIDEO_ERROR_DEVICE_LOST,
    VIDEO_ERROR_CANCELED
} VIDEO_RECORD_ERROR;

typedef struct VIDEO_RECORD_CONFIG
{
    RECT bounds;
    UINT requestedFps;
    BOOL includeCursor;
    BOOL includeSystemAudio;
    BOOL forceSoftwareEncoder;
} VIDEO_RECORD_CONFIG;

typedef struct VIDEO_RECORD_PROGRESS
{
    ULONGLONG elapsed100ns;
    UINT framesWritten;
    UINT droppedFrames;
} VIDEO_RECORD_PROGRESS;

typedef struct VIDEO_RECORD_RESULT
{
    WCHAR path[MAX_PATH];
    ULONGLONG duration100ns;
    UINT width;
    UINT height;
    UINT fps;
    UINT framesWritten;
    UINT droppedFrames;
    BOOL usedHardwareEncoder;
    BOOL capturedSystemAudio;
    BOOL audioDeviceLost;
    BYTE *posterBits;
    UINT posterStride;
} VIDEO_RECORD_RESULT;

BOOL VideoRecorder_Prepare(HWND notifyWindow, const VIDEO_RECORD_CONFIG *config);
BOOL VideoRecorder_Begin(void);
void VideoRecorder_RequestStop(void);
void VideoRecorder_Shutdown(void);
BOOL VideoRecorder_IsActive(void);
VIDEO_RECORD_STATE VideoRecorder_GetState(void);
UINT VideoRecorder_GetDiagnosticStage(void);
BOOL VideoRecorder_VerifyOutput(const VIDEO_RECORD_RESULT *recording, BOOL requireAudio);
const WCHAR *VideoRecorder_GetErrorText(VIDEO_RECORD_ERROR error);
void VideoRecorder_FreeResult(VIDEO_RECORD_RESULT *result);

#if defined(__d3d11_h__)
// d3d11.dll and dxgi.dll are resolved from System32 on first use (see video_capture.c), so
// they are not static imports and a normal launch does not load them.
HRESULT WINAPI LazyCreateDXGIFactory1(REFIID riid, void **factory);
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
    ID3D11DeviceContext **context);
#endif

#endif
