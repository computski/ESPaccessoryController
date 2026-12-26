
/*
	Name:       ESPaccessoryController
	Created:	2026-12-15
	Author:     J.Ossowski
	Hardware:	NodeMCU EXP8266

	This project implements a LocoNet over TCP accessory controller.  It is intended to be used with JMRI Panel Pro.

	There are three configuration options, set with the M command;

	1.LocoNet HOST on home Wifi set
	2.LocoNet CLIENT on home Wifi
	3.Stand alone LocoNet HOST 
	
	1 & 2 will connect to the home Wifi, same with JMRI Decoder Pro.  With 1, this device acts as a LocoNet host and JMRI will connect to 
	this device's IP and port.  With 2, this device acts as a client, connecting to another LocoNet host such as my ESP_DCC with railcom DCC controller project.  
	JMRI also needs to connect to that same LocoNet host.

	With 3, you do not need a home Wifi network.  The JMRI laptop will connect to this device (which acts as a hotspot) and this device will run as a LocoNet host 
	on its own IP and port.


	ESP01 this code will run on an ESP01 with 1MB flash.  In vMicro set the flash size as 1MB (fS:144kb) and remember to select LittleFS as the filesystem.
	This allows a super cheap build option but requires I2C expansion modules.  Could add it to the PCB layout with a blank pad layout for an AMS1117-3.3 regulator.

*/






#include <ArduinoJson.h>
#include <ArduinoJson.hpp>  //apparently ver 7.4.3
#include "ESPservo.h"
#include "ESPaccessory.h"
#include "ACCweb.h"

/*Because the Arduino IDE is rather basic and requires an .INO file, this creates issues because
modules cannot see functions declared in that .ino file. For this reason, the .INO is used as a shell
and all the code is moved into modules with their own cpp and hpp headers*/


using namespace nsESPaccessory;
using namespace nsACCweb;

void setup() {
	//set system frequency from the IDE
	//system_update_cpu_freq(160);  //this will double the clock speed from 80MHz
	ESPservoInit();
	ESPaccessorySetup();
	startWebServices();
}

void loop() {
	ESPaccessoryLoop();
	loopWebServices();
	
}

