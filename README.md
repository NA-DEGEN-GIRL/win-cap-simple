# WinCap Simple

## 한국어

### 개요

WinCap Simple은 빠른 콜드 스타트와 낮은 캡처 지연을 우선하는 Windows 캡처 도구입니다. 일반적인 .NET WinForms 구현과 C runtime까지 제거한 네이티브 Win32 구현을 함께 제공합니다.

가장 빠르고 작은 실행 파일은 `build\ㅋㅊ.exe`입니다. 네이티브 빌드는 .NET, WinForms, CRT 시작 경로를 사용하지 않으며 `/NODEFAULTLIB`와 사용자 정의 entry point로 링크됩니다. 이미지 캡처, DXGI 연사, 실시간 H.264/AAC MP4 녹화까지 모두 이 실행 파일에서 사용할 수 있습니다.

### 시스템 요구사항

- 실행: Windows 10 2004 이상 권장
- 네이티브 빌드: Visual Studio Build Tools의 `Microsoft.VisualStudio.Component.VC.Tools.x86.x64`
- .NET Framework 빌드: Windows의 .NET Framework 4.x
- .NET ReadyToRun 빌드: .NET 10 SDK
- 실시간 MP4 녹화: Windows 기본 Media Foundation 및 WASAPI 사용, FFmpeg 불필요
- Burst MP4/GIF 변환: `ffmpeg.exe`가 `PATH`에 있어야 함

### 빠른 시작

네이티브 Win32 버전:

```powershell
.\build-native.ps1
.\build\ㅋㅊ.exe
```

.NET Framework WinForms 버전:

```powershell
.\build.ps1
.\build\netfx\ㅋㅊ.exe
```

.NET 10 ReadyToRun 보조 빌드:

```powershell
.\build-dotnet.ps1
.\build\dotnet-r2r\ㅋㅊ.exe
```

### 빌드 결과

```text
build\ㅋㅊ.exe             네이티브 Win32 주력 빌드
build\netfx\ㅋㅊ.exe       .NET Framework WinForms 빌드
build\dotnet-r2r\ㅋㅊ.exe  .NET 10 ReadyToRun WinForms 빌드
```

`build-native.ps1`은 실행 중인 `ㅋㅊ.exe`를 종료하고 `build` 폴더를 정리한 뒤 새 Release 실행 파일을 만듭니다.

### 기능

- 직사각형, 자유형, 창, 디스플레이 이미지 캡처
- 이미지 회전, 가로/세로 대칭, 마커와 1/3/6/10/16/24px 굵기
- PNG 기본 이미지 복사·저장과 `Format: PNG/BMP` 전환
- Layered 토글을 통한 투명·오버레이 창 포함
- 영역 표시와 경과 시간이 유지되는 Burst 캡처
- Burst 결과를 FFmpeg로 MP4 또는 GIF로 변환
- Rectangle 또는 Display 영역의 실시간 MP4 화면 녹화
- 공통 `Delay` 입력: 0~60초, 기본값 0
- 동영상 30/60 FPS 선택과 커서 포함 토글
- H.264 영상과 AAC 시스템 오디오
- 녹화 영역 테두리, `REC HH:MM:SS`, Stop 버튼, `Esc` 중지
- 완료한 MP4의 마지막 프레임, 재생 시간, FPS, 프레임 및 드롭 수 표시

### 화면 녹화

1. 모드를 `Rectangle` 또는 `Display`로 선택합니다.
2. `Delay`, `FPS`, `Cursor`를 설정하고 `Record`를 누릅니다.
3. Rectangle 모드에서는 한 디스플레이 안에 완전히 들어가는 영역을 선택합니다.
4. 상태가 `Preparing`에서 선택적 카운트다운을 거쳐 `REC HH:MM:SS`로 바뀝니다.
5. 작은 컨트롤러의 Stop 또는 `Esc`로 종료합니다.

Stop을 누르면 영역 테두리가 즉시 사라지고 `Finalizing`이 표시됩니다. 8초 안에 종료되지 않으면 컨트롤러에 `Exit` 버튼이 활성화됩니다. 이를 눌러 종료를 확인하면 앱을 강제 종료하므로 미완료 녹화는 손실될 수 있습니다.

녹화 엔진은 DXGI Output Duplication으로 데스크톱 프레임을 받고, D3D11 Video Processor로 BGRA를 NV12로 변환한 다음 Media Foundation Sink Writer로 MP4를 작성합니다. 하드웨어 H.264 경로를 먼저 협상하며 사용할 수 없으면 CPU readback과 소프트웨어 H.264로 전환하고 실제 FPS를 30으로 제한합니다.

