// 
// 
// 

#include "ACCweb.h"
#include "ESPaccessory.h"
#include <ESP8266mDNS.h>


/*ESP8266WebServer replaced with AsyncWebServer which is more robust.  The ESP8266WebServer library has a bug in the streamFile() function 
that causes it to fail when serving files larger than 21kb.  The AsyncWebServer library does not have this limitation and can serve larger files without issues.
The AsyncWebServer library also has better performance and can handle multiple connections more efficiently.  It also handles content types automatically

mDNS is used to advertise this device e.g. ACC_ESP.local but we cannot reliably resolve the laptop hosting the JMRI app through the laptop name.
This is because the mDNS library has some limitations (cause crashes) and also Windows by default turns off network discovery and this can only be enabled
on a private netowrk.  So rather than force the user to weaken their laptop security, instead we have to know the laptop IP address.
*/




using namespace nsACCweb;

//create an instance of the AsyncWebServer class on port 80
AsyncWebServer web(80);

//the websocket is also on port 80 by default
AsyncWebSocket ws("/ws");

void handleFormSubmit(AsyncWebServerRequest* request) {
	if (request->hasParam("username", true)) { // true = check POST body
		const AsyncWebParameter* p = request->getParam("username", true);  //need to use const
		Serial.printf("username=%s\n", p->value().c_str());
	}
	request->send(200, "text/plain", "Form Received");
}


void listRootFiles() {
	Serial.println(F("LittleFS files in root directory:"));
	Dir root = LittleFS.openDir("/");
	while (root.next()) {
		Serial.print("File: ");
		Serial.print(root.fileName());
		Serial.print(" | Size: ");
		Serial.println(root.fileSize());
	}
}

void getHardware(AsyncWebServerRequest* request) {
	//used to return the wsUri string.  Note the websocket is hardcoded to port 81
	JsonDocument doc;
	doc["wsUri"] = getWsUri();
	doc["cpu"] = ESP.getCpuFreqMHz();
	doc["I2C"] = nsESPaccessory::bootController.hasI2Cmodules;
	doc["heap"] = ESP.getFreeHeap();
	
	
	
	//We can avoid a String class, but need to guesstimate a useful buffer size
	char jsonChar[512];
	serializeJsonPretty(doc, jsonChar, sizeof(jsonChar));
	//request->send(200, "text/json", jsonChar);
	request->send(200, "application/json", jsonChar);  //AI says use application

}



//call regularly from main loop
void nsACCweb::loopWebServices(void) {
	// Cleanup disconnected websocket clients safely from memory
	ws.cleanupClients();
	//2026-07-26 keep refreshing the MDNS
	MDNS.update();
}


void nsACCweb::startWebServices() {
	Serial.print("start ACCweb");

	// Start the Flash Files System
	LittleFS.begin();
	listRootFiles();

	// Serve static files directly from LittleFS (fixes >21KB serving issue automatically)
	//web.serveStatic("/", LittleFS, "/").setDefaultFile("index.htm");
	web.serveStatic("/", LittleFS, "/").setDefaultFile("hardware.htm");

	// Special GET/POST handlers
	web.on("/hardware", HTTP_GET, [](AsyncWebServerRequest* request) {
		getHardware(request);
		});

	web.on("/submit", HTTP_POST, [](AsyncWebServerRequest* request) {
		handleFormSubmit(request);
		});

	// 404 Handler
	web.onNotFound([](AsyncWebServerRequest* request) {
		request->send(404, "text/plain", "404: Not Found");
		});

	// Attach the WebSocket handler to the Web Server instance
	ws.onEvent(onWsEvent);
	web.addHandler(&ws);

	web.begin();
	Serial.println(F("HTTP server started. Websockets started"));

	


	//2026-07-26 allow user to find device via http://ACC_ESP.local rather than using the assigned IP address
	
	if (!MDNS.begin(nsESPaccessory::bootController.MDNS)) {
		Serial.println("Error setting up MDNS responder!");
	}
}



