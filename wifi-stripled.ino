/*
 * Copyright (c) 2020, Luc Yriarte
 * License: BSD <http://www.opensource.org/licenses/bsd-license.php>
 */

#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <DHT.h>

#define FONT_4x6_FIXED_MEDIUM
#define FONT_5x6_FIXED_MEDIUM
#define FONT_5x7_FIXED_MEDIUM
#define FONT_5x8_FIXED_MEDIUM
#define FONT_6x8_FIXED_MEDIUM
#define FONT_6x9_FIXED_MEDIUM
#define FONT_6x10_FIXED_MEDIUM
#define FONT_6x12_FIXED_MEDIUM
#define FONT_6x13_FIXED_MEDIUM
#define FONT_7x13_FIXED_BOLD
#define FONT_8x13_FIXED_MEDIUM
#define FONT_8x13_FIXED_BOLD
#include <StripDisplay.h>

#define STRIPLED_SCREEN
#ifdef STRIPLED_SCREEN
#include "XBMFont.h"
#endif
#include "qdbmp.h"

/* **** **** **** **** **** ****
 * Constants
 * **** **** **** **** **** ****/

#define BPS_HOST 9600

#define serverPORT 80
#define WIFI_CLIENT_DELAY_MS 500
#define WIFI_CLIENT_CONNECTED_DELAY_MS 100
#define WIFI_SERVER_DELAY_MS 200
#define WIFI_CONNECT_DELAY_MS 3000
#define WIFI_CONNECT_RETRY_DELAY_MS 1000
#define WIFI_CONNECT_RETRY 5

#define REQ_BUFFER_SIZE 1024

#define CONNECT_MSG_DELAY_MS 20000
#define MAIN_LOOP_POLL_MS 10
#define MINIMUM_UPDATE_MS 2

const CRGB RGB_BLACK = CRGB(0,0,0);
const CRGB RGB_FRONT = CRGB(3,2,1);

CRGB temperatureColors[] = {CRGB(3,0,3),CRGB(0,0,6),CRGB(0,6,0),CRGB(3,3,0),CRGB(5,1,0),CRGB(6,0,0)};
#define N_TEMPERATURE_COLORS (sizeof(temperatureColors) / sizeof(CRGB))
#define TEMPERATURE_DELTA -3

#define STRIPLED_GPIO_0	5
#define BITMAP_W_0	32
#define BITMAP_H_0	16
#define STRIPLED_W_0	32
#define STRIPLED_H_0	8

StripLEDPanel panels_0[] = {
{
	0,
	0,
	0,
	STRIPLED_W_0,
	STRIPLED_H_0,
	WRAP_COLUMNS,
	ORIGIN_TOP_LEFT
},
{
	STRIPLED_W_0*STRIPLED_H_0,
	0,
	STRIPLED_H_0,
	STRIPLED_W_0,
	STRIPLED_H_0,
	WRAP_COLUMNS,
	ORIGIN_TOP_LEFT
}
};

#define N_PANELS_0 (sizeof(panels_0) / sizeof(StripLEDPanel))



#define MSG_SCROLL_START_MS 3000
#define MSG_SCROLL_MS 50
#define MSG_SCROLL_CHARS 2

#define ANIM_ROTATE_MS 50
#define ANIM_CHARCODES_MS 500
#define ANIM_SPRITES_MS 300
#define ANIM_TEMPERATURE_MS 10000

/* **** **** **** **** **** ****
 * Global variables
 * **** **** **** **** **** ****/

/* 
 * XBM font
 */

#ifdef STRIPLED_SCREEN
#define N_FONT 12
XBMFont * fontPtrs[N_FONT] = {
	&fixedMedium_4x6,
	&fixedMedium_5x6,
	&fixedMedium_5x7,
	&fixedMedium_5x8,
	&fixedMedium_6x8,
	&fixedMedium_6x9,	
	&fixedMedium_6x10,	
	&fixedMedium_6x12,	
	&fixedMedium_6x13,	
	&fixedBold_7x13,	
	&fixedMedium_8x13,	
	&fixedBold_8x13	
};
#endif

/*
 * WiFi
 */

WiFiServer wifiServer(serverPORT);
WiFiClient wifiClient;

typedef struct {
  char * SSID;
  char * passwd;
  IPAddress address;
  IPAddress gateway;
  IPAddress netmask;
} wifiNetInfo;

wifiNetInfo networks[] = {
  {
    "network1",
    "password",
    IPAddress(192,168,0,2),
    IPAddress(192,168,0,1),
    IPAddress(255,255,255,0)
  },
  {
    "network2",
    "password",
    IPAddress(0,0,0,0),
    IPAddress(0,0,0,0),
    IPAddress(0,0,0,0)
  }
};

#define N_NETWORKS (sizeof(networks) / sizeof(wifiNetInfo))

int i_network = -1;
int wifiStatus = WL_IDLE_STATUS;
char hostnameSSID[] = "ESP_XXXXXX";
char wifiMacStr[] = "00:00:00:00:00:00";
byte wifiMacBuf[6];
#ifdef STRIPLED_SCREEN
bool displayingIpAddress = false;
#endif

/* 
 * http request buffer
 */
char reqBuffer[REQ_BUFFER_SIZE];
int reqBufferIndex=0;


/* **** **** **** **** **** ****
 * Robot commands
 * **** **** **** **** **** ****/

/*
 * Time management
 */ 

typedef struct {
	int updated_ms;
	int poll_ms;
} POLLInfo;


/*
 * STRIPLED
 */
 
typedef struct {
	StripDisplay * stripP;
} STRIPLEDInfo;

