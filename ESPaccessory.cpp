
/*2026-12-13 bugs
if you change pin0 of bank1 to aspect, the sensors stop working.  why?

*/


/*
* 2026-10-5 status, given that we built a web page interface
* >seems that if unit cannot connect to LocoNet, it retries too rapidly and causes a WDT reset.  We need to slow down the retry rate.
* >its not clear how we enable/disable I2C from web.
* >there is no means to command a pin from web.
* >there is no means to emulate a DCC command from web. BE and BX enable/disables this via serial at present.
* note: if we have a web dropdown to enable/disable I2C, we need a means to show when I2C was auto disabled due to comms failure.
* its really a case of enabled-but-not-working.  We need to show this on the web page. Do this as I2C status=ok|fail|disabled
* thing is i think we just override the bootController.hasPCA9685modules flag to false if we have a comms failure.
* we'd have to check the underlying boot?? object for original value.
* NO: KISS.  if the I2C comms check fails, it overrides the bootController.hasPCA9685modules flag to false.  
* if user then saves some other setting, it will save the hasPCA9685modules flag as false.  
* i.e. it overrides the original user setting, which is ok because there is a hardware problem which user needs to fix.
* Actually i think we need a separate comms check global var denoting I2C is good.
* 
* >the unit does not fall back to local AP mode if it cannot connect to the home wifi.  We need to implement this.  Was not a feature of the relay project.
* 
* 2026-08-08 bug. if you change SSID it fails to connect.  i think its adding unwanted chars...
* its prob capturing a CRLF char on end that we don't want and we also need to skip thro the leading spaces
* 
* 2026-08-10 client and host are opposites.  host needs to respond to SEND and issue RECEIVE (sensor event is also RECEIVE)
* whereas client needs to respond to RECEIVE (e.g. turnout) and issue SEND for sensor events
* 
* 
* 2026-07-27 bugs
* boots, but only bank 0 through to pin 8.
* Does not state the I2C is working.  That's because you need to set BE. by default I2C is disabled
* You need to be able to program pin 9 as a sensor pin and give it a dcc address. also, if it is addr 0 default then it should not send messages
* 
* 
* 
* 2026-06-15 still to fix
* 1. PCA when it boots it stays attached.  needs to follow the attach state. FIXED
* 2. PCA processServo does not have code for aspects  FIXED
* 3. PCA i am not sure MAS is working corretly  FIXED
* 4. d and D can be made one.  d just needs to accept a numeric as the new state rather than t|c|n|T only.  D can be removed.
* 5. x dump of PCA banks is showing nonense for pin0  FIXED
* 
This module handles all communication whether Serial commands or LocoNet messages.  It also programs up the three available banks of servos
bank 0 is the ESP8266 device
bank 1 is an optional PCF 8574A bank on I2C address 0x38
bank 2 is an optional PCF 8574A bank on I2C address 0x39
bank 3 is an optional PCA 9685 bank on I2C address 0x40
bank 4 is an optional PCA 9685 bank on I2C address 0x41

Note: D0 on the ESP cannot be used as a servo control.  It can only support signal aspects and acting as a sensor.

for ESPservo.cpp
1/ calc position/180 giving a percentile of the range.  note that swing is either side of 90
2/ calc max-min pulse lengths, i.e. delta range and multiply by the percentile
3/ and min-length as an offset, and we are done.
the main loop deals in degrees either side of 90.  And the rate determins how quikly we move by one degree.
eg. a 5 degree swing are 5 steps, each will take 

rate is zero by default, so all delay is dealt with via vs.timeDelay.  this ticks up toward zero at 15mS intervals
it is reloaded with what value?  if vs.rate is neg, then this is loaded into vs.timeDelay (i.e. counts of 15mS)
if rate is +ve, then vs.TimeDelay is loaded with zero, because we will instead be increasing the movement value
Qn, what is the default rate value on boot?  It is zero
If we have a 25 degree swing (either side of 90), we step in 1 degree increments.  i.e. 50 steps of 15mS each, is 750mS or 3/4 of a second.


Known issue, if a PCA device is not present, the adafruit library will cause a hang and WDT crash.
For this reason if no I2C devices are found at boot, I2C is disabled
https://www.google.com/search?q=Adafruit+PWM+Servo+Driver+Library+causes+esp8266+crash+if+no+device+present&rlz=1C1CHBF_enAU1138AU1138&oq=Adafruit+PWM+Servo+Driver+Library+causes+esp8266+crash+if+no+device+present&gs_lcrp=EgZjaHJvbWUyBggAEEUYOTIGCAEQIRgKMgcIAhAhGI8CMgcIAxAhGI8CMgcIBBAhGI8C0gEJMTE3NzBqMGo3qAIAsAIA&sourceid=chrome&ie=UTF-8
*/


/*Commands, uppercase set the wifi and TCP server params

S=set network SSID-STA
W=set network SSID-STA pwd
T=set TCP server IP
P=set TCP server port
D=dump param buffer.   DELETED.
R=reboot
M=mode;  //toggles client or server
X=dump WIFI and server params
J=search for JMRI ip:port and report this
K=search for DCC_ESP ip:port and report this
V = verbose

2026-11-15 have removed all turnout/aspect/sensor/MAS programming from serial.  It is now accomplished via the web interface only
the serial commands now



commands from servo
SERVO SET-UP command is: s pin,addr,swing,invert,[continuous] 
pin is 4-12, addr is 1-2048, swing is 5-180 and invert is 0|1 where 1 inverts the direction. 
Optional continuous (default 0) will keep drive active after movement has ceased.

ASPECT SET-UP command is: a pin,addr,invert,[ignorePower] pin is 4-12, addr is 1-204, invert is 0|1
and optional ignorePower (default 1) will ignore DCC power parameter and instead is always powered on.

PIN command is: p pin, c|t|n|T pin is 4-12, c|t|n|T correspond to closed, thrown, neutral, Toggle.
Once a pin is mapped to a DCC address, it will respond to that DCC turnout.

RATE command is: r pin,rate pin is 4-12, rate is -10 to +10 where negative values retard rate of servo rotation. 
Command has no effect on aspects.

DCC EMULATION command is:d addr t|c|T|n, [power] Simulates a DCC command from loconet.
A dcc controller itself can only send t|c, whereas T|n are for our convenience when setting up providing Toggle and neutral. 
Optional power will power/depower a signal aspect

DUMP command is: x, this will dump current settings to serial

VERBOSE command is: v, this will dump loconet messages to serial. reverts to verbose OFF at boot.

*/




/*
NodeMCU hardware SZDOIT board
https://randomnerdtutorials.com/esp8266-pinout-reference-gpios/
D0 GPIO16 (also on-board LED active low)
D1 GPIO5 PWMA
D2 GPIO4 PWMB
D3 GPIO0 dir A (WPU, flash button, boot fails if low)
D4 GPIO2 dir B (WPU, boot fails if low. Also on-module LED, active low)
D5 GPIO14 
D6 GPIO12
D7 GPIO13
D8 GPIO15 (WPD, boot fails if hi)

Assuming you use active pull down sensors, then all pins bar D8 can host a sensor
The A0 analog input could also host a sensor, which we will map to D9.

So BANK0 CAN HAVE 9 io pins, we will map them as 0 through 8 to mirror the nodemcu naming
on the PCA9685 device it will be pins 0-15

CAUTION:
D0 is high at boot. not adviseable to use as a sensor.
D1 and D2 are free to use the WPU option.
D3 and D4 are pulled high with on-board resistors.  used for I2C.
D5-D7 are free to use the WPU option.
D8 is pulled low with on-board resistor.  Sensor_WPU is not	viable.
D9 is actually A0.  Sensor_WPU not viable.




*/

#include "ESPaccessory.h"
#include "ESPservo.h"
#include "ACCweb.h"
#include <stdint.h>
#include <Wire.h>

#include <Adafruit_PWMServoDriver.h>
//https://github.com/adafruit/Adafruit-PWM-Servo-Driver-Library/blob/master/examples/servo/servo.ino

#include <PCF8574.h>
//https://github.com/RobTillaart/PCF8574

const uint8_t NodeMCUmap[9] = {16,5,4,0,2,14,12,13,15};
//5,4 are commonly used for SCL,SDA on I2C
void processDevice(void);


#define TRACE

#ifndef TRACE
#define trace(traceCodeBlock) ;
#else
#define trace(traceCodeBlock) traceCodeBlock
#endif

//Debug testing. Used to measure the execution time within processServo(). This is called every 15mS and must
//comfortably complete execution within this period before the next call. sync pulse is on D8
//disable by renaming nSYNC_PULSE
#define nSYNC_PULSE


using namespace nsESPaccessory;

//version control and capture of some system defaults for new compilations
///note, IP addresses are stored as a string to allow more easy editing in a web window or serial


/*Modes;
* C: connect via wifi to STA SSID and act as a client (i.e. when using with ESP_DCC_controller project)
* S: connect via wifi to STA SSID and act as a loconet host (JMRI panel pro interworks directly with this module)
* L: act as a standalone wifi AP and act as a loconet host (JMRI panel pro interworks directly with this module)
* J: connect via wifi to STA SSID and look for a JMRI server on the network. connect as client.
* D: connect via wifi to STA SSID and look for a DCC_ESP server on the network. connect as client.
*/



