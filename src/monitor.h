#pragma once
#include <stdint.h>
int connectEQ(void);
void disconnectEQ(void);
int updateEQ(const int32_t *values);
unsigned pull(float *buffer, unsigned frames);
int refreshOutputs(void);
uint32_t outputID(unsigned index);
const char *outputName(uint32_t id);
uint32_t currentOutput(void);
int selectOutput(uint32_t id);
int volumePercent(void);
int changeVolume(int percent);
