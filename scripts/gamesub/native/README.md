# GameSub native recognition

This folder builds two independent C++20 libraries. The host keeps its VASR protocol, playback clock and offline subtitle resources.

- **Compatible search** (`gamesub_compat`): reads the older inverted arrays directly and gives the same offsets and hits as the older algorithm. Put the DLL in `GameSub/app/gamesub`. Packages without it still work. It also holds the NPC search, which queries the existing SQLite fingerprint database read-only.
- **Streaming search** (`gs_stream_native`): processes new samples only, on an absolute sampling grid, with short and long peak pairs, rolling offset votes and a bounded list of candidates. Its GSSTRM02 index must be built from the reference audio by the same extractor. Reference audio is not read at run time.

From the root of the repository, in an x64 C++ developer terminal:

```powershell
cmake -S scripts/gamesub/native -B build/gamesub-native -A x64
cmake --build build/gamesub-native --config Release --parallel 2
ctest --test-dir build/gamesub-native -C Release --output-on-failure
cmake --install build/gamesub-native --config Release --prefix build/gamesub-native-dlls
```

`stage_runtime.py --native-dir` picks up both DLLs from the install folder. During development, `GAMESUB_COMPAT_LIBRARY` and `GAMESUB_STREAM_NATIVE_DLL` can point to them by absolute path.

Offline index and replay tools:

```text
python scripts/gamesub/build_stream_police.py --resources <resources.json> --references <reference audio folder> --output <new file.bin>
python scripts/gamesub/replay_grouped_worker.py --module-root <folder with gamesub> --resources <resources.json> --audio <recording.wav> --expected-id <id used only to check the result> --output <report.json>
```

Set `GAMESUB_STREAM_INDEX` to the `.bin` file to try it; the `.bindings.json` file next to it ties it to the resource revision. Songs and radio use `build_stream_music.py`, `merge_broadcast_indices.py` and `GAMESUB_BROADCAST_STREAM_INDEX` in the same way.

Tests: `scripts/gamesub/tests` covers the host side, `native/stream/test_stream_native.py` the library and its Python interface.