//++++++++++++ TCP IP ++++++++++++++++++++++++++++++++++++++++++++
IPAddress TCPserverIP;
AsyncClient* clientX; //points to currently active client
static std::vector<std::string> messages;

enum RELAY {
	S_BOOT_WIFI_STA_LOCONET_HOST,
	S_BOOT_WIFI_STA_LOCONET_CLIENT,
	S_BOOT_WIFI_AP_LOCONET_HOST,
	S_FAULT,
	S_TCP_CONNECTED_AS_CLIENT,
	S_TCP_RECONNECT_AS_CLIENT,
	S_TCP_PENDING_CONNECT_AS_CLIENT
	
};


bool heartbeatLEDstate = true;
bool MASledState = true;

static os_timer_t hearbeatTimer;

static os_timer_t servoTimer;
#define SERVO_TIMEOUT 15  //15ms


static uint8_t deviceState = S_BOOT_WIFI_AP_LOCONET_HOST;



//void payloadTimerCallback(void* pArg);
static os_timer_t payloadTimer;

bool MAScommandSync;

/*servo control.  VIRTUALSERVO is each virtualised device with its params.  Commanded over serial for testing
or DCC in normal operation. VIRTUALSERVO objects support both mechanical servos and LED aspect signals */

Adafruit_PWMServoDriver PCAbank3 = Adafruit_PWMServoDriver(0x40);
Adafruit_PWMServoDriver PCAbank4 = Adafruit_PWMServoDriver(0x41);

PCF8574 PCFbank1(0x38);
PCF8574 PCFbank2(0x39);


uint8_t assertMASoutput(VIRTUALSERVO vs,uint8_t bank);


void payloadTimerCallback(void* pArg)
{
	Serial.println("payloadTimer Event");
	os_timer_disarm(&payloadTimer);

	//more stuff..not using payloadTimer in this project

}


//local function declarations, not visible outside of this module
static void heartbeat(void* arg);
static void handleData(void* arg, AsyncClient* client, void* data, size_t len);
void onConnect(void* arg, AsyncClient* client);
void onDisconnect(void* arg, AsyncClient* client);
void bootTCPclient(void);
void bootTCPserver(void);
void stringIPtoArray(char* s, uint8_t* myIP);
void eeGetSettings(void);
//void eePutSettings(void);
void checkSerial(void);
static void sendEnqueuedMessages();
static void PCAservoWrite(VIRTUALSERVO *vs, uint8_t bank, bool attach);

bool verbose;

bool nsESPaccessory::queueMessage(std::string s) {
	if (s.empty()) return false;
	messages.push_back(s);
	return true;
}


void nsESPaccessory::ESPaccessorySetup() {
	Serial.begin(115200);
	delay(200);
	Serial.setTimeout(500);

	verbose = false;
	eeGetSettings();

	//2026-10-12 new block, we run I2C tests and determine now whether we can boot the PCA modules if present
	//if you use PCA.begin and there is no PCA device, the PCA library will crash the device.

	if (bootController.hasI2Cmodules) {
		// SCL is D4 and SDA is D3.  These are already pulled up on the NodeMCU module.
		//D0 is an RTC pin and does not work with Wire.
		Wire.begin(NodeMCUmap[3], NodeMCUmap[4]);  //sda,scl
		//PCF devices officially top out at 100kHz, but we can run them at 200kHz overclocked. 
		Wire.setClock(200000);

	
		/*I2C device scan*/
		byte error, address;
		int nDevices;

		Serial.println(F("I2C scanning..."));
		nDevices = 0;
		for (address = 1; address < 127; ++address)
		{
			// The i2c_scanner uses the return value of Write.endTransmisstion
			// to confirm an device is at the address
			Wire.beginTransmission(address);
			error = Wire.endTransmission();

			if (error == 0)
			{
				Serial.print("I2C device found at address 0x");
				if (address < 16)
					Serial.print("0");
				Serial.print(address, HEX);
				Serial.println(" !");
				++nDevices;
			}
			else if (error == 4)
			{
				Serial.print(F("Unknown error at address 0x"));
				if (address < 16)
					Serial.print("0");
				Serial.println(address, HEX);
			}
		}

		if (nDevices == 0) {
			Serial.println(F("No I2C devices found\n"));
			//disable any calls to the PCA modules because the PCA library will cause a hang and a WDT crash
			bootController.hasI2Cmodules = false;
		}
		else {
			if (bootController.hasI2Cmodules) {
				//IMPORTANT: Wire must be started before calling pwm.begin, and if no PCA devices are present
				//the PWM libary will cause a WDT timeout
				PCAbank3.begin();
				PCAbank3.setPWMFreq(50);
				delay(10);
				PCAbank4.begin();
				PCAbank4.setPWMFreq(50);
				Serial.println(F("boot PCA modules"));
			}
		}

	}

	bootVirtualServo();



	
	
//used for debug.  Will output a hi pulse on D8 at the start of the 15mS PWM pulse interval and goes low again when all processing
//is finished.  This allows you to confirm that all floating point math and code runs comfortably inside this 15mS timer window
//rename to SYNC_PULSE to enable, nSYNC_PULSE to disable
#ifdef SYNC_PULSE
	pinMode(NodeMCUmap[8], OUTPUT); 
#endif
	
	Serial.println(F("For help use ?"));

	//lambda function to boot as AP.
	auto bootAP = []() {
		WiFi.mode(WIFI_AP);
		//if AP_SSID is >=7 chars use it, else default to ACC_ESP
		if (strlen(bootController.AP_SSID) >= 7) {
			WiFi.setHostname(bootController.AP_SSID);
		}
		else {
			WiFi.setHostname("ACC_ESP");
		}
		//wait for the softAP to start, then set the ip address
		delayMicroseconds(500);
		//IPAddress class requires the address to be provided as 4 octets
		uint8_t apIP[4];
		stringIPtoArray(bootController.AP_IP, apIP);
		IPAddress Ip(apIP[0], apIP[1], apIP[2], apIP[3]);
		IPAddress NMask(255, 255, 255, 0);
		WiFi.softAPConfig(Ip, Ip, NMask);  //static IP, gateway, subnet
		WiFi.softAP(bootController.AP_SSID, bootController.AP_pwd);
		Serial.print(F("AP started "));
		Serial.println(WiFi.softAPIP().toString());
		};


	//lambda function to boot as STA with fallback to AP if it fails to connect to the home wifi.
	//this is a safety feature to allow the user to connect to the AP and fix the wifi settings
	auto bootSTA= [bootAP]() {
		WiFi.mode(WIFI_STA);
		WiFi.setHostname(bootController.STA_SSID);
		Serial.printf("Connecting to Wifi %s", bootController.STA_SSID);
		WiFi.begin(bootController.STA_SSID, bootController.STA_pwd);
		long dotTimer = millis();
		uint8_t timeout = 0;
		while (WiFi.status() != WL_CONNECTED) {
			checkSerial();
			if (millis() - dotTimer >= 500) {
				Serial.print('.');
				dotTimer = millis();
				//2026-11-11 add a timeout after 20 sec, revert to boot as an AP.  This is a safety feature to allow the user to connect to the AP and fix the wifi settings
				if (timeout++ > 40) {  // 40 * 500ms = 20 seconds
					Serial.println(F("\nTimeout connecting to WiFi, reverting to AP mode"));
					//note we need to add bootAP() to the lambda capture list to use it here
					bootAP();
					//override state
					deviceState = S_BOOT_WIFI_AP_LOCONET_HOST;
					bootController.Mode = 'L';
					return;
				}
			}
		}
		//want the ESP to auto reconnect the WiFi if it fails
		WiFi.setAutoReconnect(true);
		Serial.print("Wifi Connected, IP address: ");
		Serial.println(WiFi.localIP().toString());
		};


	//choose boot mode and try to boot as requested.
	switch (bootController.Mode) {
	case 'L':
		//boot as a complete standalone AP running a loconet server
		deviceState = S_BOOT_WIFI_AP_LOCONET_HOST;
		bootAP();
		break;
	case 'S':
		//boot as a loconet server on the building wifi
		deviceState = S_BOOT_WIFI_AP_LOCONET_HOST;
		bootSTA();
		break;
	
	default:
		//this is J|D|C
		//boot as a client on building wifi (or on the DCC-ESP local AP).  aquire TCP/PORT manually 'C' or automatically J|D
		deviceState = S_BOOT_WIFI_STA_LOCONET_CLIENT; 
		//bootSTA handles fallback to booting as AP.
		bootSTA();
		break;
	}


	//confirm how we have booted, and start TCPserver or TCPclient as appropriate.  
	switch (bootController.Mode) {
	case 'L':  //standalone system
	case 'S':   //loconet server on home Wifi
		bootTCPserver();
		break;

	default:    //loconet client on home Wifi
		bootTCPclient();
		break;
	}
		
		


	//https://sub.nanona.fi/esp8266/hello-world.html
	os_timer_setfn(&servoTimer, (os_timer_func_t*)processDevice, NULL);
	os_timer_arm(&servoTimer, SERVO_TIMEOUT, true);
	
}



