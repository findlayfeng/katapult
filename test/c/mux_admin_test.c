// C-level unit tests for the device half of the mux: katapult's CanBoot row.
//
// The mux has two halves. The host speaks the admin channels; the device half
// (src/mux.c) is what a kaytapult board answers with, and it has its own table
// of rows - the CanBoot bytes (generic/canserial.c), not klipper's:
//
//   0x3f0 MUX_ADMIN_LISTEN   broadcast: 0x00 query, 0x11 set id, 0x12 clear id
//   0x3f1 MUX_ADMIN_REPLY    an unnamed device's answer to 0x00: [0x20][uuid][0x11]
//   0x3f2 MUX_ADMIN_UNICAST  pointed scan [id][0x00] to one device or 0xff to all
//   0x3f3 MUX_ADMIN_UNICAST_REPLY  the pointed answer: [id][0x20][uuid][0x11]
//
// and two rules that are not a command at all: a unit on the device's own reply
// id means someone else answers as it (it gives its id up), and a unit on the
// id it answers on that is not a frame shape it knows is dropped. klipper's own
// rows (0x02 bootloader, 0x05 restart) are not katapult's and are dropped in
// silence.
//
// The recording mux_send below is the wire the device half answers on; every
// check reads back what it recorded, decoded with the same header/admin parsers
// the device writes through. Build and run: `make -C test/c`.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The source under test, included so its statics (mux_adopt_id and friends) are
// reachable: this is a unit test of that file, not of a copy of it.
#include "../src/mux.c"

static int failures;

static void
check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failures++;
}

// The wire the device answers on: every mux_send() the tests provoke lands here
// so the sent units can be read back whole.
#define SENT_MAX 8
static uint8_t sent_bytes[SENT_MAX][MUX_HEADER_BYTES + 1 + MUX_ADMIN_DATA_MAX];
static uint_fast8_t sent_len[SENT_MAX];
static int sent_count;

void
mux_send(const uint8_t *bytes, uint_fast8_t len)
{
    if (sent_count < SENT_MAX && len <= sizeof(sent_bytes[0])) {
        memcpy(sent_bytes[sent_count], bytes, len);
        sent_len[sent_count] = len;
    }
    sent_count++;
}

// mux.c's command_get_canbus_id() (the !CONFIG_CANSERIAL arm) answers through
// this; no test here reaches it, so it does nothing.
void
command_respond_ack(uint32_t acked_cmd, uint32_t *out, uint32_t out_len)
{
    (void)acked_cmd;
    (void)out;
    (void)out_len;
}

static void
reset_sent(void)
{
    sent_count = 0;
    memset(sent_len, 0, sizeof(sent_len));
}

static const uint8_t uuid_a[MUX_UUID_LEN] = { 0xa1, 0xb2, 0xc3, 0xd4, 0xe5, 0xf6 };
static const uint8_t uuid_b[MUX_UUID_LEN] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };

// Hand one whole unit (or raw frame) to mux_input in a scratch buffer and answer
// what it answers; `out` receives what is left at the front for the parser and
// `remain` its length.
static int
feed(const uint8_t *bytes, size_t len, uint8_t *out, size_t *remain)
{
    uint8_t buf[256];
    if (len > sizeof(buf)) {
        check(0, "test bug: item larger than the scratch buffer");
        return -1;
    }
    memcpy(buf, bytes, len);
    size_t l = len;
    int ready = mux_input(buf, &l);
    if (out && l)
        memcpy(out, buf, l);
    if (remain)
        *remain = l;
    return ready;
}

// Build an admin unit for `arb` with mux_admin_unit() and feed it to mux_input().
static int
feed_admin(uint32_t arb, const uint8_t *args, uint_fast8_t args_len
           , size_t *remain)
{
    uint8_t unit[128];
    uint_fast8_t n = mux_admin_unit(unit, sizeof(unit), arb, args, args_len);
    if (!n) {
        check(0, "test bug: admin unit does not build");
        return -1;
    }
    return feed(unit, n, NULL, remain);
}

// Back to an unnamed device: the clear broadcast is the wire way to drop the
// node id (mux_assigned has no setter a test calls directly), and the uuid is
// overwritten for the next case.
static void
become_unnamed(const uint8_t *uuid)
{
    mux_set_uuid(uuid);
    const uint8_t clear[1] = { MUX_CMD_CLEAR_CANBOOT_NODEID };
    feed_admin(MUX_ADMIN_LISTEN, clear, 1, NULL);
    reset_sent();
    check(mux_node_id() == 0, "precondition: the device is unnamed");
}

