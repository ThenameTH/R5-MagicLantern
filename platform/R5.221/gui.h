#ifndef _cameraspecific_gui_h_
#define _cameraspecific_gui_h_

/* R5 2.2.1
 *
 * event->param of type-0 events in gui_main_task (GuiMainQueue).
 * Buttons: press = even code, unpress = code + 1; arg is 1 in both cases.
 * Dials: one code per direction, arg = number of clicks.
 *
 * Verified from the R5.221 ROM UiOpe switch callbacks (Sw*_Button strings at
 * 0xE0108C9C..0xE0109A28; callbacks in 0xE01089xx..0xE01097xx). Each callback
 * logs its name and tail-calls 0xE08ABFA0 with the event code in r0 and arg 1
 * in r1. Examples:
 *   SwSub_Dial    0xE01096C4: delta<0 -> 0x00, delta>0 -> 0x01
 *   SwMain_Dial   0xE0109724: delta<0 -> 0x08, delta>0 -> 0x09
 *   SwUNAVI       0xE0108B72: press/unpress -> 0x2B/0x2C
 *   SwLvMovieStart 0xE01091D4: press/unpress -> 0x2D/0x2E
 *   SwDirectionKey 0xE0108B44: 0x76..0x7F
 * These R5.221 values match the R6.190 mapping inherited by this port and
 * differ from R5.152's sub-dial direction definitions.
 *
 * GUICMD/OLC codes are verified separately from gui_massive_event_loop
 * 0xE05A65AC. Its 32-bit jump table at 0xE05A6E78 maps:
 *   0x9F -> 0xE05A7D7C (case logs GUICMD_SW1_ON)
 *   0xAF -> 0xE05A7F8C (GUICMD_LOCK_OFF)
 *   0xB1 -> 0xE05A7F58 (GUICMD_OPEN_SLOT_COVER)
 *   0xB6 -> 0xE05A7FF0 (GUICMD_START_AS_CHECK)
 *   0xB7 -> 0xE05A81AE (calls 0xE077608C; its code-0xB7 branch is
 *           copyOlcDataToStorage, whose log string is at 0xE07764B0)
 * Codes >= 0xDA (including negative codes seen as unsigned) take the default
 * unknown-event path at 0xE05A8508. BGMT_LV (-0xF3) is not a R5.221 ROM event.
 */

/* QCD2 (rear dial, around SET): the R5.221 SwSub_Dial callback
 * 0xE01096C4 maps negative (counter-clockwise) delta to 0x00 and positive
 * (clockwise) delta to 0x01; these are WHEEL_UP / WHEEL_DOWN below. */
#define BGMT_WHEEL_UP                0x00 // SwSub_Dial delta<0, counter-clockwise
#define BGMT_WHEEL_DOWN              0x01 // SwSub_Dial delta>0, clockwise; arg = number of clicks

// 0x02/0x03: SUB2 dial (no switch callback found in R5.221)
// 0x04/0x05: Sw3rd_Dial (R5.221 0xE01096F4); not used by ML
// 0x06/0x07: SwLensRing (R5.221 0xE0109694); not used by ML

#define BGMT_WHEEL_LEFT              0x08 // SwMain_Dial delta<0 (R5.221 0xE0109724)
#define BGMT_WHEEL_RIGHT             0x09 // SwMain_Dial delta>0

#define BGMT_PRESS_SET               0x0A
#define BGMT_UNPRESS_SET             0x0B
#define BGMT_MENU                    0x0C // UNPRESS 0x0D
#define BGMT_INFO                    0x0E // UNPRESS 0x0F

#define BGMT_PLAY                    0x12 // SwPlay_Button; UNPRESS 0x13
#define BGMT_TRASH                   0x14 // SwErase_Button; UNPRESS 0x15

#define BGMT_PRESS_ZOOM_IN           0x1C // SwScale_Button; magnify button
#define BGMT_UNPRESS_ZOOM_IN         0x1D

#define BGMT_PRESS_REC               0x2D // SwLvMovieStartButton; movie REC button
#define BGMT_UNPRESS_REC             0x2E

// M-Fn 0x22/0x23, AF-ON 0x46/0x47,
// AE lock (*) 0x48/0x49, AF point select 0x4A/0x4B: not used by ML
// AF stop (lens) 0x4E/0x4F, SwAfStop_ButtonCBR 0xE010907E: Canon reports the
// released state (0x4F) once at startup (seen on camera); not used by ML

#define BGMT_Q                       0x2B // SwUNAVI; UNPRESS 0x2C; dialog PRESS_UNAVI_BUTTON
#define BGMT_UNPRESS_Q               0x2C

#define BGMT_RATE                    0x32 // SwRating_Button; UNPRESS 0x33; in ML menu remapped to Q

/* multi-controller (SwDirectionKeyCBR 0xE0108B44; R5.221) */
#define BGMT_UNPRESS_UDLR            0x76 // release, any direction and centre
#define BGMT_PRESS_UP                0x77
#define BGMT_PRESS_UP_RIGHT          0x78
#define BGMT_PRESS_UP_LEFT           0x79
#define BGMT_PRESS_RIGHT             0x7A
#define BGMT_PRESS_LEFT              0x7B
#define BGMT_PRESS_DOWN_RIGHT        0x7C
#define BGMT_PRESS_DOWN_LEFT         0x7D
#define BGMT_PRESS_DOWN              0x7E
#define BGMT_JOY_CENTER              0x7F // SwDirectionKeyCBR centre; press

#define BGMT_PRESS_HALFSHUTTER       0x9F // GUICMD_SW1_ON; +1 SW1 off, +2 SW2 on, +3 SW2 off

/* GMT_GUICMD_* and GMT_OLC_INFO_CHANGED are not UiOpe button-callback codes;
 * they are verified from the gui_massive_event_loop jump table at 0xE05A6E78. */

// needed for correct shutdown from powersave modes
#define GMT_GUICMD_LOCK_OFF          0xAF // GUICMD_LOCK_OFF
#define GMT_GUICMD_OPEN_SLOT_COVER   0xB1 // GUICMD_OPEN_SLOT_COVER
#define GMT_GUICMD_START_AS_CHECK    0xB6 // GUICMD_START_AS_CHECK

#define GMT_OLC_INFO_CHANGED         0xB7 // copyOlcDataToStorage uiCommand(%d)

/* Codes below are WRONG: R5.221 gui_massive_event_loop treats codes >= 0xDA
 * (negative codes seen as unsigned) through the default unknown-event path. */
#define BGMT_LV                      -0xF3 // MILC, always LV.

//#define BGMT_PRESS_ZOOM_OUT          -0xF6
//#define BGMT_UNPRESS_ZOOM_OUT        -0xF7
#endif