void nsESPaccessory::ESPaccessoryLoop() {
	
	

	static unsigned long previousMillis;
	static unsigned long interval;
	unsigned long currentMillis = millis();

	//TCP connection state engine and heatbeat indicator state engine
	switch (deviceState) {
	case S_FAULT:
		break;
	case S_TCP_CONNECTED_AS_CLIENT:
		//LED: flash led 0.2 sec on, 5 off
		if (currentMillis - previousMillis >= interval) {
			//digitalWrite(16, ledState);  //led is active low, false=on    DEBUG disable
			interval = heartbeatLEDstate ? 5000 : 200;
			heartbeatLEDstate = !heartbeatLEDstate;
			previousMillis = currentMillis;
		}
		break;

	case S_TCP_RECONNECT_AS_CLIENT:
		bootTCPclient();
		deviceState = S_TCP_PENDING_CONNECT_AS_CLIENT;
		break;

	case S_TCP_PENDING_CONNECT_AS_CLIENT:
		//we kicked off ONE new attempt at a connect
		//LED: 1 sec on/off
		if (currentMillis - previousMillis >= 1000) {
			heartbeatLEDstate = !heartbeatLEDstate;
			previousMillis = currentMillis;

			//NOTE: this technique of only allowing one pending connect at a time seems to work.  The asyncTCP object does have a timeout on it, and will call disconnect
			//after about 60 sec.  At this point we will retry the connection.
			//There is a risk that old instances of the client remain in memory and after about 30 instances are created the ESP will run out of resources and crassh, i.e. 
			//its a memory leak.

		}
		break;

	case S_BOOT_WIFI_AP_LOCONET_HOST:
	case S_BOOT_WIFI_STA_LOCONET_HOST:
	case S_BOOT_WIFI_STA_LOCONET_CLIENT:
		//refactor. if we have a client we must be connected to wifi also
		if (clientX) {
			//LED: yes, we have a client. flash 0.2 then 5 sec
			if (currentMillis - previousMillis >= interval) {
				interval = heartbeatLEDstate ? 5000 : 200;  //active low
				heartbeatLEDstate = !heartbeatLEDstate;
				previousMillis = currentMillis;
			}
		}
		else {
			//no client but is Wifi active?
			if ((deviceState == S_BOOT_WIFI_AP_LOCONET_HOST) || (WiFi.isConnected())) {
				//LED: slow flash 1s
					if (currentMillis - previousMillis >= 1000) {
					heartbeatLEDstate = !heartbeatLEDstate;
					previousMillis = currentMillis;
				}
			}
			else {
				//LED: urgent flash 0.2 duty
				if (currentMillis - previousMillis >= 200) {
					heartbeatLEDstate = !heartbeatLEDstate;
					previousMillis = currentMillis;
				}
			}
		}
		break;

	}


	checkSerial();
	sendEnqueuedMessages();

}// end main loop

#pragma region "...TCP..."

//called every 10 sec from intervalTimer
//it sends a heartbeat message when acting as a TCP client. This is used by the DCC_ESP controller
static void heartbeat(void* arg) {
	if (deviceState != S_TCP_CONNECTED_AS_CLIENT) return;
	AsyncClient* client = reinterpret_cast<AsyncClient*>(arg);
	queueMessage("ACCESP\n\0");
}

//event callback for TCP inbound data whether we are in server or client mode
static void handleData(void* arg, AsyncClient* client, void* data, size_t len) {
	if (verbose) {
		trace(Serial.printf("\n%d bytes from server %s \n", len, client->remoteIP().toString().c_str());)
			Serial.print("IN: ");
		Serial.write((uint8_t*)data, len);  //write the bytes as received
	}

	//uint8_t* ptr = (uint8_t*)data;
	nsLOCONETaccessoryProcessor::handleLocoNet(arg, client, data, len);
}

void onConnect(void* arg, AsyncClient* client) {
	//Serial.printf("\n client has been connected to %s on port %d \n", SERVER_HOST_NAME, TCP_PORT);
	//in client mode, this is us connecting to the host
	//in host mode, this is a new client connecting to us.



	switch (bootController.Mode) {
	case 'L':
	case 'S':
		//we are the host, and the client has a remoteIP
		Serial.printf("\nclient connection from %s\n", client->remoteIP().toString().c_str());;
		clientX = client;
		break;
	default:
		Serial.printf("\nconnected as client to %s on port %d \n", TCPserverIP.toString().c_str(), bootController.tcpPort);
		deviceState = S_TCP_CONNECTED_AS_CLIENT;
		heartbeat(client);
		clientX = client;
		os_timer_arm(&hearbeatTimer, 10000, true); // schedule for reply to server at next 10s
	}

	//notify any open web pages of this change
	nsACCweb::sendHardwareStatus();
}

void onDisconnect(void* arg, AsyncClient* client) {
	Serial.printf("\nclient disconnected\n");
	switch (bootController.Mode) {
	case 'L':
	case 'S':
		//we are the host so no need to nullptr clientX which is our server
		Serial.printf("\nremote client disconnected\n");
		os_timer_disarm(&hearbeatTimer);
		clientX = nullptr;
		break;
	default:
		//clients of all types need to attempt a reconnect
		deviceState = S_TCP_RECONNECT_AS_CLIENT;
		os_timer_disarm(&hearbeatTimer);
		clientX = nullptr;

	}

	//notify any open web pages of this change
	nsACCweb::sendHardwareStatus();
}

void bootTCPclient(void) {
	uint16_t myPort;
	bool useManual = true;
	
	switch (bootController.Mode){
	case 'J':
		useManual = !nsACCweb::discoverJMRI(TCPserverIP, myPort);
		break;
	case 'D':
		useManual = !nsACCweb::discoverDCCESP(TCPserverIP, myPort);
		break;
	}

	if (useManual) {
		//default is the manually configured ip:port
		Serial.println(F("Revert to manual configured TCP server ip:port"));
		uint8_t tempIP[4];
		stringIPtoArray(bootController.tcpIP, tempIP);
		TCPserverIP = IPAddress(tempIP);
		myPort = bootController.tcpPort;
	}
	else {
	//for auto discovered ip:port update bootController so these values display on the web page
	//but do not write them back to eeprom as we don't wish to overwrite the manual settings
		bootController.tcpPort = myPort;
		strncpy(bootController.tcpIP, TCPserverIP.toString().c_str(), sizeof(bootController.tcpIP));
	}


	Serial.printf("Attempt connect to TCP server %s on port %d\n", TCPserverIP.toString().c_str(), bootController.tcpPort);

	AsyncClient* client = new AsyncClient;
	client->onData(&handleData, client);
	client->onConnect(&onConnect, client);

	//client->onError(&onError, client);
	client->onDisconnect(&onDisconnect, client);
	client->connect(TCPserverIP, bootController.tcpPort);

	//does it reconnect automatically? NO.  You need to destroy object by setting a nullptr;
	//onDisconnect, then you can open a new client which will sit and wait for the server to reappear


	os_timer_disarm(&hearbeatTimer);
	os_timer_setfn(&hearbeatTimer, &heartbeat, client);
	//this timer is not triggered yet, see on_timer_arm()
	//make sense as there is no point arming it until we are connected

}



#pragma region "...TCP SERVER..."
static void handleNewClient(void* arg, AsyncClient* client) {
	if (verbose) { Serial.printf("\nnew client ip: %s", client->remoteIP().toString().c_str()); }

	// register events
	client->onData(&handleData, NULL);   //can use the same handle data routine as when we are a client
	clientX = client;  //this should work
	//client->onError(&handleError, NULL);
	//client->onDisconnect(&handleDisconnect, NULL);
	//client->onTimeout(&handleTimeOut, NULL);
}

void bootTCPserver(void) {
	//hold on, what's the wifi IP, so if we connect as 114 then the port below should be the same.
	//how did we do this in the controller? Actually you don't provide an IP, you provide a port.

	AsyncServer* server = new AsyncServer(bootController.tcpPort); // start listening on tcp port
	server->onClient(&handleNewClient, server);
	server->begin();
	Serial.println(F("boot as LOCONET server"));
}
#pragma endregion


void sendEnqueuedMessages() {
	if (messages.size() == 0) return;
	std::string jumboMessage;

	for (auto m : messages) {
		jumboMessage.append(m);
	}

	//2026-04-22 bug fix, if you queue messages but there's no client, the block below will cause a crash
	if (!clientX) {
		messages.clear();
		return;
	}

	if (jumboMessage.size() > 0) {
		char* data = new char[jumboMessage.size() + 1];
		copy(jumboMessage.begin(), jumboMessage.end(), data);
		data[jumboMessage.size()] = '\0';

		if (clientX->space() > sizeof(data) && clientX->canSend()) {
			clientX->add(data, strlen(data));
			clientX->send();

			if (verbose) {//needs to be verbose and capture the serial lines
				Serial.print("OUT: ");
				Serial.write(jumboMessage.c_str());
			}
			messages.clear();
		}
		//we used new to create *data.  delete now else you create a memory leak
		delete data;
	}

}

void stringIPtoArray(char* s, uint8_t* myIP) {
	//IPAddress class requires the address to be provided as 4 octets
	char* p = nullptr;
	char ipBoot[17];
	strcpy(ipBoot, s);

	//strtok modifies its arguement, have to use a copy.
	p = strtok((char*)ipBoot, ",.");
	int i = 0;
	while (p != NULL) {
		myIP[i] = strtol(p, NULL, 10);
		i++;
		if (i == 4) break;
		//more data?
		p = strtok(NULL, ",.");
	}
	return;
}