STRIPLEDInfo stripledInfos[] = {
	{
	new StripDisplay(
		BITMAP_W_0,
		BITMAP_H_0,
		(CRGB*) malloc(STRIPLED_W_0*STRIPLED_H_0*N_PANELS_0*sizeof(CRGB)),
		panels_0,
		N_PANELS_0
		)
	}
};

int stripledCount(STRIPLEDInfo * stripledInfosP) {
	return stripledInfosP->stripP->getWidth() * stripledInfosP->stripP->getHeight();
}

#define N_STRIPLED (sizeof(stripledInfos) / sizeof(STRIPLEDInfo))
int i_stripled = N_STRIPLED-1;

/*
 * TEMPERATURE
 */
 
typedef struct {
	DHT * dhtP;
	int dht_gpio;
	int dht_type;
} TEMPERATUREInfo;

TEMPERATUREInfo temperatureInfos[] = {
	{
		NULL,
		12,	// D6
		DHT22
	}
};

#define N_TEMPERATURE (sizeof(temperatureInfos) / sizeof(TEMPERATUREInfo))

/*
 * LED
 */
 
typedef struct {
	POLLInfo pollInfo;
	int gpio;
	int state;
	int blink;
	int blink_on_ms;
	int blink_off_ms;
} LEDInfo;

#define WIFI_STATUS_LED 0
#define WIFI_BLINK_CONNECTING 150
#define WIFI_BLINK_CONNECTED 4950

LEDInfo ledInfos[] = {
	{
		{0, 0},
		2,	// D4 led
		LOW,
		-1,
		WIFI_BLINK_CONNECTING,50
	}
};

#define N_LED (sizeof(ledInfos) / sizeof(LEDInfo))


/*
 * Serial
 */
 
typedef struct {
	int gpio_rx;
	int gpio_tx;
	int bps;
	bool software;
} SERIALInfo;

SERIALInfo serialInfos[] = {
	{
		3, // RX
		1, // TX
		BPS_HOST,
		false
	}
};

#define N_SERIAL (sizeof(serialInfos) / sizeof(SERIALInfo))


/*
 * MESSAGE
 */
 
typedef struct {
	int strip_index;
	POLLInfo pollInfo;
	String text;
	XBMFont* fontP;
	int align;
	int offset;
} MESSAGEInfo;

MESSAGEInfo messageInfos[] = {
	{
		0,
		{0, MSG_SCROLL_MS},
		"",
		NULL,
		ALIGN_CENTER,
		0
	}
};
int i_message = 0;

#define N_MESSAGE (sizeof(messageInfos) / sizeof(MESSAGEInfo))


/*
 * ANIM
 */
 
 enum {
	ANIM_NONE,
	ANIM_ROTATE,
	ANIM_CHARCODES,
	ANIM_SPRITES,
	ANIM_TEMPERATURE
};

typedef struct {
	int strip_index;
	POLLInfo pollInfo;
	int kind;
} ANIMInfo;

ANIMInfo animInfos[] = {
	{
		0,
		{0, MSG_SCROLL_MS},
		ANIM_NONE
	},
	{
		1,
		{0, MSG_SCROLL_MS},
		ANIM_NONE
	}
};

/*
 * CHARCODES
 */
 
typedef struct {
	ANIMInfo * animInfoP;
	int charNext;
	int charEnd;
} CHARCODESInfo;

CHARCODESInfo charcodesInfos[] = {
	{
		&animInfos[0],
		0,
		255
	},
	{
		&animInfos[1],
		0,
		255
	}
};

/*
 * SPRITES
 */
 
typedef struct {
	int w;
	int h;
	unsigned char * charBytes;
} XBMInfo;

typedef struct {
	XBMInfo * XBMInfoP;
	CRGB crgb;
} SPRITEState;

typedef struct {
	SPRITEState * spriteStates;
	int nStates;
	int nStep;
	int currStep;
	int x0; int y0;
	int x; int y;
	int dx;	int dy;
} SPRITE_ANIM_Phase;

typedef struct {
	SPRITE_ANIM_Phase * animPhases;
	int nPhases;
	int phase;
} SPRITE_ANIM_PHASE_List;

typedef struct {
	ANIMInfo * animInfoP;
	SPRITE_ANIM_PHASE_List * spriteAnimations;
	int nSprites;
} SPRITESInfo;

SPRITESInfo spritesInfos[] = {
};


/* **** **** **** **** **** ****
 * Functions
 * **** **** **** **** **** ****/

void setup() {
	int i,j;
	for (i=0; i < N_LED; i++)
		pinMode(ledInfos[i].gpio, OUTPUT);
	for (i=0; i < N_TEMPERATURE; i++) {
		temperatureInfos[i].dhtP = new DHT(temperatureInfos[i].dht_gpio,temperatureInfos[i].dht_type);
		temperatureInfos[i].dhtP->begin();
	}
	FastLED.addLeds<NEOPIXEL,STRIPLED_GPIO_0>(stripledInfos[0].stripP->getLeds(), STRIPLED_W_0*STRIPLED_H_0*N_PANELS_0);
	for (i=0; i < N_SERIAL; i++)
		if (!serialInfos[i].software)
			Serial.begin(serialInfos[i].bps);
	wifiMacInit();
#ifdef STRIPLED_SCREEN
	stripledInfos[0].stripP->setup(fontPtrs[0]);
	stripledInfos[0].stripP->setText(wifiMacStr);
#endif
	setMessageDefaults();
	Serial.print("WiFi.macAddress: ");
	Serial.println(wifiMacStr);
}

