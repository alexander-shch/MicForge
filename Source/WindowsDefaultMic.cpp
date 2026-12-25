#include "WindowsDefaultMic.h"
#include "StandaloneRouting.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propsys.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>

namespace turdpolish::windows_audio
{
namespace
{
using Microsoft::WRL::ComPtr;

// Windows exposes endpoint enumeration publicly, but has no documented desktop
// API for changing the system default. This interface is used only for the
// optional default-microphone feature. Failure is handled without affecting DSP.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) PolicyConfig : IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat (PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat (PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat (PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat (PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod (PCWSTR, INT, INT64*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod (PCWSTR, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode (PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode (PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue (PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue (PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint (PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility (PCWSTR, INT) = 0;
};
class __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyConfigClient;

struct ComApartment
{
    HRESULT result = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
    ~ComApartment() { if (SUCCEEDED (result)) CoUninitialize(); }
    bool usable() const { return SUCCEEDED (result) || result == RPC_E_CHANGED_MODE; }
};

juce::String friendlyName (IMMDevice& device)
{
    ComPtr<IPropertyStore> properties;
    if (FAILED (device.OpenPropertyStore (STGM_READ, properties.GetAddressOf()))) return {};
    PROPVARIANT value;
    PropVariantInit (&value);
    juce::String name;
    if (SUCCEEDED (properties->GetValue (PKEY_Device_FriendlyName, &value))
        && value.vt == VT_LPWSTR && value.pwszVal != nullptr)
        name = juce::String (value.pwszVal);
    PropVariantClear (&value);
    return name;
}

juce::String endpointId (IMMDevice& device)
{
    LPWSTR raw = nullptr;
    if (FAILED (device.GetId (&raw)) || raw == nullptr) return {};
    const juce::String id (raw);
    CoTaskMemFree (raw);
    return id;
}
}

DefaultMicResult restoreVbCableDefaultMic()
{
    ComApartment apartment;
    if (! apartment.usable()) return DefaultMicResult::failed;

    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS (enumerator.GetAddressOf()))))
        return DefaultMicResult::failed;

    ComPtr<IMMDeviceCollection> devices;
    if (FAILED (enumerator->EnumAudioEndpoints (eCapture, DEVICE_STATE_ACTIVE, devices.GetAddressOf())))
        return DefaultMicResult::failed;

    UINT count = 0;
    if (FAILED (devices->GetCount (&count))) return DefaultMicResult::failed;
    juce::String cableId;
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IMMDevice> device;
        if (FAILED (devices->Item (i, device.GetAddressOf()))
            || device.Get() == nullptr || ! routing::isVbCableRecording (friendlyName (*device.Get()))) continue;
        const auto id = endpointId (*device.Get());
        if (id.isEmpty()) continue;
        if (cableId.isNotEmpty() && cableId != id) return DefaultMicResult::ambiguous;
        cableId = id;
    }
    if (cableId.isEmpty()) return DefaultMicResult::unavailable;

    constexpr ERole roles[] { eConsole, eMultimedia, eCommunications };
    bool needsChange[3] {};
    bool anyChange = false;
    for (int i = 0; i < 3; ++i)
    {
        ComPtr<IMMDevice> current;
        needsChange[i] = FAILED (enumerator->GetDefaultAudioEndpoint (eCapture, roles[i], current.GetAddressOf()))
                      || current.Get() == nullptr || endpointId (*current.Get()) != cableId;
        anyChange |= needsChange[i];
    }
    if (! anyChange) return DefaultMicResult::alreadyDefault;

    ComPtr<PolicyConfig> policy;
    if (FAILED (CoCreateInstance (__uuidof (PolicyConfigClient), nullptr, CLSCTX_ALL,
                                  __uuidof (PolicyConfig), reinterpret_cast<void**> (policy.GetAddressOf()))))
        return DefaultMicResult::failed;
    bool success = true;
    for (int i = 0; i < 3; ++i)
        if (needsChange[i])
            success &= SUCCEEDED (policy->SetDefaultEndpoint (cableId.toWideCharPointer(), roles[i]));
    return success ? DefaultMicResult::restored : DefaultMicResult::failed;
}
}