#pragma endregion

#pragma region "...SERIAL ROUTINES..."

/// <summary>
/// Read incoming serial commands and action
/// 2026-11-15 these a greatly reduced, banks are no longer programmed via serial
/// </summary>
void checkSerial(void) {
	
	if (!Serial.available()) return;
	char SerialBuffer[64];
	Serial.readString().toCharArray(SerialBuffer, 64);

	//need a temporary virtualservo object to parse new values into
//	VIRTUALSERVO vsParse;
	uint8_t i = 0;
	//remove any trailling cr lf characters
	for (i == 0;i < sizeof(SerialBuffer);i++) {
		if (SerialBuffer[i] == '\n') { SerialBuffer[i] = '\0'; }
		if (SerialBuffer[i] == '\r') { SerialBuffer[i] = '\0'; }
	}
	i = 0;

	char* pch;


	//+++ TCP-IP and WIFI COMMANDS +++
	if (SerialBuffer[0] == 'T') {  //set TCPserver IP
			//set server address.  expect next params to be a series of integers
			const char s[2] = ".";
			char* token;
			uint8_t myIP[4];

			/* get the first token */
			token = strtok(SerialBuffer + 1, s);


			/* walk through other tokens */
			while (token != NULL) {
				//printf(" %s\n", token);
				myIP[i++] = strtol(token,NULL,10);
				token = strtok(NULL, s);
			}
			//expect i=4
			if (i != 4) { Serial.println("bad IP address\n"); }
			else
			{//use this IP
				char dump[80];
				//actually i  want to just use the string, if its valid
				//wow, C is a pain in the ass with strings
				//and we want to ensure 
				sprintf(dump, "%d.%d.%d.%d", myIP[0], myIP[1], myIP[2], myIP[3]);

				//save this to bootController and update eeprom
				//need to restart server with it.
				//note, garbage like 192.abc.3.4 will convert to 192.0.3.4 and any ints over 255 will be modulus
				//negative ints will be expressed as inverse e.g. -8 becomes 248
				//still you can see what it has done through the X dump command


				//need a routine to restart the tcp client
				Serial.printf("Server IP set as %s\n", dump);
				Serial.println(F("Now you must REBOOT\n\n"));
				strncpy(bootController.tcpIP, dump, sizeof(bootController.tcpIP));
				bootController.isDirty = true;
				eePutSettings();
			}
	}

	
		if (SerialBuffer[0] == 'P') {
			//set tcp port
			uint16_t port = strtol(SerialBuffer + 1,NULL,10);

			//need a routine to restart the tcp client
			Serial.printf("Server port set as %d\n", port);
			Serial.println(F("Now you must REBOOT\n\n"));
			bootController.tcpPort = port;
			bootController.isDirty = true;
			eePutSettings();
		}

		if (SerialBuffer[0] == 'X') {
			std::string s;
			dumpX(s);
			//replaceAll(s, "\n", "<br/>\n");  //can replace cr with <br/>
			Serial.println(s.c_str());

			Serial.printf("PCA min %d\n", bootController.PCAservoMin);
			Serial.printf("PCA max %d\n", bootController.PCAservoMax);

		}

		if (SerialBuffer[0] == 'D') {
			nsACCweb::discoverMyDCC();
		}

		if (SerialBuffer[0] == 'J') {
			nsACCweb::discoverMyJMRI();
		}

			

		if (SerialBuffer[0] == 'S') {
			//set Station SSID
			i = 0;
			char buffer[20];  //full of nulls
			while (SerialBuffer[++i] == ' ') {}; //ignore leading spaces
			strncpy(buffer, SerialBuffer + i , 19);
			memset(bootController.STA_SSID, '\0', sizeof(bootController.STA_SSID));
			strncpy(bootController.STA_SSID, buffer, sizeof(bootController.STA_SSID));
			Serial.printf("STA SSID set to %s\n", bootController.STA_SSID);
			Serial.println(F("Now you must REBOOT\n\n"));
			bootController.isDirty = true;
			eePutSettings();
		}

		if (SerialBuffer[0] == 'W') {
			//set Station SSID
			i = 0;
			char buffer[21];  //full of nulls
			while (SerialBuffer[++i] == ' ') {}; //ignore leading spaces
			strncpy(buffer, SerialBuffer+i, 20);  //max ssid or pwd is 20 char
			//if keyword none is given, wipe the pwd
			if (strcmp(buffer, "none") == 0) { memset(bootController.STA_pwd, '\0', sizeof(bootController.STA_pwd)); }
			else {
				//copy password
				strncpy(bootController.STA_pwd, buffer, sizeof(bootController.STA_pwd));
			}

			Serial.printf("STA password set to %s\n", bootController.STA_pwd);
			Serial.println(F("Password must be min 8 chars"));
			Serial.println(F("Now you must REBOOT\n\n"));
			bootController.isDirty = true;
			eePutSettings();
		}

		if (SerialBuffer[0] == '?') {
			Serial.println(F("R=reboot"));
			Serial.println(F("S=set SSID"));
			Serial.println(F("W=set SSID pwd"));
			Serial.println(F("T=set TCP server IP"));
			Serial.println(F("P=set TCP server port"));
			Serial.println(F("M=LocoNet mode"));
			Serial.println(F("V=toggle verbose"));
			Serial.println(F("X=dump WIFI params\n"));
			Serial.println(F("all turnouts, signals and sensors are programmed through the web interface"));
			
		}

		if (SerialBuffer[0] == 'R') {
			Serial.println(F("REBOOTING...\n\n"));
			Serial.flush();
			ESP.restart();
		}

		if (SerialBuffer[0] == 'M') {
			//switch modes MS ML MC or M? to query current mode
			bootController.isDirty = true;

			switch (SerialBuffer[1])
			{
			case 'S':
				bootController.Mode = 'S';
				Serial.println(F("LocoNet HOST on home Wifi set\n"));
				break;	
			case 'L':
				bootController.Mode = 'L';
				Serial.println(F("Stand alone LocoNet HOST set\n"));
				break;
			case 'C':
				bootController.Mode = 'C';
				Serial.println(F("LocoNet CLIENT on home Wifi set\n"));
				break;
			case '?':
			default:
				bootController.isDirty = false;
				switch (bootController.Mode) {
				case 'S':
					Serial.println(F("S: LocoNet HOST on home Wifi\n"));
					break;
				case'L':
					Serial.println(F("L: Stand alone LocoNet HOST\n"));
					break;
				case'C':
					Serial.println(F("C: LocoNet CLIENT on home Wifi\n"));
				}
 			}

			if (bootController.isDirty) {
				Serial.println(F("Now you must REBOOT\n\n"));
				eePutSettings();
			}
			
		}


		if ((SerialBuffer[0] == 'V')||(SerialBuffer[0] == 'v')) {
			//toggle verbose
			verbose = !verbose;
			if (verbose) {
				Serial.println(F("verbose ON\n"));
			}
			else {
				Serial.println(F("verbose OFF\n"));
			}
		}

		//+++ SERVO SIGNAL AND SENSOR RELATED commands +++


		if (SerialBuffer[0] == 'j') {
		//DEBUG
			Serial.printf("b0p8 state %d posn %d\n", virtualservoCollection[8].state, virtualservoCollection[8].position);
			Serial.printf("b0p9 state %d posn %d\n", virtualservoCollection[9].state, virtualservoCollection[9].position);

			Serial.printf("b1p0 state %d posn %d\n", virtualservoCollectionBank1[0].state, virtualservoCollectionBank1[0].position);
			Serial.printf("b1p1 state %d posn %d\n", virtualservoCollectionBank1[1].state, virtualservoCollectionBank1[1].position);
			Serial.printf("b1 last %d", PCFbank1.valueOut());

			Serial.printf("power %d\n", virtualservoCollectionBank3[0].power);
			Serial.printf("cont %d\n", virtualservoCollectionBank3[0].continuous);
			Serial.printf("posn %d\n", virtualservoCollectionBank3[0].position);
			Serial.printf("state %d\n", virtualservoCollectionBank3[0].state);
			Serial.printf("device %d\n\n", virtualservoCollectionBank3[0].deviceType);
			Serial.printf("power %d\n", virtualservoCollectionBank3[1].power);
			Serial.printf("cont %d\n", virtualservoCollectionBank3[1].continuous);
			Serial.printf("posn %d\n", virtualservoCollectionBank3[1].position);
			Serial.printf("state %d\n", virtualservoCollectionBank3[1].state);
			Serial.printf("device %d\n", virtualservoCollectionBank3[1].deviceType);
		}

		if (SerialBuffer[0] == 'F') {
		//DEBUG.
			setVirtualServoDefaults();
			Serial.println(F("VS Defaults restored\n"));
		
		}


}  //end checkSerial()






#pragma region ".... SERVOS SIGNALS AND SENSORS ....."






