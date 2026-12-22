# Main code build rules

src-y += sched.c bootentry.c command.c flashcmd.c initial_pins.c
src-$(CONFIG_ENABLE_LED) += led.c

# The serial mux: the units and the admin channel (mux.c), and the hash the
# identity is derived with, the same one canserial_set_uuid uses
# (generic/chipid_uuid.h, fed with the chip id the arch chipid.c reads - the
# arch makefile adds that source for this build). No reset helper is listed
# here: the mux admin rows do their own resets (mux.c) and a katapult line has
# no 0x02, so generic/armcm_reset.c stays only in each arch Makefile's
# deployer-y.
# SERIAL and CANSERIAL exclude each other on every arch, so fasthash.c is never
# listed twice, and the output directory is asked for here because the arch
# makefiles that build fasthash for CAN are not the ones a UART build reaches.
src-$(CONFIG_MUX_SERIAL) += mux.c
src-$(CONFIG_MUX_SERIAL) += ../lib/fast-hash/fasthash.c
dirs-$(CONFIG_MUX_SERIAL) += lib/fast-hash

deployer-y += deployer.c