#pragma region WEBSOCKET_routines
//These relate to interactions on the web pages
// Unified Asynchronous WebSocket Event Handler
void nsACCweb::onWsEvent(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len) {
	switch (type) {
	case WS_EVT_CONNECT: {
		Serial.printf("[%u] Connected WS from IP: %s\n", client->id(), client->remoteIP().toString().c_str());
		break;
	}
	case WS_EVT_DISCONNECT: {
		Serial.printf("[%u] Disconnected WS\n", client->id());
		break;
	}
	case WS_EVT_DATA: {
		AwsFrameInfo* info = (AwsFrameInfo*)arg;
		if (info->opcode == WS_TEXT) {
			// Null-terminate the data packet safe safely
			data[len] = 0;

			JsonDocument doc;
			DeserializationError err = deserializeJson(doc, (char*)data);
			if (err) {
				Serial.println(F("parseObject() failed"));
				Serial.println(err.c_str());
				return;
			}
			
			//reboot is supported from any page
			const char* action = doc["action"];
			if ((action != nullptr) && strcmp(action, "reboot") == 0) {
				Serial.println(F("REBOOTING...\n\n"));
				Serial.flush();
				ESP.restart();
				return;
			}
			
			const char* sPage = doc["page"];
			if (sPage == nullptr) return;

			if (strcmp(sPage, "hardware") == 0) {
				processHardware(doc);
				return;
			}
			
			if (strcmp(sPage, "bank0") == 0 || strcmp(sPage, "bank1") == 0 || strcmp(sPage, "bank2") == 0 || strcmp(sPage, "bank3") == 0 || strcmp(sPage, "bank4") == 0) {
				//valid actions are poll|write|read|command
				if ("command" == doc["action"]){
					processCommand(doc);
				}else
				{
					processBank(doc);
				}
				return;
			}
		


			if (strcmp(sPage, "state") == 0) {  //DEBUG - remove from prod
				sendStateToWebsocket();
				return;
			}
		}

		break;
	}
	case WS_EVT_PONG:
	case WS_EVT_ERROR:
		break;
	}
}

//Note, seems like we have to use the String class
//using char payload[5000] results in hangups.
void nsACCweb::sendJson(JsonObject& out) {
	String payload;
	serializeJson(out, payload);
	ws.textAll(payload); // Broadcasts cleanly via Async dynamically allocated frame chunks
}

void nsACCweb::sendJson(JsonDocument out) {
	String payload;
	serializeJson(out, payload);
	ws.textAll(payload);
}





/// <summary>
/// sends a hardware status message to any open webpage so that it can show the most recent client connection status without
/// using the poll method which would overwrite any edits the user is working on
/// </summary>
void nsACCweb::sendHardwareStatus(void) {
	using namespace nsESPaccessory;
	JsonDocument out;
	out["page"] = "hardware";
	out["action"] = "status";
	out["tcpConnected"] = nsESPaccessory::tcpConnected();
	sendJson(out);

}



