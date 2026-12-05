#include "common.h"
#include <CoreAudio/AudioServerPlugIn.h>
#include <mach/mach_time.h>
#include <pthread.h>

typedef AudioServerPlugInDriverRef Driver;
typedef AudioObjectID ID;
typedef const AudioObjectPropertyAddress *Address;
typedef const AudioServerPlugInClientInfo *Client;
typedef const AudioServerPlugInIOCycleInfo *Cycle;
enum { PLUG = 1, DEVICE, INPUT, OUTPUT, VOLUME, MUTE, PERIOD = 4096, CAP = 65536, DELAY = 4096 };
static AudioServerPlugInDriverInterface methods;
static AudioServerPlugInDriverInterface *instance = &methods;
static atomic_uint refs, clients, active[5];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static UInt64 epoch, generation;
static double ticks;
static AudioServerPlugInHostRef driverHost;
static _Atomic Float32 volume = 1;
static atomic_uint muted;
static float currentGain = 1;

static Float32 toDB(Float32 v) {
    return 40 * log10f(fmaxf(.01f, fminf(1, v)));
}

static Float32 fromDB(Float32 db) {
    return db <= -80 ? 0 : powf(10, fminf(db, 0) / 40);
}

void *WaveEQFactory(CFAllocatorRef allocator, CFUUIDRef type) {
    if (!CFEqual(type, kAudioServerPlugInTypeUUID))
        return NULL;
    ++refs;
    return &instance;
}

static ULONG retain(void *d) {
    return ++refs;
}

static ULONG release(void *d) {
    return --refs;
}

static HRESULT query(void *d, REFIID iid, LPVOID *out) {
    CFUUIDRef id = CFUUIDCreateFromUUIDBytes(NULL, iid);
    bool ok = CFEqual(id, IUnknownUUID) || CFEqual(id, kAudioServerPlugInDriverInterfaceUUID);
    CFRelease(id);
    *out = ok ? &instance : NULL;
    if (ok)
        retain(d);
    return ok ? S_OK : E_NOINTERFACE;
}

static OSStatus init(Driver d, AudioServerPlugInHostRef host) {
    mach_timebase_info_data_t t;
    mach_timebase_info(&t);
    driverHost = host;
    ticks = 1e9 * t.denom / t.numer / RATE;
    active[INPUT] = active[OUTPUT] = 1;
    return 0;
}

