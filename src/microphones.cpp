// SPDX-License-Identifier: MIT
#include "microphones.hpp"

#ifdef Q_OS_MACOS
#include <CoreAudio/CoreAudio.h>

#include <vector>
#endif

namespace shadcn::detail {

#ifdef Q_OS_MACOS
namespace {

constexpr AudioObjectPropertyAddress devicesAddress{
    kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};

QString text(AudioObjectID device, AudioObjectPropertySelector selector) {
    const AudioObjectPropertyAddress address{selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    CFStringRef value = nullptr;
    UInt32 size = sizeof(value);
    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &value) != noErr || !value) return {};
    const auto result = QString::fromCFString(value);
    CFRelease(value);
    return result;
}

bool records(AudioObjectID device) {
    const AudioObjectPropertyAddress streams{kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput, kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(device, &streams, 0, nullptr, &size) != noErr || size == 0) return false;
    const AudioObjectPropertyAddress hidden{kAudioDevicePropertyIsHidden, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 isHidden = 0;
    size = sizeof(isHidden);
    return AudioObjectGetPropertyData(device, &hidden, 0, nullptr, &size, &isHidden) != noErr || isHidden == 0;
}

} // namespace

QList<Microphone> Microphones::list() {
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &devicesAddress, 0, nullptr, &size) != noErr) return {};
    std::vector<AudioObjectID> devices(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &devicesAddress, 0, nullptr, &size, devices.data()) != noErr) return {};
    devices.resize(size / sizeof(AudioObjectID)); // one may have been unplugged in between
    QList<Microphone> found;
    for (const auto device : devices)
        if (records(device)) found.append({text(device, kAudioDevicePropertyDeviceUID), text(device, kAudioObjectPropertyName)});
    return found;
}

Microphones::Microphones() {
    AudioObjectAddPropertyListener(
        kAudioObjectSystemObject, &devicesAddress,
        [](AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* self) -> OSStatus {
            emit static_cast<Microphones*>(self)->changed();
            return noErr;
        },
        this);
}
#else
QList<Microphone> Microphones::list() { return {}; }
Microphones::Microphones() = default;
#endif

Microphones& Microphones::instance() {
    // Never deleted, because the system may call back while the application is closing.
    static auto* const only = new Microphones;
    return *only;
}

} // namespace shadcn::detail