시스템 오디오는 WASAPI loopback으로 캡처합니다. 준비 단계에서 오디오를 열 수 없으면 무음으로 계속할지 묻습니다. 녹화 중 장치가 사라지면 영상은 계속 기록하고 남은 오디오 구간은 무음으로 채웁니다.

### 클립보드와 저장

- 이미지에서 `Ctrl+C`는 선택한 PNG/BMP 형식과 호환용 DIB 데이터를 제공합니다.
- 이미지의 Save는 현재 `Format: PNG/BMP` 설정에 맞는 확장자와 파일 형식을 사용합니다.
- 동영상에서 `Ctrl+C`는 MP4 바이트가 아니라 Unicode `CF_HDROP` 파일 참조를 복사합니다.
- Explorer와 파일 붙여넣기를 지원하는 메신저에서는 `Ctrl+V`로 실제 MP4 파일을 붙여 넣을 수 있습니다.
- 동영상의 Save는 현재 임시 MP4를 선택한 위치로 복사합니다.
- 이미지 회전·대칭·마커·PNG/BMP 컨트롤은 현재 결과가 동영상일 때 비활성화됩니다.

### 키보드 단축키

| 단축키 | 동작 |
|---|---|
| `Ctrl+N` | 새 이미지 캡처 |
| `Ctrl+C` | 현재 이미지 데이터 또는 MP4 파일 복사 |
| `Esc` | 선택 취소 또는 녹화 중지 |

### 임시 파일

Burst 프레임:

```text
%TEMP%\WinCapSimple\Bursts\<yyyyMMdd_HHmmss>\frame_NNNN.{bmp|png}
```

실시간 녹화:

```text
%TEMP%\WinCapSimple\Recordings\recording_yyyyMMdd_HHmmss[_NN].mp4
```

녹화 중에는 같은 이름의 `.partial.mp4`에 작성하고 Finalize 성공 후 `.mp4`로 원자적으로 바꿉니다. 실패한 현재 partial 파일은 삭제합니다. 첫 Record 준비 중에 1일이 지난 partial 파일과 7일이 지난 임시 MP4를 정리하므로 앱 콜드 스타트에는 정리 비용이 추가되지 않습니다. 기존 MP4는 새 캡처 후에도 즉시 삭제하지 않아 클립보드의 파일 참조가 깨지지 않습니다.

### 성능 설계

- 네이티브 실행 파일은 CRT 없이 링크되고 필요한 기능을 사용할 때만 무거운 구성 요소를 로드합니다.
- 시작할 때 정적으로 가져오는 DLL은 kernel32, user32, gdi32뿐입니다. 저장 대화상자(comdlg32)와 D3D11/DXGI는 처음 사용할 때 System32에서 로드합니다.
- 툴바 컨트롤 배치는 DeferWindowPos로 한 번에 적용하고, 크기가 같은 WM_SIZE에서는 다시 배치하지 않습니다.
- Media Foundation, WASAPI, COM, MMCSS DLL은 첫 Record 전에는 로드되지 않습니다.
- 첫 Record에서 만든 D3D11 장치와 동적 함수 포인터는 이후 녹화에 재사용합니다. 제거된 장치는 무효화하고 다음 녹화에서 다시 만듭니다.
- 하드웨어 녹화는 GPU에서 영역 복사와 NV12 변환을 수행하고 Media Foundation에 DXGI surface를 전달합니다.
- 녹화 타임라인은 QPC 기준입니다. 인코더가 늦으면 대기열을 늘리지 않고 예정 프레임을 드롭해 UI와 오디오가 계속 뒤처지는 것을 막습니다.
- 오디오는 이벤트 방식 캡처, 고정 2초 링 버퍼와 재사용 읽기 버퍼를 사용합니다. 패킷의 QPC 시각으로 무음 구간을 녹화 중에 채우므로 Stop 이후에 긴 무음을 몰아서 인코딩하지 않습니다.
- Sink Writer의 기본 입력 대기를 끄고 영상·오디오 대기열 크기를 검사합니다. 영상 대기열이 가득 차면 프레임을 건너뛰고, 오디오 적체가 한도를 넘으면 오류로 종료합니다.
- 하드웨어 녹화 경로에서는 완료 후 마지막 프레임 미리보기를 만들 때만 전체 프레임을 CPU로 읽습니다. 소프트웨어 fallback은 재사용 staging texture에서 프레임을 읽습니다.
- Burst는 1ms 타이머 해상도, MMCSS/우선순위 범위, 연속 RAM 프레임 블록과 픽셀 재복사 없는 BMP 저장 경로를 사용합니다. 프레임 복사는 바이트 반복 대신 `rep movsb` 기반 memcpy를 씁니다.
- Display Burst는 DXGI Output Duplication과 캐시된 D3D11 장치를 사용하고 실패 시 GDI로 전환합니다.
- PNG 인코더는 PNG 복사·저장 시에만, Burst MP4/GIF용 FFmpeg는 변환 요청 시에만 실행됩니다.

