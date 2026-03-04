#include <Arduino.h>
#include <Wire.h>
#include <avr/wdt.h>

#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>
#include <Adafruit_SHTC3.h>

#include "button_state.h"

#define SCREEN_WIDTH 20
#define SCREEN_HEIGHT 4
#define RELAYPIN 10
#define LEDPIN 11
#define BTNSELECT 9
#define BTNUP 12
#define BTNDOWN 2

byte degrees[8] = {
    0b00110, 
    0b01001, 
    0b00110, 
    0b00000, 
    0b00000, 
    0b00000, 
    0b00000, 
    0b00000 
};

hd44780_I2Cexp _lcd;
Adafruit_SHTC3 _sensor = Adafruit_SHTC3();
uint32_t _interval;
bool _heatOn = false;
float _temp = 24.0;
float _tempMin = 23.8;
float _tempMax = 24.2;
unsigned long _maxHeatTime = 120000; //  only allow the heat to remain on for 1 minute at a time
unsigned long _maxHeatTimeSec = 120;
unsigned long _cooldownTime = 15000; //  if we reach max heat time, cool down this long
unsigned long _cooldownSec = 15;
unsigned long _sensorLast = 0; //  when last was the sensor read
unsigned long _since = 0;      //  when we turned the heater on or off
unsigned long _now = 0;
float _temperature = 0;
float _humidity = 0;
bool _cooldown = false; //  true when cooldown is in effect
bool _cycle = false;    //  whether on not to cycle while heating
bool _ledOn = false;
unsigned long _ledTime = 700; //  led on/off time when blinking
unsigned long _ledLast = 0;   //  last time the led was toggled
unsigned long _lcdLast = 0;   //  last time the display was updated
unsigned long _lcdInterval = 1000;
sensors_event_t _humidityEvent, _tempEvent;
ButtonState _buttonState[] = {ButtonState(), ButtonState(), ButtonState()}; // select, up, down
int _mode = 0;                                                              //  0-none, 1-target temp, 2-max heat time, 3-cooldown time
unsigned long _modeLast = 0;
unsigned long _modeTimeout = 10000;
bool _initialized = false;
int _encoderClk = 0;
int _encoderClkPrev = 0;
int _encoderDt = 0;
int _encoderDtPrev = 0;

bool readSensor();
void evaluateSensor();
void toggleHeater(bool on);
void getButtonStates();
bool EvalState(int index, bool pressed);
void printDefault(float t, float h, bool heatOn);
void printTempMode(float t);
void printHeatMode(unsigned long l);
void printCoolMode(unsigned long l);
void printError();
void onDownPressed();
void onUpPressed();

void setup()
{
    // wdt_enable(WDTO_8S); // Set watchdog timeout to 8 seconds
    Serial.begin(9600);
    Serial.println("Starting...");

    pinMode(LEDPIN, OUTPUT);
    pinMode(RELAYPIN, OUTPUT);
    pinMode(BTNSELECT, INPUT_PULLUP);
    pinMode(BTNUP, INPUT_PULLUP);
    pinMode(BTNDOWN, INPUT_PULLUP);

    //  initialize the display
    _lcd.begin(SCREEN_WIDTH, SCREEN_HEIGHT);
    _lcd.clear();
    _lcd.setCursor(5, 0);
    _lcd.print("Hello");
    _lcd.createChar(0, degrees);

    Serial.println("SHTC3 test");
    if (!_sensor.begin())
    {
        Serial.println("Failed to initialize the sensor");
    }
    _initialized = true;
    _interval = 1000;

    if (_initialized)
    {
        Serial.println("Ready to go");
    }
    else
    {
        Serial.println("Not initialized");
        printError();
    }
}