/// <summary>
/// Asserts the pin output state based on the MASstate of the vs object.
/// Default state, including boot (which sets MASstate=127) or no-match on the MASstate code will be tristate.
/// If MASstate code does appear in one/more of the parameter arrays, it will drive the pin active hi|low or the flash variants thereof.
/// </summary>
/// <param name="vs">target virtual servo</param>
/// <returns>pin output state just set: 0 low, 1 hi, 2 tristate.</returns>
uint8_t assertMASoutput(VIRTUALSERVO vs, uint8_t bank) {
	/*All MAS pins will boot as power=off, i.e. tristate
	* if no MAS command code is reserved, we exit tristate
	* flash-lo and flash-hi, if resolved are gated with the LEDstate. This allows a pin to go low-high flashing if the same command
	* is present in [hi-flash] [hi-flash] e.g. A pin addr 0 [] [] [7] [7] will alternate hi-lo on the output
	* if [hi] [lo] codes also match, then these take precedence over flash, and high takes precedence over low
	* e.g. A pin addr 0 [7] [7] [7] [7] will always drive hi on resolving a 7
	* invert is applied to the final pin state after the brackets are resolved
	*/


	//note, arduino.h defines constants of LOW=0, HIGH=1 but no tristate
	//this is why we use our own states here
	enum output {
		LO,
		HI,
		TRISTATE,
	};

	uint8_t outputState = TRISTATE;

	for (int a = (ASPECT_PARAMETER_SIZE * 4) - 1;a > -1;a--) {
		switch (int(a / ASPECT_PARAMETER_SIZE)) {
		case 3:
			//flash low
			if (vs.aspectParameters[a] == vs.MASstate) {
				//assert low gated with ledState == low, this allows flash lo/hi to work on the same pin
				if (!MASledState) outputState = LO;
				//PCA banks will follow the MASledState or the inverse of in this case
				if (bank > 0) {	outputState = MASledState ? LO : HI;}
			}
			break;

		case 2:
			//flash high
			if (vs.aspectParameters[a] == vs.MASstate) {
				//assert hi gated with ledState == high, this allows flash lo/hi to work on the same pin
				if (MASledState) outputState = HI;
				//PCA banks will follow the MASledState
				if (bank > 0) { outputState = MASledState ? HI : LO; }
			}
			break;

		case 1:
			//solid low
			if (vs.aspectParameters[a] == vs.MASstate) {
				outputState = LO;
			}
			break;

		case 0: //solid hi, which has highest precedence
			if (vs.aspectParameters[a] == vs.MASstate) {
				outputState = HI;
			}
			break;
		}

	}

	if (bank == 0) {
		uint8_t gpioPin = NodeMCUmap[vs.pin];

		//assert the output pin, also process invert
		switch (outputState) {
		case TRISTATE:
			pinMode(gpioPin, INPUT);
			break;

		case LO:
			outputState = vs.invert ? HI : LO;
			pinMode(gpioPin, OUTPUT);
			digitalWrite(gpioPin, outputState == LO ? LOW : HIGH);
			break;

		case HI:
			outputState = vs.invert ? LO : HI;
			pinMode(gpioPin, OUTPUT);
			digitalWrite(gpioPin, outputState == LO ? LOW : HIGH);
			break;

		}
	}
	else {
	//bank 1 or 2.  These are PCA and do not support tristate.
		//vs is a copy, not by ref.  but that said, if we can inspect members of aspectParameters, these cannot be copied so means 
		//vs is byRef, hence we can modify it.  we need to translate these output states to 0 pwm and 4096 pwm

		switch (outputState) {
		case HI:
			outputState = vs.invert ? LO : HI;
			break;
		default:
			//drive low, whether we want LO or TRISTATE
			outputState = vs.invert ? HI : LO;
		}

		//only invoke .setPWM if we have working I2C comms with the module.  Otherwise a WDT timeout will occur due to the library
		if (bootController.hasI2Cmodules){
			if (bank == 1) {
					outputState == HI ? PCAbank3.setPin(vs.pin, 4095) : PCAbank3.setPin(vs.pin, 0);
			}
			else {
				PCAbank3.setPin(vs.pin, 0, vs.invert);
				outputState == HI ? PCAbank4.setPin(vs.pin, 4095) : PCAbank4.setPin(vs.pin, 0);
			}
		}
	}

	return outputState;
}





void nsESPaccessory::commandTurnout(int16_t addr, bool thrown) {
	//find all aspects and servos with addr, and assert thrown state
	//do this across all virtualservoCollection arrays
	
	auto localHelper = [addr,thrown](VIRTUALSERVO& vs) {
		if (vs.address != addr) return;
		switch (vs.deviceType) {
		case DEVICE_SERVO:
			vs.state = thrown ? SERVO_TO_THROWN : SERVO_TO_CLOSED;
			break;
		case DEVICE_ASPECT:
			vs.state = thrown ? ASPECT_THROWN : ASPECT_CLOSED;
			break;
		}
		};

	for (auto& vs : virtualservoCollection) { localHelper(vs); }
	for (auto& vs : virtualservoCollectionBank1) { localHelper(vs); }
	for (auto& vs : virtualservoCollectionBank2) { localHelper(vs); }
	for (auto& vs : virtualservoCollectionBank3) { localHelper(vs); }
	for (auto& vs : virtualservoCollectionBank4) { localHelper(vs); }

	if (verbose) {
		Serial.printf("address %d ", addr);
		thrown? Serial.println("thrown"): Serial.println("closed");
	}
	//send the new state to the websocket clients, but only for specific DCC address
	nsACCweb::sendStateToWebsocket(addr);
}

void nsESPaccessory::commandMAS(int16_t addr, uint8_t state) {
	//find all MAS with addr, and assert new state
	//do this across all virctualservoCollection arrays
	auto localHelper = [addr, state](VIRTUALSERVO& vs) {
		if (vs.address != addr) return;
		if (vs.deviceType != DEVICE_MAS) return;
		//set the new state, processServo() will act on this
		vs.MASstate = state;
		};

	for (auto& vs : virtualservoCollection) { localHelper(vs); }
	for (auto& vs : virtualservoCollectionBank3) { localHelper(vs); }
	for (auto& vs : virtualservoCollectionBank4) { localHelper(vs); }
	//send the new state to the websocket clients
	nsACCweb::sendStateToWebsocket(addr);

}


/// <summary>
/// read debounced state of sensor
/// </summary>
/// <param name="addr">DCC address of sensor. Only first matching sensor is returned</param>
/// <returns>true(1) or false(0) if device exists, -1 if not found</returns>
int8_t nsESPaccessory::getSensorState(int16_t addr) {
	//Sensors can only exist in bank0, 1 & 2. Bank3 and Bank4 are PCA modules.
	//This routine does not report if the state has changed, only the current state.
	//We only expect one DCC address to be assigned to a sensor, and will return on the first match. 
	//IMPORTANT: if a sensor operates inverted, vs.state will be the net result of this.  e.g. if debounced state is low and invert is true, then state is declared high.
	//this is handled elsewhere.  All this routine does is return vs.state.
	 
	//lambda to check each device in nominated bank	
	auto localHelper = [addr](VIRTUALSERVO& vs) {
		if (vs.address != addr) return -1;
		if ((vs.deviceType != DEVICE_SENSOR) && (vs.deviceType != DEVICE_SENSOR_WPU)) return -1;
		if (vs.state == SENSOR_LOW) return 0;
		return 1;
	};

	for (auto& vs : virtualservoCollection) { 
		int8_t result = localHelper(vs);
		if (result != -1) return result;
	}

	for (auto& vs : virtualservoCollectionBank1) {
		int8_t result = localHelper(vs);
		if (result != -1) return result;
	}
	for (auto& vs : virtualservoCollectionBank2) {
		int8_t result = localHelper(vs);
		if (result != -1) return result;
	}
	
	//did not find a matching sensor in any bank
	return -1;
}




#pragma endregion




const int EEOFFSET = 192;


/// <summary>
/// set virtual server bank defaults. Only affects the virtualservoCollection arrays, not the EEPROM.  
/// </summary>
void nsESPaccessory::setVirtualServoDefaults(void) {
	
	auto localHelper = [](VIRTUALSERVO& vs,uint8_t bank) {
		static uint8_t p;
		static uint8_t lastBank = 99;
		if (bank != lastBank) {
			//reset pin count
			p = 0;
			lastBank = bank;
		}
		
		//bank 0,3 and 4 can default to DEVICE_SERVO. bank 1 and 2 need to default to DEVICE_SENSOR_WPU

		//initialise the pin assignments move all servos and aspects to closed position
		vs.address = 0;
		memset(vs.aspectParameters, MAS_EMPTY_VAL, 4 * ASPECT_PARAMETER_SIZE * sizeof(int8_t));
		vs.continuous = 0;
			if ((bank == 1) || (bank == 2)) vs.deviceType = DEVICE_SENSOR_WPU;
			else vs.deviceType = DEVICE_SERVO;
		vs.invert = 0;
		vs.MASstate = 127;
		vs.pin = p;
		vs.position = 90;
		vs.power = false;
		vs.rate = 0;
		vs.state = SERVO_BOOT;
		vs.swing = 25;
		vs.timeDelay = 0;
		
		//special case for virtual pin 9 of the Bank 0 ESP servo array, set this as a sensor
		if ((0==bank) && (9==p)) vs.deviceType = DEVICE_SENSOR;
	p++;

	};

	//initialise each bank
	for (auto& vs : virtualservoCollection) { localHelper(vs, 0 ); };
	for (auto& vs : virtualservoCollectionBank1) { localHelper(vs, 1); };
	for (auto& vs : virtualservoCollectionBank2) { localHelper(vs, 2); };
	for (auto& vs : virtualservoCollectionBank3) { localHelper(vs, 3); };
	for (auto& vs : virtualservoCollectionBank4) { localHelper(vs, 4); };

}



