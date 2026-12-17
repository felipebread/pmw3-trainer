# MinHook pin

This is the reviewed MinHook 1.3.4 source already used by the project's FPS and full-level experiments.

The upstream `CMakeLists.txt` embedded in this source still declares version 1.3.3. That stale build metadata is intentionally recorded rather than treated as proof of the source release. The reviewed file hashes are:

| File | SHA-256 |
|---|---|
| `include/MinHook.h` | `c3608e584bd9659aebdbb4c8c82585605989193623f240552d35c43311b3d31a` |
| `src/hook.c` | `4005d39875ca4b8a957aabba73bd053cba77e50a8b383d48e0cb44c13f26669b` |
| `src/trampoline.c` | `824ed887ec9da606960962af8973205d1f97cd03241e75517eba485280fb6377` |
| `src/buffer.c` | `69045b390e0f18cf149ea0451ae750f389654eb8d2ed7f2f89c7ff04b7909519` |
| `src/hde/hde32.c` | `2d4d7dd73d609028822aaf71ac05112b83fe6cc2ae2d6d71fa051b3fc6acfc43` |

License: [BSD-2-Clause text](LICENSE.txt). Upstream: <https://github.com/TsudaKageyu/minhook>.
