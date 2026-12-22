#ifndef __MUX_H
#define __MUX_H

#include <stddef.h> // size_t
#include <stdint.h> // uint8_t, uint32_t

// The serial mux: the unit format a shared byte stream carries.
//
// A unit is a checked two-byte header naming an arbitration id, followed by one
// frame - either an unmodified klipper frame or, on an admin channel, one CAN
// admin frame behind a one-byte marker (below). The header's check bits cover
// the frame body's first byte as well as the id, so they read that byte too (the
// header check is three bytes wide; mux.c holds the codeword). The byte stream a
// device reads is therefore either raw frames (a path with one device on it) or
// units (a path with several), and the first byte says which: a header always
// starts with a bit set that no frame length has.
//
// The specification is docs/klippy/developer-manual/mux-protocol.md in
// the klipperx checkout. mux.c holds the encoding, the decoders, the unit
// builders, and the device half that uses them: the identity and node id this
// device answers with, the admin channels it replies on, the id-collision rule,
// and the in-place resolution of an incoming stream (mux_input).
//
// What is katapult's own is the command table the device half answers: katapult
// carries its own CAN admin rows (the CanBoot values, the same bytes as
// generic/canserial.c), while klipper's row names klipper's commands. The two
// are distinguishable because the host addresses one firmware or the other; an
// unknown command byte is dropped in silence on either channel.

// The id a device is addressed by, as arbitration ids: CAN's mapping, and the
// same one the host uses (assign.rs). `mux_arb_id` and `mux_reply_arb_id`
// answer 0 for an id the wire format cannot address (the range is the single
// byte the admin message carries), so 0 is also "not a node's id".
#define MUX_ARB_BASE 0x100
#define MUX_MAX_NODE_ID 0xff
uint32_t mux_arb_id(uint32_t nodeid);
uint32_t mux_reply_arb_id(uint32_t nodeid);
uint32_t mux_node_id_from_arb(uint32_t arb);
int mux_is_reply_arb(uint32_t arb);

// The admin channels, spelled with CAN's own values (generic/canserial.h): the
// ids sit outside the assigned band, the even one listens and the odd one
// answers, and the commands and the response byte mean what they mean there.
// There are two pairs of them and no third, and they differ in how a frame says
// who it is for:
//
//   0x3f0 / 0x3f1  the **broadcast** channel: every device behind every port
//                  hears it, including the ones with no node id yet, so a frame
//                  that names a device carries that name (a uuid).
//   0x3f2 / 0x3f3  the **unicast** channel: the frame's first data byte is the
//                  target's node id, and the answer's first byte is the
//                  answering device's own id - so what a command means never
//                  depends on the arb it arrived on, and `0xff` in that byte
//                  names every device, the id-less boards included.
#define MUX_ADMIN_LISTEN 0x3f0
#define MUX_ADMIN_REPLY 0x3f1
#define MUX_ADMIN_UNICAST 0x3f2
#define MUX_ADMIN_UNICAST_REPLY 0x3f3
#define MUX_CMD_QUERY_UNASSIGNED 0x00
#define MUX_CMD_SET_CANBOOT_NODEID 0x11
#define MUX_CMD_CLEAR_CANBOOT_NODEID 0x12
#define MUX_RESP_NEED_NODEID 0x20

