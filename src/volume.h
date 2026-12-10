#pragma once

typedef struct {
    Float32 level;
    UInt32 mute;
} OutputLevel;
static AudioObjectPropertyAddress levelAddr = {kAudioDevicePropertyVolumeScalar, OUTPUT_SCOPE, 0};
static AudioObjectPropertyAddress muteAddr = {kAudioDevicePropertyMute, OUTPUT_SCOPE, 0};
static AudioDeviceID speakers;
static OutputLevel savedVirtual, applied;
static bool softwareVolume;

static OSStatus getLevel(AudioDeviceID id, OutputLevel *v) {
    OSStatus err = readProp(id, levelAddr.mSelector, OUTPUT_SCOPE, &v->level, sizeof v->level);
    if (!err)
        err = readProp(id, muteAddr.mSelector, OUTPUT_SCOPE, &v->mute, sizeof v->mute);
    return err;
}

static OSStatus putLevel(AudioDeviceID id, OutputLevel v) {
    OutputLevel old;
    OSStatus err = getLevel(id, &old);
    if (err)
        return err;
    if (v.mute && !old.mute)
        err = AudioObjectSetPropertyData(id, &muteAddr, 0, NULL, 4, &v.mute);
    if (!err && old.level != v.level)
        err = AudioObjectSetPropertyData(id, &levelAddr, 0, NULL, 4, &v.level);
    if (!err && !v.mute && old.mute)
        err = AudioObjectSetPropertyData(id, &muteAddr, 0, NULL, 4, &v.mute);
    return err;
}

static void syncLevel(void) {
    OutputLevel v;
    if (!softwareVolume || getLevel(source, &v))
        return;
    if (!speakers) {
        outputGain = v.mute ? 0 : v.level * v.level;
        return;
    }
    if (v.level != applied.level || v.mute != applied.mute) {
        if (putLevel(speakers, v))
            return;
        applied = v;
    }
    outputGain = (v.mute || v.level == 0) ? 0 : 1;
}

static void detachVolume(void) {
    if (speakers)
        putLevel(source, savedVirtual);
    speakers = 0;
    softwareVolume = false;
    outputGain = 1;
}

static void attachVolume(AudioDeviceID id) {
    CFStringRef model = NULL;
    if (READ(source, kAudioDevicePropertyModelUID, model) || !model)
        return;
    softwareVolume = CFEqual(model, WAVEEQ_MODEL_UID);
    CFRelease(model);
    if (!softwareVolume)
        return;
    UInt32 transport = 0;
    Boolean writable = false;
    if (!READ(id, kAudioDevicePropertyTransportType, transport) &&
        transport == kAudioDeviceTransportTypeBuiltIn &&
        !AudioObjectIsPropertySettable(id, &levelAddr, &writable) && writable &&
        !AudioObjectIsPropertySettable(id, &muteAddr, &writable) && writable &&
        !getLevel(id, &applied) && !getLevel(source, &savedVirtual) && !putLevel(source, applied)) {
        speakers = id;
        outputGain = (applied.mute || applied.level == 0) ? 0 : 1;
    } else
        syncLevel();
    smoothGain = outputGain;
}
