// 
// 
// 


#define nTRACE

#ifndef TRACE
#define trace(traceCodeBlock) ;
#else
#define trace(traceCodeBlock) traceCodeBlock
#endif


#include "LocoNetAccessoryProcessor.h"
#include "ESPaccessory.h"
#include "ACCweb.h"
using namespace nsLOCONETaccessoryProcessor;



void nsLOCONETaccessoryProcessor::handleLocoNet(void* arg, AsyncClient* client, void* data, size_t len) {
	//trace(Serial.printf("\nLOCOnet %s \n", client->remoteIP().toString().c_str());)
		//malloc gives more efficient memory usage than a fixed buffer - remember to use free
		char* buffer;
	buffer = (char*)malloc(len + 1);
	//incoming *data was void, need to cast to const char
	strncpy(buffer, (const char*)data, len);
	buffer[len] = '\0';  //terminate with a null

	if (nsESPaccessory::isLoconetHost()) {
		//Loconet HOST. Incoming messages may include SEND-space as a prefix and cr multiple times over in 
		//a single message.  Use SEND-space as a token separator.  Look ahead through buffer to find all tokens
		char* ptr = strstr(buffer, "SEND ");
		char* ptrNext;

		while (ptr != nullptr) {
			ptrNext = strstr(ptr + 5, "SEND ");

			if (ptrNext != nullptr) {
				//sneaky; temporarily put a null terminator at ptrNext position
				//so that we don't send the entire rest of string
				ptrNext[0] = '\0';
				tokenProcessor(ptr + 5, client);  //send part after "SEND "
				ptrNext[0] = 'S';  //revert to S
			}
			else {
				//last token
				tokenProcessor(ptr + 5, client);  //send part after "SEND "
				break;
			}
			ptr = ptrNext;
		}
	}
	else {
		//Loconet CLIENT, incoming messages are prefixed with RECEIVE-space and may contain this and cr 
		//multiple times in a single message
		//Use RECIEVE-space as a token separator.  Look ahead through buffer to find all tokens

		char* ptr = strstr(buffer, "RECEIVE ");
		char* ptrNext;

		while (ptr != nullptr) {
			ptrNext = strstr(ptr + 8, "RECEIVE ");

			if (ptrNext != nullptr) {
				//sneaky; temporarily put a null terminator at ptrNext position
				//so that we don't send the entire rest of string
				ptrNext[0] = '\0';
				tokenProcessor(ptr + 8, client);  //process part after "RECEIVE "
				ptrNext[0] = 'R';  //revert to R
			}
			else {
				//last token
				tokenProcessor(ptr + 8, client);  //send part after "RECIEVE "
				break;
			}
			ptr = ptrNext;
		}
	}


	free(buffer);
}








