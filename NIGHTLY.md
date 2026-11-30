### What's new in this batch

Flash the **merged bin at 0x0** (erase first): each nightly is a fresh wipe-and-flash.

- **Chat history survives power-off:** MeshCore and Meshtastic messages (channels and DMs,
  sent and received, with their unread marks) are now saved to the deck's flash and come
  back after a reboot or power cycle. The deck keeps the last 128 MeshCore and 96 Meshtastic
  messages, as before; the oldest drop off first. Changes are written within 15 s, and
  straight away when the screen turns off or locks, so lock or sleep the deck before you
  flip the power switch. A DM still waiting for its ACK at power-off shows **[FAIL]** after
  the reboot. Restored Meshtastic messages saved while the clock was unset show their age as
  `?`. Note: the erase step of a nightly reflash wipes this history (and the rest of the
  saved data) too.
- **Message alerts:** new DMs (and, if you choose, @mentions or every message) now get noticed:
  - **Sound** through the built-in speaker, with five retro tones made on the deck: **PAGER CHIRP**
    (the default, at LOW volume), **SMS MORSE**, **TERM BELL**, **ARCADE BLIP** and **BEEPER BOOP**,
    or **SILENT**. Volume LOW / MED / HIGH. At most one tone every 2.5 s on a busy channel.
  - A **banner** at the top for 4 s with the sender and the start of the message (not for the chat
    you're already reading).
  - The screen and keyboard light **flash** (only the keyboard light while the screen is off).
  - **Unread counts** everywhere: `[3]` in the header next to the clock, `[CORE 2]` / `[TASTIC 1]`
    on the HOME buttons.
  - **Locked or screen off:** the deck stays dark by default (tone and keyboard blink only), or wakes
    up if you pick WAKE UP. The lock screen only ever shows how many messages are unread (e.g.
    `3 NEW MESSAGES / CORE 2  TASTIC 1`), never who sent them or what they say. Touch is still
    ignored while locked; a key or the trackball wakes it, holding the trackball 3 s unlocks.
  - Everything is in the new **SETUP > ALERTS** page: alerts on/off, ALERT ON (DMs ONLY / DMs + @ME /
    ALL MSGS), CORE and TASTIC on/off separately, TONE (plays each one as you pick it), VOLUME,
    TEST ALERT, BANNER, FLASH LIGHTS and SCREEN OFF/LOCKED (STAY DARK / WAKE UP). Saved like the
    other settings.
