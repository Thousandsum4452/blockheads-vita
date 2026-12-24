#pragma once
// The answers our fake Java side gives (java_side.c).
#include "jni.h"
typedef struct { int width, height; char language[8], country[8]; } JavaConfig;
void java_configure(const JavaConfig *c);
extern volatile bool g_java_window_up;