/// <summary>
/// Loconet token processor. The LocoNet over TCP protocol requries that for a LocoNet HOST every incoming loconet SEND XX YY message
/// be echoed out as RECEIVE XX YY followed by SENT OK.  Then the processor can actually process the message content.
/// This processor only handles turnout, aspect and sensor messages
/// For LocoNet CLIENTS, only RECEIVE messages are present in the message stream and we don't need to echo anything
/// </summary>
/// <param name="msg">A single incoming SEND message</param>
/// <param name="client">TCP client</param>
void nsLOCONETaccessoryProcessor::tokenProcessor(char* msg, AsyncClient* client) {
	//its easier to break on spaces using strtok and build a vector of ints
	//and use strtoul just for conversion of a single token rather than iteration of msg
	//https://wiki.rocrail.net/doku.php?id=loconet:ln-pe-en


	std::vector<std::uint8_t> tokens;
#define BUFSIZE 25
	char buf[BUFSIZE];

	//trace(Serial.printf("In: %s\r\n", msg);)

	//Loconet over TCP for HOST requires that we echo the message prefixed by RECEIVE
	//and follow this with SENT OK.  For Loconet CLIENT we do not echo anything
	std::string m;
	
	//msg is expected to be space separated hex values
	if (nsESPaccessory::isLoconetHost()) {
		m.append("RECEIVE ");
		m.append(msg);
		m.append("\nSENT OK\n");
		nsESPaccessory::queueMessage(m);
	}

	char* tokenSplit = strtok(msg, " ");
	while (tokenSplit != NULL) {
		//tokens.push_back(strtoul(tokenSplit, nullptr, 16));
		//emplace does not create copies of things and is more efficient
		tokens.emplace_back(strtoul(tokenSplit, nullptr, 16));
		tokenSplit = strtok(NULL, " ");
	}

	uint8_t checksum;
	//XOR all tokens, should give 0xFF
	for (auto t : tokens) { checksum ^= t; }

	//if checksum fails, ignore the message
	if (checksum != 0xFF) {
		trace(Serial.println("checksum fail");)
			return;
	}

	m.clear();

	//TWO-TOKEN messages not supported
	//OPC_IDLE:
	//OPC_GPON:
	//PC_GPOFF:

	

	//FOUR-TOKEN messages
	if (tokens.size() == 4) {

		switch (tokens[0]) {
			
		case OPC_SW_REP://request a sensor status, decays to 0xB2 handler.  Panel Pro sends B2 instead of B1
		case OPC_INPUT_REP:  //report a sensor status, i.e. an asynchronous event on a sensor
			/* <0xB2>,<SN1>,<SN2>,<CHK>*/
			/* <0xB1>,<SN1>,<SN2>,<CHK> SENSOR state REPORT  NO feedback
<SN1> =<0,A6,A5,A4- A3,A2,A1,A0>, 7 ls adr bits. A1,A0 select 1 of 4 input pairs in a DS54
<SN2> =<0,1,I,L- A10,A9,A8,A7> Report/status bits and 4 MS adr bits.
 this <B1> opcode encodes input levels for turnout feedback
"I" =0 for "aux" inputs (normally not feedback), 1 for "switch" input used for turnout
feedback for DS54 ouput/turnout # encoded by A0-A10
"L" = 0 for this input 0V (LO), 1= this input > +6V (HI)
alternately;
<SN2> =<0,0,C,T- A10,A9,A8,A7>
Report/status bits and 4 MS adr bits.
this <B1> opcode encodes current OUTPUT levels
"C"= 0 if "Closed" ouput line is OFF, 1="closed" output line is ON (sink current)
"T"=0 if "Thrown" output line is OFF, 1="thrown" output line is ON (sink I)

*/

			{//scope block
				
				//Digitrax DS54 address logic. SN1,2 hold A10-A0, left shift these and append SN2<5> as lsb A0, giving 12 bits
				//this logic needs to go into the ESPACC

				uint16_t addr = ((tokens[2] & 0b1111)<< 7) + tokens[1];
				addr = addr << 1;
				addr += (tokens[2] & 0b100000) == 0 ? 0 : 1;
				addr++;  //DCC addresses start at 1, range 1-4096
				
					if (nsESPaccessory::getVerbose()) {
						Serial.printf("qry sensor %d\n", addr);
					};

				//call out to the hardware. Preempt a L=0 response
					//2026-08-09 rethink. if in client mode we need to respond to RECEIVE messages, then
					//for sensor data we want to only respond to these if this device has a sensor on that address
					//if not then we should not respond at all, which allows a different client to respond if it supports
					//that address.
					//But as a host, we have to process the request and send RECEIVE else no other clients will be aware of 
					//the poll.

					sensorEvent(addr, nsESPaccessory::getSensorState(addr));
					//sensorEvent queues a message in the buffer if the sensor exists on this device

					

/*2026-08-08
ok so as a host this works. if you poll sensor 19 from JRMI, this host will echo the message as SENT OK but will
not generate a final RECEIVE state message if the device 19 is not present on this host.  meanwhile JRMI will broadcast
the first RECEIVE message on port 4234 which invites other ESP_ACC clients to respond. If they do, they need to respond 
with a SEND message and will see that come back as a RECEIVE followed by SENT OK.  The client should not respond to this
message else it will get stuck in a loop.  Easiest way is to put a timer on the sensor which will put a blanking delay on it
for say 2 sec after it raises an event, but this delay is cleared on sighting of the next SENT OK message.

*/



			}
			return;
			

		case OPC_SW_REQ:
			/*Command a turnout.
			<0xB0>,<SW1>,<SW2>,<CHK>
			<SW1> =<0,A6,A5,A4, A3,A2,A1,A0>, 7 ls adr bits. A1,A0 select 1 of 4 input pairs in a DS54
			<SW2> =<0,0,DIR,ON, A10,A9,A8,A7> Control bits and 4 MS adr bits.
			DIR=1 for Closed,/GREEN, =0 for Thrown/RED
			ON=1 for Output ON, =0 FOR output OFF
			Note-,Immediate response of <0xB4><30><00> if command failed, otherwise no response

			JRMI Panel Pro sends turnouts as 0-2047 which maps to 1-2048 in the 'real world'. It sends a turnout command twice.  First with power on, then with power off.
			e.g. throw+poweron then throw+poweroff
			*/

			uint16_t addr = tokens[1];
			addr += (tokens[2] & 0x0F) << 7; //bug fix 2026-10-8 we overshifted <<8
			addr++;  //loconet address 0 is DCC address 1
						
			bool thrown = (tokens[2] &  0b00100000) == 0 ? true : false;
			bool onState = (tokens[2] & 0b00010000) == 0 ? false : true;

			if (nsESPaccessory::getVerbose) {
				//snprintf(buf, 5, "%02X", );
				if (thrown) {
					Serial.printf("Turnout %d thrown\n", addr);
				}
				else {
					Serial.printf("Turnout %d closed\n", addr);
				}
			}

			//only respond to the onState version of the command
			if (onState) nsESPaccessory::commandTurnout(addr, thrown);
		}
		return;
	}//end 4 token block

	//VARIABLE-LENGTH token messages
	switch (tokens[0]) {

	case OPC_IMM_PACKET:
		//used for multi-aspect signalling (MAS).  the DCC payload itself is captured in the tokens
		//<0xED>,<0B>,<7F>,<REPS>,<DHI>,<IM1>,<IM2>,<IM3>,<IM4>,<IM5>,<CHK>
		//<REPS> D4,5,6=#IM bytes,D3=0(reserved); D2,1,0=repeat CNT
		//<DHI >= <0, 0, 1, IM5.7 - IM4.7, IM3.7, IM2.7, IM1.7>
		//LACK=<B4>,<7D>,<7F>,<chk> if CMD ok
		//example from Panel Pro, note that it violates DHI coding as <5> should be 1
		//[ED 0B 7F 30 01 01 77 03 00 00 22]  Extended Accessory Decoder Set Digitrax Address 8 (NMRA Address 4) to Aspect 3.

		//there's no need to decode this message in full.  We will pass on the DCC payload to a routine that directly puts DCC packets into the
		//packet engine for transmission.  IM1,IM2 are the encoded address and IM3 is the command.  Note that IMs are 7 bits, their <7> is held in
		//DHI

	{//scope block
		//expect 11 tokens
		
		
		if (tokens[1] != 0x0B) return;

		uint8_t payloadLength = (tokens[3] & 0b111000) >> 4;
		uint8_t repeats = tokens[3] & 0b11;  //zero means no repeats, i.e. one transmission

		//now build a payload array, note that locoNet data bytes are only 7bits so we need to recover the msb from
		//the DHI byte
		uint8_t payload[5];
		for (int i = 0;i < 5;i++) {
			payload[i] = tokens[5 + i];
			//add <7> for each IM as indicated in DHI byte
			payload[i] += (tokens[4] & (1 << i)) != 0 ? 0x80 : 0;
		}

		//note that the Extended Accessory Decoder specification is found here, and is updated as of 2025
		//https://www.nmra.org/sites/default/files/standards/sandrp/DCC/S/s-9.2.1_dcc_extended_packet_formats.pdf
		//{preamble} 0 10AAAAAA 0 0BBB0AA1 0 XXXXXXXX 0 EEEEEEEE 1
		//byte 1 is A<7-2> byte 2 BBB=A<10-8> 1s compliment, AA=A<1-0>  and byte 3 is a full 8-bit payload

				//addr is wrong!  33 dcc (offset checked) generates 36 in addr var
				//ED 0B 7F 32 01   09 71 15 00 00 38   should give 33 true dcc.
				uint16_t addr = payload[1]>>4;  //BBB part
				addr ^= 0b111; //1's compliment
				addr = addr << 6; //move to <10-8> posn
				addr += (payload[0] & 0b111111); //add <7-2>
				addr = addr << 2;
				addr += ((payload[1] & 0b110) >> 1);  //add <1-0>
				addr++;  //Loconet starts at zero, DCC starts at 1
				//%.0f is decimal no dp, %02X is hex
				if (nsESPaccessory::getVerbose) {
					snprintf(buf, 5, "%02X", payload[2]);
					Serial.printf("MAS %d %s\n", addr, buf);
				}

				nsESPaccessory::commandMAS(addr, payload[2]);


				//final response is LACK=<B4>,<7D>,<7F>,<chk> if CMD ok
		nsESPaccessory::queueMessage("RECEIVE 0xB4 0x7D 0x7F 0x49\n");
		//should only transmit this if we are HOST

	}
	break;
	
	}  //end tokens[0] block

}

