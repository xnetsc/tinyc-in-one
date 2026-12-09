/* rig.h - the tdxsvc acceptance rig's shared declarations:
 * the test doubles the payload drives and the records it
 * asserts against (see rig.c). */
#ifndef TDXSVC_RIG_H
#define TDXSVC_RIG_H

#include <stdint.h>

/* Register a TD image under a name, as if it were a file on
 * the service side's filesystem.  The dispatcher's tdxcd core
 * opens it by that name. */
void tdxsvc_rig_add_image(const char *name, const uint8_t *base,
                          uint64_t size);

/* How many images the component has opened / closed so far:
 * the payload asserts the two stay equal - every create the
 * execution face makes is matched by a close, including the
 * failure paths. */
extern unsigned tdxsvc_rig_opens;
extern unsigned tdxsvc_rig_closes;

/* The recording mock SEAMCALL transport's log: every call's
 * leaf and operands, plus a checksum of the page a call
 * consumed (the TD_PARAMS page for TDH.MNG.INIT, the source
 * page for TDH.MEM.PAGE.ADD; 0 for the rest). */
#define TDXSVC_MOCK_MAX_CALLS 512
struct tdxsvc_mock_call {
    uint32_t leaf;
    uint32_t reserved;
    uint64_t rcx, rdx, r8, r9, sum;
};
extern struct tdxsvc_mock_call tdxsvc_mock_calls[TDXSVC_MOCK_MAX_CALLS];
extern unsigned tdxsvc_mock_ncalls;

/* The mock module's MRTD: a definition of the double, not of
 * any real module.  The fold is FNV-1a (64-bit) over, in
 * order: the 1024 TD_PARAMS bytes TDH.MNG.INIT was handed,
 * then for each TDH.MEM.PAGE.ADD in order the source page's
 * 4096 bytes followed by the target GPA's 8 little-endian
 * bytes.  At TDH.MR.FINALIZE the fold's 64-bit state becomes
 * the MRTD, repeated little-endian six times to fill 48
 * bytes.  The payload recomputes the fold from the image it
 * built and asserts the readback matches: what that proves
 * is that the pages the face fed the module are the image's
 * pages, in the image's order, and the value init returns is
 * the value the module side computed over them. */
extern uint8_t tdxsvc_mock_mrtd[48];

/* The quote exchange double's records. */
extern unsigned tdxsvc_mock_quote_calls;
extern uint64_t tdxsvc_mock_quote_report_sum;

/* Install / remove the mock as the TDX face's SEAMCALL
 * transport. */
void tdxsvc_rig_install_mock(void);
void tdxsvc_rig_remove_mock(void);

void tdxsvc_mock_reset(void);
/* Make the named leaf fail once with the given raw status
 * word (the transport reports the call made, the status word
 * refuses - the shape a module refusal takes). */
void tdxsvc_mock_fail_on(uint32_t leaf, uint64_t status);
/* Every leaf answers VMfailInvalid: the module is not there. */
void tdxsvc_mock_set_absent(int absent);
/* The MRTD field identifier the image under test states: the
 * mock answers TDH.MNG.RD for [field, field + 6). */
void tdxsvc_mock_set_mrtd_field(uint64_t field);

/* The quote the exchange double answers with: 256 bytes -
 * "TDXQUOTE" then byte i = 0x71 + i.  Deliberately unlike
 * anything the launch produces, so a quote that returns it
 * proves the bytes came from the service side of the
 * channel, not from local state. */
#define TDXSVC_MOCK_QUOTE_LEN 256u

#endif /* TDXSVC_RIG_H */
