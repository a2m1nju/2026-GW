# GLFW 빌드 및 검증

## 지원 환경

- Windows 10/11, x86 또는 x64
- Visual Studio 2022의 **C++를 사용한 데스크톱 개발**, Windows SDK
- OpenGL 2.1 이상을 지원하는 그래픽 드라이버(호환 프로필 필요, 이전 잠수정 셰이더는 3.3 필요)
- CMake 방식은 CMake 3.20 이상 추가 필요

GLFW 3.4와 GLEW 2.2.0 소스/헤더/라이선스는 `third_party`에 포함한다.
빌드 중 인터넷 접속이나 추가 라이브러리 설치가 필요 없고, 별도의
`freeglut.dll`, `glfw3.dll`, `glew32.dll`도 필요 없다. MSVC CRT 역시 정적 링크한다.
기존 GDI 한글 글꼴, GDI+ 이미지, WinHTTP 통신 때문에 게임 전체는 Windows 전용이다.
GLFW 도입만으로 Linux/macOS 지원을 제공하지는 않는다.

## Visual Studio / 명령줄

`SimpleGame.sln`을 열어 Debug/Release 및 x86/x64를 선택하고 빌드한다.
솔루션의 x86은 프로젝트의 Win32 구성에 대응한다.

```bat
build_nereid.cmd
build_nereid.cmd Release x64
```

첫 명령은 Debug x86이다. 스크립트는 VS 설치 위치를 자동 검색하고 빌드 후
생존 로직과 장비 UI 테스트를 실행한다. PDB 서버 문제를 겪는 PC에서만 다음을 사용한다.

```bat
build_nereid.cmd Release x64 nosymbols
```

실행 파일은 `Debug`, `Release`, `x64/Debug`, `x64/Release`에 생성된다.
Assets와 Shaders도 실행 파일 옆에 자동 복사된다. 실행 시 리소스 경로를
실행 파일 폴더에 맞추므로 탐색기, IDE, 다른 작업 폴더에서 실행할 수 있다.
다른 PC에 전달할 때는 해당 출력 폴더의 exe, Assets, Shaders를 함께 전달한다.

## CMake (로컬 소스만 사용)

```bat
cmake -S . -B build/cmake-x64 -A x64
cmake --build build/cmake-x64 --config Release
ctest --test-dir build/cmake-x64 -C Release --output-on-failure
```

x86은 별도 빌드 폴더에서 `-A Win32`를 사용한다. 생성기를 바꾸거나 아키텍처를
바꿀 때는 같은 캐시 폴더를 재사용하지 않는다. 필요 시 구성 단계에
`-DNEREID_NO_SYMBOLS=ON`을 추가한다. 타 플랫폼에서는 Windows 전용 기능에 대한
오류를 구성 단계에서 명확히 안내한다.

## 회귀 검증

```bat
x64\Release\SimpleGame.exe --smoke-test
x64\Release\SimpleGame.exe --equipment-ui-test
x64\Release\SimpleGame.exe --platform-test
x64\Release\SimpleGame.exe --benchmark
x64\Release\SimpleGame.exe --capture-equipment-small
```

앞의 두 테스트는 창 없이 실행한다. `--platform-test`는 실제 OpenGL 창과 GLFW
콜백을 생성하고, 콜백에 입력을 주입해 누름/해제, Tab, 반복 입력, 방향키,
포커스 상실 시 입력 초기화와 일시 정지, 좌표 변환 및 렌더링 GL 오류를 검증한다.
물리 키보드 입력이나 다른 DPI 모니터의 하드웨어 테스트를 대체하지 않는다.

`--benchmark`는 1440×900, MSAA 4, VSync 꺼짐, 고정된 동일 장면에서 60프레임을
준비하고 300프레임의 렌더링·swap·GPU 완료 시간을 측정한다. `glFinish`는 이 측정
모드에만 사용한다. 시뮬레이션·모니터 통신·이벤트 대기 시간은 측정 대상이 아니다.
최종 프레임의 캡처 저장 시간은 포함되므로 평균에 작은 영향을 줄 수 있다.
일반 게임은 고정밀 GLFW 시간, 프레임당 한 번의 갱신/렌더링을 사용하고,
기존 1ms Sleep 대신 최대 1ms 이벤트 대기를 사용한다. 최소화 상태는 100ms까지
이벤트를 기다리며 불필요한 렌더링을 멈춘다.

### 2026-11-03 측정

Windows, NVIDIA RTX 4060, Release x64, 동일 MSAA 4. FreeGLUT 원본과 GLFW를
번갈아 3회 실행한 결과(ms):

| 실행 | 기존 평균 | GLFW 평균 | 기존 p95 | GLFW p95 |
| --- | ---: | ---: | ---: | ---: |
| 1 | 6.739 | 6.334 | 7.806 | 7.420 |
| 2 | 6.713 | 6.214 | 7.455 | 7.056 |
| 3 | 6.629 | 6.195 | 7.604 | 6.834 |

평균들의 평균은 6.694 → 6.248ms(약 6.7% 감소). 이 장면과 PC에서 성능 저하는
관찰되지 않았다. 모든 GPU·장면의 성능 보장은 아니므로 다른 PC에서는 같은 명령으로
재측정한다. 구/원기둥/원뿔은 시작 시 display list로 생성해 프레임마다 재사용한다.
기존 한글 글리프 및 지형 캐시는 유지한다.

확인한 항목: MSBuild Debug/Release × x86/x64 빌드, CMake Release x64 빌드와
CTest, 기존 로직/장비 테스트, GLFW 플랫폼 테스트, 게임 장면 전후 캡처 비교.
기존 잠수정 프로토타입도 GLFW로 교체했으며, 그 영문 글꼴은 FreeGLUT 비트맵 대신
Windows Arial/Times New Roman 캐시를 사용하므로 글꼴 모양에 소폭 차이가 있다.

설계 참고: https://www.glfw.org/docs/3.4/quick.html

커밋 대상만 추출한 별도 폴더에서도 CMake Release 빌드, CTest, 플랫폼 테스트와
640×480 장비 화면 캡처를 검증했다. DLL 의존성 검사에서는 Windows 시스템 DLL만 확인했다.
