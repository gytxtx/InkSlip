#pragma once

#include <cstdint>
#include "boards/board_select.h"

namespace runtime { struct BoardInfo; }

namespace platform {

void earlyInit();
void initSerial(uint32_t baud, bool txOnly);
uint32_t millisNow();
void delayMs(uint32_t ms);
void yieldCpu();
void setCpuLowPower(bool lowPower);
void stopNetwork();
void deepSleepForever();
void reboot();
uint8_t resetReasonCode();

void spiBegin(int8_t sck, int8_t miso, int8_t mosi, int8_t ss);
void spiEnd();
void i2cBegin(int8_t sda, int8_t scl, uint32_t hz);
void i2cSetClock(uint32_t hz);
void i2cEnd();
bool i2cBusReady();

float readBatteryVolts();
uint32_t randomU32();
uint32_t freeHeapBytes();
uint32_t maxFreeBlockBytes();
uint32_t freeStackBytes();
void fillBoardInfo(::runtime::BoardInfo& out);

bool otaSupported();
bool otaBegin(size_t imageBytes);
size_t otaWrite(const uint8_t* data, size_t len);
bool otaEnd();
void otaAbort();

}  // namespace platform