// An admin unit is that shape with the channel's own frame behind the header
// instead of a klipper one:
//
//     [2B header][0x80 | len][data …len bytes…]
//                    ▲          ▲
//                    │          └── one CAN admin frame's data, byte for byte:
//                    │              [cmd][args…] on the broadcast channel,
//                    │              [id][cmd][args…] on the unicast one -
//                    │              nothing added or removed
//                    └── marker: bit 7 set, the low bits how many data bytes
//
// `len` is a byte count, never CAN FD's DLC code: the frame carries 1..=64
// data bytes (MUX_ADMIN_DATA_MAX), so 0x80 alone (len 0) is no frame at all (a
// frame's data begins with its command byte). The marker cannot collide with a
// klipper frame - a frame's first byte is its length, bit 7 clear - which is
// what tells the two kinds of unit apart one byte after the header.
//
// The command table is each firmware's own CAN table, taken over as it stands:
// the bytes below are katapult's CanBoot rows, exactly what
// generic/canserial.c's admin message carries. The two channels carry different
// rows, because they reach different devices: the broadcast one is for the
// id-less boards a naming pass is about, the unicast one for everything a node
// id already addresses.
//
// The broadcast channel, MUX_ADMIN_LISTEN (answers MUX_ADMIN_REPLY): every
// device hears it, including the ones with no id yet. katapult's rows:
//
//   0x00 QUERY_UNASSIGNED      [0x00]              every unassigned device
//                                                  answers [0x20][uuid][app]
//   0x11 SET_CANBOOT_NODEID    [0x11][uuid][id]    the device `uuid` adopts `id`;
//                                                  if another device was handed
//                                                  this device's id, this device
//                                                  gives its id up
//   0x12 CLEAR_CANBOOT_NODEID  [0x12]              the device gives its id up
//
// and one response on it, which is how a scan names what it found:
//
//   0x20 NEED_NODEID           [0x20][uuid][app]   an unassigned device's
//                                                  answer to 0x00, with the
//                                                  application byte MUX_APP_CANBOOT
//
// The unicast channel, MUX_ADMIN_UNICAST (answers MUX_ADMIN_UNICAST_REPLY): the
// frame's first data byte is the target's node id, so one unit reaches the whole
// tree and only the device that byte names acts on it. katapult's rows, every
// one of them after that id byte:
//
//   0x00 QUERY_UNASSIGNED      [id][0x00]          the pointed scan: the device
//                                                  answers [id][0x20][uuid][app],
//                                                  its own id first, on the
//                                                  channel that asked
//
// klipper's row differs: it names the set-id command 0x01 and also knows 0x02
// (REQUEST_BOOTLOADER) and 0x05 (RESTART_DEVICE). katapult is the bootloader
// itself and has no use for either reset, so those bytes - and every other
// unknown byte - are dropped in silence on both channels.
//
// 0x00 on the unicast channel is not 0x00 on the broadcast one, and the two are
// deliberate: a broadcast reaches the id-less boards a scan is looking for and an
// assigned one stays quiet there (which is what makes the answer mean "this one
// has no id yet"), while a unicast frame names its device in the frame itself, so
// it is always the one asked and always answers. That answer is what the host's
// attach handshake reads.
//
// The application byte of an answer says what the device runs (katapult sends
// MUX_APP_CANBOOT 0x11, klipper none at all), and the path after it says where it
// is: each bridge the answer came through appends its own port index there, one
// byte per hop, `MUX_PATH_FLAG | port` - the flag marks a path byte, the low bits
// are the port index - innermost first. The application byte never has the flag
// set, so the two are told apart by the byte that starts each, and the number of
// hops is the number of flagged bytes: nothing has to be counted when one is
// appended. A device answered directly sends no path at all.
#define MUX_PATH_FLAG 0x80

// The application byte this build answers a scan with, so the host names it
// right: CAN's CANBUS_CMD_SET_CANBOOT_NODEID by value, which is what the host's
// UnassignedNode::application_name() reads as "CanBoot". Klipper builds send no
// byte (read as Klipper), so the shape with the byte is the one to use here.
#define MUX_APP_CANBOOT 0x11

// The node id that names every device rather than one: the unicast channel's
// target byte, which is how a scan reaches the id-less boards too. Reserved in
// that byte: a node id of 0xff is otherwise an ordinary id.
#define MUX_BROADCAST_ID 0xff