void setMessageDefaults() {
#ifdef STRIPLED_SCREEN
	messageInfos[i_message].fontP = fontPtrs[11];
	stripledInfos[i_message].stripP->setFont(messageInfos[i_message].fontP);
	stripledInfos[i_message].stripP->setAlignment(ALIGN_CENTER);
	stripledInfos[i_message].stripP->setBgColor(RGB_BLACK);
	stripledInfos[i_message].stripP->setFgColor(RGB_FRONT);
#endif
}

/*
 * Time management
 */

/*
 * Fractioned delay
 * - poll_ms: requested delay
 * - from_ms: system time where delay started
 */
bool pollDelay(int poll_ms, int from_ms) {
	int elapsed_ms = millis() - from_ms;
	if (elapsed_ms < poll_ms) {
		FastLED.delay(poll_ms - elapsed_ms);
		return true;
	}
	return false;
}

/*
 * Verify elapsed delay
 * - poll_ms: requested delay
 * - updated_ms: system time where last checked
 * Return false if elapsed
 */
bool updatePollInfo(POLLInfo * pollInfoP) {
	int current_ms = millis();
	if (pollInfoP->poll_ms <= current_ms - pollInfoP->updated_ms) {
		pollInfoP->updated_ms = current_ms;
		return true;
	}
	return false;
}

/*
 * Set requested delay
 */
bool handlePollInfoRequest(const char * req, POLLInfo * pollInfoP) {
	String strReq = req;
	pollInfoP->poll_ms = strReq.toInt();
	return true;
}

/*
 * WiFi
 */

void wifiMacInit() {
	WiFi.macAddress(wifiMacBuf);
	int i,j,k;
	j=0; k=4;
	for (i=0; i<6; i++) {
		wifiMacStr[j] = '0' + (wifiMacBuf[i] >> 4);
		if (wifiMacStr[j] > '9')
			wifiMacStr[j] += 7;
		if (i>2)
			hostnameSSID[k++] = wifiMacStr[j];
		++j;
		wifiMacStr[j] = '0' + (wifiMacBuf[i] & 0x0f);
		if (wifiMacStr[j] > '9')
			wifiMacStr[j] += 7;
		if (i>2)
			hostnameSSID[k++] = wifiMacStr[j];
		j+=2;
	}
}

bool wifiConnect(int retry) {
	wifiStatus = WiFi.status();
	if (i_network >= 0 && wifiStatus == WL_CONNECTED)
		return true;
	for (i_network=0; i_network<N_NETWORKS; i_network++) {
		if (wifiNetConnect(&networks[i_network], retry))
			return true;
	}
	WiFi.disconnect();
	wifiStatus = WiFi.status();
	i_network = -1;
	return false;
}

bool wifiNetConnect(wifiNetInfo *net, int retry) {
#ifdef WIFI_STATUS_LED
	ledInfos[WIFI_STATUS_LED].blink_on_ms = WIFI_BLINK_CONNECTING;
	updateLEDStatus(WIFI_STATUS_LED);
#endif
	Serial.print("Connecting to: ");
	Serial.println(net->SSID);
#ifdef STRIPLED_SCREEN
	handleSSIDRequest();
#endif
	WiFi.config(net->address, net->gateway, net->netmask);  
	wifiStatus = WiFi.begin(net->SSID, net->passwd);
	Serial.print("trying..");
	while (wifiStatus != WL_CONNECTED && retry > 0) {
		retry--;
		Serial.print(" ... ");
		delayWithUpdateStatus(WIFI_CONNECT_DELAY_MS);
		wifiStatus = WiFi.waitForConnectResult(WIFI_CONNECT_DELAY_MS);
		Serial.print(wifiStatus);
	}
	Serial.println();
	if (wifiStatus == WL_CONNECTED) {
#ifdef WIFI_STATUS_LED
		ledInfos[WIFI_STATUS_LED].blink_on_ms = WIFI_BLINK_CONNECTED;
		updateLEDStatus(WIFI_STATUS_LED);
#endif
		Serial.print("WiFi client IP Address: ");
		Serial.println(WiFi.localIP());
		net->address = WiFi.localIP();
#ifdef STRIPLED_SCREEN
		handleIPRequest();
		displayingIpAddress = true;
#endif
		if (MDNS.begin(hostnameSSID)) {
			Serial.print("Registered mDNS hostname: ");
			Serial.println(hostnameSSID);
  		}
	}
	return wifiStatus == WL_CONNECTED;
}


/*
 * Blink led
 */

void updateLEDStatus(int index) {
	if (ledInfos[index].blink) {
		if (!updatePollInfo(&(ledInfos[index].pollInfo)))
			return;
		if (ledInfos[index].state == LOW) {
			ledInfos[index].state = HIGH;
			ledInfos[index].pollInfo.poll_ms = ledInfos[index].blink_on_ms;
		}
		else {
			ledInfos[index].state = LOW;
			ledInfos[index].pollInfo.poll_ms = ledInfos[index].blink_off_ms;
		}
	}
	if (ledInfos[index].blink > 0)
		ledInfos[index].blink--;
	digitalWrite(ledInfos[index].gpio, ledInfos[index].state);
}

bool handleLEDRequest(const char * req) {
	String strReq = req;
	int index = strReq.toInt();
	if (index < 0 || index >= N_LED)
		return false;
	strReq = strReq.substring(strReq.indexOf("/")+1);
	if (strReq.startsWith("POLL/")) {
		ledInfos[index].blink = -1;
		handlePollInfoRequest(strReq.substring(5).c_str(), &(ledInfos[index].pollInfo));
		ledInfos[index].blink_on_ms = ledInfos[index].pollInfo.poll_ms;
		return true;
	}
	if (strReq.endsWith("ON")) {
		ledInfos[index].blink = 0;
		ledInfos[index].state = HIGH;
	}
	else if (strReq.endsWith("OFF")) {
		ledInfos[index].blink = 0;
		ledInfos[index].state = LOW;
	}
	else
		return false;
	return true;
}


