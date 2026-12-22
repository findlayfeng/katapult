// The configuration the C-level unit tests compile the firmware sources with.
// Kept minimal on purpose: a test that needs another symbol says so here.
//
// CONFIG_SERIAL_RX_RING is deliberately not defined: rx_ring.h then leaves
// RX_RING_SIZE out, while RX_WINDOW_MAX stays defined from mux.h's
// MUX_HEADER_BYTES + MUX_TUNNEL_FRAME_MAX (130) - the number ring_window_test
// pins.
#ifndef __TEST_AUTOCONF_H
#define __TEST_AUTOCONF_H

#define CONFIG_MUX_SERIAL 1
#define CONFIG_CANSERIAL 0

#endif
