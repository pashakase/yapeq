#pragma once
#include <CoreAudio/CoreAudio.h>
#include <stdatomic.h>
#include <string.h>
#include <math.h>

#define WAVEEQ_DEVICE_UID CFSTR("org.waveeq.audio.stereo")
#define WAVEEQ_MODEL_UID CFSTR("org.waveeq.audio.model.v3")
enum { RATE = 48000 };
static const AudioStreamBasicDescription pcm = {
    RATE, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked, 8, 1, 8, 2, 32, 0};
