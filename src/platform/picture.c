// See picture.h.
#include "picture.h"

#define FULL (960.0f * 544 / (720 * 408))
static const float g_more[4] = { 1, 1.35f, FULL * 1.15f, 720.0f * 408 / (640 * 368) };                      // about how much more work the step above is

int picture_step(Picture *p, bool in_world, float fps, float aim, float work, float chip) {
    if (in_world != p->in_world || !in_world || aim <= 0) { *p = (Picture){ .in_world = in_world }; return 0; }
    p->calls++;
    if (chip <= 0) return p->step;
    // Late, and it is the chip that is late: when the processor needs as long, fewer pixels change nothing. The smallest size loses
    // lines, so it is only for when it is really slow.
    const bool late = p->step < 2 ? fps < 55 && chip > 17 : p->step == 2 && fps < 36 && chip > 26;
    p->late = late && chip > work + 2 ? p->late + 1 : 0;
    if (p->late >= 3) {
        if (p->went && p->calls - p->went < 40) p->hold = p->hold ? p->hold * 2 : 60;             // it had just become sharper: that was too early
        p->step++;
        p->late = p->room = 0;
        p->went = 0;
        return p->step;
    }
    if (p->hold > 0 && p->step && p->hold-- > 0) return p->step;
    const float then = chip * g_more[p->step];   // what the chip would need for a sharper picture
    p->room = p->step && (then < 14.5f || then < work - 2) ? p->room + 1 : 0;
    if (p->room >= 4) { p->step--; p->room = p->late = 0; p->went = p->calls; }
    return p->step;
}
