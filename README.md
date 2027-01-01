# Codex Desk

<p>
  <img src="docs/screens/quiet.png" width="32%" alt="Listening for a reset announcement">
  <img src="docs/screens/expected.png" width="32%" alt="Countdown to an expected reset">
  <img src="docs/screens/detected.png" width="32%" alt="Reset detected on monitored accounts">
</p>

A Wi-Fi display for Codex usage resets on the **Waveshare ESP32-C6-Touch-LCD-1.47 (8 MB)**. It counts down to announced resets and turns green when a reset is detected.

Reset forecasts and confirmations come from **[codex-reset.com](https://codex-reset.com/)**. They reflect the accounts the site monitors. Your own quota may update at a different time. No sign-in or API key is needed. Times use CET/CEST.

## First install over USB

1. Download the **USB.hex** file from the [latest release](https://github.com/ldtnz/codex-desk/releases/latest).
2. Connect the display with a USB data cable. Open [ESP Tool](https://espressif.github.io/esptool-js/) in desktop Chrome or Edge. Under **Program**, choose **460800** baud and click **Connect**.
3. Click **Add HEX File** once and select the downloaded file. Leave the first file row empty and **Erase all** unchecked. Click **Program**, wait for completion, then disconnect and press **RESET**.
4. Join the Wi-Fi network shown on the display. Open [192.168.4.1](http://192.168.4.1/), choose your 2.4 GHz network and select **Save and restart**. To change networks later, hold **BOOT** for 3 seconds and release.

## Update over Wi-Fi

From version 1.3.2, the display checks GitHub at startup and every 6 hours. A small download arrow appears when a newer stable release is available. Double-tap to see the version. You choose when to install it.

1. On the same Wi-Fi network, open [codex-desk.local](http://codex-desk.local/) and use the download link, or get the **OTA.bin** file from the [latest release](https://github.com/ldtnz/codex-desk/releases/latest).
2. Choose that file on the update page and click **Update firmware**. Briefly press **BOOT** when prompted. Keep the display powered until it restarts.

If the page won't open, hold **BOOT** for 3 seconds, release it and join the display's Wi-Fi. Open [192.168.4.1/update](http://192.168.4.1/update) to upload the file.

## Touch controls

- **Double-tap** to open or close details. In details, swipe right to brighten or left to dim.
- **Hold for 3 seconds** to lock the current orientation or resume automatic rotation.
- **Tap four times** to switch to 20% brightness or restore the previous level.

Brightness resets to **2% at midnight** and **100% at 08:00** (CET/CEST). Manual changes last until the next reset.