void nsACCweb::processHardware(JsonDocument& doc) {
	using namespace nsESPaccessory;
	//maybe pass by ref and save memory?
	//Strictly we should validate the IP address and no port can be set to 0
	//the client should only send up the fields that were changed.
	// 
//can we use std::string


	const char* v = doc["action"];
	Serial.printf("processHW %s\n", v);

	//reboot?
	if (strcmp(v, "reboot") == 0) {
		Serial.println(F("REBOOTING...\n\n"));
		Serial.flush();
		ESP.restart();
		return;
	}



	JsonDocument out;
	out["page"] = "hardware";
	out["action"] = "poll";


	//valid inbound actions are poll|write
	//valid outbound actions are poll|ok|fail

	if (strcmp(v, "write") == 0) {
		Serial.println("write");
		v = doc["AP_SSID"];
		if (v != nullptr) {
			strncpy(bootController.AP_SSID, v, sizeof(bootController.AP_SSID));
			//cannot set the AP SSID to null
			if (bootController.AP_SSID[0] == '\0') {
				strncpy(bootController.AP_SSID, "DCC_ESP\0", sizeof(bootController.AP_SSID));
				bootController.isDirty = true;
			}

		}

		v = doc["AP_pwd"];
		if (v != nullptr) {
			//"none" is used explicity to instruct system to set a null pwd
			if (strcmp(v, "none") == 0) { memset(bootController.AP_pwd, '\0', sizeof(bootController.AP_pwd)); }
			else {
				//length of password must be 8+ chars
				if (strlen(v) >= 7) {
					strncpy(bootController.AP_pwd, v, sizeof(bootController.AP_pwd));
					bootController.isDirty = true;
				}
			}
		}

		v = doc["mDNS"];
		if (v != nullptr) {
			Serial.printf("mDNS %d\n", strlen(v));
			if (strlen(v) > 4) {
				//only change mDNS if supplied string is >4 chrs
				strncpy(bootController.MDNS, v, sizeof(bootController.MDNS));
				bootController.isDirty = true;
			}
		}

		v = doc["STA_SSID"];
		if (v != nullptr) {
			strncpy(bootController.STA_SSID, v, sizeof(bootController.STA_SSID));
			//writing null is ok.
			bootController.isDirty = true;
		}

		v = doc["STA_pwd"];
		if (v != nullptr) {
			//"none" is used explicity to instruct system to set a null pwd
			if (strcmp(v, "none") == 0) { memset(bootController.STA_pwd, '\0', sizeof(bootController.STA_pwd)); }
			else {
				//only save passwords 8+ char
				if (strlen(v) >= 7) strncpy(bootController.STA_pwd, v, sizeof(bootController.STA_pwd));
			}
			bootController.isDirty = true;
		}

		v = doc["AP_IP"];
		if (v != nullptr) {
			//ip address is stored as dot separated. really we should validate this
			strncpy(bootController.AP_IP, v, sizeof(bootController.AP_IP));
			bootController.isDirty = true;
		}

		v = doc["loconetIP"];
		if (v != nullptr) {
			//ip address is stored as dot separated. really we should validate this
			strncpy(bootController.tcpIP, v, sizeof(bootController.tcpIP));
			bootController.isDirty = true;
		}

		v = doc["loconetPort"];
		if (v != nullptr) {
			if (strtol(v, NULL, 10) > 0 && strtol(v, NULL, 10) <= 65535) {
				bootController.isDirty = true;
				bootController.tcpPort = strtol(v, NULL, 10);
			}
		}

		v = doc["mode"];
		//2026-11-13 changed this to report the actual char as we need to know if we are an auto discover mode or not.
		//need to validate S|L|J|D|C
		//note also that a null written to STA_SSID will need to force L mode.  You cannot be a client if you have no STA_SSID to connect to.
		if (v != nullptr) {
			switch(v[0]) {
				case 'S':
				case 'L':
				case 'J':
				case 'D':
					bootController.Mode = v[0];
					break;
				default:
					bootController.Mode = 'C';
			}
			bootController.isDirty = true;
		}

		//clients are C:manual config | J:JMRI client autodiscover | D:dcc-esp autodiscover
		//servers are S:standalone server | L:standalone wifi server
		//i.e. setting STA_SSID will force mode to L.  acc_esp cannot run as a client when its hosting an AP because its not expecting to support
		//acc_esp clients itself.

		//today we select run-as client or controller.  but controller only makes sense for L and S modes, and the other 3 are client modes.
		//mode actually maps to the tcp-mode dropdown and the client/controller dropdown and is locked into whether we are running as an AP or not.


		v = doc["I2C"];
		if (v != nullptr) {
			bootController.hasI2Cmodules = (strcmp(v, "true") == 0) ? true : false;
			bootController.isDirty = true;
		}

		out["action"] = bootController.isDirty ? "ok" : "fail";
		if (bootController.isDirty)	eePutSettings();

	}//end write


	out["wsUri"] = getWsUri();
	out["mDNS"] = bootController.MDNS;

	out["AP_IP"] = bootController.AP_IP;
	out["AP_SSID"] = bootController.AP_SSID;
	out["AP_pwd"] = bootController.AP_pwd[0] == '\0' ? "none" : "*****";
	char buffer[30];
	byte mac[6];
	WiFi.macAddress(mac);
	snprintf(buffer, sizeof(buffer), "%02X:%02X:%02X:%02X:%02X:%02X", mac[5], mac[4], mac[3], mac[2], mac[1], mac[0]);
	out["mac"] = buffer;

	char buff[3];
	buff[0] = bootController.Mode;
	buff[1] = '\0';
	out["mode"] = buff;
	out["version"] = bootController.softwareVersion;
	out["loconetIP"] = bootController.tcpIP;
	out["loconetPort"] = bootController.tcpPort;
	out["STA_SSID"] = bootController.STA_SSID;
	out["STA_pwd"] = bootController.STA_pwd[0] == '\0' ? "none" : "*****";
	out["networkIP"] = WiFi.localIP().toString();  //when connected to a router
	out["I2C"] = bootController.hasI2Cmodules;
	out["tcpConnected"] = nsESPaccessory::tcpConnected();

	sendJson(out);
}

