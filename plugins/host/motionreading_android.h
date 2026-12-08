// The motion reader: one C call reads what host needs of a motion event, so
// the input thread, inputthread_android.go, crosses into C once per event
// rather than once per pointer and field.

#ifndef HOST_MOTIONREADING_ANDROID_H
#define HOST_MOTIONREADING_ANDROID_H

#include <stdint.h>

#include <android/input.h>

// motionPointerCapacity is how many of an event's pointers are read: Android
// tracks at most 16.
#define motionPointerCapacity 16

// motionReading is a motion event's action, its pointer index bits
// included, and its first pointerCount pointers' IDs, tool types and
// positions in pixels.
typedef struct {
	int32_t action;
	int32_t pointerCount;
	int32_t ids[motionPointerCapacity];
	int32_t toolTypes[motionPointerCapacity];
	float xs[motionPointerCapacity];
	float ys[motionPointerCapacity];
} motionReading;

// readMotion reads event, a motion event, into reading.
void readMotion(const AInputEvent* event, motionReading* reading);

#endif