/*
 * Strip led
 */

bool showGradient(int index, int src, int dst, CRGB srcrgb, CRGB dstrgb) {
	if (src < 0 || src >= stripledCount(&stripledInfos[index]))
		return false;
	if (dst <= src || dst >= stripledCount(&stripledInfos[index]))
		return false;
	int dr = dstrgb.r-srcrgb.r, dg = dstrgb.g-srcrgb.g, db = dstrgb.b-srcrgb.b;
	for (int i=src; i<=dst; i++) {
		stripledInfos[index].stripP->getLeds()[i] = CRGB(min(255,max(0,dstrgb.r - dr*(dst-i)/(dst-src))), min(255,max(0,dstrgb.g - dg*(dst-i)/(dst-src))), min(255,max(0,dstrgb.b - db*(dst-i)/(dst-src))));
	}
  return true;
}


bool showRainbow(int index, int src, int dst, int bright) {
	if (src < 0 || src >= stripledCount(&stripledInfos[index]))
		return false;
	if (dst <= src || dst >= stripledCount(&stripledInfos[index]))
		return false;
  return showGradient(index, src, dst/3, CRGB(bright, 0, 0), CRGB(0, bright, 0))
    && showGradient(index, dst/3, 2*dst/3, CRGB(0, bright, 0), CRGB(0, 0, bright))
    && showGradient(index, 2*dst/3, dst, CRGB(0, 0, bright), CRGB(bright, 0, 0));
}


bool showTemperatureGradient(int index, int src, int dst, int bright, int temp, int maxtemp) {
	if (src < 0 || src >= stripledCount(&stripledInfos[index]))
		return false;
	if (dst <= src || dst >= stripledCount(&stripledInfos[index]))
		return false;
  int nleds = dst - src;
  int nshow = min(nleds, min(temp, maxtemp) * nleds / maxtemp);
  for (int i=0; i<N_TEMPERATURE_COLORS-1; i++) {
    showGradient(index, 
      src+i+(i*nleds)/N_TEMPERATURE_COLORS, 
      i+2<N_TEMPERATURE_COLORS ? src+i+((i+1)*nleds)/N_TEMPERATURE_COLORS : dst,
      CRGB(temperatureColors[i].r*bright, temperatureColors[i].g*bright, temperatureColors[i].b*bright), 
      CRGB(temperatureColors[i+1].r*bright, temperatureColors[i+1].g*bright, temperatureColors[i+1].b*bright));
  }
  for (int i=dst; i>src + nshow; i--)
    stripledInfos[index].stripP->getLeds()[i] = RGB_BLACK;
  return true;
}


bool showTemperature(int index, int src, int temp) {
	temp = max(-10,min(50,temp+TEMPERATURE_DELTA));
  int nled= 1+(temp+9)%10;
	int icol = max(1+(temp-1)/10,0);
  CRGB rgb = temperatureColors[icol];
  if (temp < 0) {
    nled = 10 - nled;
    rgb = temperatureColors[0];
  }
  else if (temp == 0)
    rgb = CRGB(2,2,2);
  int i = src;
  while (i<src + nled)
    stripledInfos[index].stripP->getLeds()[i++] = rgb;
	while (i<src + 10)
    stripledInfos[index].stripP->getLeds()[i++] = RGB_BLACK;
  return true;
}


/*
 * Message text
 */

void updateMessageScroll(int index) {
	if (!updatePollInfo(&(messageInfos[index].pollInfo)))
		return;
  if (stripledInfos[index].stripP->getTextWidth() < stripledInfos[index].stripP->getWidth())
    return;
	messageInfos[index].offset = messageInfos[index].offset + 1;
	if (messageInfos[index].offset >= stripledInfos[index].stripP->getTextWidth())
		messageInfos[index].offset = -messageInfos[index].fontP->getWidth()*MSG_SCROLL_CHARS;
	stripledInfos[index].stripP->displayText(messageInfos[index].offset);
}

void updateMessageText(int index, String text) {
	messageInfos[index].text = text;
	messageInfos[index].offset = 0;
	stripledInfos[index].stripP->setText(text);
	if (stripledInfos[index].stripP->getTextWidth() > stripledInfos[index].stripP->getWidth())
		messageInfos[index].offset = -messageInfos[index].fontP->getWidth()*MSG_SCROLL_CHARS;
	stripledInfos[index].stripP->displayText(messageInfos[index].offset);
}

void updateMessageAlign(int index, int align) {
	stripledInfos[index].stripP->setAlignment(align);
	messageInfos[index].offset = 0;
	stripledInfos[index].stripP->displayText(messageInfos[index].offset);
}

void updateMessageLine(int index, int line) {
	stripledInfos[index].stripP->setLine(line);
	stripledInfos[index].stripP->displayText(messageInfos[index].offset);
}

void updateMessageBg(int index, CRGB bg) {
	stripledInfos[index].stripP->setBgColor(bg);
	stripledInfos[index].stripP->displayText(messageInfos[index].offset);
}

void updateMessageFg(int index, CRGB fg) {
	stripledInfos[index].stripP->setFgColor(fg);
	stripledInfos[index].stripP->displayText(messageInfos[index].offset);
}


/*
 * Animation
 */

void rotateStripledDisplay(int index) {
	CRGB carry = stripledInfos[index].stripP->getLeds()[0];
	for (int i=0; i<stripledCount(&stripledInfos[index])-1; i++) {
		stripledInfos[index].stripP->getLeds()[i] = stripledInfos[index].stripP->getLeds()[i+1];
	}
	stripledInfos[index].stripP->getLeds()[stripledCount(&stripledInfos[index])-1] = carry;
}