/// <summary>
/// process an incoming json doc to perform an action on a matching bank
/// </summary>
/// <param name="doc"></param>
void nsACCweb::processBank(JsonDocument& doc) {
	//Not all arduino compilers support std::size(something) so we use const size_t and define them.
	
	using namespace nsESPaccessory;

	// Default response is a poll
	JsonDocument out;
	out["page"] = doc["page"];
	out["action"] = "poll";
	// Create the pins[] array inside the main object
	JsonArray pins = out["pins"].to<JsonArray>();

	// Actions are poll|write

	// I come from the lambda down under. Define lambda routine to process changes passed up in [doc]
	auto localHelperWrite = [doc](VIRTUALSERVO& vs) {
		bool fail = true;
		VIRTUALSERVO vsParse = vs;

		// Directly assign the array reference
		JsonArrayConst pinsArray = doc["pins"];

		// Loop through to find pin using modern V7 syntax
		JsonObjectConst matchedPin;

		for (JsonObjectConst item : pinsArray) {
			if (item["pin"].is<int>() && item["pin"].as<int>() == vs.pin) {
				matchedPin = item;
				break;
			}
		}

		// Exit now if no match
		if (matchedPin.isNull()) return;
		// Safe extraction with empty fallback.  const char* modeStr = matchedPin["mode"] | ""; 
		
		// Parse device-specific fields
		if ( "Servo"== matchedPin["mode"]){
			vsParse.deviceType = DEVICE_SERVO;
			uint8_t swing = matchedPin["swing"];
			if (swing < 91) { vsParse.swing = swing; fail = false; }

			int8_t rate = matchedPin["rate"];
			if ((rate > -10) && (rate < 10)) { vsParse.rate = rate; fail = false; }
		}

		if ("MAS" == matchedPin["mode"]) {
			vsParse.deviceType = DEVICE_MAS;
			std::string MASarray = matchedPin["MASarray"];

			Serial.printf("MASarray in %s\n", MASarray.c_str());

			bool is_valid = std::all_of(MASarray.begin(), MASarray.end(), [](unsigned char c) {
				return std::isxdigit(c);
				});

			if ((MASarray.size() == 64) && is_valid) {
				for (int i = 0; i < 32; i++) {
					vsParse.aspectParameters[i] = std::stoi(MASarray.substr(i * 2, 2), nullptr, 16);
				}
				fail = false;
			}
		}

		
		if ("SensorW" == matchedPin["mode"]) {
			vsParse.deviceType = DEVICE_SENSOR_WPU;
			fail = false;
		}
		else if ("Sensor" == matchedPin["mode"]) {
			vsParse.deviceType = DEVICE_SENSOR;
			fail = false;
		}
		else if ("Aspect" == matchedPin["mode"]) {
			vsParse.deviceType = DEVICE_ASPECT;
			fail = false;
		}

		if (!fail) {
			uint16_t addr = matchedPin["addr"];
			if (addr > 2048) fail = true;
			vsParse.address = addr;
			vsParse.invert = matchedPin["invert"];
			vsParse.continuous = matchedPin["cont"];
		}

		if (!fail) {
			vs = vsParse;
			bootController.isDirty = true;
		}
		Serial.printf("pin update %d result=%d\n", vs.pin, fail);
		};

	// Lambda function to generate output
	auto localHelperOutput = [&pins](VIRTUALSERVO& vs) {
		//not all compilers support std::size(something)
		const size_t devTypeSize = 6;
		const size_t servoStateSize = 13;
		//make sure the array matches the enum order!!
		const std::string devType[devTypeSize] = { "Servo","Aspect","MAS","Sensor","SensorW","I2C" };
		//note servos have interstitial states such as servo-to-thrown.  Report these as thrown|closed because that is the ultimate state.
		const std::string servoState[servoStateSize] = { "Neutral","Thrown","Thrown","Closed","Closed","x","Thrown","Closed","MAS","High","Low","x","x" };
		JsonObject pin = pins.add<JsonObject>();

		if (vs.deviceType < devTypeSize) pin["mode"] = devType[vs.deviceType];
		pin["pin"] = vs.pin;
		pin["addr"] = vs.address;
		pin["invert"] = vs.invert;
		pin["cont"] = vs.continuous;
		pin["swing"] = vs.swing;
		pin["rate"] = vs.rate;
		pin["MASstate"] = vs.MASstate;
		if (vs.state < servoStateSize) pin["state"] = servoState[vs.state];

		char buffer[70];
		char* ptr = buffer;
		for (size_t i = 0; i < sizeof(vs.aspectParameters); i++) {
			snprintf(ptr, 3, "%02X", vs.aspectParameters[i]);
			ptr += 2;
		}
		pin["MASarray"] = buffer;
		};

	//DO THE PROCESSING
	if ("write" == doc["action"]) {
		if ("bank0" == doc["page"]) { for (auto& vs : virtualservoCollection) { localHelperWrite(vs); } }
		if ("bank1" == doc["page"]) { for (auto& vs : virtualservoCollectionBank1) { localHelperWrite(vs); } }
		if ("bank2" == doc["page"]) { for (auto& vs : virtualservoCollectionBank2) { localHelperWrite(vs); } }
		if ("bank3" == doc["page"]) { for (auto& vs : virtualservoCollectionBank3) { localHelperWrite(vs); } }
		if ("bank4" == doc["page"]) { for (auto& vs : virtualservoCollectionBank4) { localHelperWrite(vs); } }
		eePutSettings();
	}

	// OUTPUT GENERATION 
	if ("bank0" == doc["page"]) {
		out["active"] = "true";
		// Fix: Bank0 originally only sent 10 pins chunked into groups of 5
		for (uint8_t r = 0; r < 5; r++) { localHelperOutput(virtualservoCollection[r]); }
		sendJson(out);
		pins = out["pins"].to<JsonArray>();
		for (uint8_t r = 5; r < 10; r++) { localHelperOutput(virtualservoCollection[r]); }
	}

	//see if we can send all 8 pins in one go.
	if ("bank1" == doc["page"]) {
		out["active"] = nsESPaccessory::bankActive(1);
		for (uint8_t r = 0; r < 9; r++) { localHelperOutput(virtualservoCollectionBank1[r]); }
		sendJson(out);
	}

	if ("bank2" == doc["page"]) {
		out["active"] = nsESPaccessory::bankActive(2);
		for (uint8_t r = 0; r < 9; r++) { localHelperOutput(virtualservoCollectionBank2[r]); }
		sendJson(out);
	}

	if ("bank3" == doc["page"]) {
		out["active"] = nsESPaccessory::bankActive(3);
		for (uint8_t r = 0; r < 5; r++) { localHelperOutput(virtualservoCollectionBank3[r]); }
		sendJson(out);
		pins = out["pins"].to<JsonArray>();
		for (uint8_t r = 5; r < 10; r++) { localHelperOutput(virtualservoCollectionBank3[r]); }
		sendJson(out);
		pins = out["pins"].to<JsonArray>();
		for (uint8_t r = 10; r < 16; r++) { localHelperOutput(virtualservoCollectionBank3[r]); }
	}

	if ("bank4" == doc["page"]) {
		out["active"] = nsESPaccessory::bankActive(4);
		for (uint8_t r = 0; r < 5; r++) { localHelperOutput(virtualservoCollectionBank4[r]); }
		sendJson(out);
		pins = out["pins"].to<JsonArray>();
		for (uint8_t r = 5; r < 10; r++) { localHelperOutput(virtualservoCollectionBank4[r]); }
		sendJson(out);
		pins = out["pins"].to<JsonArray>();
		for (uint8_t r = 10; r < 16; r++) { localHelperOutput(virtualservoCollectionBank4[r]); }
	}

	sendJson(out);
}