/// <summary>
/// set virtual servos at boot.
/// I2C tests must be done before calling this function
/// </summary>
void nsESPaccessory::bootVirtualServo(void) {
	auto localHelper = [](VIRTUALSERVO& vs, uint8_t bank) {
		static uint8_t p;
		static uint8_t lastBank = 99;
		if (bank != lastBank) {
			//reset pin count
			p = 0;
			lastBank = bank;
		}

			vs.pin = p;
			vs.state = SERVO_BOOT;

			//special case on bank0, set certain pins as I2C
			if ((0 == bank) && bootController.hasI2Cmodules){
				if (3 == p) vs.deviceType = DEVICE_I2C;
				if (4 == p) vs.deviceType = DEVICE_I2C;
			}

			vs.timeDelay = 0;
			vs.MASstate = 127;
			//vs.position = 90;  //neutral
			//minimum useful swing is 5 degrees, max is 90
			if ((vs.swing < 5) || (vs.swing > 90)) vs.swing = 5;

			//calculate closed posn (we may be inverted) then back off 5 degrees and set that as posn
			if (vs.invert) {
				//max position
				vs.position = 90 + vs.swing - 5;
			}
			else {
				//min position, normal for closed
				vs.position = 90 - vs.swing + 5;
			}

			p++;
	};

	//initialise each bank
	for (auto& vs : virtualservoCollection) { localHelper(vs, 0); };
	for (auto& vs : virtualservoCollectionBank1) { localHelper(vs, 1); };
	for (auto& vs : virtualservoCollectionBank2) { localHelper(vs, 2); };
	for (auto& vs : virtualservoCollectionBank3) { localHelper(vs, 3); };
	for (auto& vs : virtualservoCollectionBank4) { localHelper(vs, 4); };

}





/// <summary>
/// restores settings from EEPROM. If the software version has changed, we overwrite the eeprom with defaults
/// max EEPROM we can use is 4096
/// </summary>
void eeGetSettings(void) {
	CONTROLLER defaultController;  //grab defaults
	EEPROM.begin(3400);  //ESP does not have dedicated eeprom and must be allocated from Flash.  Need 3400 for 5 banks
	int eeAddr = 0;
	bool factory = false;
	EEPROM.get(eeAddr, bootController);
	if (defaultController.softwareVersion != bootController.softwareVersion) {
		/*need to re-initiatise eeprom with factory defaults*/
		/*If software version has changed, we need to re-initiatise eeprom with factory defaults*/
		Serial.println(F("restore factory defaults"));
		factory = true;
		EEPROM.put(0, defaultController);
		//eeAddr += sizeof(defaultController);
		eeAddr = EEOFFSET; //bug fix
				
		setVirtualServoDefaults();

		/*write back default values*/
		EEPROM.put(eeAddr, virtualservoCollection);
		eeAddr += sizeof(virtualservoCollection);
		//and banks 1 & 2
		EEPROM.put(eeAddr, virtualservoCollectionBank1);
		eeAddr += sizeof(virtualservoCollectionBank1);
		EEPROM.put(eeAddr, virtualservoCollectionBank2);
		eeAddr += sizeof(virtualservoCollectionBank2);
		//and banks 3 & 4
		EEPROM.put(eeAddr, virtualservoCollectionBank3);
		eeAddr += sizeof(virtualservoCollectionBank3);
		EEPROM.put(eeAddr, virtualservoCollectionBank4);
		eeAddr += sizeof(virtualservoCollectionBank4);

	}
		/*either way, now populate our structs with EEprom values*/
		eeAddr = 0;
		EEPROM.get(eeAddr, bootController);
		//eeAddr += sizeof(bootController);
		eeAddr = EEOFFSET; //bug fix as bootController seems to vary in size.
		EEPROM.get(eeAddr, virtualservoCollection);
		eeAddr += sizeof(virtualservoCollection);
		//and banks 1 & 2
		EEPROM.get(eeAddr, virtualservoCollectionBank1);
		eeAddr += sizeof(virtualservoCollectionBank1);
		EEPROM.get(eeAddr, virtualservoCollectionBank2);
		eeAddr += sizeof(virtualservoCollectionBank2);
		//and banks 3 & 4
		EEPROM.get(eeAddr, virtualservoCollectionBank3);
		eeAddr += sizeof(virtualservoCollectionBank3);
		EEPROM.get(eeAddr, virtualservoCollectionBank4);
		eeAddr += sizeof(virtualservoCollectionBank4);
		
		Serial.print(F("\n\nEEPROM="));
		Serial.println(eeAddr, DEC);
			
		Serial.print(F("\nsofware version "));
		Serial.println(bootController.softwareVersion, DEC);
		if (factory) Serial.println(F("factory reset"));
		
}




/// <summary>
/// save settings to EEPROM, we save the bootController struct
/// </summary>

void  nsESPaccessory::eePutSettings(void) {
	Serial.println("eePut entry");
	if (bootController.isDirty == false) { return; }
	int eeAddr = 0;
	EEPROM.put(eeAddr, bootController);
	eeAddr += sizeof(bootController);  //is approx 128 bytes
	eeAddr = EEOFFSET;  //bug fix, to be safe, move to a higher block

	EEPROM.put(eeAddr, virtualservoCollection);
	eeAddr += sizeof(virtualservoCollection);
	//and banks 1 and 2
	EEPROM.put(eeAddr, virtualservoCollectionBank1);
	eeAddr += sizeof(virtualservoCollectionBank1);
	EEPROM.put(eeAddr, virtualservoCollectionBank2);
	eeAddr += sizeof(virtualservoCollectionBank2);
	//and banks 3 and 4
	EEPROM.put(eeAddr, virtualservoCollectionBank3);
	eeAddr += sizeof(virtualservoCollectionBank3);
	EEPROM.put(eeAddr, virtualservoCollectionBank4);
	eeAddr += sizeof(virtualservoCollectionBank4);

	//with 5 banks we are using 3360 bytes
	EEPROM.commit();
	trace(Serial.printf("EEPROM commit, bytes %d\r\n", eeAddr);)
	bootController.isDirty = false;
}


#pragma endregion



bool nsESPaccessory::getVerbose(void) {
	return verbose;
}

bool nsESPaccessory::isLoconetHost(void) {
	return bootController.Mode == 'S' ? true : false;
}



