# Muse voice on the M5Stack Cardputer ADV

Hold **Space** or **GO** while you speak, then release to send a voice note. The Cardputer shows Muse's reply and reads it through the built-in speaker. After pairing, the Cardputer talks to Muse over Wi-Fi and can run with the phone away. Use **Esc** to go back, **Enter** to select, and the keyboard arrows to navigate.

## Build, flash, and pair

Install and activate **ESP-IDF 6.0.3** using the [ESP32 build instructions](../README.md#1-install-esp-idf-v603). Connect the Cardputer ADV via USB and substitute its serial port in the commands below. Run these from the repository root.

```sh
cd esp32
tools/muse/board.sh build cardputer-adv
tools/muse/board.sh flash cardputer-adv /dev/cu.usbmodemXXXX
python tools/muse/provision-sdk-token.py /dev/cu.usbmodemXXXX
```

Create your own [Muse Gadget SDK token](https://gadgets.muse.ai/settings/sdk-tokens) and enter it at the hidden USB provisioning prompt. The script stores it on the device. Keep serial monitors closed during provisioning. If you intend to share a build, follow the [SDK token guidance](../README.md#2-build) to avoid embedding credentials.

In the Muse app, enable **Allow community devices** in the device developer settings. Choose **Add Device**, follow the Wi-Fi setup prompts, and confirm pairing on the Cardputer with **Enter**.

## Enable Cartesia speech

The default local English voice works without a Cartesia account. For Cartesia speech, create your own API key in the [Cartesia dashboard](https://play.cartesia.ai) and run the following from `esp32` with the ESP-IDF Python environment active.

```sh
python tools/muse/provision-cartesia.py /dev/cu.usbmodemXXXX
```

Reply text is sent to Cartesia over HTTPS when a key is configured. To remove it and return to local speech, run the same command with `--clear`. Keep the speaker enabled and its volume above zero. Playback starts after the reply settles.

The Cardputer ADV has no PSRAM. The firmware reserves internal memory for microphone and Muse startup and shares a TLS receive buffer between Muse and Cartesia. Wi-Fi stays connected during speech, and the Muse session reconnects after playback. Cloud playback is limited to 30 seconds per reply. This profile handles voice notes and spoken replies. It does not implement live calls or personal avatar sync.

The 1.0.10 firmware was tested on a paired Cardputer ADV after restart with complete Cartesia replies of 2.80, 17.68, and 17.52 seconds. The tests matched the received audio to speaker-driver writes and checked that Muse reconnected after every reply.