### 제한사항

- 실시간 녹화는 네이티브 빌드의 Rectangle 및 Display 모드만 지원합니다.
- Rectangle 녹화 영역은 한 디스플레이 안에 있어야 합니다.
- 회전된 디스플레이, HDR 정확 색상 관리, 여러 디스플레이에 걸친 영역은 1차 녹화 범위에서 제외됩니다.
- Window/Freeform 동영상 녹화, 마이크, 일시정지, 녹화 길이 지정은 아직 지원하지 않습니다.
- 출력은 SDR 8-bit 4:2:0 H.264 Main MP4이며 오디오는 AAC-LC입니다.
- 컨트롤러 캡처 제외는 Windows 10 2004 이상의 `WDA_EXCLUDEFROMCAPTURE`에 의존합니다.
- MP4 파일 붙여넣기는 대상 앱이 `CF_HDROP`을 지원해야 합니다.
- DRM 보호 콘텐츠와 일부 하드웨어 오버레이·게임 화면은 OS 또는 렌더링 방식 때문에 캡처되지 않을 수 있습니다.
- Burst MP4/GIF 변환에는 별도 FFmpeg가 필요하지만 실시간 Record에는 필요하지 않습니다.

### Headless 검증

```powershell
$exe = Resolve-Path '.\build\ㅋㅊ.exe'
(Start-Process $exe -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-dxgi' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-audio' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-software' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-60' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-audio-60' -WindowStyle Hidden -Wait -PassThru).ExitCode
```

- `--self-test`: BMP/PNG 이미지 캡처·저장과 PNG 크기·RGBA 포맷 회귀
- `--self-test-dxgi`: 같은 프로세스에서 Display Burst 두 번 실행 및 D3D11 캐시 재사용
- `--self-test-video`: 짧은 실제 녹화, MP4 Finalize, H.264, 짝수 해상도, 타임스탬프, 파일 클립보드 구조
- `--self-test-video-audio`: 위 검사와 AAC 시스템 오디오 스트림
- `--self-test-video-software`: 커서 합성과 강제 소프트웨어 H.264 fallback
- `--self-test-video-60`, `--self-test-video-audio-60`: 최대 1920×1080 영역에서 커서를 포함해 8초간 60FPS 요청 녹화. 하드웨어를 사용할 수 없으면 30FPS fallback도 검증합니다.

종료 코드 `0`은 통과입니다. 동영상 self-test는 메시지 전용 숨은 창에서 실제 Stop 명령, 테두리 제거, 종료 상태 유지, 종료 지연 시 Exit 버튼을 검사합니다. 저장 파일을 다시 읽어 H.264/AAC 샘플, FPS, 해상도와 길이도 검증하며 사용자 클립보드는 변경하지 않습니다. 표준 출력을 리디렉션하면 실제 FPS·프레임·드롭·Stop 완료 시간을 볼 수 있습니다.

### OS 캐시와 백신 영향

Windows 파일 캐시와 백신 검사는 앱 설정만으로 완전히 제거할 수 없습니다. 변동을 줄이려면 고정 설치 폴더에서 같은 서명·해시의 Release 실행 파일을 사용하고, 배포 시 코드 서명을 고려하세요. Defender 제외가 꼭 필요하다면 신뢰하는 실행 파일 또는 설치 폴더 하나로만 범위를 제한하세요. 개발 폴더나 다운로드 폴더 전체 제외는 권장하지 않습니다.

## English

### Overview

WinCap Simple is a Windows capture utility optimized for fast cold starts and low capture latency. It includes a conventional .NET WinForms implementation and a native Win32 implementation that removes even the C runtime startup path.