/// <summary>
/// PROCESS SERVO POSITIONS AND SIGNAL ASPECTS.  Call every 15mS from a timer.
/// It processes all pins in all banks
/// </summary>
void processDevice(void) {
	static VIRTUALSERVO* vsBoot = nullptr;
	static uint8_t bootTimer = 0;
	static uint8_t tick;
	
	

#ifdef SYNC_PULSE
	digitalWrite(NodeMCUmap[8], HIGH);
#endif

	if (tick++ > 33) {
		//0.5sec counter used to toggle MAS leds and also sync to the edge
		tick = 0;
		MAScommandSync = true;
		MASledState = !MASledState;
	}

	
	/*2026-05-24 note on speed tests.  With 160MHz clock, this entire routine executes within 160uS, or at most 1mS when I2C commands are issued to a servo
	this is well within a 15mS repeat call period.  My concerns that the floating point math might take too long are not bourne out.
	It is possible, I suppose, that if all PCA servos were commanded to move at once then  we might exceed the 15mS repeat-call interval.


	with two full PCAbanks, and continuous calls to update each PWM pin (32 of) over I2C @ 400KHz, the routine takes 6.83mS
	we can reduce this by means of a change flag, as PWM only needs to be written if there is a change. The PCA hardware itself will keep transmitting
	the same PWM independent of further I2C instructions.

	refactor: at the point we are about to set SERVO_THROWN|CLOSED we check whether we want continuous or not.  if no, then set pwm to zero
	if yes, then do nothing, as the PCA will continue with the last PWM setting.
	then in SERVO_THROWN|CLOSED itself, we do nothing.


	*/


		
	auto servoHelper = [](VIRTUALSERVO& vs,int8_t activeBank) {
		static uint8_t pcfbankMask = 0xFF;
		//exit if pin not valid
		switch (activeBank) {
		case 0:
#ifdef  SYNC_PULSE		
			if (vs.pin == 7) return;
#endif 		
			if (vs.pin >= 10) return;
			break;
	
		case 1:
		case 2:
			//reset bank mask to 1s
			if (vs.pin == 0) {
				pcfbankMask = 0xFF;
				//read the full bank value now. these values are buffered and available through the .value() method as we iterate each pin
				activeBank == 1 ? PCFbank1.read8() : PCFbank2.read8();
			}
			if (vs.pin >= 8) return;
			break;
		default:
			if (vs.pin >= 16) return;
		}


		uint8_t maxPosition = vs.swing + 90;
		uint8_t minPosition = 90 - vs.swing;
		//gpioPin is required for bank 0 only, but for code safety ensure it is always populated
		uint8_t gpioPin = activeBank==0? NodeMCUmap[vs.pin]: NodeMCUmap[0];


		//Servo rotation rates. +ve rate values will speed up movement by increasing the movement increment above 1			
		uint8_t increment = vs.rate > 0 ? vs.rate : 1;
		//.timeDelay is used for -ve rate values			
		vs.timeDelay += vs.timeDelay < 0 ? 1 : 0;

		switch (vs.state) {
		case SERVO_NEUTRAL:
			vs.position = 90;
			if (0 == activeBank) { ESPservoAttach(vs.pin, true); }
			else { PCAservoWrite(&vs, activeBank, true); }
			break;

		case SERVO_TO_CLOSED:
			//-ve rotation rate values will slow down movement		
			//break on negative values. zero and positive will reset timeDelay (positive vals are edge case errors)		
			if (vs.timeDelay < 0) break;
			vs.timeDelay = vs.rate < 0 ? vs.rate : 0;

			//swing toward minPosition, unless invert is true		
			if (vs.invert) {
				vs.position += vs.position < maxPosition ? increment : 0;
			}
			else {
				vs.position -= vs.position > minPosition ? increment : 0;
			}

			if ((vs.position >= maxPosition) || (vs.position <= minPosition)) {
				vs.state = SERVO_CLOSED;
			}

			//servos are only supported on bank 0, 3 and 4.
			switch (activeBank) {
			case 0:
				ESPservoAttach(vs.pin, true);
				break;

			case 3:
			case 4:
				PCAservoWrite(&vs, activeBank, true);
				break;

			}
						
			break;

		case SERVO_TO_THROWN:
			//-ve rotation rate values will slow down movement		
			if (vs.timeDelay < 0) break;
			vs.timeDelay = vs.rate < 0 ? vs.rate : 0;

			//swing toward maxPosition unless invert is true		
			if (vs.invert) {
				vs.position -= vs.position > minPosition ? increment : 0;
			}
			else {
				vs.position += vs.position < maxPosition ? increment : 0;
			}

			if ((vs.position >= maxPosition) || (vs.position <= minPosition)) {
				vs.state = SERVO_THROWN;
			}

			switch (activeBank) {
			case 0:
				ESPservoAttach(vs.pin, true);
				break;
			case 3:
			case 4:
				PCAservoWrite(&vs, activeBank, true);
				break;
			}
			break;

		case SERVO_THROWN:
			vs.position = vs.invert ? minPosition : maxPosition;
			if (activeBank != 0) break;  //PCA banks; do nothing. PWM will continue to send per last instruction if required, else it was instructed to detach
			if (!vs.continuous) ESPservoAttach(vs.pin, false);
			break;

		case SERVO_CLOSED:
			vs.position = vs.invert ? maxPosition : minPosition;
			if (activeBank != 0) break;  //PCA banks; do nothing.
			if (!vs.continuous) ESPservoAttach(vs.pin, false);
			break;

		case ASPECT_CLOSED:
			//JMRI convention is closed = low, open = high
			//for pcf banks we write to an output mask and output this on the 8th bit
			switch (activeBank) {

			case 0:
				if ((vs.power) || (vs.ignorePowerParameter)) {
					//actively drive the pin. Thrown is a high state unless invert is active	
					pinMode(gpioPin, OUTPUT);
					digitalWrite(gpioPin, vs.invert ? HIGH : LOW);
				}
				else {
					//pin to tri-state	
					pinMode(gpioPin, INPUT);
				}
				break;

			case 1:
			case 2:
				//at present we use PCF devices for bank1 & 2. These do not support tri state so there is no need to observe vs.power or vs.ignorePowerParameter
				//actively drive the pin low?
				if (!vs.invert) bitClear(pcfbankMask, vs.pin);
				break;

			case 3:
				if (!bootController.hasI2Cmodules) break;
				PCAbank3.setPin(vs.pin, 0, vs.invert);
				break;

			case 4:
				if (!bootController.hasI2Cmodules) break;
				PCAbank4.setPin(vs.pin, 0, vs.invert);
				break;
			}
			break;

		case ASPECT_THROWN:
			switch (activeBank) {
			case 0:
				if ((vs.power) || (vs.ignorePowerParameter)) {
					//actively drive the pin. Thrown is a high state unless invert is active	
					pinMode(gpioPin, OUTPUT);
					digitalWrite(gpioPin, vs.invert ? LOW : HIGH);
				}
				else {
					//pin to tri-state	
					pinMode(gpioPin, INPUT);
				}
				break;

			case 1:
			case 2:
				//at present we use PCF devices for bank1 & 2. These do not support tri state so there is no need to observe vs.power or vs.ignorePowerParameter
				//actively drive the pin low?
				if (vs.invert) bitClear(pcfbankMask, vs.pin);
				break;

			case 3:
				//PCA devices do not support tri state, so the vs.power parameter is to be ignored.  We have to drive active high or low
				//strictly we don't need to keep updating .setPWM but we'd need a flag to keep track of at least one write
				if (!bootController.hasI2Cmodules) break;
				PCAbank3.setPin(vs.pin, 4095, vs.invert);
				break;

			case 4:
				if (!bootController.hasI2Cmodules) break;
				PCAbank4.setPin(vs.pin, 4095, vs.invert);
				break;
			}
			break;


		case ASPECT_MULTIPLE:
			// MAScommandSync is set by an LEDstate edge, thus synchronising all changes with the master LED clock.		
			// this prevents short-duration flashses when changing to one of the MAS flashing aspects		
			if (MAScommandSync) assertMASoutput(vs, activeBank);
			break;


		case SENSOR_HIGH:
		case SENSOR_LOW:
			//sensors are not supported on PCA banks 3 & 4
			//bank 0 is the ESP, and bank 1 and 2 are PCF which requires an I2C read
			if (activeBank >2) break;
			
			//for sensors we repurpose the position parameter to record the input state every 15ms		
			//and this in turn is used to debounce the input 8 zeros or 1s must be seen		
			if ((vs.deviceType != DEVICE_SENSOR) && (vs.deviceType != DEVICE_SENSOR_WPU)) break;
			vs.position = vs.position << 1;
			
			//for logic inversion, we invert the captured state and store in vs.position.  This means vs.state is always the desired post debounce, post inversion state.
				switch (activeBank) {
				case 0:
					if (vs.pin == 9) {
						//process the A0 analog pin.
						vs.invert ? (vs.position += analogRead(A0) > 340 ? 0 : 1) : (vs.position += analogRead(A0) > 340 ? 1 : 0);
					}
					else {
						vs.invert ? (vs.position += digitalRead(gpioPin) == LOW ? 1 : 0) : (vs.position += digitalRead(gpioPin) == HIGH ? 1 : 0);
					}
					break;

				case 1:
					//PCF banks are bulk read once per 15mS, rather than reading each pin sequentially.
					//the read value is available through .value()
					//process the specific input
					vs.invert ? (vs.position += (PCFbank1.value() >> vs.pin) & 0x01 ? 0 : 1) : (vs.position += (PCFbank1.value() >> vs.pin) & 0x01 ? 1 : 0);
					break;
				case 2:
					vs.invert ? (vs.position += (PCFbank2.value() >> vs.pin) & 0x01 ? 0 : 1) : (vs.position += (PCFbank2.value() >> vs.pin) & 0x01 ? 1 : 0);
					break;

				default:
					//bank 3 or 4. we should never reach this code branch.
					goto exit_sensor;
					break;
				}


			//2026-04-21 found the sensor bug.  If you queue a TCP message before you are connected then this caused a crash		
			//this is now fixed in sendEnqueueMessages().  No need to suspend &servoTimer		

			//declare a new state if we have 8 consecutive high or low readings.  This is a debounced state change		
				if ((vs.state == SENSOR_HIGH) && (vs.position == 0)) {
					//declare low FIRST, then report it
					vs.state = SENSOR_LOW;
					nsLOCONETaccessoryProcessor::sensorEvent(vs.address, false);
					break;
				}

				if ((vs.state == SENSOR_LOW) && (vs.position == 0xFF)) {
					vs.state = SENSOR_HIGH;
					nsLOCONETaccessoryProcessor::sensorEvent(vs.address, true);
					break;
				}
			exit_sensor:
			break;

		case HEARTBEAT_HIGH:
			//convention is heartbeatLEDstate is activelow		
			if (activeBank != 0) break;
			if (heartbeatLEDstate) break;
			digitalWrite(gpioPin, HIGH);
			vs.state = HEARTBEAT_LOW;
			break;
		case HEARTBEAT_LOW:
			if (activeBank != 0) break;
			if (!heartbeatLEDstate) break;
			digitalWrite(gpioPin, LOW);
			vs.state = HEARTBEAT_HIGH;
			break;

		case SERVO_BOOT:
			if (vsBoot == nullptr) {
				//handle next-up servo to boot. servos are booted in the CLOSED position	
				//and aspects are booted with POWER=off	
				vsBoot = &vs;
				bootTimer = 34;

				//vs and vsBoot are the same item	
				switch (vs.deviceType) {
				case DEVICE_SENSOR:
				case DEVICE_SENSOR_WPU:
					Serial.print(F("Sensor boot "));
					Serial.println(vs.pin, DEC);
					//bank and pin specific configuration
					switch (activeBank) {
					case 0:
						//pin 9 of bank 0 is actually A0 and requires no configuration
						if (vs.pin != 9) {
							ESPservoAttach(vs.pin, false);
							vs.deviceType == DEVICE_SENSOR_WPU ? (pinMode(gpioPin, INPUT_PULLUP)):(pinMode(gpioPin, INPUT));
						}
						break;

					case 1:
						//configure pin as a sensor input. This is the same as writing 1, which takes the output WPU.  only 0 drive and active low
						PCFbank1.write(vs.pin, HIGH);
						break;

					case 2:
						PCFbank2.write(vs.pin, HIGH);
						break;
											
					}//end switch

					vsBoot = nullptr;
					vs.position = 0xFF;  //spoof a high input state
					vs.state = SENSOR_HIGH;
					//immediately move on to next device
					bootTimer = 0;
					break;

				case DEVICE_SERVO:
					//special case for pin0 on Bank0. This cannot operate as a servo so instead make it a heartbeat indicator
		
					if ((0==activeBank) && (0==vs.pin)) {
						vs.state = HEARTBEAT_HIGH;   
						pinMode(gpioPin, OUTPUT);
						vsBoot = nullptr;
						bootTimer = 0;
						//break;
					}
					vs.timeDelay = 0;
					vs.position = vs.invert ? maxPosition : minPosition;
					if (0==activeBank) {
						ESPservoAttach(vs.pin, true);
						ESPservoWrite(vs.pin, vs.position);
					}
					else {
						PCAservoWrite(&vs, activeBank, true);
					}
					break;

				case DEVICE_MAS:
					vs.MASstate = 127;
					//roll into DEVICE_ASPECT
				case DEVICE_ASPECT:
					vs.power = false;
					vs.state = vs.deviceType == DEVICE_MAS ? ASPECT_MULTIPLE : ASPECT_CLOSED;
					vsBoot = nullptr;
					bootTimer = 0;
					if (0==activeBank) ESPservoAttach(vs.pin, false);
					Serial.print(F("MAS/Aspect boot "));
					Serial.println(vs.pin, DEC);

					//only bank 0 can support tristate (i.e. use the vs.power parameter)
					//and possibly in future if I use an MCP23008 for bank1 or 2
					if (0 != activeBank) vs.ignorePowerParameter = true;
					break;

				case DEVICE_I2C:
					vsBoot = nullptr;
					bootTimer = 0;
					break;

				}


			}
			else if (vsBoot == &vs) {
				//This is the current boot-servo. Decrement bootTimer	
				bootTimer -= bootTimer > 0 ? 1 : 0;
				//timed out?	
				if (bootTimer == 0) {
					vs.state = SERVO_CLOSED;   //2026-10-04 what if its not a servo?  say its mas or a sensor?
					//detach if !vs.continuous
					if (activeBank!=0) PCAservoWrite(&vs, activeBank, vs.continuous);
					Serial.print(F("pin boot "));
					Serial.println(vs.pin, DEC);
					//release for next vs to boot
					vsBoot = nullptr;
				}
			}
			break;
		}


		//perform any final actions
		switch (activeBank) {
		case 0:
			//update servo positions every 15ms. This is only required on bank 0
			//bank 3 and 4, continually transmit servo position data and are updated in the lambda function	
			//using calls to PCAservoWrite()		

#ifdef SYNC_PULSE		
			if (vs.deviceType == DEVICE_SERVO) {
				if (vs.pin != 8) ESPservoWrite(vs.pin, vs.position);
			}
#else		
			if (vs.deviceType == DEVICE_SERVO) ESPservoWrite(vs.pin, vs.position);
#endif // SYNC_PULSE		
			break;

		case 1:
			//pcf banks are written once after all 8 bits are processed
			if (vs.pin == 7) PCFbank1.write8(pcfbankMask);
			break;

		case 2:
			if (vs.pin == 7) PCFbank2.write8(pcfbankMask);
			break;

		}

		};  //end lambda


	for (auto& vs : virtualservoCollection) { servoHelper(vs, 0); }
	for (auto& vs : virtualservoCollectionBank1) { servoHelper(vs, 1); }
	for (auto& vs : virtualservoCollectionBank2) { servoHelper(vs, 2); }
	for (auto& vs : virtualservoCollectionBank3) { servoHelper(vs, 3); }
	for (auto& vs : virtualservoCollectionBank4) { servoHelper(vs, 4); }


#ifdef SYNC_PULSE
		digitalWrite(NodeMCUmap[8], LOW);
#endif



}//end function