/// <summary>
/// Send websocket giving status updates to all banks.  Call this after processing a turnout or MAS command, or a sensor change.
/// </summary>
void nsACCweb::sendStateToWebsocket(void) {
	
	using namespace nsESPaccessory;
	Serial.println("ws sendState");  //debug
	JsonDocument out;
	out.clear();
	out["page"] = "bank0";
	out["action"] = "state";
	// Create the pins[] array inside the main object
	JsonArray pins = out["pins"].to<JsonArray>();

	auto localHelperOutput = [&pins](VIRTUALSERVO& vs) {
		// Add a "pin" object
		//note servos have interstitial states such as servo-to-thrown.  Report these as thrown|closed because that is the ultimate state.
		const size_t servoStateSize = 13;
		const std::string servoState[servoStateSize] = { "Neutral","Thrown","Thrown","Closed","Closed","x","Thrown","Closed","MAS","High","Low","x","x" };
		JsonObject pin = pins.add<JsonObject>();
		pin["pin"] = vs.pin;
		pin["MASstate"] = vs.MASstate;  //vs.state
		if (vs.state < servoStateSize) pin["state"] = servoState[vs.state];

		};

	// the websocket output should be small enough we can send all pins in each back in one go.
	for (auto& vs : virtualservoCollection) { localHelperOutput(vs); }
	sendJson(out);

	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank1";
	for (auto& vs : virtualservoCollectionBank1) { localHelperOutput(vs); }
	sendJson(out);
	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank2";
	for (auto& vs : virtualservoCollectionBank2	) { localHelperOutput(vs); }
	sendJson(out);

	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank3";
	for (auto& vs : virtualservoCollectionBank3) { localHelperOutput(vs); }
	sendJson(out);
	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank4";
	for (auto& vs : virtualservoCollectionBank4) { localHelperOutput(vs); }
	sendJson(out);

}

