// SPDX-License-Identifier: MIT
// Reads Windows' mute switch for the capture endpoint through Core Audio. Kept out of audio.cpp,
// which compiles miniaudio's implementation with its own copies of these COM interfaces.
#include <windows.h>

#include <endpointvolume.h>
#include <mmdeviceapi.h>

#include "listener/audio.h"

namespace tvk::listener {

std::optional<bool> AudioCapture::MutedInWindows() const
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninit = SUCCEEDED(init);  // RPC_E_CHANGED_MODE: COM is already up on this thread
    std::optional<bool> muted;
    IMMDeviceEnumerator* devices = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&devices))) &&
        devices) {
        IMMDevice* device = nullptr;
        const HRESULT found = endpointId_.empty() ? devices->GetDefaultAudioEndpoint(eCapture, eConsole, &device)
                                                  : devices->GetDevice(endpointId_.c_str(), &device);
        if (SUCCEEDED(found) && device) {
            IAudioEndpointVolume* volume = nullptr;
            if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&volume))) &&
                volume) {
                BOOL value = FALSE;
                if (SUCCEEDED(volume->GetMute(&value))) muted = value != FALSE;
                volume->Release();
            }
            device->Release();
        }
        devices->Release();
    }
    if (uninit) CoUninitialize();
    return muted;
}

}  // namespace tvk::listener
