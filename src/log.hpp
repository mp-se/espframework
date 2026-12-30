/*
  Copyright (c) 2021-2026 Magnus
  https://github.com/mp-se/espframework

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <https://www.gnu.org/licenses/>.
*/
#ifndef SRC_LOG_HPP_
#define SRC_LOG_HPP_

#include <ArduinoLog.hpp>
#include <espframework.hpp>

#define ERR_FILENAME "/error.log"
#define ERR_FILENAME2 "/error2.log"
#define ERR_FILEMAXSIZE 2048

class SerialDebug {
 private:
  uint32_t _serialSpeed;

 public:
  explicit SerialDebug(const uint32_t serialSpeed = 115200L,
                       bool autoBegin = true, uint8_t tx = -1, uint8_t rx = -1);

  void setup(const uint32_t serialSpeed = 115200L, uint8_t tx = -1,
             uint8_t rx = -1);
  void begin(Print* p);
  uint32_t getSerialSpeed() { return _serialSpeed; }
  static Logging* getLog() { return &Log; }
};

void printTimestamp(Print* _logOutput, int _logLevel);
void printNewline(Print* _logOutput);

void writeErrorLog(const char* format, ...);       // 80 char buffer
void writeErrorLogLarge(const char* format, ...);  // 400 char buffer
void dumpErrorLog1();
void dumpErrorLog2();

// Returns the output to use for the log. Same as p, except for the USB port in
// the chip (C3, S3): that output is skipped while no program reads the port.
Print* getLogOutput(Print* p);

#if defined(ESPFWK_USE_SERIAL_PINS) && !defined(ESP8266)
#define EspSerial Serial1
#else
#define EspSerial Serial
#endif

#endif  // SRC_LOG_HPP_

// EOF
