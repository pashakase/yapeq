#include "monitor.h"
#include "common.h"
enum { COUNT = 131072 };
static float tap[COUNT][4];
static atomic_uint written, consumed;
static _Bool acceptBlock;
static void monitorInput(float *p, unsigned n) {
    unsigned w = written;
    acceptBlock = n <= COUNT - (w - consumed);
    if (!acceptBlock)
        return;
    for (unsigned i = 0; i < n; i++)
        memcpy(tap[(w + i) % COUNT], p + 2 * i, 8);
}

static void monitorOutput(float *p, unsigned n);
#include "audio.h"
static void monitorOutput(float *p, unsigned n) {
    unsigned w = written;
    if (!acceptBlock)
        return;
    for (unsigned i = 0; i < n; i++)
        memcpy(tap[(w + i) % COUNT] + 2, p + 2 * i, 8);
    written = w + n;
}

unsigned pull(float *p, unsigned limit) {
    unsigned r = consumed, n = written - r;
    if (n > limit)
        n = limit;
    for (unsigned i = 0; i < n; i++)
        memcpy(p + 4 * i, tap[(r + i) % COUNT], 16);
    consumed = r + n;
    return n;
}

int updateEQ(const int32_t *values) {
    if (ready)
        return 0;
    pending = design(values, values[5]);
    ready = true;
    return 1;
}

static AudioUnit unit;
static AudioDeviceIOProcID io;
static AudioDeviceID original, *outputs;
static unsigned outputCount;
static const AudioObjectPropertyAddress route = {kAudioHardwarePropertyDefaultOutputDevice, GLOBAL,
                                                 0};

int refreshOutputs(void) {
    AudioDeviceID *ids;
    unsigned count;
    if (scanDevices(&ids, &count))
        return -1;
    free(outputs);
    outputs = ids;
    outputCount = count;
    return (int)count;
}

uint32_t outputID(unsigned index) {
    return index < outputCount ? outputs[index] : 0;
}

const char *outputName(uint32_t id) {
    static char name[512];
    deviceName(id, name, sizeof name);
    return name;
}

uint32_t currentOutput(void) {
    return sink;
}

static OSStatus setDefault(AudioDeviceID id) {
    return AudioObjectSetPropertyData(kAudioObjectSystemObject, &route, 0, NULL, sizeof id, &id);
}

static void resetQueue(void) {
    tail = head;
    primed = false;
    consumed = written;
    memset(eq.z, 0, sizeof eq.z);
}

int selectOutput(uint32_t id) {
    if (!physicalOutput(id))
        return kAudioHardwareBadDeviceError;
    if (id == sink && unit) {
        UInt32 running = 0, size = sizeof running;
        if (!AudioUnitGetProperty(unit, kAudioOutputUnitProperty_IsRunning, kAudioUnitScope_Global,
                                  0, &running, &size) &&
            running)
            return setDefault(source);
    }
    AudioUnit next = NULL;
    OSStatus err = createOutput(id, play, &next);
    if (err)
        return err;

    if (!io) {
        AudioDeviceIOProcID input = NULL;
        err = AudioDeviceCreateIOProcID(source, capture, NULL, &input);
        if (!err)
            err = AudioDeviceStart(source, input);
        if (err) {
            if (input)
                AudioDeviceDestroyIOProcID(source, input);
            AudioComponentInstanceDispose(next);
            return err;
        }
        io = input;
    }

    if (unit && (err = AudioOutputUnitStop(unit))) {
        if (physicalOutput(sink)) {
            AudioComponentInstanceDispose(next);
            return err;
        }
        AudioComponentInstanceDispose(unit);
        unit = NULL;
        sink = 0;
    }
    detachVolume();
    attachVolume(id);
    resetQueue();
    err = AudioOutputUnitStart(next);
    if (!err)
        err = setDefault(source);
    if (err) {
        AudioOutputUnitStop(next);
        AudioComponentInstanceDispose(next);
        detachVolume();
        if (unit)
            attachVolume(sink);
        if (unit && AudioOutputUnitStart(unit)) {
            AudioComponentInstanceDispose(unit);
            unit = NULL;
            sink = 0;
        }
        return err;
    }
    if (unit)
        AudioComponentInstanceDispose(unit);
    unit = next;
    sink = id;
    return 0;
}

int connectEQ(void) {
    if (refreshOutputs() < 0 || !source)
        return 2;
    eq.now = target = design((int[5]){0}, -6);
    if (READ(kAudioObjectSystemObject, route.mSelector, original))
        original = 0;
    if (!physicalOutput(original))
        return 0;
    OSStatus err = selectOutput(original);
    if (err)
        disconnectEQ();
    return err;
}

void disconnectEQ(void) {
    AudioDeviceID id = 0;
    UInt32 alive = 0;
    bool available = original && original != source &&
                     !READ(original, kAudioDevicePropertyDeviceIsAlive, alive) && alive;
    AudioDeviceID restore = available ? original : sink;
    if (source && !READ(kAudioObjectSystemObject, route.mSelector, id) && id == source && restore &&
        (restore == original || physicalOutput(restore)))
        setDefault(restore);
    if (unit) {
        AudioOutputUnitStop(unit);
        AudioComponentInstanceDispose(unit);
        unit = NULL;
    }
    if (io) {
        AudioDeviceStop(source, io);
        AudioDeviceDestroyIOProcID(source, io);
        io = NULL;
    }
    detachVolume();
    free(outputs);
    outputs = NULL;
    outputCount = 0;
    sink = 0;
}

int volumePercent(void) {
    syncLevel();
    Float32 level = 0;
    UInt32 mute = 0;
    if (readProp(source, kAudioDevicePropertyVolumeScalar, OUTPUT_SCOPE, &level, sizeof level))
        return -1;
    readProp(source, kAudioDevicePropertyMute, OUTPUT_SCOPE, &mute, sizeof mute);
    return mute ? 0 : (int)lroundf(level * 100);
}

int changeVolume(int percent) {
    OutputLevel level = {fminf(1, fmaxf(0, percent / 100.f)), 0};
    OSStatus err = putLevel(source, level);
    if (!err)
        syncLevel();
    return err;
}
