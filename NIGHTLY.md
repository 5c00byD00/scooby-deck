### What's new in this batch

Flash the **merged bin at 0x0** (erase first): each nightly is a fresh wipe-and-flash.

- **GPS / location:** the onboard GPS is on. **SETUP > LOCATION** (hotkey **G**) shows fix status
  (NO DATA / SEARCHING / 2D / 3D FIX), satellites, latitude, longitude, altitude, last fix, GPS
  UTC time and how much NMEA data has come in, live. A steady fix sets the deck's clock (the
  CLOCK row and SETUP > TIME then say **GPS**). Your own position stays private by default:
  **SHARE POSITION** (OFF / AREA ~730 m / EXACT) sends it on the TASTIC primary channel every
  15 min while there is a fix. The deck stays CLIENT_MUTE: other nodes' positions are never
  rebroadcast, and MeshCore adverts still carry no location. First fix outdoors takes 1-5 min.
- **LINK / SIGNAL page:** **SETUP > LINK / SIGNAL** (hotkey **L** from anywhere when not typing)
  shows the last frame heard on each mesh, live: SNR, RSSI, a signal bar with the margin above
  the LoRa floor for the spreading factor (WEAK / FAIR / GOOD / STRONG), hops, route type,
  packet type, and the path. MeshCore paths are named by repeater where the key prefix matches
  a contact (e.g. `PATH MidtownR>4F`); Meshtastic shows hops used of the hop start, sender, and
  the relaying node (`VIA ..7c`, named when known). The last frame we sent on each mesh is at
  the bottom.
- **SELF TEST:** **SETUP > SELF TEST** checks the hardware with PASS / FAIL and the measured
  value: LoRa radio (frequencies, noise floor; read-only, nothing is sent), GPS (fix and
  satellites), display, keyboard, trackball and touch (press, roll and tap to pass), speaker
  (a short TERM BELL, skipped when alerts are SILENT), battery (volts and %), SD card (mount and
  list), WiFi/BT radios present, memory, and the partition the firmware runs from (shows
  whether M5 Launcher started it). **RUN AGAIN** repeats it.
- **MeshCore first:** in SETUP, **3 MESHCORE** now comes before **4 MESHTASTIC**, and the
  LISTENING TO setting cycles **MESHCORE > MESHTASTIC > BOTH**. CORE was already first
  everywhere else: on boot the deck lands on HOME with **[ CORE ]** selected, the HOME buttons,
  the unread counts (header `[3]`, lock screen, HOME `[MSGS]`), SETUP > ALERTS and the
  LINK / SIGNAL page all list CORE ahead of TASTIC. Nothing changes for the listening mode you
  have saved (BOTH out of the box), and Meshtastic stays fully working as the second mesh.
  Position sharing on TASTIC is still OFF by default.
