// The few symbols the firmware sources under test call out to.
//
// They are here so a unit test can link `src/mux.c` (and anything else that is
// pure logic) without a board: nothing in these tests sends or answers an ack,
// and the stubs say so if one ever tries.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

void
mux_send(const uint8_t *bytes, uint_fast8_t len)
{
    (void)bytes;
    fprintf(stderr, "stub: mux_send called (%u bytes)\n", (unsigned)len);
    abort();
}

// mux.c's command_get_canbus_id() (the !CONFIG_CANSERIAL arm) answers through
// this; no test here reaches it.
void
command_respond_ack(uint32_t acked_cmd, uint32_t *out, uint32_t out_len)
{
    (void)acked_cmd;
    (void)out;
    (void)out_len;
    fprintf(stderr, "stub: command_respond_ack called\n");
    abort();
}