/// <summary>
/// overload. send a state update for a specific dcc address.
/// <param name="address">dcc address, non zero</param>
/// </summary>
void nsACCweb::sendStateToWebsocket(uint16_t address) {
	if (nsESPaccessory::getVerbose()) Serial.printf("ws event %d\n", address);
	
	if (address == 0) return;

	//keep event for now, for debug purposes.
	using namespace nsESPaccessory;
	JsonDocument out;
	out.clear();
	out["page"] = "bank0";
	out["action"] = "state";
	// Create the pins[] array inside the main object
	JsonArray pins = out["pins"].to<JsonArray>();

	auto localHelperOutput = [&pins,address](VIRTUALSERVO& vs) {
		// Add a "pin" object
		//note servos have interstitial states such as servo-to-thrown.  Report these as thrown|closed because that is the ultimate state.
		//return true if the pin corresponding to the address was found.
		if (vs.address != address) return false;
		const size_t servoStateSize = 13;
		const std::string servoState[servoStateSize] = { "Neutral","Thrown","Thrown","Closed","Closed","x","Thrown","Closed","MAS","High","Low","x","x" };
		JsonObject pin = pins.add<JsonObject>();
		pin["pin"] = vs.pin;
		pin["MASstate"] = vs.MASstate;  //vs.state
		if (vs.state < servoStateSize) pin["state"] = servoState[vs.state];
		Serial.printf("found state %d\n",vs.state);

		return true;
		};

	bool found = false;

	for (auto& vs : virtualservoCollection) { found |= localHelperOutput(vs); }
	if (found )	sendJson(out);

	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank1";
	found = false;
	for (auto& vs : virtualservoCollectionBank1) { found |= localHelperOutput(vs); }
	if (found)	sendJson(out);

	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank2";
	found = false;
	for (auto& vs : virtualservoCollectionBank2) { found |= localHelperOutput(vs); }
	if (found)	sendJson(out);

	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank3";
	found = false;
	for (auto& vs : virtualservoCollectionBank3) { found |= localHelperOutput(vs); }
	if (found)	sendJson(out);
	pins = out["pins"].to<JsonArray>();
	out["page"] = "bank4";
	found = false;
	for (auto& vs : virtualservoCollectionBank4) { found |= localHelperOutput(vs); }
	if (found)	sendJson(out);


}



