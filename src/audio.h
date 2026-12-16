#pragma once
#include "eq.h"
#include <AudioUnit/AudioUnit.h>
#include <stdio.h>
#include <stdlib.h>
enum { CAPACITY = 32768, PREFILL = 2048 };
static float fifo[CAPACITY][2];
static atomic_uint head, tail;
static Settings pending, target;
static atomic_bool ready;
static EQ eq;
static OSStatus capture(AudioDeviceID device, const AudioTimeStamp *now, const AudioBufferList *in,
                        const AudioTimeStamp *it, AudioBufferList *out, const AudioTimeStamp *ot,
                        void *ctx) {
    if (!in || !in->mNumberBuffers)
        return 0;
    const AudioBuffer *b = in->mBuffers;
    if (!b->mData || b->mNumberChannels != 2)
        return 0;
    unsigned w = head, n = b->mDataByteSize / 8;
    if (n > CAPACITY - (w - tail))
        return 0;
    for (unsigned i = 0; i < n; i++)
        memcpy(fifo[(w + i) % CAPACITY], (char *)b->mData + 8 * i, 8);
    head = w + n;
    return 0;
}

static _Atomic float outputGain = 1;
static float smoothGain = 1;
static bool primed;
static OSStatus play(void *ctx, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts,
                     UInt32 bus, UInt32 n, AudioBufferList *out) {

    float *p = out->mBuffers[0].mData;
    unsigned r = tail, available = head - r;
    if (available < n || (!primed && available < PREFILL)) {
        primed = false;
        memset(p, 0, n * 8);
        return 0;
    }
    primed = true;
    for (unsigned i = 0; i < n; i++)
        memcpy(p + 2 * i, fifo[(r + i) % CAPACITY], 8);
    tail = r + n;
    if (ready) {
        target = pending;
        ready = false;
    }
    monitorInput(p, n);
    equalize(&eq, &target, p, n);
    float gain = outputGain;
    if (gain != 1 || smoothGain != 1) {
        for (unsigned i = 0; i < n; i++) {
            smoothGain += fminf(1.f / 240, fmaxf(-1.f / 240, gain - smoothGain));
            p[2 * i] *= smoothGain;
            p[2 * i + 1] *= smoothGain;
        }
    }
    monitorOutput(p, n);
    return 0;
}

static OSStatus readProp(AudioObjectID id, UInt32 sel, UInt32 scope, void *p, UInt32 n) {
    AudioObjectPropertyAddress addr = {sel, scope, 0};
    return AudioObjectGetPropertyData(id, &addr, 0, NULL, &n, p);
}

#define GLOBAL kAudioObjectPropertyScopeGlobal
#define OUTPUT_SCOPE kAudioObjectPropertyScopeOutput
#define READ(id, sel, x) readProp(id, sel, GLOBAL, &(x), sizeof(x))
static AudioDeviceID source, sink;

static bool physicalOutput(AudioDeviceID id) {
    UInt32 transport, alive, size;
    AudioObjectPropertyAddress addr = {kAudioDevicePropertyStreams, OUTPUT_SCOPE, 0};
    return id && id != source && !READ(id, kAudioDevicePropertyDeviceIsAlive, alive) && alive &&
           !READ(id, kAudioDevicePropertyTransportType, transport) &&
           transport != kAudioDeviceTransportTypeAggregate &&
           transport != kAudioDeviceTransportTypeVirtual &&
           !AudioObjectGetPropertyDataSize(id, &addr, 0, NULL, &size) && size;
}

static OSStatus scanDevices(AudioDeviceID **devices, unsigned *count) {
    AudioObjectPropertyAddress addr = {kAudioHardwarePropertyDevices, GLOBAL, 0};
    UInt32 bytes;
    OSStatus err = AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &addr, 0, NULL, &bytes);
    if (err)
        return err;
    AudioDeviceID *ids = calloc(1, bytes);
    if (!ids)
        return kAudioHardwareUnspecifiedError;
    err = AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, NULL, &bytes, ids);
    if (err) {
        free(ids);
        return err;
    }
    *count = 0;
    for (unsigned i = 0; i < bytes / sizeof(*ids); i++) {
        AudioDeviceID id = ids[i];
        CFStringRef uid = NULL;
        if (READ(id, kAudioDevicePropertyDeviceUID, uid) || !uid)
            continue;
        bool isWaveEQ = CFEqual(uid, WAVEEQ_DEVICE_UID);
        CFRelease(uid);
        if (isWaveEQ)
            source = id;
        else if (physicalOutput(id))
            ids[(*count)++] = id;
    }
    *devices = ids;
    return noErr;
}

static void deviceName(AudioDeviceID id, char *label, size_t size) {
    CFStringRef name = NULL;
    bool ok = false;
    if (!READ(id, kAudioObjectPropertyName, name) && name) {
        ok = CFStringGetCString(name, label, size, kCFStringEncodingUTF8);
        CFRelease(name);
    }
    if (!ok)
        snprintf(label, size, "Выход %u", (unsigned)id);
}

static OSStatus createOutput(AudioDeviceID device, AURenderCallback render, AudioUnit *out) {
    AudioComponentDescription desc = {kAudioUnitType_Output, kAudioUnitSubType_HALOutput,
                                      kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent component = AudioComponentFindNext(NULL, &desc);
    if (!component)
        return kAudioHardwareUnsupportedOperationError;
    AudioUnit u = NULL;
    OSStatus err = AudioComponentInstanceNew(component, &u);
    if (err)
        return err;
    AURenderCallbackStruct cb = {render, NULL};
    err = AudioUnitSetProperty(u, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0,
                               &device, sizeof device);
    if (!err)
        err = AudioUnitSetProperty(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0,
                                   &pcm, sizeof pcm);
    if (!err)
        err = AudioUnitSetProperty(u, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input,
                                   0, &cb, sizeof cb);
    if (!err)
        err = AudioUnitInitialize(u);
    if (err)
        AudioComponentInstanceDispose(u);
    else
        *out = u;
    return err;
}

#include "volume.h"
