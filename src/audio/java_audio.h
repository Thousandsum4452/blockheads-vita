#pragma once
#include "../jni/jni.h"
extern const JavaMethodDef g_java_audio[];       // answers for AudioTrack and AudioPlayer (see java_audio.c)
void audio_loudness(int choice);                 // 0 as recorded, 1 loud, 2 louder: the Vita's speakers are small