// Assert that exactly one unit went out, on `arb`, carrying the admin data
// `args` behind a well-formed header and marker.
static void
check_sent_unit(uint32_t arb, const uint8_t *args, uint_fast8_t args_len
                , const char *what)
{
    uint32_t got_arb = 0;
    uint_fast8_t consumed = 0;
    struct mux_admin admin;
    int ok = sent_count == 1
        && mux_decode_header(sent_bytes[0], sent_len[0], &got_arb, &consumed)
           == MUX_HEADER_COMPLETE
        && got_arb == arb
        && consumed == MUX_HEADER_BYTES
        && mux_parse_admin(&sent_bytes[0][MUX_HEADER_BYTES]
                           , sent_len[0] - MUX_HEADER_BYTES, &admin)
        && admin.args_len == args_len
        && (args_len == 0 || !memcmp(admin.args, args, args_len));
    check(ok, what);
}

// a. An unnamed device answers the broadcast scan with its uuid and application
//    byte, on the broadcast reply channel.
static void
test_a_an_unnamed_device_answers_a_broadcast_scan(void)
{
    become_unnamed(uuid_a);
    const uint8_t query[1] = { MUX_CMD_QUERY_UNASSIGNED };
    feed_admin(MUX_ADMIN_LISTEN, query, 1, NULL);
    check(sent_count == 1, "broadcast [0x00]: an unnamed device answers once");
    uint8_t answer[1 + MUX_UUID_LEN + 1] = { MUX_RESP_NEED_NODEID };
    memcpy(&answer[1], uuid_a, MUX_UUID_LEN);
    answer[1 + MUX_UUID_LEN] = MUX_APP_CANBOOT;
    check_sent_unit(MUX_ADMIN_REPLY, answer, sizeof(answer)
                    , "the answer is [0x20][uuid][0x11] on MUX_ADMIN_REPLY (0x3f1)");
    check(sent_count == 1 && sent_len[0] == MUX_HEADER_BYTES + 1 + sizeof(answer)
          , "the sent unit is the header plus the marked 8-byte frame");
}

// b. A named device stays quiet on the broadcast scan - that is what makes the
//    answer mean "this one has no id yet".
static void
test_b_a_named_device_stays_quiet_on_the_broadcast_scan(void)
{
    become_unnamed(uuid_a);
    mux_adopt_id(7);
    reset_sent();
    const uint8_t query[1] = { MUX_CMD_QUERY_UNASSIGNED };
    feed_admin(MUX_ADMIN_LISTEN, query, 1, NULL);
    check(sent_count == 0, "broadcast [0x00]: a named device answers nothing");
    check(mux_node_id() == 7, "and keeps id 7");
}

// c. Set-id: adopts only when the uuid is ours, is idempotent, ignores an id the
//    wire cannot address, and gives the id up when another device is handed it.
static void
test_c_assignment_idempotence_and_collision(void)
{
    become_unnamed(uuid_a);
    uint8_t assign[1 + MUX_UUID_LEN + 1] = { MUX_CMD_SET_CANBOOT_NODEID };
    memcpy(&assign[1], uuid_a, MUX_UUID_LEN);
    assign[1 + MUX_UUID_LEN] = 7;
    size_t remain = 0;
    feed_admin(MUX_ADMIN_LISTEN, assign, sizeof(assign), &remain);
    check(mux_node_id() == 7, "broadcast [0x11][uuidA][7] adopts id 7");
    check(remain == 0, "and the assignment unit itself is consumed");

    feed_admin(MUX_ADMIN_LISTEN, assign, sizeof(assign), NULL);
    check(mux_node_id() == 7, "the same assignment again is idempotent");

    uint8_t assign_zero[1 + MUX_UUID_LEN + 1] = { MUX_CMD_SET_CANBOOT_NODEID };
    memcpy(&assign_zero[1], uuid_a, MUX_UUID_LEN);
    assign_zero[1 + MUX_UUID_LEN] = 0;
    feed_admin(MUX_ADMIN_LISTEN, assign_zero, sizeof(assign_zero), NULL);
    check(mux_node_id() == 7, "[0x11][uuidA][0] is not adopted: id stays 7");

    uint8_t assign_other[1 + MUX_UUID_LEN + 1] = { MUX_CMD_SET_CANBOOT_NODEID };
    memcpy(&assign_other[1], uuid_b, MUX_UUID_LEN);
    assign_other[1 + MUX_UUID_LEN] = 7;
    feed_admin(MUX_ADMIN_LISTEN, assign_other, sizeof(assign_other), NULL);
    check(mux_node_id() == 0,
          "[0x11][uuidB][7]: another device handed id 7 makes us give it up");
    check(sent_count == 0, "no assignment broadcast is answered");
}