static OSStatus create(Driver d, CFDictionaryRef desc, Client c, ID *id) {
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus destroy(Driver d, ID id) {
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus client(Driver d, ID id, Client c) {
    return 0;
}

static OSStatus change(Driver d, ID id, UInt64 action, void *info) {
    return 0;
}

static OSStatus property(ID id, Address a, UInt32 qs, const void *q, UInt32 capacity, UInt32 *size,
                         void *out) {
    bool stream = id == INPUT || id == OUTPUT;
    bool input = a->mScope == kAudioObjectPropertyScopeInput;
    bool output = a->mScope == kAudioObjectPropertyScopeOutput;
    ID children[] = {INPUT, OUTPUT};
    ID owned[] = {INPUT, OUTPUT, VOLUME, MUTE};
    bool control = id == VOLUME || id == MUTE;
    Float32 scalar = volume;
    AudioValueRange dbRange = {-80, 0};
    UInt32 value;
    CFStringRef str;
    Float64 rate = RATE;
    AudioValueRange range = {RATE, RATE};
    AudioStreamRangedDescription format = {pcm, range};
    const void *data = NULL;
    UInt32 bytes = 0;
    if (id < PLUG || id > MUTE)
        return kAudioHardwareBadObjectError;
    if (a->mElement != 0)
        return kAudioHardwareUnknownPropertyError;
#define DATA(x)            \
    do {                   \
        data = &(x);       \
        bytes = sizeof(x); \
    } while (0)
#define UINT(x)      \
    do {             \
        value = (x); \
        DATA(value); \
    } while (0)
#define STRING(x)  \
    do {           \
        str = (x); \
        DATA(str); \
    } while (0)
    switch (a->mSelector) {
        case kAudioObjectPropertyBaseClass:
            UINT(control ? (id == VOLUME ? kAudioLevelControlClassID : kAudioBooleanControlClassID)
                         : kAudioObjectClassID);
            break;
        case kAudioObjectPropertyClass:
            UINT(control  ? (id == VOLUME ? kAudioVolumeControlClassID : kAudioMuteControlClassID)
                 : stream ? kAudioStreamClassID
                 : id == DEVICE ? kAudioDeviceClassID
                                : kAudioPlugInClassID);
            break;
        case kAudioObjectPropertyOwner:
            UINT((stream || control) ? DEVICE : id == DEVICE ? PLUG : 0);
            break;
        case kAudioObjectPropertyManufacturer:
            STRING(CFSTR("WaveEQ"));
            break;
        case kAudioObjectPropertyName:
            STRING(stream ? (id == INPUT ? CFSTR("Monitor") : CFSTR("Playback")) : CFSTR("WaveEQ"));
            break;
        case kAudioObjectPropertyOwnedObjects:
            if (stream || control)
                return *size = 0, 0;
            if (id == PLUG) {
                UINT(DEVICE);
                break;
            }
            data = owned + (output ? 1 : 0);
            bytes = input ? 4 : output ? 12 : 16;
            if (out && capacity < bytes)
                bytes = capacity / 4 * 4;
            break;
        default:
            if (id == PLUG)
                switch (a->mSelector) {
                    case kAudioPlugInPropertyDeviceList:
                        UINT(DEVICE);
                        break;
                    case kAudioPlugInPropertyTranslateUIDToDevice:
                        UINT(q && qs == sizeof(str) && *(CFStringRef *)q &&
                                     CFEqual(*(CFStringRef *)q, WAVEEQ_DEVICE_UID)
                                 ? DEVICE
                                 : 0);
                        break;
                    case kAudioPlugInPropertyResourceBundle:
                        STRING(CFSTR(""));
                        break;
                    case kAudioPlugInPropertyBoxList:
                    case kAudioPlugInPropertyClockDeviceList:
                        return *size = 0, 0;
                    default:
                        return kAudioHardwareUnknownPropertyError;
                }
            else if (control)
                switch (a->mSelector) {
                    case kAudioControlPropertyScope:
                        UINT(kAudioObjectPropertyScopeOutput);
                        break;
                    case kAudioControlPropertyElement:
                        UINT(0);
                        break;
                    case kAudioBooleanControlPropertyValue:
                        if (id != MUTE)
                            return kAudioHardwareUnknownPropertyError;
                        UINT(muted);
                        break;
                    default:
                        if (id != VOLUME)
                            return kAudioHardwareUnknownPropertyError;
                        switch (a->mSelector) {
                            case kAudioLevelControlPropertyScalarValue:
                                DATA(scalar);
                                break;
                            case kAudioLevelControlPropertyDecibelValue:
                                scalar = toDB(scalar);
                                DATA(scalar);
                                break;
                            case kAudioLevelControlPropertyDecibelRange:
                                DATA(dbRange);
                                break;
                            case kAudioLevelControlPropertyConvertScalarToDecibels:
                            case kAudioLevelControlPropertyConvertDecibelsToScalar:
                                if (out && capacity >= 4) {
                                    memcpy(&scalar, out, 4);
                                    scalar =
                                        a->mSelector ==
                                                kAudioLevelControlPropertyConvertScalarToDecibels
                                            ? toDB(scalar)
                                            : fromDB(scalar);
                                }
                                DATA(scalar);
                                break;
                            default:
                                return kAudioHardwareUnknownPropertyError;
                        }
                }
            else if (stream)
                switch (a->mSelector) {
                    case kAudioStreamPropertyDirection:
                        UINT(id == INPUT);
                        break;
                    case kAudioStreamPropertyIsActive:
                        UINT(atomic_load(&active[id]));
                        break;
                    case kAudioStreamPropertyStartingChannel:
                        UINT(1);
                        break;
                    case kAudioStreamPropertyTerminalType:
                        UINT(kAudioStreamTerminalTypeLine);
                        break;
                    case kAudioStreamPropertyLatency:
                        UINT(0);
                        break;
                    case kAudioStreamPropertyVirtualFormat:
                    case kAudioStreamPropertyPhysicalFormat:
                        DATA(pcm);
                        break;
                    case kAudioStreamPropertyAvailableVirtualFormats:
                    case kAudioStreamPropertyAvailablePhysicalFormats:
                        DATA(format);
                        break;
                    default:
                        return kAudioHardwareUnknownPropertyError;
                }
            else
                switch (a->mSelector) {
                    case kAudioDevicePropertyStreams:
                        if (input || output)
                            UINT(input ? INPUT : OUTPUT);
                        else {
                            DATA(children);
                            if (out && capacity < bytes)
                                bytes = capacity / 4 * 4;
                        }
                        break;
                    case kAudioDevicePropertyDeviceUID:
                        STRING(WAVEEQ_DEVICE_UID);
                        break;
                    case kAudioDevicePropertyModelUID:
                        STRING(WAVEEQ_MODEL_UID);
                        break;
                    case kAudioDevicePropertyTransportType:
                        UINT(kAudioDeviceTransportTypeVirtual);
                        break;
                    case kAudioDevicePropertyClockDomain:
                    case kAudioDevicePropertyIsHidden:
                    case kAudioDevicePropertySafetyOffset:
                        UINT(0);
                        break;
                    case kAudioDevicePropertyLatency:
                        UINT(input ? DELAY : 0);
                        break;
                    case kAudioDevicePropertyDeviceIsAlive:
                        UINT(1);
                        break;
                    case kAudioDevicePropertyDeviceCanBeDefaultDevice:
                    case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice:
                        UINT(output);
                        break;
                    case kAudioDevicePropertyDeviceIsRunning:
                        UINT(clients != 0);
                        break;
                    case kAudioDevicePropertyZeroTimeStampPeriod:
                        UINT(PERIOD);
                        break;
                    case kAudioDevicePropertyNominalSampleRate:
                        DATA(rate);
                        break;
                    case kAudioDevicePropertyAvailableNominalSampleRates:
                        DATA(range);
                        break;
                    case kAudioObjectPropertyControlList:
                        data = owned + 2;
                        bytes = input ? 0 : 8;
                        if (out && capacity < bytes)
                            bytes = capacity / 4 * 4;
                        break;
                    case kAudioDevicePropertyRelatedDevices:
                        UINT(DEVICE);
                        break;
                    default:
                        return kAudioHardwareUnknownPropertyError;
                }
    }
    if (out && capacity < bytes)
        return kAudioHardwareBadPropertySizeError;
    if (out && bytes)
        memcpy(out, data, bytes);
    *size = bytes;
    return 0;
}

#define PROP Driver d, ID id, pid_t pid, Address a
#define QUAL UInt32 qs, const void *q
static Boolean has(PROP) {
    UInt32 n;
    return !property(id, a, 0, NULL, 0, &n, NULL);
}

static OSStatus writable(PROP, Boolean *yes) {
    *yes = (id == INPUT || id == OUTPUT) && a->mSelector == kAudioStreamPropertyIsActive;
    if (id == VOLUME)
        *yes = a->mSelector == kAudioLevelControlPropertyScalarValue ||
               a->mSelector == kAudioLevelControlPropertyDecibelValue;
    if (id == MUTE)
        *yes = a->mSelector == kAudioBooleanControlPropertyValue;
    return has(d, id, pid, a) ? 0 : kAudioHardwareUnknownPropertyError;
}

static OSStatus sizeOf(PROP, QUAL, UInt32 *n) {
    return property(id, a, qs, q, 0, n, NULL);
}

static OSStatus get(PROP, QUAL, UInt32 cap, UInt32 *n, void *out) {
    return property(id, a, qs, q, cap, n, out);
}

static OSStatus set(PROP, QUAL, UInt32 n, const void *data) {
    Boolean yes;
    if (writable(d, id, pid, a, &yes) || !yes)
        return kAudioHardwareUnsupportedOperationError;
    if (n != 4)
        return kAudioHardwareBadPropertySizeError;
    AudioObjectPropertyAddress changed[2] = {*a, *a};
    if (id == VOLUME) {
        Float32 v = *(const Float32 *)data;
        if (!isfinite(v))
            return kAudioHardwareIllegalOperationError;
        if (a->mSelector == kAudioLevelControlPropertyDecibelValue)
            v = fromDB(v);
        v = fminf(1, fmaxf(0, v));
        if (atomic_exchange(&volume, v) == v)
            return 0;
        changed[0].mSelector = kAudioLevelControlPropertyScalarValue;
        changed[1].mSelector = kAudioLevelControlPropertyDecibelValue;
    } else if (id == MUTE) {
        UInt32 m = !!*(const UInt32 *)data;
        if (atomic_exchange(&muted, m) == m)
            return 0;
    } else
        active[id] = !!*(const UInt32 *)data;
    if (driverHost)
        driverHost->PropertiesChanged(driverHost, id, id == VOLUME ? 2 : 1, changed);
    return 0;
}

static _Atomic UInt64 samples[CAP], tags[CAP];
_Static_assert(ATOMIC_LLONG_LOCK_FREE == 2, "64-bit atomics required");
static OSStatus start(Driver d, ID id, UInt32 c) {
    pthread_mutex_lock(&lock);
    if (clients++ == 0) {
        for (int i = 0; i < CAP; i++)
            tags[i] = 0;
        epoch = mach_absolute_time();
        ++generation;
    }
    pthread_mutex_unlock(&lock);
    return 0;
}

static OSStatus stop(Driver d, ID id, UInt32 c) {
    pthread_mutex_lock(&lock);
    if (clients)
        --clients;
    pthread_mutex_unlock(&lock);
    return 0;
}

static OSStatus stamp(Driver d, ID id, UInt32 c, Float64 *s, UInt64 *h, UInt64 *seed) {
    *s = floor((mach_absolute_time() - epoch) / (ticks * PERIOD)) * PERIOD;
    *h = epoch + (UInt64)(*s * ticks);
    *seed = generation;
    return 0;
}

#define READ_OP kAudioServerPlugInIOOperationReadInput
#define WRITE_OP kAudioServerPlugInIOOperationWriteMix
static OSStatus will(Driver d, ID id, UInt32 c, UInt32 op, Boolean *yes, Boolean *inPlace) {
    *yes = op == READ_OP || op == WRITE_OP;
    *inPlace = true;
    return 0;
}

#define BLOCK UInt32 c, UInt32 op, UInt32 n, Cycle cycle
static OSStatus boundary(Driver d, ID id, BLOCK) {
    return 0;
}

static OSStatus process(Driver d, ID id, ID stream, BLOCK, void *buf, void *aux) {
    bool read = op == READ_OP;
    if (!read && op != WRITE_OP)
        return kAudioHardwareUnsupportedOperationError;
    SInt64 t = read ? cycle->mInputTime.mSampleTime - DELAY : cycle->mOutputTime.mSampleTime;
    bool enabled = active[read ? INPUT : OUTPUT];
    float v = volume, gain = (muted || v == 0) ? 0 : v * v;
    for (UInt32 i = 0; i < n; i++, t++) {
        unsigned slot = (UInt64)t % CAP;
        UInt64 bits = 0, tag = (UInt64)t + 1;
        char *p = (char *)buf + 8 * i;
        if (read) {
            if (enabled && t >= 0 && tags[slot] == tag) {
                bits = samples[slot];
                if (tags[slot] != tag)
                    bits = 0;
            }
            memcpy(p, &bits, 8);
        } else {
            currentGain += fminf(1.f / 240, fmaxf(-1.f / 240, gain - currentGain));
            if (enabled) {
                float frame[2];
                memcpy(frame, p, 8);
                frame[0] *= currentGain;
                frame[1] *= currentGain;
                memcpy(&bits, frame, 8);
            }
            tags[slot] = 0;
            samples[slot] = bits;
            tags[slot] = tag;
        }
    }
    return 0;
}

static AudioServerPlugInDriverInterface methods = {
    NULL,   query,  retain, release, init,     create,  destroy, client,
    client, change, change, has,     writable, sizeOf,  get,     set,
    start,  stop,   stamp,  will,    boundary, process, boundary};
