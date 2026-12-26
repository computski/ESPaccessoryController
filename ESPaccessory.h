// ESPaccessory.h

#ifndef _ESPACCESSORY_h
#define _ESPACCESSORY_h

#if defined(ARDUINO) && ARDUINO >= 100
	#include "arduino.h"
#else
	#include "WProgram.h"
#endif

#include <string>  //required for std::string
#include <ESP8266WiFi.h>
#include <ESPAsyncTCP.h>
#include <EEPROM.h>
#include <vector>
#include "LocoNetAccessoryProcessor.h"


namespace nsESPaccessory {
	#define ASPECT_PARAMETER_SIZE	8	//# of parameters in each MAS parameter array
	#define MAS_EMPTY_VAL 255			//char which denotes a MAS parameter is not-set

	//this comment line is required to stop the compiler throwing warnings in the cpp file whereever VIRTUALSERVO is used :-)
	
	enum DEVICE_TYPES : uint8_t {
		DEVICE_SERVO,
		DEVICE_ASPECT,
		DEVICE_MAS,
		DEVICE_SENSOR,
		DEVICE_SENSOR_WPU,
		DEVICE_I2C
	};

	enum SERVOSTATE : uint8_t {
		SERVO_NEUTRAL,
		SERVO_TO_THROWN,
		SERVO_THROWN,
		SERVO_TO_CLOSED,
		SERVO_CLOSED,
		SERVO_BOOT,
		ASPECT_THROWN,
		ASPECT_CLOSED,
		ASPECT_MULTIPLE,
		SENSOR_HIGH,
		SENSOR_LOW,
		HEARTBEAT_LOW,
		HEARTBEAT_HIGH
	};
	
	struct VIRTUALSERVO {
		//uint8_t bank;  //deleted
		uint8_t pin;
		uint16_t address;
		uint8_t swing;
		bool invert;
		bool continuous;
		bool power;
		bool ignorePowerParameter;
		DEVICE_TYPES deviceType;
		SERVOSTATE state;
		uint8_t position;  //0-180 degrees
		int8_t rate;  //+ve values speed up movement, -ve slow it down
		int8_t timeDelay;  //working register, loaded negative and counts up to zero
		uint8_t aspectParameters[ASPECT_PARAMETER_SIZE * 4];
		uint8_t MASstate;  //Multiple Aspect Signal commanded state
	};


	struct AppConfig {
		int maxUsers=99;
		bool debugMode=false;
	};

	// Declared and initialized in the header safely:
	//inline AppConfig globalConfig{ 100, true };
	inline AppConfig globalConfig;

	
	struct CONTROLLER
	{
		long softwareVersion = 20261212;  //yyyymmdd captured as an integer
		char AP_SSID[21] = "ACC_ESP";   //local SSID when operating as a stand alone LocoNet server
		char AP_pwd[21] = "";
		char AP_IP[17] = "192.168.6.2\0";   //local IP when acting as stand alone LocoNet server
		char STA_SSID[21] = "YOUR_SSID\0";  //SSID when running as a station on an external WiFi network
		char STA_pwd[21] = "1122112211\0";//pwd for station
		char tcpIP[17] = "192.168.1.121\0";   //when acting as a client, target IP to connect to
		uint16_t tcpPort = 1234;       //when acting as a client or server, the tcp port
		char Mode = 'J';  //C client manual config | J JMRI client autodiscover | D dcc-esp autodiscover| S server | L as standalone wifi server
		bool hasI2Cmodules = false; //denotes I2C modules are present
		uint16_t PCAservoMin = 150;
		uint16_t PCAservoMax = 600;
		char MDNS[17] = "ACC_ESP\0";  //mDNS name
		bool isDirty = false;  //will be true if EEPROM needs to be written
	};

	//if Mode!=C then Discovery is forced to M

	//make this available as a global
inline	CONTROLLER bootController;
inline VIRTUALSERVO virtualservoCollection[10];		 //ESP8266 bank
inline VIRTUALSERVO virtualservoCollectionBank1[8];  //PCF8574A bank
inline VIRTUALSERVO virtualservoCollectionBank2[8];  //PCF8574A bank
inline VIRTUALSERVO virtualservoCollectionBank3[16]; //PCA9685 bank
inline VIRTUALSERVO virtualservoCollectionBank4[16]; //PCA9685 bank

	void ESPaccessoryLoop();
	void ESPaccessorySetup();
	bool queueMessage(std::string s);
	bool getVerbose(void);
	bool isLoconetHost(void);
	void eePutSettings(void);

	void commandTurnout(int16_t addr, bool thrown);
	void commandMAS(int16_t addr, uint8_t state);
	int8_t getSensorState(int16_t addr);
	void dumpX(std::string& s);
	void replaceAll(std::string& src, const std::string& from, const std::string& to);
	void setVirtualServoDefaults(void);
	void bootVirtualServo(void);
	bool tcpConnected();
	std::string bankActive(uint8_t bank);
}

#endif