/// <summary>
/// deals with incoming websocket command.  Commands must start with Ucase
/// </summary>
void nsACCweb::processCommand(JsonDocument& doc) {
	using namespace nsESPaccessory;
	if (doc["page"] == nullptr) return;
	if (doc["action"] == nullptr) return;
	if (doc["action"] != "command") return;
	
	//find pins, and action them.
	auto localHelperCommand = [doc](VIRTUALSERVO& vs) {
		// Directly assign the array reference
		JsonArrayConst pinsArray = doc["pins"];

		// Loop through to find pin using modern V7 syntax
		JsonObjectConst matchedPin;

		for (JsonObjectConst item : pinsArray) {
			if (item["pin"].is<int>() && item["pin"].as<int>() == vs.pin) {
				matchedPin = item;
				break;
			}
		}
		
		if (matchedPin.isNull()) return;
		Serial.printf("processCommand pin %d \n", vs.pin);

		//commands are only valid on servos
		if(vs.deviceType != DEVICE_SERVO) return;

		switch (vs.state) {
		case SERVO_TO_THROWN:
		case SERVO_THROWN:
		case SERVO_NEUTRAL:
			//move to closed if command was toggle, else if command was Closed
			//note that toggle will cause a neutral servo to move to closed.
			if (("Toggle" == matchedPin["command"]) || ("Closed" == matchedPin["command"])) {
				vs.state = SERVO_TO_CLOSED;
			};
			
			//also send state update over Loconet, but not for neutral
			Serial.println("sendState to Loconet");  //debug
			nsLOCONETaccessoryProcessor::turnoutEvent(vs.address, (vs.state == SERVO_TO_THROWN));
			if ("Neutral" == matchedPin["command"]) vs.state = SERVO_NEUTRAL;

			break;
		case SERVO_TO_CLOSED:
		case SERVO_CLOSED:
				//move to thrown if command was toggle, else if command was Thrown
			if (("Toggle" == matchedPin["command"]) || ("Thrown" == matchedPin["command"])) {
					vs.state = SERVO_TO_THROWN;
			};
			
			//also send state update over Loconet, but not for neutral
			nsLOCONETaccessoryProcessor::turnoutEvent(vs.address, (vs.state == SERVO_TO_THROWN));
			if ("Neutral" == matchedPin["command"]) vs.state = SERVO_NEUTRAL;
						
			break;

		}
	};  //end lambda

	//execute the command on the relevant bank
	if ("bank0" == doc["page"]) {
		for (auto& vs : virtualservoCollection) { localHelperCommand(vs); }
	}

	//bank 1 & 2 do not support servos and thus cannot websocket support commands

	if ("bank3" == doc["page"]) {
		for (auto& vs : virtualservoCollectionBank3) { localHelperCommand(vs); }
	}
	if ("bank4" == doc["page"]) {
		for (auto& vs : virtualservoCollectionBank4	) { localHelperCommand(vs); }
	}


	//send a state update to the websocket clients
	sendStateToWebsocket();

}





