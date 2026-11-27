/* lcm_bound_fix (t51-mod-options, split out by the orchestrator for rc13): vanilla off-by-one in
 * LifeCycleManager.LateUpdate's game-time callback loop no longer throws ArgumentOutOfRangeException.
 *
 * Field evidence: the logs of both guests in two co-op field tests show "ArgumentOutOfRangeException ... at
 * InXile.Threading.LifeCycleManager.LateUpdate" without any respec; t51's Free Respec runs hit it
 * more often (perk/skill ability removal cancels several timed callbacks at once).
 * Root cause (agents/t51-mod-options/REPORT.md, lcm-bound-disasm.txt, native-throw-evidence.txt;
 * re/out/t33_lcm.c:185-239,405-430, re/out/orc_lcm_cancel.c, re/out/t18_lifecycle.c):
 *  - Pass 1 walks WaitForSecondsCallback from _waitForSecondsCount-1 down to 0 and invokes every
 *    due Operation. A callback may CancelAfterGameTimeSeconds() other entries, shrinking the list.
 *  - The loop guards "cmp edi,[list._size]; jg reload" (VA 0x182870B71): only index > Count takes
 *    the native reload path (index = _waitForSecondsCount-1, 0x2870C4F -> 0x2870B28). index == Count
 *    falls through to List.get_Item, which throws (native trace: get_Item return 0x2870BC3).
 *  - The throw aborts LateUpdate before pass 2 removes the one-shot entries pass 1 already ran, so
 *    those run again next frame, and every remaining entry/pass that frame is skipped.
 * Fix: JG -> JGE (one opcode byte, 0x8F -> 0x8D at 0x2870B75), so index == Count also takes the
 * existing native reload. Every writer of the list keeps _waitForSecondsCount equal to its size
 * (Add +1: CallAfterGameTimeSeconds 0x286F450 / RepeatCallAfterGameTimeSeconds 0x2871C90; RemoveAt -1:
 * those two, CancelAfterGameTimeSeconds 0x286FD20 and LateUpdate pass 2; Clear = 0: Reset 0x2871F40,
 * CleanSlate 0x2870020), so the reloaded index is Count-1 and the loop cannot spin. Valid indices
 * are unchanged. Vanilla defect: no wire/save effect, active for every player count, not in the
 * protocol fingerprint. A byte mismatch leaves the game untouched and logs. */
#include "../core/framework.h"

static const unsigned char lcm_expected[]={0x3b,0x79,0x18,0x0f,0x8f,0xd5,0x00,0x00,0x00,0xf3,0x41,0x0f,0x10,0x77,0x1c,0xf6,0x82,0x2f,0x01,0x00,0x00,0x02,0x74,0x18};
static const unsigned char lcm_replacement[]={0x0f,0x8d,0xd5,0x00,0x00,0x00};
static const wl3_fixup lcm_fixups[]={{5,9,WL3_REL32}};
static const wl3_patch patches[]={{{"LifeCycleManager.LateUpdate: retry index >= Count",0x2870B71,lcm_expected,NULL,sizeof(lcm_expected),lcm_fixups,WL3_COUNT(lcm_fixups)},3,sizeof(lcm_replacement),WL3_BYTES,lcm_replacement,0,NULL}};
static wl3_feature lcm_bound_fix={"lcm_bound_fix",0,patches,WL3_COUNT(patches),NULL,0,NULL,0,NULL,NULL,0,0,0};
WL3_REGISTER(lcm_bound_fix);