/// <summary>
/// declare a sensor event as a loconet message, and trigger a state update to the websocket clients.
/// </summary>
/// <param name="event">event state we are declaring with -1 meaning no sensor found </param>
void nsLOCONETaccessoryProcessor::sensorEvent(uint16_t address,int8_t event) {
	if (nsESPaccessory::getVerbose()) { 
		Serial.printf("sensor event %d val %d\n", address, event);
	};

//If this device does not host this sensor, then do not transmit a RECEIVE message
	if (event < 0) return;


/* <0xB2>,<SN1>,<SN2>,<CHK> SENSOR state REPORT  NO feedback
<SN1> =<0,A6,A5,A4, A3,A2,A1,A0>, 7 ls adr bits. A1,A0 select 1 of 4 input pairs in a DS54
<SN2> =<0,1,I,L, A10,A9,A8,A7> Report/status bits and 4 MS adr bits.
 this <B1> opcode encodes input levels for turnout feedback
"I" =0 for "aux" inputs (normally not feedback), 1 for "switch" input used for turnout
feedback for DS54 ouput/turnout # encoded by A0-A10
"L" = 0 for this input 0V (LO), 1= this input > +6V (HI)
alternately;
<SN2> =<0,0,C,T A10,A9,A8,A7>
Report/status bits and 4 MS adr bits.
this <B1> opcode encodes current OUTPUT levels
"C"= 0 if "Closed" ouput line is OFF, 1="closed" output line is ON (sink current)
"T"=0 if "Thrown" output line is OFF, 1="thrown" output line is ON (sink I)
*/
	uint8_t payload[4];
	payload[0] = 0xB2;
	
	address--; //DCC address space starts at 1, but its mapped to base zero for loconet transmissions
	payload[1] = (address >> 1) & 0x7F;  //drop <0> by shifting right
	payload[2] = (address >> 8); //use rshift 8 as we want address <15-8> in posn <7-0>
	payload[2] += event ? 0b01010000 : 0b01000000;  //the event state maps to SN2<4>
	payload[2] += (address & 0b1) << 5; //<0> of address maps to SN2<5>
	payload[3] = 0xFF ^ payload[2] ^ payload[1] ^ payload[0];
	
	char buf[25];
	if (nsESPaccessory::isLoconetHost()) {
		//Loconet HOST declares async events as RECEIVE
		snprintf(buf, 25, "RECEIVE %02X %02X %02X %02X\n", payload[0], payload[1], payload[2], payload[3]);
	}
	else {
		//Loconet CLIENT declares async events as SEND
		snprintf(buf, 25, "SEND %02X %02X %02X %02X\n", payload[0], payload[1], payload[2], payload[3]);
	}
	
	nsESPaccessory::queueMessage(buf);
	
	//report the sensor state to the websocket so that any web clients can update their display
	//this includes sensors with no-set zero dcc addresses.
	nsACCweb::sendStateToWebsocket(++address, event);

}