The primary fast build is `build\ㅋㅊ.exe`. It avoids .NET, WinForms, and CRT startup, and links with `/NODEFAULTLIB` plus a custom entry point. Image capture, DXGI burst capture, and real-time H.264/AAC MP4 recording are available in this executable.

### Requirements

- Runtime: Windows 10 version 2004 or later recommended
- Native build: Visual Studio Build Tools component `Microsoft.VisualStudio.Component.VC.Tools.x86.x64`
- .NET Framework build: Windows .NET Framework 4.x
- .NET ReadyToRun build: .NET 10 SDK
- Live MP4 recording: built-in Media Foundation and WASAPI; FFmpeg is not required
- Burst MP4/GIF conversion: `ffmpeg.exe` must be available in `PATH`

### Quick Start

Native Win32 build:

```powershell
.\build-native.ps1
.\build\ㅋㅊ.exe
```

.NET Framework WinForms build:

```powershell
.\build.ps1
.\build\netfx\ㅋㅊ.exe
```

.NET 10 ReadyToRun helper build:

```powershell
.\build-dotnet.ps1
.\build\dotnet-r2r\ㅋㅊ.exe
```

### Build Outputs

```text
build\ㅋㅊ.exe             Primary native Win32 build
build\netfx\ㅋㅊ.exe       .NET Framework WinForms build
build\dotnet-r2r\ㅋㅊ.exe  .NET 10 ReadyToRun WinForms build
```

`build-native.ps1` stops a running `ㅋㅊ.exe`, safely cleans the repository's `build` directory, and creates a fresh Release executable.

### Features

- Rectangle, freeform, window, and display image capture
- Image rotation, horizontal/vertical flip, and marker widths of 1/3/6/10/16/24px
- PNG-default image copy/save with a `Format: PNG/BMP` switch
- Layered toggle for transparent and overlay windows
- Burst capture with a persistent area outline and elapsed progress
- MP4 or GIF conversion of burst results through FFmpeg
- Real-time MP4 recording for Rectangle and Display targets
- Shared `Delay` input from 0 to 60 seconds, default 0
- 30/60 FPS video selection and cursor toggle
- H.264 video with AAC system audio
- Recording border, `REC HH:MM:SS`, Stop button, and `Esc` stop
- Final-frame preview with duration, FPS, written frames, and dropped frames

### Screen Recording

1. Select `Rectangle` or `Display` mode.
2. Set `Delay`, `FPS`, and `Cursor`, then press `Record`.
3. In Rectangle mode, select an area fully contained by one display.
4. The state changes from `Preparing` through an optional countdown to `REC HH:MM:SS`.
5. Stop from the compact controller or press `Esc`.

Stop immediately removes the area border and shows `Finalizing`. If completion takes longer than eight seconds, an `Exit` button becomes available. Confirming Exit force-closes the app, so the unfinished recording may be lost.

The recording engine obtains desktop frames through DXGI Output Duplication, converts BGRA to NV12 with the D3D11 Video Processor, and writes MP4 through Media Foundation Sink Writer. It negotiates a hardware H.264 path first. If that path is unavailable, it falls back to CPU readback and software H.264 and limits the effective frame rate to 30 FPS.

System audio is captured with WASAPI loopback. If audio cannot be prepared, the app asks whether to continue silently. If the device disappears during recording, video continues and the remaining audio timeline is filled with silence.

### Clipboard and Save

- On an image, `Ctrl+C` publishes the selected PNG/BMP representation plus a compatible DIB.
- Image Save uses the file extension and encoding selected by the current `Format: PNG/BMP` setting.
- On a video, `Ctrl+C` publishes a Unicode `CF_HDROP` file reference instead of copying all MP4 bytes.
- Explorer and messaging apps that accept pasted files can paste the actual MP4 with `Ctrl+V`.
- Save copies the current temporary MP4 to a chosen destination.
- Image rotation, flip, marker, and PNG/BMP controls are disabled while the current result is a video.

### Keyboard Shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+N` | New image capture |
| `Ctrl+C` | Copy the current image data or MP4 file |
| `Esc` | Cancel selection or stop recording |

### Temporary Files

Burst frames:

```text
%TEMP%\WinCapSimple\Bursts\<yyyyMMdd_HHmmss>\frame_NNNN.{bmp|png}
```

Live recordings:

```text
%TEMP%\WinCapSimple\Recordings\recording_yyyyMMdd_HHmmss[_NN].mp4
```