/*
//PCA notes
//PCAbank3.setPWM(vs.pin, whenOn, whenOff);  whenOn is usually 0, whenOff is when 0-4096 that output goes low
//if both are zero then presumably there is no high pulse
//
//PCAbank3.setPin(pin, pulse value, invert);  pulse value is 0-4096 where 0 is completely OFF unless invert is true
//PCAbank3.setOutputMode(totem);  true for totem outputs, false for open drain. this is global and all outputs will be of same type.
*/



/// <summary>
/// accepts a virtual servo member, processes it per position and updates it
/// </summary>
/// <param name="vs">target vs</param>
/// <param name="bank">bank 3 or 4</param>
/// <param name="attach">true if pwm active. False sets output hard low.</param>
void PCAservoWrite(VIRTUALSERVO *vs, uint8_t bank, bool attach) {
	//the PCA library will cause a hang and WDT crash if no PCA modules present
	if (!bootController.hasI2Cmodules) return;
	if (vs->pin > 15) return;
	if (bank <3) return;
	
	if (attach) {
		float d = vs->position / 180.0;
		d *= (bootController.PCAservoMax - bootController.PCAservoMin);  //full range
		d += bootController.PCAservoMin;  //add min pulse offset
		if (bank == 3) {
			PCAbank3.setPWM(vs->pin, 0, (uint16_t)d);
		}
		else {
			PCAbank4.setPWM(vs->pin, 0, (uint16_t)d);
		}
		vs->power = true;
		return;
	}
	//detach, pull output low
		if (!vs->power) return;
		if (bank == 3) {
			PCAbank3.setPin(vs->pin, 0, false);
		}
		else {
			PCAbank4.setPin(vs->pin, 0, false);
		}
		vs->power = false;
}


void nsESPaccessory::dumpX (std::string &s) {
	//use const std::string &s for efficient read only
	char buf[100];


	//wifi and IP configs
	snprintf(buf,sizeof(buf),"\nSoftware ver %d\nMAC ", bootController.softwareVersion);
	s.append(buf);
	s.append(WiFi.macAddress().c_str());
	snprintf(buf,sizeof(buf),"\nmDNS name %s\n", bootController.MDNS);
	s.append(buf);
	
	switch (bootController.Mode) {
	case 'S':
		snprintf(buf,sizeof(buf),"Network SSID %s\n", bootController.STA_SSID);
		s.append(buf);
		s.append("Running as LocoNet SERVER\nLoconet server IP "); //cannot use F to make a string literal
		s.append(WiFi.localIP().toString().c_str());
		snprintf(buf,sizeof(buf),"\nLoconet port %d\n\n", bootController.tcpPort);
		s.append(buf);
		break;
	case 'L':
		snprintf(buf,sizeof(buf),"Running as standalone LocoNet SERVER\nSSID %s\n", bootController.AP_SSID);
		s.append(buf);
		snprintf(buf,sizeof(buf),"LocoNet server IP %s\nLoconet port %d\n\n", WiFi.softAPIP().toString().c_str(), bootController.tcpPort);
		s.append(buf);
		break;
	case  'C':
		snprintf(buf,sizeof(buf),"Network SSID %s\nRunning as Loconet CLIENT\n", bootController.STA_SSID);
		s.append(buf);
		snprintf(buf,sizeof(buf),"Loconet server IP %s\nLoconet port %d\n\n", bootController.tcpIP, bootController.tcpPort);
		s.append(buf);
	}
	//prompt();
	//Serial.printf("PCA min %d\n", bootController.PCAservoMin);
	//Serial.printf("PCA max %d\n", bootController.PCAservoMax);

}

void nsESPaccessory::replaceAll(std::string& src, const std::string& from, const std::string& to) {
	if (from.empty()) return;

	size_t start_pos = 0;
	// Find the next occurrence starting from the last replaced position
	while ((start_pos = src.find(from, start_pos)) != std::string::npos) {
		src.replace(start_pos, from.length(), to);

		// Move forward to avoid infinite loops if 'to' contains 'from'
		start_pos += to.length();
	}
}

bool nsESPaccessory::tcpConnected() {
	if (!clientX) return false;
	return clientX->connected();
}

/// <summary>
/// is this particular bank active? i.e. responds on I2C
/// </summary>
/// <param name="bank"></param>
/// <returns></returns>
std::string nsESPaccessory::bankActive(uint8_t bank) {
	if (!bootController.hasI2Cmodules) return "false";

	switch (bank) {
	case 0:
		return "true";
	case 1:
		return PCFbank1.isConnected() ? "true" : "false";
	case 2:
		return PCFbank2.isConnected() ? "true" : "false";
	case 3:
		Wire.beginTransmission(0x40);
		return (Wire.endTransmission() == 0)? "true":"false";
	case 4:
		Wire.beginTransmission(0x41);
		return (Wire.endTransmission() == 0) ? "true" : "false";

	}
	return "false";
}