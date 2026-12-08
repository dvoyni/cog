// The motion reader, which motionreading_android.h declares.

#include "motionreading_android.h"

void readMotion(const AInputEvent* event, motionReading* reading) {
	reading->action = AMotionEvent_getAction(event);
	size_t count = AMotionEvent_getPointerCount(event);
	if (count > motionPointerCapacity) {
		count = motionPointerCapacity;
	}
	reading->pointerCount = (int32_t)count;
	for (size_t i = 0; i < count; i++) {
		reading->ids[i] = AMotionEvent_getPointerId(event, i);
		reading->toolTypes[i] = AMotionEvent_getToolType(event, i);
		reading->xs[i] = AMotionEvent_getX(event, i);
		reading->ys[i] = AMotionEvent_getY(event, i);
	}
}
