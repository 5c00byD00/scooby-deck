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