void loop()
{
    if (!_initialized)
        return;

    //  reset the watchdog on ever successful loop
    wdt_reset();
    _now = millis();

    //  blink the led
    if (!_heatOn && ((_now - _ledLast) > _ledTime))
    {
        _ledOn = !_ledOn;
        _ledLast = _now;
        if (_ledOn)
        {
            digitalWrite(LEDPIN, HIGH);
        }
        else
        {
            digitalWrite(LEDPIN, LOW);
        }
    }
    //  get button state
    getButtonStates();

    //  reset mode
    if ((_now - _modeLast) > _modeTimeout)
    {
        _mode = 0;
    }

    if (((_now - _buttonState[0].Last) < _lcdInterval) || ((_now - _lcdLast) > _lcdInterval))
    {
        _lcdLast = _now;
        _buttonState[0].Last = 0;
        //  update the display
        if (_mode == 0)
        {
            printDefault(_temperature, _humidity, _heatOn);
        }
        else if (_mode == 1)
        {
            printTempMode(_temp);
        }
        else if (_mode == 2)
        {
            printHeatMode(_maxHeatTimeSec);
        }
        else if (_mode == 3)
        {
            printCoolMode(_cooldownSec);
        }
    }

    if (readSensor())
        evaluateSensor();

    delay(10);
}

bool readSensor()
{
    if ((_now - _sensorLast) < _interval)
        return false;

    _sensorLast = _now;
    //  get temperature
    _sensor.getEvent(&_humidityEvent, &_tempEvent);
    if (isnan(_tempEvent.temperature))
    {
        Serial.println(F("Error reading temperature"));
    }
    else
    {
        _temperature = _tempEvent.temperature;
    }
    //  get humidity
    if (isnan(_humidityEvent.relative_humidity))
    {
        Serial.println(F("Error reading humidity"));
    }
    else
    {
        _humidity = _humidityEvent.relative_humidity;
    }

    return true;
}

void evaluateSensor()
{
    if (_heatOn && (_temperature > _tempMax))
    {
        if (_cycle)
        {
            _cycle = false;
        }
        toggleHeater(false);
    }
    else if (!_heatOn && (_temperature < _tempMin))
    {
        if (_cycle)
        {
            if (_cooldown)
            {
                if ((_now - _since) > _cooldownTime)
                {
                    _cooldown = false;
                }
            }
            else
            {
                toggleHeater(true);
            }
        }
        else
        {
            toggleHeater(true);
        }
    }
    else if (_heatOn && ((_now - _since) > _maxHeatTime))
    {
        //  taking too long to get hot so cycle to protect stuff
        _cycle = true;
        _cooldown = true;
        toggleHeater(false);
    }
}

void toggleHeater(bool heatOn)
{
    if (_heatOn == heatOn)
        return;

    if (heatOn)
    {
        digitalWrite(RELAYPIN, HIGH);
        Serial.println("Heater on!");
        digitalWrite(LEDPIN, HIGH);
        _ledOn = true;
    }
    else
    {
        digitalWrite(RELAYPIN, LOW);
        Serial.println("Heater off!");
        digitalWrite(LEDPIN, LOW);
        _ledOn = false;
    }
    _heatOn = heatOn;
    Serial.print("Heat on: ");
    Serial.println(_heatOn);
    _since = _now;
}

void getButtonStates()
{
    bool pressed[] = {false, false, false};
    pressed[0] = (digitalRead(BTNSELECT) == LOW);
    pressed[1] = (digitalRead(BTNUP) == LOW);
    pressed[2] = (digitalRead(BTNDOWN) == LOW);

    for (int i = 0; i < 3; i++)
    {
        if (EvalState(i, pressed[i]))
        {
            if (i == 0)
            {
                Serial.print("Increment Mode: ");
                Serial.println(_mode);
                _mode = (_mode == 3) ? 0 : _mode + 1;
                _modeLast = _now;
            }
            else if (i == 1)
            {
                onUpPressed();
            }
            else if (i == 2)
            {
                onDownPressed();
            }
        }
    }
}

