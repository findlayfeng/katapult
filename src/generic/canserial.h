#ifndef __CANSERIAL_H__
#define __CANSERIAL_H__

#include <stdint.h> // uint32_t

#define CANBUS_ID_ADMIN 0x3f0
#define CANBUS_ID_ADMIN_RESP 0x3f1
// The addressed admin channel (mux.h MUX_ADMIN_UNICAST): the frame says which
// node id it is for, or who is answering, in its first data byte. The listening
// id is received like the broadcast one - the target byte is what picks the
// device, so every device arms its filter for it - and neither id is an address
// of its own. The reply id is an answer every device sends under and none reads.
#define CANBUS_ID_ADMIN_UNICAST 0x3f2
#define CANBUS_ID_ADMIN_UNICAST_RESP 0x3f3

// canserial.c
void canserial_notify_tx(void);
struct canbus_msg;
int canserial_process_data(struct canbus_msg *msg);
void canserial_set_uuid(uint8_t *raw_uuid, uint32_t raw_uuid_len);

#endif // canserial.h
