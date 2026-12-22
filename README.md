# Gustave

A 3D-printed robotic hand with five servos, one per finger. It copies your own hand through a webcam, takes orders over Telegram, and can pick its own gestures with a local AI model.

## What's inside

| Part | What it does | Code |
| --- | --- | --- |
| Firmware | Moves the servos, runs the Telegram bot, the HTTP API and the stream overlay | `firmware/gustave` (C++, ESP32-S3) |
| Vision | Watches your hand through a webcam and sends the matching pose to Gustave | `vision/hand_mirror.py` (Python, OpenCV, MediaPipe through cvzone) |
| Phone app | Opens and closes the hand from an Android phone | `app` (Flutter, Bluetooth LE) |

## Features

- **Hand mirroring:** the webcam script works out which fingers are up and Gustave copies the pose. Tilting an open hand from side to side makes it wave, and showing two hands pauses or resumes the mirroring.
- **Telegram bot:** button menus for gestures, single fingers, grip strength, speed and rock-paper-scissors. The admin can tune each servo's open and closed position from the chat.
- **Local AI:** free text goes to a model running in [Ollama](https://ollama.com), which picks the gesture. In auto mode the model chooses a new gesture every 25 seconds.
- **Stream overlay:** `/overlay` is a transparent page for streaming software. It shows the last gesture and who triggered it.
- **Easy Wi-Fi setup:** on first start the hand opens its own network, `Gustave-AP`, where you enter your Wi-Fi details.

## Hardware

- ESP32-S3 board
- PCA9685 servo driver on I2C: SDA on GPIO 21, SCL on GPIO 48
- Five servos on channels 0 to 4: thumb, index, middle, ring, pinky

The open and closed positions at the top of `gustave.ino` fit my hand. Tune them for yours before the first full grip, so no servo pushes against its end stop.

## Set up the firmware

1. In the Arduino IDE, install ESP32 board support and these libraries: Adafruit PWM Servo Driver, WiFiManager, UniversalTelegramBot and ArduinoJson.
2. In `firmware/gustave`, copy `secrets.example.h` to `secrets.h`. Add your Telegram bot token and the address of the computer running Ollama. Git ignores `secrets.h`.
3. Upload `gustave.ino`, then join the `Gustave-AP` network to connect the hand to your Wi-Fi.

## Run the hand mirroring

```
cd vision
pip install -r requirements.txt
set GUSTAVE_IP=192.168.1.10
python hand_mirror.py
```

Use the IP address the firmware prints on the serial monitor. Press Esc to stop. The script is written for a Windows webcam.

## HTTP API

| Endpoint | What it does |
| --- | --- |
| `/open` `/fist` `/point` `/peace` `/rock` `/bird` `/wave` `/pulse` | Plays one gesture |
| `/pose?b=11001` | Sets all five fingers at once, thumb first: 1 is open, 0 is closed |
| `/mirror?t=0&i=100&m=100&r=50&p=50` | Sets each finger from 0 (open) to 100 (closed) |
| `/finger?idx=1&pct=60` | Moves one finger, from 1 (index) to 4 (pinky) |
| `/grip?pct=50` | Closes the whole hand to a percentage |
| `/rps` | Plays a round of rock-paper-scissors |
| `/auto` | Turns the AI auto mode on or off |
| `/telegram` | Turns the Telegram bot on or off |
| `/status` | Returns the last gesture as JSON |

## Next steps

- [ ] Finish the five-servo rebuild of the hand
- [ ] Build a base for the arm
- [ ] Move the phone app to the HTTP API: it was written for an earlier Bluetooth firmware, and the current one only uses Wi-Fi
- [ ] Limit the bot's `/admin` command to approved chats

## Credits

The printed hand started from a design on Thingiverse. Its files aren't included here.
