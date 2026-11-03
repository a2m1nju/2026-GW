# Vendored graphics dependencies

All required headers and implementation sources are committed here. Builds do
not use FetchContent, a package manager, a submodule, an installed SDK for GLFW,
or prebuilt GLFW/GLEW binaries. Both libraries are linked statically, using the
same architecture and CRT as the game. Windows SDK system libraries are still
required.

| Library | Version | Upstream archive | License |
| --- | --- | --- | --- |
| GLFW | 3.4 | https://github.com/glfw/glfw/archive/refs/tags/3.4.zip | `glfw/LICENSE.md` (zlib/libpng) |
| GLEW | 2.2.0 | https://github.com/nigels-com/glew/releases/download/glew-2.2.0/glew-2.2.0.zip | `glew/LICENSE.txt` (BSD/MIT and component notices) |

Downloaded archive SHA-256:

```text
GLFW A133DDC3D3C66143EBA9035621DB8E0BCF34DBA1EE9514A9E23E96AFD39FD57A
GLEW A9046A913774395A095EDCC0B0AC2D81C3AACCA61787B39839B941E9BE14E0D4
```

These hashes record the downloaded inputs; they are not upstream signatures.
GLFW's source archive is retained unchanged. GLEW's unused `auto`, `bin`,
`build`, `config`, `doc`, and `lib` directories are omitted; its generated
`include/GL` headers, `src/glew.c`, and license notices are unchanged.

`SimpleGame.vcxproj` compiles the GLFW common/null/Win32 backend C sources and
GLEW directly into the executable. CMake uses GLFW's upstream CMake target and
a static GLEW target. When updating GLFW, keep the MSBuild source list in sync
with `glfw/src/CMakeLists.txt`, then test x86/x64 Debug/Release again.

FreeGLUT headers, import libraries and runtime DLLs have been removed. The
game owns its cached primitive geometry and text renderer.
