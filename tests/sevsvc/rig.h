/* rig.h - the sevsvc acceptance rig's shared declarations:
 * the test doubles the payload drives and the records it
 * asserts against (see rig.c). */
#ifndef SEVSVC_RIG_H
#define SEVSVC_RIG_H

#include <stdint.h>

/* Register a boot image under a name, as if it were a file on
 * the service side's filesystem.  The dispatcher's sevcd core
 * opens it by that name. */
void sevsvc_rig_add_image(const char *name, const uint8_t *base,
                          uint64_t size);

/* How many images the component has opened / closed so far:
 * the payload asserts the two stay equal - every create the
 * execution face makes is matched by a close, including the
 * failure paths. */
extern unsigned sevsvc_rig_opens;
extern unsigned sevsvc_rig_closes;

/* The recording mock PSP transport's log. */
#define SEVSVC_MOCK_MAX_CMDS 64
extern uint32_t sevsvc_mock_cmds[SEVSVC_MOCK_MAX_CMDS];
extern unsigned sevsvc_mock_ncmds;
extern uint64_t sevsvc_mock_start_policy; /* LAUNCH_START's */

#define SEVSVC_MOCK_MAX_UPD 64
extern uint64_t sevsvc_mock_upd_gpa[SEVSVC_MOCK_MAX_UPD];
extern uint32_t sevsvc_mock_upd_type[SEVSVC_MOCK_MAX_UPD];
extern uint64_t sevsvc_mock_upd_sum[SEVSVC_MOCK_MAX_UPD];
extern unsigned sevsvc_mock_nupd;

/* Install / remove the mock as the SEV face's PSP transport. */
void sevsvc_rig_install_mock(void);
void sevsvc_rig_remove_mock(void);

void sevsvc_mock_reset(void);
/* Make the named command fail with the given firmware status
 * (the transport reports success, the firmware status does
 * not - the shape a firmware refusal takes). */
void sevsvc_mock_fail_on(uint32_t cmd, uint32_t fw);

/* The guest-status pattern the mock firmware answers with:
 * deliberately unlike anything the launch digest produces,
 * so a quote that returns it proves the bytes came from the
 * firmware side of the transport, not from local state. */
#define SEVSVC_MOCK_GS_POLICY 0x00000001000abcdeull
/* measurement byte i: 0xA0 + i; host_data byte i: 0x50 + i */

#endif /* SEVSVC_RIG_H */