void updateCharcodes(int index) {
	int w = stripledInfos[index].stripP->getWidth();
	int h = stripledInfos[index].stripP->getHeight();
	CRGB bg = RGB_BLACK;
	CRGB fg = RGB_FRONT;
	stripledInfos[index].stripP->fillBitmap(0, 0, w, h, bg);
#ifdef STRIPLED_SCREEN
	stripledInfos[index].stripP->setFont(&fixedMedium_4x6);
	stripledInfos[index].stripP->setText(String(charcodesInfos[index].charNext));
	stripledInfos[index].stripP->renderText(0,0,fg);
	stripledInfos[index].stripP->setFont(messageInfos[index].fontP);
	stripledInfos[index].stripP->setText(String((char) charcodesInfos[index].charNext));
	stripledInfos[index].stripP->renderText(
		w - (messageInfos[index].fontP->getWidth() + 1), 
		(h - messageInfos[index].fontP->getHeight()) / 2, 
		fg);
#endif
	stripledInfos[index].stripP->displayBitmap();
#ifdef STRIPLED_SCREEN
	stripledInfos[index].stripP->setAlignment(messageInfos[index].align);
	if (charcodesInfos[index].charNext >= charcodesInfos[index].charEnd)
		charcodesInfos[index].animInfoP->kind = ANIM_NONE;
	charcodesInfos[index].charNext++;
#endif
}

void resetSprites(int index) {
	for (int iSprite = 0; iSprite < spritesInfos[index].nSprites; iSprite++) {
		spritesInfos[index].spriteAnimations[iSprite].phase = 0;
		for (int iPhase = 0; iPhase < spritesInfos[index].spriteAnimations[iSprite].nPhases; iPhase++) {
			SPRITE_ANIM_Phase * animPhaseP = &spritesInfos[index].spriteAnimations[iSprite].animPhases[iPhase];
			animPhaseP->currStep = 0;
			animPhaseP->x = animPhaseP->x0;
			animPhaseP->y = animPhaseP->y0;
		}
	}
}

void updateSprites(int index) {
	int w = stripledInfos[index].stripP->getWidth();
	int h = stripledInfos[index].stripP->getHeight();
	CRGB bg = RGB_BLACK;
	stripledInfos[index].stripP->fillBitmap(0, 0, w, h, bg);
	spritesInfos[index].animInfoP->kind = ANIM_NONE;
	for (int iSprite = 0; iSprite < spritesInfos[index].nSprites; iSprite++) {
		if (spritesInfos[index].spriteAnimations[iSprite].phase >= 0) {
			spritesInfos[index].animInfoP->kind = ANIM_SPRITES;
			SPRITE_ANIM_Phase * animPhaseP = &spritesInfos[index].spriteAnimations[iSprite].animPhases[spritesInfos[index].spriteAnimations[iSprite].phase];
			SPRITEState * spriteStateP = &animPhaseP->spriteStates[animPhaseP->currStep % animPhaseP->nStates];
			stripledInfos[index].stripP->renderXpm(animPhaseP->x, animPhaseP->y, 
				spriteStateP->XBMInfoP->w, spriteStateP->XBMInfoP->h,
				spriteStateP->XBMInfoP->charBytes,
				spriteStateP->crgb);
			animPhaseP->x += animPhaseP->dx;
			animPhaseP->y += animPhaseP->dy;
			animPhaseP->currStep++;
			if (animPhaseP->nStep > 0 && animPhaseP->currStep >= animPhaseP->nStep) {
				spritesInfos[index].spriteAnimations[iSprite].phase++;
				if (spritesInfos[index].spriteAnimations[iSprite].phase >= spritesInfos[index].spriteAnimations[iSprite].nPhases)
					spritesInfos[index].spriteAnimations[iSprite].phase = -1;
			}
		}
	}
	stripledInfos[index].stripP->displayBitmap();
}

void updateAnimation(int index) {
	if (animInfos[index].kind == ANIM_NONE || !updatePollInfo(&(animInfos[index].pollInfo)))
		return;
	switch (animInfos[index].kind) {
		case ANIM_ROTATE:
			rotateStripledDisplay(animInfos[index].strip_index);
			break;
		case ANIM_CHARCODES:
			updateCharcodes(animInfos[index].strip_index);
			break;
		case ANIM_SPRITES:
			updateSprites(animInfos[index].strip_index);
			break;
		case ANIM_TEMPERATURE:
			showTemperature(i_stripled, 0, (int)temperatureInfos[0].dhtP->readTemperature());
			break;
	}
}


/*
 * Handle REST commands
 */

String decodeUrl(String encoded) {
	String decoded = "";
	int i = 0;
	int j = encoded.indexOf("%", i);
	while (j >= 0) {
		decoded += encoded.substring(i,j) + String((char)strtol(encoded.substring(j+1,j+3).c_str(), NULL, 16));
		i=j+3;
		j = encoded.indexOf("%", i);
	}
	decoded += encoded.substring(i);
	return decoded;
}

bool handleSERIALRequest(const char * req) {
	String strReq = req;
	int index = strReq.toInt();
	if (index < 0 || index >= N_SERIAL)
		return false;
	String strMsg = decodeUrl(strReq.substring(strReq.indexOf("/SEND/")+6));
	if (!serialInfos[index].software)
		Serial.println(strMsg);
	return true;
}

bool handleSTRIPRequest(const char * req) {
	String strReq = req;
	int index = strReq.toInt();
	if (index < 0 || index >= N_STRIPLED)
		return false;
	i_stripled = index;
	index = strReq.indexOf("/");
	if (index > -1)
		return dispatchHttpRequest(strReq.substring(index+1).c_str());
	return true;
}

