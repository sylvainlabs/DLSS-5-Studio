# Building DLSS 5 Studio

You need Windows 11 (x64) and:

- Visual Studio 2022 or its Build Tools, with C++ and the Windows SDK;
- CMake and Ninja or MSBuild;
- Qt 6.8.3 for MSVC 2022 64-bit, with the Shader Tools module;
- vcpkg for the libraries listed in `vcpkg.json`.

Options are passed to CMake; `CMakePresets.json` has examples. If an optional library is
missing, its feature is turned off and CMake says so while configuring.

## What is not in the repository

NVIDIA, AMD and Intel components, models and SDKs are not included. The app starts without
them and hides whatever needs them.

## Where things are

- `qml/Studio`: the interface;
- `src/ui`: the link between the interface and the engine;
- `src/engine`: capture, pacing, frame generation, settings;
- `src/pipeline` and `shaders`: image processing;
- `i18n/catalog.json`: translations. After adding a text, run `python scripts/i18n/extract.py`,
  then `python scripts/i18n/extract.py --check`;
- `tests/unit` and `tests/qml/quick`: the tests.

## Support

If you want to support the project: [Tipeee](https://fr.tipeee.com/sylvainlabs/).