An active recording is written to `.partial.mp4` and atomically renamed after a successful Finalize. The current failed partial file is deleted. Preparation for the first Record lazily removes partial files older than one day and temporary MP4 files older than seven days, so cleanup does not affect application cold start. Older MP4 files are not deleted immediately when a new result replaces them, preserving clipboard file references.

### Performance Design

- The native executable links without the CRT and loads expensive components only when their feature is requested.
- At startup the only statically imported DLLs are kernel32, user32, and gdi32. The Save dialog (comdlg32) and D3D11/DXGI load from System32 on first use.
- Toolbar layout is applied as one DeferWindowPos batch and skipped for WM_SIZE messages that keep the same size.
- Media Foundation, WASAPI, COM, and MMCSS DLLs are not loaded before the first Record.
- D3D11 devices and dynamic function pointers created for the first Record are cached for later recordings. Removed devices are invalidated and rebuilt on the next recording.
- The hardware path performs crop and NV12 conversion on the GPU and passes DXGI surfaces to Media Foundation.
- A QPC-based timeline drops scheduled frames instead of growing a queue when encoding falls behind, preventing accumulating UI and audio latency.
- Audio uses event-driven capture, a fixed two-second ring buffer, and a reusable read buffer. Packet QPC timestamps place silent gaps on the timeline during recording, avoiding a large silence backlog after Stop.
- Sink Writer input throttling is disabled with explicit video/audio queue limits. A full video queue drops scheduled frames; excessive audio backlog ends the session with an error.
- On the hardware path, a full-frame CPU readback occurs only once for the final preview. The software fallback reads from a reusable staging texture.
- Burst uses 1ms timer resolution, scoped MMCSS/priority changes, one contiguous RAM frame block, and a BMP path without an extra pixel copy. Frame copies use a `rep movsb` memcpy instead of a byte loop.
- Display Burst uses DXGI Output Duplication with a cached D3D11 device and falls back to GDI when required.
- PNG encoding runs only for PNG copy/save actions, and FFmpeg runs only for a requested Burst export.

### Limitations

- Live recording is available only in the native build and only for Rectangle and Display modes.
- A Rectangle recording must stay inside one display.
- Rotated displays, exact HDR color management, and cross-display regions are outside the first recording scope.
- Window/Freeform video recording, microphone input, pause, and a fixed recording duration are not implemented.
- Output is SDR 8-bit 4:2:0 H.264 Main MP4 with AAC-LC audio.
- Controller exclusion relies on `WDA_EXCLUDEFROMCAPTURE` from Windows 10 version 2004 or later.
- MP4 paste requires a target application that supports `CF_HDROP`.
- DRM-protected content and some hardware-overlay or game surfaces may not be capturable due to OS policy or rendering method.
- Burst MP4/GIF conversion needs FFmpeg; live Record does not.

### Headless Verification

```powershell
$exe = Resolve-Path '.\build\ㅋㅊ.exe'
(Start-Process $exe -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-dxgi' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-audio' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-software' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-60' -WindowStyle Hidden -Wait -PassThru).ExitCode
(Start-Process $exe -ArgumentList '--self-test-video-audio-60' -WindowStyle Hidden -Wait -PassThru).ExitCode
```

- `--self-test`: BMP/PNG capture and save, including PNG dimensions and RGBA format
- `--self-test-dxgi`: two Display Burst runs in one process, including D3D11 cache reuse
- `--self-test-video`: short real recording, MP4 Finalize, H.264 stream, even dimensions, timestamps, and file-drop clipboard layout
- `--self-test-video-audio`: all video checks plus an AAC system-audio stream
- `--self-test-video-software`: cursor composition and forced software H.264 fallback
- `--self-test-video-60`, `--self-test-video-audio-60`: eight seconds at a requested 60 FPS, with cursor composition and an area up to 1920×1080. The 30 FPS fallback is also checked when hardware encoding is unavailable.

Exit code `0` means pass. Video self-tests use hidden message-only windows to check the actual Stop command, border removal, stable stopping state, and timeout Exit button. They reopen the file to verify H.264/AAC samples, FPS, dimensions, and duration without replacing the user's clipboard. Redirect standard output to see effective FPS, frames, drops, and Stop completion time.

### OS Cache and Antivirus Impact

Application settings cannot completely eliminate Windows file caching or antivirus scans. For lower variance, run the same signed Release executable from a stable installation directory and consider code signing for distribution. If a Defender exclusion is unavoidable, limit it to one trusted executable or installation folder. Broad exclusions for development or download folders are not recommended.
