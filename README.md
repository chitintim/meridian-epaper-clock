# Meridian E-paper Clock

A low-power clock, Chinese calendar, and weather display for the **Seeed reTerminal E1001**. It runs directly on the device with **no server, account, API key, or companion app**.

![Emulated device preview](docs/images/device-preview.png)

*This is an emulator rendering of the firmware’s actual 800 × 480 layout, not a photograph.*

## Features

- Large 12-hour clock with Chinese period, date, weekday, and lunar date
- Current temperature and conditions, high/low temperatures, rain indication, and three forecast days with icons
- Onboard SHT4x indoor temperature and humidity
- Direct HTTPS weather from [Open-Meteo](https://open-meteo.com/), cached offline for up to 18 hours
- Fixed city presets, custom coordinates, or optional approximate IP-based location
- Independent UTC offset from UTC−12 to UTC+14 in one-hour steps
- Wi-Fi setup and settings through a phone-hosted captive web page
- Regional e-ink updates for the clock, weather, indoor readings, and battery
- RTC-backed time and deep sleep between minute updates

## Hardware

- Seeed reTerminal E1001, 7.5-inch monochrome 800 × 480 e-paper
- ESP32-S3 with PSRAM
- PCF8563 real-time clock
- SHT4x temperature/humidity sensor
- Three physical buttons: left white, right white, and green

The firmware is specifically for the E1001. It does not auto-detect other panels.

## Build and flash

Install [PlatformIO](https://platformio.org/), then connect the E1001 with a USB data cable:

```sh
pio run -e reterminal_e1001
pio run -e reterminal_e1001 -t upload --upload-port /dev/cu.usbserial-110
```

Replace the upload port with the port shown by:

```sh
pio device list
```

On Windows this is typically `COM3` or similar; on Linux it is commonly `/dev/ttyUSB0`.

## Controls

| Action | Result |
| --- | --- |
| Short green press | Refresh weather over Wi-Fi |
| Hold green for 2 seconds | Open settings; hold again to exit |
| Left / right white in settings | Move between Location, UTC offset, Weather, and Done |
| Short green in settings | Change the selected option or confirm Done |
| Both white buttons for 5 seconds | Open the Wi-Fi setup page |
| KEY0 + KEY2 while powering on | Also open Wi-Fi setup |

Settings automatically return to the clock after two minutes without input. Weather and UTC changes are saved in flash.

![Settings preview](docs/images/settings.png)

## Phone setup

On first boot without a stored network, the clock creates a password-protected Wi-Fi access point named `Meridian-XXXX`. The screen shows two QR codes:

1. Join the clock’s Wi-Fi network.
2. Open the setup page, or visit `http://192.168.4.1/`.

The self-contained page configures Wi-Fi, weather, location, and UTC offset. It loads no external scripts, fonts, images, or analytics. Wi-Fi passwords stay on the device and are never returned to the page.

![Wi-Fi setup preview](docs/images/wifi-setup.png)

## Location and time

Weather location choices in the phone page are:

- Automatic: one request to `https://ipwho.is/` per boot, using the last saved coordinates if it fails
- Hong Kong, Tokyo, Singapore, London, New York, Los Angeles, or Sydney
- Custom latitude, longitude, and display name

Automatic location is an **approximate IP-based city estimate, not GPS or Wi-Fi positioning**. It is opt-in and does not run continuously. The clock otherwise uses the saved Hong Kong coordinates.

The UTC offset is independent of weather location. Hong Kong is `+8`. Fixed UTC offsets do not apply daylight-saving changes, so choose the current offset when needed.

## Refresh and power behavior

- The RTC keeps time while the ESP32 deep-sleeps.
- A minute wake writes both the complete previous image and the complete new image to the panel controller, then refreshes only the clock window. This prevents random pixels outside the window.
- Weather, indoor readings, and battery changes use separate top and bottom regional windows with the same old/new image rebase.
- Full refreshes occur after flashing or settings, when panel history is unknown, every 30 minutes or 30 windows, and for non-clock content changes. These are required by the currently proven stable panel policy.
- Weather is fetched hourly. Indoor readings are sampled hourly by day and every six hours at night; battery is displayed in 5% steps.
- Wi-Fi is turned off between requests.

Actual battery life depends on signal quality, temperature, and the battery’s condition.

## Regenerate the previews

The previews are produced by the same layout, fonts, icons, QR generator, weather parser, lunar table, and monochrome rasterizer used by the firmware:

```sh
python3 -m pip install Pillow
tools/render_previews.sh
```

The command also checks that a minute change selects the clock window and that dynamic content selects the stable full-refresh path.

## Project layout

- `src/main.cpp` — wake cycle, settings, weather caching, and button handling
- `src/eink/` — layout, fonts, rasterizer, QR screens, and UC8179 panel driver glue
- `src/platform/` — RTC, sensor bus, Wi-Fi, configuration, and captive portal
- `lib/core/` — weather, time, lunar calendar, Wi-Fi, and portal logic
- `tools/` — host-side preview renderer

## Privacy and network services

There is no custom backend and no telemetry. Normal operation contacts only:

- `api.open-meteo.com` for weather
- `pool.ntp.org` or `time.cloudflare.com` when clock synchronization is needed
- `ipwho.is` only when automatic location is enabled, at most once per boot

HTTPS uses the Arduino ESP32 built-in CA certificate bundle.

## Credits and licenses

- Weather data: [Open-Meteo](https://open-meteo.com/)
- Optional IP geolocation: [ipwho.is](https://ipwho.is/)
- Lunar calendar table: Hong Kong Observatory calendar data, covering 2023–2051
- Bitmap glyphs: Noto Sans TC, distributed under the SIL Open Font License; see `LICENSE-NotoSansTC-OFL.txt`
- Panel driver: [GxEPD2](https://github.com/ZinggJM/GxEPD2)
- JSON: [ArduinoJson](https://arduinojson.org/)
- QR codes: [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library)

Project source is available under the MIT License; see `LICENSE`. Third-party libraries retain their own licenses.
