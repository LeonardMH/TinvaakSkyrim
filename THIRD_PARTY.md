# Third-party software

Tinvaak's own source code is MIT (see `LICENSE`). Every dependency is listed here before it is used.

## Licensing of the shipped files

- **`Tinvaak.dll`** statically links CommonLibSSE-NG, which is GPL-3.0-or-later with a Modding Exception and a GPL-3.0 Linking Exception (since its v5.0.0, July 2026). The DLL is therefore distributed as a GPL-3.0-or-later combined work. Its complete corresponding source is this repository plus the pinned CommonLibSSE-NG submodule. Tinvaak's own files remain MIT, which is GPL-compatible.
- **`TinvaakListener.exe`** does not link CommonLibSSE-NG. It is MIT, plus the licenses of the libraries below that it uses.
- No code from Spell Hotbar NG (GPL-3.0) or any other GPL project is copied into this repository.

## Libraries

| Dependency | Version | Used by | License | How it is included |
| --- | --- | --- | --- | --- |
| [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG) | v16.13.0 (`8c12f82`) | plugin | GPL-3.0-or-later WITH Modding Exception AND GPL-3.0 Linking Exception | git submodule `lib/commonlibsse-ng`, built from source |
| ↳ [spdlog](https://github.com/gabime/spdlog) | v1.16.0 | plugin (via CommonLib) | MIT | xmake package |
| ↳ [DirectXMath](https://github.com/microsoft/DirectXMath) | 2024.02 | plugin (via CommonLib) | MIT | xmake package |
| ↳ [DirectXTK](https://github.com/microsoft/DirectXTK) | 24.2.0 | plugin (via CommonLib) | MIT | xmake package |
| ↳ [rapidcsv](https://github.com/d99kris/rapidcsv) | v8.92 | plugin (via CommonLib, VR) | BSD-3-Clause | xmake package |
| ↳ [OpenVR headers](https://github.com/ValveSoftware/openvr) | submodule pin | plugin (via CommonLib, VR) | BSD-3-Clause | nested submodule |
| ↳ [MinHook](https://github.com/TsudaKageyu/minhook) (HDE64 only) | v1.3.4 | plugin (via CommonLib patch safety) | BSD-2-Clause | downloaded and SHA-256 checked by CommonLib's build |
| [SKSE Menu Framework 3 API](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API) | commit `1dcb701` (2026-08-29) | plugin | LGPL-2.1 | header vendored unchanged with its LICENSE in `lib/SKSEMenuFramework/` |
| [nlohmann/json](https://github.com/nlohmann/json) | v3.12.0 | core, plugin, listener | MIT | xmake package |
| [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) | v2.0.3 (win-x64, shared, MD, no TTS) | listener | Apache-2.0 | prebuilt release fetched by `tools/fetch_deps.py`, SHA-256 pinned |
| ↳ [ONNX Runtime](https://github.com/microsoft/onnxruntime) | bundled with sherpa-onnx | listener | MIT | DLL from the sherpa-onnx release |
| [miniaudio](https://github.com/mackron/miniaudio) | 0.11.22 | listener | Public domain or MIT-0 | xmake package (header only) |
| [doctest](https://github.com/doctest/doctest) | 2.4.12 | unit tests only | MIT | xmake package |

## Models

Speech models are downloaded by `tools/fetch_models.py` (SHA-256 pinned) and shipped read-only under `Data/SKSE/Plugins/Tinvaak/models/`.

| Model | Use | License | Source |
| --- | --- | --- | --- |
| Silero VAD (`silero_vad.onnx`) | voice activity detection, shipped | MIT | sherpa-onnx `asr-models` release |
| `sherpa-onnx-zipformer-small-en-2023-06-26` (int8 encoder and joiner, fp32 decoder) | speech recognition, shipped (spike S1 pick) | Apache-2.0 (icefall / k2-fsa, trained on LibriSpeech) | sherpa-onnx `asr-models` release |
| `bpe.model` for that zipformer | builds `bpe.vocab` for hotwords at fetch time | Apache-2.0 | `Zengwei/icefall-asr-librispeech-zipformer-small-2023-05-16` on Hugging Face, revision `295a92f` |
| Moonshine tiny-en and base-en (quantized, 2026-02-27) | S1 comparison only, not shipped | MIT (Useful Sensors) | sherpa-onnx `asr-models` release |

## Development tools (not shipped)

| Tool | Use | License |
| --- | --- | --- |
| Windows built-in voices (System.Speech) | synthetic clips for the S1 first pass (`tools/synth_clips.ps1`) | part of Windows |
| Python 3 standard library | `tools/*.py` | PSF |

## Runtime requirements (not redistributed)

- SKSE64 / SKSEVR, Address Library for SKSE Plugins / VR Address Library, SKSE Menu Framework 3.x (flat only, optional at runtime).
- Microsoft Visual C++ 2015–2022 runtime, which SKSE itself already requires.
