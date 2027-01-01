# Local dashboard

Boards on mains power stay awake, with or without the TFT. Connect to the board's TAC_dash_XXXX access point and open
http://192.168.4.1/ in a browser. The page works offline. Access ends when the
board sleeps. Anyone with network access to this local server can read the
measurements, connection status, station SSID (WiFi mode) and event history.

The firmware embeds data/dashboard.html at build time. GET /api/status returns
a single cached snapshot. The browser polls every five seconds. Radio windows
take priority and may delay a response. The countdown is an estimate.
The charts retain up to 13 distinct samples observed by this browser tab.
Reloading the page starts the charts over.

The last 50 events and counters are in RAM and reset at boot, including deep
sleep wake. Clear view hides earlier events in the current page. Download
exports visible entries with uptime timestamps. RX1 and RX2 indicate receive
windows. A transmitted uplink alone does not establish delivery to TTN.

Enable Log to SD Card in setup to record local data. Capacity and write status
are updated during logging. Free space is queried on mains after a successful
write. No card is mounted by the dashboard itself.

The separate HTML_Test/dashboard.html uses simulated data for design reviews.
It is not embedded in firmware.
