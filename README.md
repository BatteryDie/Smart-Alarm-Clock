# Smart Alarm Clock

An ESPHome clock for the Waveshare Pico-Clock-Green with a Raspberry Pi Pico W.
It displays the time and date, uses the onboard DS3231 RTC, and exposes controls
to Home Assistant. The local ESPHome component drives the LED matrix, buttons,
buzzer, and ambient-light sensor.

https://github.com/user-attachments/assets/948f8410-aafe-4f7a-8c61-3750c0b3eec1

## Requirements

- [Waveshare Pico-Clock-Green](https://www.waveshare.com/wiki/Pico-Clock-Green) with [Raspberry Pi Pico W](https://www.waveshare.com/wiki/Raspberry_Pi_Pico_W)
- [Home Assistant](https://www.home-assistant.io/) with [ESPHome](https://esphome.io/)
- 2.4 GHz Wi-Fi network

## Installation

1. Before importing or installing the YAML, open **Secrets** in the ESPHome
   dashboard. Keep your existing `wifi_ssid` and `wifi_password` entries, or add
   them if missing.

   Add a secret named `sac_encryption_key`:

   - For an existing device, reuse its existing API encryption key if available.
     ESPHome's device menu may show it under **Show encryption key**.
   - For a new key, use the generated key on the
     [ESPHome API documentation page](https://esphome.io/components/api/#configuration-variables)
     or run `openssl rand -base64 32`.

   In **Secrets**, select **Add secret**, enter `sac_encryption_key` and the key
   value, then save. Keep the key private. If you change an existing device's
   key, Home Assistant may need the new key to reconnect.
2. In your ESPHome configuration directory, copy `smart-alarm-clock.yaml` and the
   complete `components/pico_clock_green` folder. For the Home Assistant ESPHome
   add-on the layout is:

   ```text
   /config/esphome/
   ├── smart-alarm-clock.yaml
   ├── secrets.yaml
   └── components/
       └── pico_clock_green/
           ├── __init__.py
           ├── pico_clock_green.cpp
           └── pico_clock_green.h
   ```

   Keep the component beside the YAML on the machine that runs ESPHome; copying
   the YAML alone is not enough.
3. Open the configuration in ESPHome and install it. For an initial USB flash,
   hold the Pico's **BOOTSEL** button while connecting USB, then install the
   generated UF2. Later updates can use ESPHome OTA.
4. Add the device through Home Assistant's ESPHome integration if it is not
   discovered automatically.

Home Assistant automatically synchronizes its time to the DS3231. The RTC stores
UTC; ESPHome displays local time using its configured timezone. If the RTC time
is invalid on first boot, the display shows `--:--` until Home Assistant provides
time. With a working backup battery, the RTC retains its time through a power
outage; the Pico itself must be powered for the display and alarm to operate.

## Home Assistant controls

| Entity | Function |
| --- | --- |
| 12-hour format | Switch between 12-hour and 24-hour display. |
| Automatic brightness | Adjust brightness using the onboard light sensor. |
| Display brightness | Manual brightness from 10% to 100%; used when automatic brightness is off. |
| Effective display brightness | Reports the current brightness. |
| Alarm hour and Alarm minute | Set the daily alarm in local time; the hour is always 0-23. |
| Alarm enabled | Enable or disable the alarm. |
| Alarm ringing | Indicates whether the buzzer is currently ringing. |
| Snooze alarm | Snooze a ringing alarm for nine minutes. |
| Message Text and Message Send | Enter and scroll a message on the display. |
| Temperature Unit | Select whether weather is displayed in °C or °F. |
| Set, Up and Down button action | Choose the action for each physical button. |

## Physical buttons

With the clock upright and the display facing you, the three unlabeled buttons
are ordered from top to bottom:

| Position | Button | Default action |
| --- | --- | --- |
| Top | Set | Show date |
| Middle | Up | Alarm toggle |
| Bottom | Down | Automatic brightness |

Choose an action independently for each button in Home Assistant. Short and long
presses both perform the assigned action once on release.

Available actions are **Hour format**, **Alarm toggle**, **Brightness up**,
**Brightness down**, **Automatic brightness**, **Show date**, **Read last
message**, and **Check current weather**. Brightness changes by 10 percentage
points, stops at 10% or 100%, and turns off automatic brightness. Show date
displays the date for five seconds. Read last message replays the most recently
sent message; that sent message is not preserved across a device restart.

While the alarm is ringing, pressing any button snoozes it for nine minutes
instead of performing its assigned action. To dismiss the alarm without snoozing,
turn off **Alarm enabled** in Home Assistant; turn it back on for future alarms.
Set the alarm time using Home Assistant.

## FAQ

- **Does the alarm work when the Pico is powered off?**
  - No, the alarm only functions while the Pico is powered. Settings are not preserved across a reboot or power loss.

- **What characters can I send in a message?**
  - Message Text accepts at most 140 characters. Message Send removes punctuation, symbols, and non-English characters, then scrolls the supported text once using the uppercase display font. Spaces, English letters, and numbers are preserved.

- **How is weather displayed?**
  - Weather uses the Home Assistant entity `weather.forecast_home`, the usual name for a Met.no installation configured for Home. If the entity has another ID, replace it for all three weather imports in the YAML. The condition and rounded current temperature scroll together, for example `Mostly cloudy 2°C`. The imported temperature is converted according to Temperature Unit.

## Credits and licensing

Hardware pin assignments and display behavior were informed by the
[Waveshare's wiki for the Pico-Clock-Green](https://www.waveshare.com/wiki/Pico-Clock-Green)
and demo. The display-scanning implementation includes material adapted from
the demo; its BSD-3-Clause attribution and terms are in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Except for the third-party material identified above, original work in this
repository is licensed under the MIT License; see [LICENSE](LICENSE) for details.