// d. Clear-id: back to unnamed, so the next scan lists the device again.
static void
test_d_clear_broadcast_drops_the_id(void)
{
    become_unnamed(uuid_a);
    uint8_t assign[1 + MUX_UUID_LEN + 1] = { MUX_CMD_SET_CANBOOT_NODEID };
    memcpy(&assign[1], uuid_a, MUX_UUID_LEN);
    assign[1 + MUX_UUID_LEN] = 7;
    feed_admin(MUX_ADMIN_LISTEN, assign, sizeof(assign), NULL);
    check(mux_node_id() == 7, "precondition: id 7 adopted");
    const uint8_t clear[1] = { MUX_CMD_CLEAR_CANBOOT_NODEID };
    feed_admin(MUX_ADMIN_LISTEN, clear, 1, NULL);
    check(mux_node_id() == 0, "broadcast [0x12]: the device gives its id up");
    check(sent_count == 0, "and answers nothing");
}

// e. Unicast: the frame names its target in its first data byte, and the answer
//    names the answering device first. 0xff names every device, unnamed ones
//    included. klipper's reset rows are not katapult's and are dropped.
static void
test_e_unicast_points_at_a_device_by_id(void)
{
    become_unnamed(uuid_a);
    mux_adopt_id(7);
    reset_sent();
    const uint8_t scan[2] = { 7, MUX_CMD_QUERY_UNASSIGNED };
    feed_admin(MUX_ADMIN_UNICAST, scan, 2, NULL);
    check(sent_count == 1, "unicast [7][0x00]: the named device answers once");
    uint8_t answer[1 + 1 + MUX_UUID_LEN + 1] = { 7, MUX_RESP_NEED_NODEID };
    memcpy(&answer[2], uuid_a, MUX_UUID_LEN);
    answer[2 + MUX_UUID_LEN] = MUX_APP_CANBOOT;
    check_sent_unit(MUX_ADMIN_UNICAST_REPLY, answer, sizeof(answer)
                    , "the answer is [7][0x20][uuid][0x11] on 0x3f3");

    reset_sent();
    const uint8_t other[2] = { 8, MUX_CMD_QUERY_UNASSIGNED };
    feed_admin(MUX_ADMIN_UNICAST, other, 2, NULL);
    check(sent_count == 0, "unicast [8][0x00]: another device's id stays silent");

    become_unnamed(uuid_a);
    const uint8_t everyone[2] = { MUX_BROADCAST_ID, MUX_CMD_QUERY_UNASSIGNED };
    feed_admin(MUX_ADMIN_UNICAST, everyone, 2, NULL);
    check(sent_count == 1, "unicast [0xff][0x00]: an unnamed device answers");
    uint8_t answer_unnamed[1 + 1 + MUX_UUID_LEN + 1] = { 0, MUX_RESP_NEED_NODEID };
    memcpy(&answer_unnamed[2], uuid_a, MUX_UUID_LEN);
    answer_unnamed[2 + MUX_UUID_LEN] = MUX_APP_CANBOOT;
    check_sent_unit(MUX_ADMIN_UNICAST_REPLY, answer_unnamed
                    , sizeof(answer_unnamed)
                    , "the unnamed answer carries id 0 as its first byte");

    become_unnamed(uuid_a);
    mux_adopt_id(7);
    reset_sent();
    const uint8_t boot[2] = { 7, 0x02 };
    feed_admin(MUX_ADMIN_UNICAST, boot, 2, NULL);
    const uint8_t restart[2] = { 7, 0x05 };
    feed_admin(MUX_ADMIN_UNICAST, restart, 2, NULL);
    check(sent_count == 0, "unicast [7][0x02] and [7][0x05] are dropped in silence");
    check(mux_node_id() == 7, "and the device keeps id 7");
}