std::string nsACCweb::getWsUri() {
	std::string wsUri = "ws://";
	//format for the new websocket handler is, and this is harded to same port as the http server, which is 80.  The websocket is on /ws
	//"ws://192.168.6.1/ws"


	if (WiFi.getMode() == WIFI_AP) {
		//send the AP default gateway
		wsUri.append(nsESPaccessory::bootController.AP_IP);
	}
	else {
		wsUri.append(WiFi.localIP().toString().c_str());
	}
	//add trailing /ws to the uri.  The websocket is hardcoded to /ws
	wsUri.append("/ws");
	return wsUri;
}
#pragma endregion


bool nsACCweb::discoverJMRI(IPAddress &ip, uint16_t &port) {
	// Query for devices broadcasting an HTTP service ('http' over 'tcp')
	// Look for "_loconetovertcpserver._tcp.local."
	int n = MDNS.queryService("loconetovertcpserver", "tcp");
	if (n == 0)  return false; 
	//return the first of possible multiple discoveries
	ip = MDNS.IP(0);
	port = MDNS.port(0);
	return true;
}

bool nsACCweb::discoverDCCESP(IPAddress& ip, uint16_t& port) {
	// Query for devices broadcasting an HTTP service ('http' over 'tcp'). In this case a dcc_esp service
	int n = MDNS.queryService("dcc_esp", "tcp");  //we are looking for the service name "dcc_esp" over TCP
	if (n == 0)  return false;
	//return the first of possible multiple discoveries
	ip = MDNS.IP(0);
	port = MDNS.port(0);
	return true;
}





void nsACCweb::discoverMyDCC() {
	Serial.println("Scanning for dcc_esp...");

	// Query for devices broadcasting an HTTP service ('http' over 'tcp')
	int n = MDNS.queryService("dcc_esp", "tcp");  //we are looking for the service name "dcc_esp" over TCP

	if (n == 0) {
		Serial.println("No services found. Is dcc_esp active?");
	}
	else {
		Serial.printf("%d service(s) found:\n", n);
		for (int i = 0; i < n; ++i) {
			// Check if this is your laptop (by hostname or service instance name)
			Serial.print(i + 1);
			Serial.print(": Hostname: ");
			Serial.print(MDNS.hostname(i));
			Serial.print(" | IP Address: ");
			Serial.print(MDNS.IP(i).toString());
			Serial.print(" | Port: ");
			Serial.println(MDNS.port(i));

			// OPTIONAL: If the hostname contains your laptop name, target it
			if (MDNS.hostname(i).indexOf("your-laptop-name") >= 0) {
				IPAddress laptopIP = MDNS.IP(i);
				Serial.print(">>> Found your laptop explicitly at IP: ");
				Serial.println(laptopIP);
				// You can now use 'laptopIP' to send your sensor data/requests!
			}
		}
	}
}

void nsACCweb::discoverMyJMRI() {
	//COOL.  This works.  we can discover the JMRI service on the laptop along with its IP and port.
	//we will add a checkbox "auto discover JMRI".  and also need to add a "connected" indicator
	//the user also has the option to manually enter dcc_esp as the host


	//_loconetovertcpserver._tcp.local
	//JMRI advertises this.  which is exactly what we want to discover.
	Serial.println("Scanning for JMRI");
	// Query for devices broadcasting an HTTP service ('http' over 'tcp')
	// Look for "_loconetovertcpserver._tcp.local."
	int n = MDNS.queryService("loconetovertcpserver", "tcp");

	if (n == 0) {
		Serial.println("not found");
	}
	else {
		Serial.printf("%d service(s) found:\n", n);
		for (int i = 0; i < n; ++i) {
			// Check if this is your laptop (by hostname or service instance name)
			Serial.print(i + 1);
			Serial.print(": Hostname: ");
			Serial.print(MDNS.hostname(i));
			Serial.print(" | IP Address: ");
			Serial.print(MDNS.IP(i).toString());
			Serial.print(" | Port: ");
			Serial.println(MDNS.port(i));
						
		}
	}


}