bool EvalState(int index, bool pressed)
{
    //  reset buttons as needed
    //  current state is unpressed, and the debounce time has elapsed
    if (pressed && _buttonState[index].IsPressed && ((_now - _buttonState[index].Start) > _buttonState[index].DEBOUNCE_TIME))
    {
        _buttonState[index].IsPressed = false;
        _buttonState[index].Start = _now;
        _buttonState[index].Last = _now;
        _buttonState[index].IsPressed = false;
    }
    //  check for pressed buttons
    //  current state is pressed, button state is unpressed
    if (pressed && !_buttonState[index].IsPressed)
    {
        _buttonState[index].IsPressed = true;
        _buttonState[index].Start = _now;
        return true;
    }
    return false;
}

void printDefault(float t, float h, bool heatOn)
{
    _lcd.clear();
    _lcd.setCursor(0, 0);
    _lcd.print("Temperature:");
    _lcd.setCursor(0, 1);
    _lcd.print(String(t, 1));
    _lcd.write((uint8_t)0);
    _lcd.print("c");
    _lcd.setCursor(0, 2);
    _lcd.print("Humidity: ");
    _lcd.setCursor(0, 3);
    _lcd.print(String(h, 1));
    _lcd.print("%");

    if (heatOn)
    {
        int x = (_cycle) ? 14 : 16;
        _lcd.setCursor(x, 1);
        String text = (_cycle) ? "cycle" : "on";
        _lcd.print(text);
    }
    else
    {
        _lcd.setCursor(15, 1);
        String text = (_cooldown) ? "cool" : "off";
        _lcd.print(text);
    }
    _lcd.display();
}

void printTempMode(float t)
{
    _lcd.clear();
    _lcd.setCursor(0, 0);
    _lcd.print("Set Temperature");

    _lcd.setCursor(0, 1);
    _lcd.print(String(t, 1));
    _lcd.print(" c");

    _lcd.display();
}

void printHeatMode(unsigned long l)
{
    _lcd.clear();

    _lcd.setCursor(0, 0);
    _lcd.print("Heat Time");

    _lcd.setCursor(0, 1);
    _lcd.print(String(l));
    _lcd.print(" s");

    _lcd.display();
}

void printCoolMode(unsigned long l)
{
    _lcd.clear();

    _lcd.setCursor(0, 0);
    _lcd.print("Cooldown Time");

    _lcd.setCursor(0, 1);
    _lcd.print(String(l));
    _lcd.print(" s");

    _lcd.display();
}

void printError()
{
    _lcd.clear();
    _lcd.setCursor(0, 0);
    _lcd.print("error!");
    _lcd.display();
}

void clear()
{
    _lcd.clear();
    _lcd.display();
}

void onDownPressed()
{
    if (_mode == 1)
    {
        _temp = (_temp <= 0) ? 0 : _temp - 1;
        _tempMax = _temp + 0.2;
        _tempMin = _temp - 0.2;
        _modeLast = _now;
    }
    else if (_mode == 2)
    {
        _maxHeatTimeSec = (_maxHeatTimeSec <= 0) ? 0 : _maxHeatTimeSec - 1;
        if (_maxHeatTimeSec <= _cooldownSec)
            _maxHeatTimeSec = _cooldownSec + 1;
        _maxHeatTime = _maxHeatTimeSec * 1000;
        _modeLast = _now;
    }
    else if (_mode == 3)
    {
        _cooldownSec = (_cooldownSec <= 0) ? 0 : _cooldownSec - 1;
        _cooldownTime = _cooldownSec * 1000;
        _modeLast = _now;
    }
}

void onUpPressed()
{
    if (_mode == 1)
    {
        _temp++;
        _tempMax = _temp + 0.2;
        _tempMin = _temp - 0.2;
        _modeLast = _now;
    }
    else if (_mode == 2)
    {
        _maxHeatTimeSec++;
        _maxHeatTime = _maxHeatTimeSec * 1000;
        _modeLast = _now;
    }
    else if (_mode == 3)
    {
        _cooldownSec++;
        if (_cooldownSec >= _maxHeatTimeSec)
            _cooldownSec = _maxHeatTimeSec - 1;
        _cooldownTime = _cooldownSec * 1000;
        _modeLast = _now;
    }
}