bool handleFONTRequest(const char * req) {
#ifdef STRIPLED_SCREEN
	String strReq = req;
	int index = strReq.toInt();
	if (index < 0 || index >= N_FONT)
		return false;
	messageInfos[i_message].fontP = fontPtrs[index];
	stripledInfos[i_message].stripP->setFont(messageInfos[i_message].fontP);
	updateMessageText(i_message, messageInfos[i_message].text);
	return true;
#else
	return false;
#endif
}

bool handleCHARCODESRequest(const char * req) {
	String strReq = req;
	charcodesInfos[i_message].charNext = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	charcodesInfos[i_message].charEnd = strReq.toInt();
	return true;
}

bool handleSTRIPLEDRequest(const char * req) {
	String strReq = req;
	int index = strReq.toInt();
	if (index < 0 || index >= stripledCount(&stripledInfos[i_stripled]))
		return false;
	strReq = strReq.substring(strReq.indexOf("/")+1);
	if (strReq.startsWith("RGB/")) {
		CRGB rgb = (uint32_t) strtol(strReq.substring(4).c_str(), NULL, 16);
		stripledInfos[i_stripled].stripP->getLeds()[index] = rgb;
		return true;
	}
	else
		return false;
	return true;
}

bool handleTEMPERATURERequest(const char * req) {
	String strReq = req;
	int src = strReq.toInt();
	if (strReq.indexOf("/") < 0)
		return showTemperature(i_stripled, src, (int)temperatureInfos[0].dhtP->readTemperature());
	strReq = strReq.substring(strReq.indexOf("/")+1);
	int dst = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	int bright = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	int maxtemp = strReq.toInt();
  return showTemperatureGradient(i_stripled, src, dst, bright, (int)temperatureInfos[0].dhtP->readTemperature(), maxtemp);
}

bool handleRAINBOWRequest(const char * req) {
	String strReq = req;
	int src = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	int dst = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	int bright = strReq.toInt();
  return showRainbow(i_stripled, src, dst, bright);
}

bool handleGRADIENTRequest(const char * req) {
	String strReq = req;
	int src = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	CRGB srcrgb = (uint32_t) strtol(strReq.substring(0,6).c_str(), NULL, 16);
	strReq = strReq.substring(strReq.indexOf("/")+1);
	int dst = strReq.toInt();
	strReq = strReq.substring(strReq.indexOf("/")+1);
	CRGB dstrgb = (uint32_t) strtol(strReq.substring(0,6).c_str(), NULL, 16);
  return showGradient(i_stripled, src, dst, srcrgb, dstrgb);
}

bool handleFILLRequest(const char * req) {
	String strReq = req;
	unsigned int x0 = strReq.toInt();
	if (x0 < 0 || x0 >= stripledInfos[i_message].stripP->getWidth())
		return false;
	strReq = strReq.substring(strReq.indexOf("/")+1);
	unsigned int y0 = strReq.toInt();
	if (y0 < 0 || y0 >= stripledInfos[i_message].stripP->getHeight())
		return false;
	strReq = strReq.substring(strReq.indexOf("/")+1);
	unsigned int dx = strReq.toInt();
	if (dx < 1 || dx > stripledInfos[i_message].stripP->getWidth()-x0)
		return false;
	strReq = strReq.substring(strReq.indexOf("/")+1);
	unsigned int dy = strReq.toInt();
	if (dy < 1 || dy > stripledInfos[i_message].stripP->getHeight()-y0)
		return false;
	strReq = strReq.substring(strReq.indexOf("/")+1);
	CRGB rgb = (uint32_t) strtol(strReq.substring(0,6).c_str(), NULL, 16);
	stripledInfos[i_message].stripP->fillBitmap(x0, y0, dx, dy, rgb);
	stripledInfos[i_message].stripP->displayBitmap();
	return true;
}

bool handleANIMRequest(const char * req) {
	String strReq = req;
	animInfos[i_stripled].kind = ANIM_NONE;
	if (strReq == "ROTATE") {
		animInfos[i_stripled].kind = ANIM_ROTATE;
		animInfos[i_stripled].pollInfo.poll_ms = ANIM_ROTATE_MS;
	}
	else if (strReq == "CHARCODES") {
		animInfos[i_stripled].kind = ANIM_CHARCODES;
		animInfos[i_stripled].pollInfo.poll_ms = ANIM_CHARCODES_MS;
	}
	else if (strReq == "SPRITES") {
		updateMessageText(i_message, "");
		animInfos[i_stripled].kind = ANIM_SPRITES;
		animInfos[i_stripled].pollInfo.poll_ms = ANIM_SPRITES_MS;
		resetSprites(i_stripled);
	}
	else if (strReq == "TEMPERATURE") {
		animInfos[i_stripled].kind = ANIM_TEMPERATURE;
		animInfos[i_stripled].pollInfo.poll_ms = ANIM_TEMPERATURE_MS;
	}
	return true;
}

bool handleMSGRequest(const char * req) {
	String strReq = req;
	String strMsg = decodeUrl(strReq.substring(strReq.indexOf("/")+1));
	updateMessageText(i_message, strMsg);
#ifdef STRIPLED_SCREEN
	displayingIpAddress = false;
#endif
	return true;
}

bool handleSCROLLRequest(const char * req) {
	return handlePollInfoRequest(req, &(messageInfos[i_message].pollInfo));
}

bool handleALIGNRequest(const char * req) {
	String strReq = req;
	if (strReq == "CENTER")
		updateMessageAlign(i_message, ALIGN_CENTER);
	else if (strReq == "LEFT")
		updateMessageAlign(i_message, ALIGN_LEFT);
	else if (strReq == "RIGHT")
		updateMessageAlign(i_message, ALIGN_RIGHT);
	else
		return false;
	return true;
}

