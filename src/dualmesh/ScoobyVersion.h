// Scooby Deck: WadaMesh (GPL-3.0) + dual-mesh time slicing after SquachWatch-CYD
// (GPL-3.0), MeshCore (MIT) and Meshtastic (GPL-3.0) protocols.
#pragma once
#define SCOOBY_DECK_NAME    "Scooby Deck"
#ifndef SCOOBY_DECK_VERSION
#define SCOOBY_DECK_VERSION "2.0.0-dev"   // local untagged builds; CI sets this from the release tag
#endif

// The ASCII banner of the boot screen and (v2) the lock screen.
#define SCOOBY_BANNER \
  " ___  ___ ___   ___  _____   __\n" \
  "/ __|/ __/ _ \\ / _ \\| _ ) \\ / /\n" \
  "\\__ \\ (_| (_) | (_) | _ \\\\ V / \n" \
  "|___/\\___\\___/ \\___/|___/ |_|  \n" \
  "     ___  ___ ___ _  __\n" \
  "    |   \\| __/ __| |/ /\n" \
  "    | |) | _| (__| ' < \n" \
  "    |___/|___\\___|_|\\_\\"
#define SCOOBY_CREDITS "> BASED ON WADAMESH + SQUACHWATCH (GPL-3.0)"