// The marker of an admin frame (the byte at the frame position, right after the
// header): bit 7 set, and the low bits are how many data bytes follow. One CAN
// admin frame's data is carried whole behind it - the command byte first, the
// arguments after - so a well-formed marker names 1..=MUX_ADMIN_DATA_MAX data
// bytes and MUX_ADMIN_FLAG alone (len 0) is no frame at all. The bit is what
// tells the marker from a klipper frame's length byte, which always has it clear.
//
// The cap is 64 and not the 127 the seven bits could name: a CAN FD data segment
// stops there, so a longer admin message has no wire that could carry it. Keeping
// `0xC1..=0xff` out of the marker range also doubles the bytes a resynchronising
// reader may drop as "cannot start a frame".
#define MUX_ADMIN_FLAG 0x80
#define MUX_ADMIN_LEN_MASK 0x7f
#define MUX_ADMIN_DATA_MAX 0x40

// What reading the marker of a frame finds: the whole frame's length (the marker
// and the data behind it), or 0 for a byte that does not start one. The frame
// readers in mux.c call this, and the builders below write through it, so the
// shape is spelled once.
uint_fast8_t mux_admin_frame_len(uint8_t first);

// The body of an admin frame: the bytes behind the marker, which are one CAN
// admin frame's data. `args` points into `frame`.
struct mux_admin {
    const uint8_t *args;
    uint_fast8_t args_len;
};
int mux_parse_admin(const uint8_t *frame, uint_fast8_t frame_len
                    , struct mux_admin *out);

// A uuid is six bytes, most significant first.
#define MUX_UUID_LEN 6

// The two bytes a unit's header occupies, and the three a header check reads:
// the header, plus the frame body's first byte whose value the check bits cover
// (mux.c). The frame's own bytes are unmodified - that first one is only also
// part of the codeword.
#define MUX_HEADER_BYTES 2
#define MUX_HEADER_SCAN_BYTES (MUX_HEADER_BYTES + 1)

// A klipper console frame carried whole inside a unit: its first byte is its
// length, klipper's MESSAGE_MIN..MESSAGE_MAX. Spelled out here because this
// firmware's own MESSAGE_* names belong to a block and its 8..=128 rule.
#define MUX_KLIPPER_FRAME_MIN 5
#define MUX_KLIPPER_FRAME_MAX 64

// One katapult message block, carried whole inside one mux unit - the
// byte-for-byte contract host `serial.rs` ("The tunnel unit") states and this side
// mirrors. It is how a **degraded** port's flashing session travels: the line
// carries the bootloader's raw stream, the bridge cuts each block out of it and
// sends it up under the port's reply id. The tag sits at the frame position (the
// bytes after the header) and can never collide with a klipper frame: a klipper
// frame's first byte is its length (MUX_KLIPPER_FRAME_MIN..MUX_KLIPPER_FRAME_MAX)
// and neither 0x01 nor 0x88 is in that range. The unit layer checks only the
// frame's shape - never the inner CRC and never the command byte; those belong to
// the consumer of the block.
#define MUX_TUNNEL_TAG0 0x01             // katapult MESSAGE_STX1 / MESSAGE_STX2
#define MUX_TUNNEL_TAG1 0x88
#define MUX_TUNNEL_POS_WORDCNT 3         // katapult MESSAGE_POS_LEN (after cmd)
#define MUX_TUNNEL_FRAME_MIN 8           // katapult MESSAGE_MIN / MESSAGE_MAX
#define MUX_TUNNEL_FRAME_MAX 128

// One block's length for its word count - katapult's own rule - or 0 when the
// count is past the limit (31 would make 132 bytes).
size_t mux_tunnel_frame_len(uint8_t word_cnt);

// The band of legal codewords that name no address: a reader drops a unit whose
// header decodes into it, which is also where an extended header would start. It
// begins past the admin channels (0x3f0..0x3f3): those are ids an ordinary unit's
// header names, so they have to decode.
#define MUX_HEADER_RESERVED_FIRST 0x3f4
#define MUX_HEADER_MAX 0x3ff