// f. A data unit on this device's own id is handed to the parser whole, its
//    header stripped; an unnamed device passes a raw katapult frame untouched.
static void
test_f_our_own_data_unit_is_handed_to_the_parser(void)
{
    static const uint8_t connect_block[8] =
        { 0x01, 0x88, 0x11, 0x00, 0xf1, 0x7c, 0x99, 0x03 };
    become_unnamed(uuid_a);
    mux_adopt_id(7);
    uint8_t unit[MUX_HEADER_BYTES + sizeof(connect_block)];
    check(mux_encode_header(unit, mux_arb_id(7), connect_block[0])
          == MUX_HEADER_BYTES, "test bug: our id's header encodes");
    memcpy(&unit[MUX_HEADER_BYTES], connect_block, sizeof(connect_block));
    uint8_t out[MUX_HEADER_BYTES + sizeof(connect_block)];
    size_t remain = sizeof(unit);
    int ready = feed(unit, sizeof(unit), out, &remain);
    check(ready == 1, "a data unit on our id is handed to the parser");
    check(remain == sizeof(connect_block)
          && !memcmp(out, connect_block, sizeof(connect_block))
          , "its 8-byte Connect block is left with the header stripped");

    become_unnamed(uuid_a);
    remain = sizeof(connect_block);
    ready = feed(connect_block, sizeof(connect_block), out, &remain);
    check(ready == 1 && remain == sizeof(connect_block)
          && !memcmp(out, connect_block, sizeof(connect_block))
          , "an unnamed device passes a raw Connect frame through untouched");
}

// g. Answering on the id we answer on: someone else answers as us, so the id is
//    given up silently.
static void
test_g_answering_on_our_reply_id_drops_the_node_id(void)
{
    become_unnamed(uuid_a);
    mux_adopt_id(7);
    reset_sent();
    const uint8_t query[1] = { MUX_CMD_QUERY_UNASSIGNED };
    feed_admin(mux_reply_arb_id(7), query, 1, NULL);
    check(mux_node_id() == 0,
          "a unit on our reply id makes us give the id up");
    check(sent_count == 0, "and it is not answered");
}

// h. A unit headed for our id whose body is no frame shape at all is dropped as
//    junk and does not crash, and its header never reaches the parser.
static void
test_h_a_unit_with_an_illegal_body_is_dropped(void)
{
    become_unnamed(uuid_a);
    mux_adopt_id(7);
    reset_sent();
    // A header for our id whose frame body opens with an admin marker naming no
    // data (0x80 alone): no frame starts that way, so the head is junk and the
    // call finds no frame to hand over. The lone 0x80 left at the front is an
    // unfinished item, not a frame.
    uint8_t unit[MUX_HEADER_BYTES + 1];
    check(mux_encode_header(unit, mux_arb_id(7), 0x80) == MUX_HEADER_BYTES
          , "test bug: our id's header encodes for body 0x80");
    unit[MUX_HEADER_BYTES] = 0x80;
    uint8_t out[MUX_HEADER_BYTES + 1];
    size_t remain = sizeof(unit);
    int ready = feed(unit, sizeof(unit), out, &remain);
    check(ready == 0
          , "an illegal body on our id leaves no frame to hand over");
    check(remain <= 1 && (remain == 0 || out[0] == 0x80)
          , "and the header behind it is stripped, not handed over");
    check(sent_count == 0 && mux_node_id() == 7
          , "and neither answers nor costs the id");

    // A body opening with 0x03 - below every frame length the mux knows. The
    // head is junk and dropped; what is left is the lone 0x03 byte, which the
    // loop reads as a raw frame (the parser judges raw frames, not the mux), so
    // the header never comes back and nothing is answered.
    check(mux_encode_header(unit, mux_arb_id(7), 0x03) == MUX_HEADER_BYTES
          , "test bug: our id's header encodes for body 0x03");
    unit[MUX_HEADER_BYTES] = 0x03;
    remain = sizeof(unit);
    ready = feed(unit, sizeof(unit), out, &remain);
    printf("# illegal body 0x03: ready=%d len=%u\n", ready, (unsigned)remain);
    check(remain <= 1 && (remain == 0 || (ready == 1 && out[0] == 0x03))
          , "body 0x03: the header is dropped, never handed over intact");
    check(sent_count == 0 && mux_node_id() == 7
          , "and the illegal unit neither answers nor costs the id");
}

int
main(void)
{
    test_a_an_unnamed_device_answers_a_broadcast_scan();
    test_b_a_named_device_stays_quiet_on_the_broadcast_scan();
    test_c_assignment_idempotence_and_collision();
    test_d_clear_broadcast_drops_the_id();
    test_e_unicast_points_at_a_device_by_id();
    test_f_our_own_data_unit_is_handed_to_the_parser();
    test_g_answering_on_our_reply_id_drops_the_node_id();
    test_h_a_unit_with_an_illegal_body_is_dropped();
    printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
