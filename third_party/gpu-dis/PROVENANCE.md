# Origin, version and changes

This is a clean file snapshot of the R4.2 offline native engine. `source-manifest.json` records the SHA256 and the build recipe of every original file. It carries no old Git history. Both targets share one set of required offline base code.

GPU DIS refers to and ports the CPU DIS of the OpenCV 5.0 series, including `modules/video/src/dis_flow.cpp`, `variational_refinement.cpp` and the DIS OpenCL, interpolation, gradient and greyscale code. Source: https://github.com/opencv/opencv . The Apache-2.0 licence of the project root and the BSD copyright and disclaimer of individual files both apply; this project keeps these original licences and does not re-attribute upstream work.

The port adds D3D12 resource, descriptor and command organisation, HLSL shaders, parallel patch scheduling, a choice of exact floating-point and integer semantics, input adaptation from FFmpeg 7.1 limited RGB24 to OpenCV GRAY, the R4.2 RGBA shared surface entry, separate bindings per slot, GPU fence and ownership checks, and an integrated worker. OpenCV and FFmpeg behaviour named in the source is a stated origin or compatibility target; it is not guaranteed to match any other version or backend.

The current estimator of GPU Block uses a 17x17 integer candidate search and 3x3 SAD, which is organised differently from the inverse search and VR of strict DIS. Both were developed with CPU DIS as a reference, so the differences must not be presented as proof of having no upstream origin. Upstream attribution and the original licences apply to the borrowed parts.

The shared infrastructure uses oneVPL, OpenVINO, OpenCL, XeSS/XeFG/XeLL and the Windows graphics interfaces through their public APIs. Third-party SDKs, models, runtimes and toolchains are not published here; get them separately under their vendors' terms. There is no NVIDIA SDK source code here.

Some shared source files keep a `probe` name for historical reasons. This export removed four unused standalone diagnostic `main` files and kept the shared code and compatibility paths that the worker needs. For the official entry points of strict DIS and Block, see README and BUILDING. `source-manifest.json` keeps both `original_sha256` (before the clean-up) and `sha256` (after it), to record the origin and what was removed.

Original additions and changes are under Apache-2.0 with the authorisation of the rights holder. The rights in upstream code are unchanged, and no exclusive copyright is claimed over third-party parts. Copies of the original licences are in `licenses`.
