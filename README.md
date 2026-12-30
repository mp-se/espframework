![release](https://img.shields.io/github/v/release/mp-se/espframework?label=latest%20release)
![issues](https://img.shields.io/github/issues/mp-se/espframework)
![pr](https://img.shields.io/github/issues-pr/mp-se/espframework)

# ESP framework

This is a framework that I use in my own ESP projects as a base. It contains a lot of basic features that are needed. It has been tested with the following targets: ESP8266, ESP32, ESP32S2, ESP32C3, ESP32S3, ESP32 PRO, ESP32S3 PRO

- [ESP framework](#esp-framework)
  - [Features](#features)
- [Code samples](#code-samples)
  - [class BaseConfig](#class-baseconfig)
  - [class SerialDebug](#class-serialdebug)
  - [class SerialWebSocket](#class-serialwebsocket)
  - [class WifiConnection](#class-wificonnection)
  - [class OtaUpdate](#class-otaupdate)
  - [class BaseWebServer](#class-basewebserver)
  - [class BaseWebServer2](#class-basewebserver2)
  - [class TemplatingEngine](#class-templatingengine)
  - [class BasePush](#class-basepush)
  - [class PerfLogging](#class-perflogging)
  - [class LoopTimer](#class-looptimer)
  - [class JsonFS](#class-jsonfs)
  - [class Uptime](#class-uptime)
  - [Misc helper methods](#misc-helper-methods)
- [Credits](#credits)

## Changes from 1.1 to 1.2

- Added support for Arduino 3.x
- Added alternative http server, PsychicHttp that supports SSL (but not ESP8266), default is still AsyncWebServer
- Enabled SSL support in PsychicHttp
- Added repeat block in TemplatingEngine, to create a document with a list

## Changes from 1.0 to 1.1

- Switched to AsynTCP from esphome 
- Switched to AsyncWebServer from mathieucarbou
- Switched to ArduinoJSON v7
- Included ArduinoLog and Incbin projects into the codebase since they are not really mainted anymore.
- Added feature to save wifi settings to Preferences API on ESP32 to make it easier to switch between project during development.
- Added support for ImprovWiFi that allows for wifi setup after flashing with web-flasher

## Supported targets

- ESP8266
- ESP32
- ESP32S2
- ESP32C3
- ESP32S3

## Compiler defines

The following defines configures the framework for the target platform

- ESP8266 
- ESP32
- ESP32C3
- ESP32S2
- ESP32S3

On ESP32 the following can be used to set the max size for firmware updates.

- MAX_SKETCH_SPACE default value is 0x1c0000 (1.8Mb)

- CFG_APPNAME name of the application
- CFG_APPVER version of the application in format major.minor.patch, i.e 1.2.3
- CFG_GITREV github revision to identify build
- LOG_LEVEL log level SILENT=0, FATAL=1, ERROR=2, WARNING=3, INFO=4, TRACE=5, VERBOSE=6

when using asyncwebserver its also recommended to add

- CONFIG_ASYNC_TCP_RUNNING_CORE=1

## Feature flags

- ESPFWK_DISABLE_OTA, Reduction 38kb on ESP32s3
- ESPFWK_DISABLE_MQTT, Reduction 1kb on ESP32s3
- ESPFWK_DISABLE_LED, Can be used to disable led functionallity if the PIN is used for other purposes
- ESPFWK_ENABLE_RGB_LED, can be used to force the use of RGB led (Required for some C3 boards which use a different API)
- ESPFWK_USE_SERIAL_PINS, Use the RX/TX Pins for serial output
- ESPFWK_REDUCE_WIFI_POWER, Reduce WIFI power (Some c3 boards might need this to work properly)
- ESPFWK_DISABLE_LOG_TIMESTAMP, Dont print timestamp if NTP is synced
- ESPFWK_PSYCHIC_HTTP, use alternative webserver with SSL support (does not work on ESP8266)
- ESPFWK_PSYCHIC_SSL, use SSL if cert and key is in filesystem (does not work on ESP8266)
- ESPFWK_SETUP_HTTPS, requires ESPFWK_PSYCHIC_SSL. When https is active the device must have an admin password and the setup mode uses https, see below
- ESPFWK_DISABLE_WEBSERVER, exclude webserver from build
- ESPFWK_DISABLE_WIFI, exclude wifi classes from build

Note! When using TX/RX pins for serial output then ARDUINO_USB_CDC_ON_BOOT=0 must be disabled for this to work. On some boards 
this is set by default and others it needs to be defined. This applies to boards with an USBC port.

## Build time overrides

These set a value instead of enabling a feature. The default is used if the flag is not defined.

- ESPFWK_OTA_VERSION_FILE, name of the file on the OTA server with the latest version (default "version.json"), e.g. `-D ESPFWK_OTA_VERSION_FILE=\"version32c3.json\"`
- ESPFWK_WIFI_PORTAL_TIMEOUT, default time in seconds that the wifi portal is active (default 240), e.g. `-D ESPFWK_WIFI_PORTAL_TIMEOUT=600`

## Create own SSL cert and key

openssl req -x509 -newkey rsa:4096 -nodes -keyout server.key -out server.crt -sha256 -days 1000

## Dependant Libraries

  The framework is dependant on other projects which are listed here. These needs to be included into your project for a successful compilation. If Arduino 3.0 is used then that is supported from v1.2.0 (Branch 1.2)

  PlatformIO:
  - platform = espressif8266 @ 4.2.1
  - platform32 = espressif32 @ 6.10.0
  - platform32 = https://github.com/pioarduino/platform-espressif32#53.03.13

  ALL
  - https://github.com/bblanchon/ArduinoJson##v7.3.0
  - https://github.com/256dpi/arduino-mqtt#v2.5.2

  ALL (AsyncWebServer)
  - https://github.com/ESP32Async/ESPAsyncWebServer#v3.7.3

  ALL (Psychic WebServer)
  - https://github.com/hoeken/PsychicHttp#1.2.1

  ESP8266
  - https://github.com/esphome/ESPAsyncTCP#v2.0.0

  ESP32 (AsyncWebServer)
  - https://github.com/ESP32Async/AsyncTCP#v3.3.7

## Features

1. **WIFI Connection**
  
  WIFI connection handler including a wifi configuration manager. You can configure up to two WIFI networks and the device will switch between them if there are connection errors. This also include a 
  double reset detector  for entering the WIFI setup mode.

2. **OTA functionallity**

  Checks for a newer software version on the provided URL. If found it will perform an update during the boot sequence.

3. **Web Server (Sync and Async)**

  Basic web server functionallity using async versions. This also limits how much time you can spend in an API. If you have longer running tasks these should be called from the loop() and not in the async server request code.

  All web pages will be embedded into the binary so they will not consume any space on the file system and it also ensure that the right files are included.

  This version is targeted at using VueJS as the UI base and is predefined to deliver the following files:
  * index.html
  * app.js.gz
  * app.css.gz
  * favicon.ico.gz

  See the example project https://mp-se/espframework-ui.

3. **Configuration**

  Extensible configuration class that persists data on the file system on the device. 
    
  [How to work with JsonDocuments](https://github.com/bblanchon/ArduinoJson)

4. **Logging**

  For logging I use this logging library which is not included in the source code since its no longer maintained by the author. 
    
  [Used logging library](https://github.com/thijse/Arduino-Log)

5. **Templating**
   
  Use a template string and transform that using data labels. Perfect for creating payloads for pushing data to external services.

6. **Push**

  Pushing data to external endpoints using either; HTTP GET, HTTP POST, INFLUXDB v2 or MQTT. Supports SSL.

7. **Performance profiling**

  Profile code segments and push result to an influx database for later analysis.

8. **Utils**

  Conversion functions between volumes, weight and temperature.

# Code samples
There is an example application with all included files for platformio. So this section will highlight the main parts for using the framework. It consists of 3 parts:
* src - Source and Header files for the classes
* platformio.ini - Build file for platformio in VSCODE

## class BaseConfig
This is a base class of the framework that stores all configuration parameters. It has a few parameters implemented but you need to extend this to store your own custom paramters. It handles read / write and parsing of the pre-defined parameters.

You can create your own class that extends this one. This way you can add your own parameters and still use the basic functionallity. You can implement the get/set methods for your own parameters and create / parse the corresponding variables. See the example classes for more information.

[How to work with JsonDocuments](https://github.com/bblanchon/ArduinoJson)

```cpp
class DemoConfig : public BaseConfig {
 private:
  // Add your own variables here
  String _param;

 public:
  DemoConfig(String baseMDNS, String fileName);

  void createJson(JsonObject& doc);
  void parseJson(JsonObject& doc);

  // Add your get set methods
  void setParam(String& p);
  String getParam();
};
```

This is an basic implementation, you need to call the relevant methods in the base class in order to extract the basic configuration settings that you want to use.
```cpp
DemoConfig::DemoConfig(String baseMDNS, String fileName)
    : BaseConfig(baseMDNS, fileName) {}

void DemoConfig::createJson(JsonObject& doc) {
  // Call base class functions
  createJsonBase(doc);
  createJsonWifi(doc);
  createJsonOta(doc);
  createJsonPush(doc);

  // Handle project specific config
}

void DemoConfig::parseJson(JsonObject& doc) {
  // Call base class functions
  parseJsonBase(doc);
  parseJsonWifi(doc);
  parseJsonOta(doc);
  parseJsonPush(doc);

  // Handle project specific config
}
```

Create a global instance of you configuration class, the parameters are the mdns name and path to where the configuration is stored.
```cpp
DemoConfig myConfig("mdnsbase", "/esplib.cfg");
```

There are two init methods that needs to be called to initialize the configuration properly.
```cpp
void setup() {
  myConfig.checkFileSystem(); // Check and format filesystem if needed
  myConfig.loadFile(); // Load from disk
}
```

## class SerialDebug
This is a wrapper that handles the initialization of the log output. Default is using the serial port but it can also be configured to use TX/RX pins on the chip so you can read the serial log if the device is running on battery power (you need a RS232 -> USB cable for this to work). 


You can set the default log level in the platformio configuration file.
```cpp
-D LOG_LEVEL=5
```

This define will redirect the serial console to the TX/RX pins of the device. Useful when debugging a device on battery power.
```cpp
-D USE_SERIAL_PINS
```

If you want to use the websocket serial this needs to be configured once webserver is started and this is shown as a seprate example.
```cpp
SerialDebug mySerial(115200L); // Serial speed as param
```

Logging examples with support for printf() parameters. 

See: https://github.com/thijse/Arduino-Log for more examples on logging.
```cpp
Log.warning(F("Log entry %d" CR), _integer);
Log.error(F("Log entry %d" CR), _integer);
Log.notice(F("Log entry %d" CR), _integer);
```

## class SerialWebSocket
Creating a global instance for serial websocket listener
```cpp
SerialWebSocket mySerialWebSocket;
```

To connect the serial websocket you need to get the webserver pointer from the async webhandler. The second param allows you to specify a secondary port that data is also written to, for example sending data to the serial port as well as the WebSocket.
```cpp
// This example will stream the serial console both to hardware serial and the 
// websocket (NULL will disable that port). 
void setup() {
  mySerialWebSocket.begin(myAsyncWebHandler.getWebServer(), &Serial);
  mySerial.begin(&mySerialWebSocket); // Reinitialzie the logging class with web socket as the primary output.
}

void loop() {
  mySerialWebSocket.loop(); // Will run the cleanup tasks such as removing closed client.
}

```

## class WifiConnection
For WIFI access create a global variable of the wifi class.
```cpp
// It requires a couple of paramaters. Reference to your configuration class, access 
// point (ssid + password), hostname/mdns. The last two can be used to hardcode wifi 
// ssid and password if you dont wan't to use the wifi manager. Empty string will disable 
// that function 

WifiConnection myWifi(&myConfig, "espSSID", "password", "esplib", "", "");
```

The following code will initialize the wifi setup but also check the double reset feature. 
```cpp
void setup() {
  myWifi.init();
  if (!myWifi.hasConfig() || myWifi.isDoubleResetDetected()) {
    myDemoWebServer.setWifiSetup(true); // Force the webserver to run in wifi mgmt mode
    myWifi.startAP(); // Start the wifi manager
  }

  myWifi.connect(); // Perform the connection
  myWifi.timeSync(); // Do an NTP sync (not required)
}

void loop() {
  myWifi.loop(); // Will run the background tasks
}
```

## class OtaUpdate
The is how you enable the OTA feature. Create a global instance.
```cpp
// Params is your configuration class and the current version string in format major.minor.patcj

OtaUpdate myOta(&myConfig, "0.0.0");
```

This will check if the wifi is connected and if a newer version exist
```cpp
void setup() {
  if (!myWifi.isConnected() || myOta.checkFirmwareVersion()) {
    myOta.updateFirmware(); // Perform OTA
  }
}
```

## class BaseWebServer
To create a webserver using the AsyncWebServer base you need to create your own class that inherits from the base class.

```cpp
class DemoWebServer : public BaseWebServer {
 private:
  DemoPush *_push;

  // Method to return a html page stored in memory
  void webReturnTestHtm(AsyncWebServerRequest *request) {
    request->send(200, "text/html", (const uint8_t *)testHtmStart,
                    strlen(reinterpret_cast<const char *>(&testHtmStart[0])));
  }

  void setupWebHandlers();

  // Method to handle incoming request for a defined endpoint
  void webHandleStatus(AsyncWebServerRequest *request);

 public:
  explicit DemoBaseWebServer(WebConfig *config, DemoPush *push);
};
```

```cpp
DemoBaseWebServer::DemoBaseWebServer(WebConfig *config, DemoPush *push)
    : BaseWebServer(config) {
  _push = push;
}

void DemoBaseWebServer::setupWebHandlers() {
  BaseWebServer::setupWebHandlers();

  // Add bindings for various endpoints
  _server->on("/api/status", HTTP_GET, std::bind(&DemoBaseWebServer::webHandleStatus, 
      this, std::placeholders::_1));
}
```

Create a global instance of your class
```cpp
DemoBaseWebServer myWebServer(&myConfig, &myPush);
```

Initialize and run the webserver.
```cpp
void setup() {
  if (myWifi.isConnected()) {
    myBaseWebServer.setuWebServer();
  }
}

void loop() {
  myBaseWebServer.loop();
}
```

## class BaseWebServer2
To create a webserver using the PsychicWebServer (ESP32 Only) you need to create your own class that inherits from the base class. 

### ESPFWK_SETUP_HTTPS
With this flag the web server enforces that https is never used without an admin password, and that the password is
never sent over http. It only has an effect when https is active (certificate and key found, not skipped with `skipSSL`).

- While `getAdminPass()` is empty the device is "unclaimed". `isAuthenticated()` and `/api/auth` refuse everything with
  `403 {"claimed":false}`, only `/api/admin/password` and the calls that never needed a login (`/api/ping`, the ones your
  class leaves open) are accepted.
- `POST /api/admin/password` with `{"password":"..."}` sets the password (8 to 64 characters, `ESPFWK_ADMIN_PASS_MIN_LENGTH`
  changes the minimum). It is only accepted over https. Without a password it needs no login (the first one to set it owns the
  device), with a password the caller must be logged in. The password is stored through `parseJson()` with the key `admin_pass`
  and `saveFile()`, and all login tokens are invalidated.
- `/api/ping` returns `"claimed"` so that the UI knows when to ask for a new password.
- The redirect of the captive portal in the wifi setup mode goes to `https://192.168.4.1` instead of http.
- Your own `createJson()` is also used for the config file, so remove `admin_pass` from the response of an api call that
  returns the configuration (`obj.remove(PARAM_ADMIN_PASS)`), the password can be set but should not be read back.

The wifi setup (access point) mode still does not ask for a login when the device is claimed, the user must be close to the
device and the mode is time limited.

```cpp
class DemoWebServer : public BaseWebServer {
 private:
  DemoPush *_push;

  // Method to return a html page stored in memory
  esp_err_t webReturnTestHtm(PsychicRequest *request) {
    PsychicResponse response(request);

    response.setContentType("text/html");
    response.setCode(200);
    response.setContent(reinterpret_cast<const uint8_t *>(indexHtmlStart),
                        reinterpret_cast<size_t>(&indexHtmlEnd[0]) -
                            reinterpret_cast<size_t>(&indexHtmlStart[0]));
    response.send();
    return ESP_OK;
  }

  void setupWebHandlers();

  // Method to handle incoming request for a defined endpoint
  esp_err_t webHandleStatus(PsychicRequest *request);

 public:
  explicit DemoBaseWebServer(WebConfig *config, DemoPush *push);
};
```

```cpp
DemoBaseWebServer::DemoBaseWebServer(WebConfig *config, DemoPush *push)
    : BaseWebServer(config) {
  _push = push;
}

void DemoBaseWebServer::setupWebHandlers() {
  BaseWebServer::setupWebHandlers();

  // Add bindings for various endpoints
  _server->on(
      "/api/status", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webHandleStatus,
                                            this, std::placeholders::_1));
}
```

Create a global instance of your class
```cpp
DemoBaseWebServer myWebServer(&myConfig, &myPush);
```

Initialize and run the webserver.
```cpp
void setup() {
  if (myWifi.isConnected()) {
    myBaseWebServer.setuWebServer();
  }
}
```

## class TemplatingEngine
This can be used to transform a template into a document with valid details, for instance sending data to an external service. It bascially an advanced string replace function that is optimized for low memory consumption.
```cpp
TemplatingEngine engine;
const char *template = "{ 'name': '${mdns}' }";

engine.setVal("${mdns}", myConfig.getMDNS());
const char *out = engine.create(template);
```

A part of the template can be written several times with different values, for instance to send a list. The text between `${separator}` and `${end}` is only written between the items and can be left out. The names `${repeat}`, `${separator}` and `${end}` are reserved for this. `create()` writes the block once.
```cpp
engine.setVal("${temp}", 20);
engine.begin("{ 'temps': [${repeat}${temp}${separator},${end}] }"); // First item

engine.setVal("${temp}", 21);
engine.addRepeat(8000); // Next item, false if the document would be longer than 8000 characters

const char *out = engine.end(); // { 'temps': [20,21] }
```

## class BasePush
This can be used to send data to an external endpoint. The configurtion parameters are stored in the configuration class and is fetched from there.
```cpp
BasePush push(&myConfig);

push.sendHttpPost("Payload"); // Send to configured http post
push.sendHttpGet("Payload");  // Send to configured http get
push.sendInfluxDb2("Payload"); // Send to configured influxdb2
push.sendMqtt("Topic:payload|Topic2:payload2|"); // Send to mqtt, can contain multiple topics and payloads. 
```

## class LoopTimer
Used to trigger an action when timer has expired.
```cpp
LoopTimer intLoop(3000); // Time in ms = 3 seconds

void loop() {
  if(intLoop.hasExipred()) {
    Log.notice(F("Loop: loop timer expired %d." CR), intLoop.getLoopCounter()); // How many times has it been triggered
    intLoop.reset(); // Reset the timer 
  }
}
```

## class JsonFS
Helper class to load / save a json document.
```cpp
JsonDocument doc;
String file = "/myfile.json";

JsonFileSystemHelper json(file);
json.saveFile(doc);
```

## class Uptime
Helper class to load / save a json document.
```cpp
myUptime.calculate();
Log.notice(F("Loop: Uptime %d days, %d hours, %d minutes, %d seconds." CR),
            myUptime.getDays(), myUptime.getHours(), myUptime.getMinutes(),
            myUptime.getSeconds());
```

## class PerfLogging
Used to collect profiling data and send that to an influx database.

In order to enable this feature you need to create a number of defines in the plataformio.ini file for the target. This also includes the parameters needed for the influxdb interaction. Influxdb v2 is assumed.

```cpp
-D PERF_ENABLE // Will activate the code for this featurs
-D PERF_INFLUX_TARGET=\""\""
-D PERF_INFLUX_BUCKET=\""\""
-D PERF_INFLUX_ORG=\""\""
-D PERF_INFLUX_TOKEN=\""\""
```

Creating an instance of the class.
```cpp
PerfLogging perf;
perf.getInstance().setBaseConfig(&myConfig);
```

Using the macros for collecting data
```cpp
PERF_BEGIN(id); // Start measuring with the defined ID (ID needs to be unique)
PERF_END(id); // Stop measuring with the defined ID
PERF_CLEAR(); // Remove all data
PERF_PUSH(); // Send data to server
```

```cpp
PERF_BEGIN("read-temp"); 
  // Do some stuff here that you want to measure. 
PERF_END("read-temp"); 

PERF_PUSH(); // Push the data once you have collected enough, or you want to start a new loop
```

## Misc helper methods
Format conversion methods
```cpp
float convertCtoF(float c);
float convertFtoC(float f);
float convertKGtoLBS(float kg);
float convertLBStoKG(float lbs);
float convertCLtoUSOZ(float cl);
float convertCLtoUKOZ(float cl);
float convertUSOZtoCL(float usoz);
float convertUKOZtoCL(float ukoz);
```

Create strings with correct number of decimals
```cpp
float reduceFloatPrecision(float f, int dec);
char* convertFloatToString(float f, char* buffer, int dec);
```

Other helper methods
```cpp
void tcp_cleanup(); // Do cleanup on lingering tcp connections that can cause crash on esp8266
void deepSleep(int t); // Sleep for t seconds.
void printHeap(String prefix); // Print out current heap information to logger
void ledOn(LedColor l = LedColor::WHITE); // Set the builtin led, supports RGB leds on C3/S3 boards
void ledOff();
```