// What reading a header off the front of a buffer found.
enum mux_header_scan {
    MUX_HEADER_COMPLETE,   // a whole arbitration id, in *consumed bytes
    MUX_HEADER_NEED_MORE,  // the buffer ends inside the header
    MUX_HEADER_INVALID,    // not a header: framing bit, check bits, or reserved
};
enum mux_header_scan mux_decode_header(const uint8_t *buf, uint_fast8_t len
                                       , uint32_t *arb, uint_fast8_t *consumed);
// The two header bytes for `arb` and the frame body's `first` byte, which the
// check bits cover: the frame is written first and the header over the bytes
// reserved in front of it.
uint_fast8_t mux_encode_header(uint8_t *buf, uint32_t arb, uint8_t first);

// The frames and units this protocol carries, each answering the bytes it wrote
// or 0 when the buffer is too small (or the id names no address).
//
// mux_admin_frame() writes `[0x80 | args_len][args]` and mux_admin_unit() puts an
// arbitrary id's header in front of it; mux_need_nodeid() is the scan answer the
// device half builds itself. The answer names `arb` because it is the same frame
// on both channels, in the shape that channel has: on MUX_ADMIN_REPLY for a scan
// on the broadcast channel, on MUX_ADMIN_UNICAST_REPLY for one pointed at this
// device - and on that channel `nodeid`, this device's own, is the frame's first
// data byte, so the host can tell which board answered a fan-out it sent.
uint_fast8_t mux_admin_frame(uint8_t *buf, uint_fast8_t buf_size
                             , const uint8_t *args, uint_fast8_t args_len);
uint_fast8_t mux_admin_unit(uint8_t *buf, uint_fast8_t buf_size, uint32_t arb
                            , const uint8_t *args, uint_fast8_t args_len);
uint_fast8_t mux_need_nodeid(uint8_t *buf, uint_fast8_t buf_size, uint32_t arb
                             , uint32_t nodeid
                             , const uint8_t *uuid, int with_app, uint8_t app);

// The device half: who this device is inside the mux, and how a stream reaches
// it. The identity is six bytes derived from the chip id; the node id starts at 0
// ("no address yet") and is adopted from the assignment.
void mux_set_uuid(const uint8_t *uuid);
const uint8_t *mux_uuid(void);
uint32_t mux_node_id(void);

// The header our own frames go out with: 0 bytes while the device has no node
// id (raw frames, exactly the old wire format), else the reply header naming us.
// `first` is the frame body's first byte, which the header's check bits cover -
// so whoever writes a frame upward writes the frame first, then calls this with
// the bytes it wrote at MUX_HEADER_BYTES. mux_out_header_len() is the room that
// frame has to leave in front of it, for a caller building into a fixed buffer;
// a count other than that room means a node id arrived in between, and the frame
// no longer fits its header (it is dropped, never sent unreadable).
uint_fast8_t mux_out_header_len(void);
uint_fast8_t mux_out_header(uint8_t *buf, uint8_t first);

// Resolve the units at the front of an incoming byte buffer, in place.
//
// This is the device's whole input path: the serial console hands its bytes here
// before the ordinary frame parser reads them (generic/serial_irq.c). Admin units
// are answered or consumed; a unit on this device's **reply** id is someone else
// answering as us and costs the node id (the collision rule); one of our own
// frames is left at the front with its header stripped, which is the frame the
// parser then reads. Raw frames - a path with one device on it - are left alone,
// which is what keeps the old wire format working.
//
// Returns 1 when the front is an ordinary frame the caller's parser should look
// at, 0 when there is nothing to parse: the front is a unit that was handled, or
// one that has not arrived whole yet. In the second case the caller must not
// parse - a unit's leading bytes are not a frame, and reading them as one would
// lose the unit.
int mux_input(uint8_t *buf, size_t *len);

// Bytes going upward: implemented by whoever carries the stream
// (generic/serial_irq.c), because only it knows where the transmit buffer is. A
// frame of our own needs no hook - the input side leaves it at the front of the
// caller's buffer, header stripped.
void mux_send(const uint8_t *bytes, uint_fast8_t len);

#endif // mux.h
