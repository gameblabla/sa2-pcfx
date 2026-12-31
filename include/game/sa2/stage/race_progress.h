#ifndef GUARD_COURSE_PROGRESS_H
#define GUARD_COURSE_PROGRESS_H

#include "global.h"

void CreateRaceProgressIndicator(void);
#if PLATFORM_PCFX
u32 GetCourseStepSize(u32 level);
#endif

#endif // GUARD_COURSE_PROGRESS_H