bool handleLINERequest(const char * req) {
	String strReq = req;
	updateMessageLine(i_message, strReq.toInt());
	return true;
}

bool handleBGRequest(const char * req) {
	String strReq = req;
	CRGB rgb = (uint32_t) strtol(strReq.substring(0,6).c_str(), NULL, 16);
	updateMessageBg(i_message, rgb);
	return true;
}

bool handleFGRequest(const char * req) {
	String strReq = req;
	CRGB rgb = (uint32_t) strtol(strReq.substring(0,6).c_str(), NULL, 16);
	updateMessageFg(i_message, rgb);
	return true;
}

bool handleSSIDChangeRequest(const char * req) {
	String strReq = req;
	int networkReq = strReq.toInt();
	if (networkReq < 0 || networkReq >= N_NETWORKS)
		return false;
	i_network = networkReq;
	return wifiNetConnect(&networks[i_network], WIFI_CONNECT_RETRY);
}

bool handleSSIDRequest() {
	if (i_network < 0 || i_network >= N_NETWORKS)
		return false;
	messageInfos[i_message].align = ALIGN_LEFT;
	stripledInfos[i_message].stripP->setBgColor(RGB_BLACK);
	stripledInfos[i_message].stripP->setFgColor(CRGB(1,0,2));
	updateMessageText(i_message, networks[i_network].SSID);
	return true;
}

bool handleIPRequest() {
	if (i_network < 0 || i_network >= N_NETWORKS)
		return false;
	messageInfos[i_message].align = ALIGN_LEFT;
	stripledInfos[i_message].stripP->setBgColor(RGB_BLACK);
	stripledInfos[i_message].stripP->setFgColor(CRGB(0,1,2));
	updateMessageText(i_message, networks[i_network].address.toString());
	return true;
}



/*
 * HTTP request main dispatch
 */

void replyHttpSuccess(String strResult) {
	wifiClient.println("HTTP/1.1 200 OK");
	wifiClient.println("Content-Type: text/plain");
	wifiClient.println("Access-Control-Allow-Origin: *");
	wifiClient.println("Connection: close");
	wifiClient.println();
	wifiClient.print(strResult);
	wifiClient.println();
}

void replyHttpError(String strError) {
	wifiClient.println("HTTP/1.1 400 Bad Request");
	wifiClient.println("Access-Control-Allow-Origin: *");
	wifiClient.println();
	wifiClient.print(strError);
	wifiClient.println();
}

void replyJsonStatus(String jsonStatus) {
	wifiClient.println("HTTP/1.1 200 OK");
	wifiClient.println("Content-Type: application/json");
	wifiClient.println("Access-Control-Allow-Origin: *");
	wifiClient.println("Connection: close");
	wifiClient.println();
	wifiClient.print(jsonStatus);
	wifiClient.println();
}

bool dispatchHttpRequest(const char * req) {
  String strReq = req;
	bool result = false;
	if (strReq.startsWith("LED/"))
		result = handleLEDRequest(strReq.substring(4).c_str());
	else if (strReq.startsWith("SERIAL/"))
		result = handleSERIALRequest(strReq.substring(7).c_str());
	else if (strReq.startsWith("STRIP/"))
		result = handleSTRIPRequest(strReq.substring(6).c_str());
	else if (strReq.startsWith("FONT/"))
		result = handleFONTRequest(strReq.substring(5).c_str());
	else if (strReq.startsWith("CHARCODES/"))
		result = handleCHARCODESRequest(strReq.substring(10).c_str());
	else if (strReq.startsWith("STRIPLED/"))
		result = handleSTRIPLEDRequest(strReq.substring(9).c_str());
	else if (strReq.startsWith("TEMPERATURE/"))
		result = handleTEMPERATURERequest(strReq.substring(12).c_str());
	else if (strReq.startsWith("TEMPERATURE"))
		result = showTemperature(i_stripled, 0, (int)temperatureInfos[0].dhtP->readTemperature());
	else if (strReq.startsWith("RAINBOW/"))
		result = handleRAINBOWRequest(strReq.substring(8).c_str());
	else if (strReq.startsWith("RAINBOW"))
		result = showRainbow(i_stripled, 0, stripledCount(&stripledInfos[i_stripled])-1, 16);
	else if (strReq.startsWith("BRIGHT"))
		result = showGradient(i_stripled, 0, stripledCount(&stripledInfos[i_stripled])-1, 0xFFA080, 0xFFFFFF);
	else if (strReq.startsWith("WARM"))
		result = showGradient(i_stripled, 0, stripledCount(&stripledInfos[i_stripled])-1, 0xA03010, 0x804010);
	else if (strReq.startsWith("DIM"))
		result = showGradient(i_stripled, 0, stripledCount(&stripledInfos[i_stripled])-1, 0x040201, 0x020100);
	else if (strReq.startsWith("OFF"))
		result = showGradient(i_stripled, 0, stripledCount(&stripledInfos[i_stripled])-1, 0, 0);
	else if (strReq.startsWith("GRADIENT/"))
		result = handleGRADIENTRequest(strReq.substring(9).c_str());
	else if (strReq.startsWith("FILL/"))
		result = handleFILLRequest(strReq.substring(5).c_str());
	else if (strReq.startsWith("ANIM/"))
		result = handleANIMRequest(strReq.substring(5).c_str());
	else if (strReq.startsWith("MSG/"))
		result = handleMSGRequest(strReq.substring(4).c_str());
	else if (strReq.startsWith("SCROLL/"))
		result = handleSCROLLRequest(strReq.substring(7).c_str());
	else if (strReq.startsWith("ALIGN/"))
		result = handleALIGNRequest(strReq.substring(6).c_str());
	else if (strReq.startsWith("LINE/"))
		result = handleLINERequest(strReq.substring(5).c_str());
	else if (strReq.startsWith("BG/"))
		result = handleBGRequest(strReq.substring(3).c_str());
	else if (strReq.startsWith("FG/"))
		result = handleFGRequest(strReq.substring(3).c_str());
	else if (strReq.startsWith("SSID/"))
		result = handleSSIDChangeRequest(strReq.substring(5).c_str());
	else if (strReq.startsWith("SSID"))
		result = handleSSIDRequest();
	else if (strReq.startsWith("IP"))
		result = handleIPRequest();
	return result;
}