/// <summary>
/// Handles turnout events raised by the web interface, raising these to LocoNet
/// </summary>
/// <param name="address">turnout DCC address</param>
/// <param name="event">c|t for closed|thrown</param>
void nsLOCONETaccessoryProcessor::turnoutEvent(uint16_t address, bool isThrown){
	if (nsESPaccessory::getVerbose()) {
		Serial.printf("turnout event %d %d\n", address, isThrown);
	};

	/*Command a turnout.
			<0xB0>,<SW1>,<SW2>,<CHK>
			<SW1> =<0,A6,A5,A4, A3,A2,A1,A0>, 7 ls adr bits. A1,A0 select 1 of 4 input pairs in a DS54
			<SW2> =<0,0,DIR,ON, A10,A9,A8,A7> Control bits and 4 MS adr bits.
			DIR=1 for Closed,/GREEN, =0 for Thrown/RED
			ON=1 for Output ON, =0 FOR output OFF
			Note-,Immediate response of <0xB4><30><00> if command failed, otherwise no response

			JRMI Panel Pro sends turnouts as 0-2047 which maps to 1-2048 in the 'real world'. It sends a turnout command twice.  First with power on, then with power off.
			e.g. throw+poweron then throw+poweroff
			
	*/

	uint8_t payload[4];
	payload[0] = OPC_SW_REQ;
	address--; //DCC address space starts at 1, but its mapped to base zero for loconet transmissions
	payload[1] = address  & 0x7F;  //retain <7-0>
	payload[2] = (address >> 7); //use rshift 7 as we want address <15-8> in posn <7-0>
	payload[2] += isThrown ? 0b00010000 : 0b00110000;  //the event state maps to DIR<5>. ON<4> is always 1
	payload[3] = 0xFF ^ payload[2] ^ payload[1] ^ payload[0];

	char buf[25];
	if (nsESPaccessory::isLoconetHost()) {
		//Loconet HOST declares turnout events as RECEIVE
		snprintf(buf, 25, "RECEIVE %02X %02X %02X %02X\n", payload[0], payload[1], payload[2], payload[3]);
	}
	else {
		//Loconet CLIENT declares events as SEND
		snprintf(buf, 25, "SEND %02X %02X %02X %02X\n", payload[0], payload[1], payload[2], payload[3]);
	}

	nsESPaccessory::queueMessage(buf);

}