bool handleHttpRequest(const char * req) {
	if (req == NULL)
		return false;
	String strReq = req;
	if (! strReq.startsWith("GET /"))
		return false;
	strReq = strReq.substring(5, strReq.indexOf(" HTTP"));
	if (strReq.startsWith("STATUS")) {
		replyJsonStatus(getJsonStatus());
		return true;
	}
	bool result = dispatchHttpRequest(strReq.c_str());
	if (result)
		replyHttpSuccess(strReq);
	else
		replyHttpError("ERROR");
	return result;
}



/* 
 * XBM font
 */

void drawTextBitmap(BMP* bmp, String text, XBMFont font, unsigned int x0, unsigned int y0, CRGB crgb) {
	unsigned int x = x0;
	for (int i=0; i<text.length(); i++) {
		char c = text.charAt(i);
		for (int j=0; j<font.getWidth(); j++) {
			for (int k=0; k<font.getHeight(); k++)
				if (font.getPixel(c,k,j))
					BMP_SetPixelRGB(bmp, x+j, y0+k, crgb.r, crgb.g, crgb.b);
		}
		x += font.getWidth();
	}
}



/* 
 * Main loop
 */


String getJsonStatus() {;
	String jsonStatus = "{";
	int deviceIndex;
	jsonStatus += "  \"LED\":[";
	for (deviceIndex=0; deviceIndex<N_LED; deviceIndex++) {
		if (deviceIndex) jsonStatus += ",";
		jsonStatus += ledInfos[deviceIndex].state == HIGH ? "1" : "0";
	}
	jsonStatus += "]";
	jsonStatus += ",  \"MSG\":[";
	for (deviceIndex=0; deviceIndex<N_MESSAGE; deviceIndex++) {
		if (deviceIndex) jsonStatus += ",";
		jsonStatus += String("\"") + messageInfos[deviceIndex].text + String("\"");
	}
	jsonStatus += "]";
        jsonStatus += ",  \"TEMPERATURE\":[";
        for (deviceIndex=0; deviceIndex<N_TEMPERATURE; deviceIndex++) {
                float temp = temperatureInfos[deviceIndex].dhtP->readTemperature();
                if (isnan(temp))
                        continue;
                if (deviceIndex) jsonStatus += ",";
                jsonStatus += String(temp);
        }
        jsonStatus += "]";
	jsonStatus += "}";
	return jsonStatus;
}

void updateStatus() {
	int deviceIndex;
	for (deviceIndex=0; deviceIndex<N_LED; deviceIndex++)
		updateLEDStatus(deviceIndex);
	for (deviceIndex=0; deviceIndex<N_STRIPLED; deviceIndex++) {
		updateAnimation(deviceIndex);
	}
#ifdef STRIPLED_SCREEN
	updateMessageScroll(i_message);
#endif
}

void delayWithUpdateStatus(int delay_ms) {
	int start_ms = millis();
	while (millis() - start_ms < delay_ms) {
		updateStatus();
		FastLED.delay(MINIMUM_UPDATE_MS);
	}
}

void delayedWifiClientStop(int start_ms) {
	while (wifiClient && wifiClient.connected() && millis() < start_ms + WIFI_CLIENT_DELAY_MS) {
		updateStatus();
		FastLED.delay(MINIMUM_UPDATE_MS);
	}
	if (wifiClient)
		wifiClient.stop();
}

void loop() {
	int start_loop_ms, connect_ms;
	showGradient(0,0,STRIPLED_W_0-1,RGB_BLACK,RGB_BLACK);
	delayWithUpdateStatus(1000);
	while (!wifiConnect(WIFI_CONNECT_RETRY))
		delayWithUpdateStatus(WIFI_CONNECT_RETRY_DELAY_MS);
	connect_ms = millis();
	setMessageDefaults();
	wifiServer.begin();
	delayWithUpdateStatus(WIFI_SERVER_DELAY_MS);
	while (wifiStatus == WL_CONNECTED) {
		start_loop_ms = millis();
		wifiClient = wifiServer.available();
		if (wifiClient && wifiClient.connected()) {
			delayWithUpdateStatus(WIFI_CLIENT_CONNECTED_DELAY_MS);
			reqBufferIndex = 0;
			while (wifiClient.available() && reqBufferIndex < REQ_BUFFER_SIZE-1) {
				reqBuffer[reqBufferIndex++] = wifiClient.read();
			}
			reqBuffer[reqBufferIndex] = 0;
			handleHttpRequest(reqBuffer);
			delayedWifiClientStop(millis());
		}
		updateStatus();
		pollDelay(MAIN_LOOP_POLL_MS, start_loop_ms);
#ifdef STRIPLED_SCREEN
		if (displayingIpAddress && millis() - connect_ms > CONNECT_MSG_DELAY_MS) {
			updateMessageText(i_message, "");
			displayingIpAddress = false;
		}
#endif
		wifiStatus = WiFi.status();
	}
  Serial.println("WiFi disconnected");
}
