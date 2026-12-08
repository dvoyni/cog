// The key reader and the character maps, which keyreading_android.h
// declares. The thread attached never returns to Java, so every local
// reference it makes is deleted.

#include "keyreading_android.h"

// env is the input thread's JNI environment, and the rest KeyCharacterMap's
// and InputDevice's classes, global references, and the methods host calls
// of them, keyCodeForLocationMethod NULL below API 33, which has none.
static JNIEnv* env;
static jclass characterMapClass;
static jmethodID loadMethod;
static jmethodID getMethod;
static jmethodID keyboardTypeMethod;
static jmethodID deadCharMethod;
static jclass inputDeviceClass;
static jmethodID getDeviceMethod;
static jmethodID keyCodeForLocationMethod;

void readKey(const AInputEvent* event, keyReading* reading) {
	reading->action = AKeyEvent_getAction(event);
	reading->keyCode = AKeyEvent_getKeyCode(event);
	reading->scanCode = AKeyEvent_getScanCode(event);
	reading->metaState = AKeyEvent_getMetaState(event);
	reading->deviceID = AInputEvent_getDeviceId(event);
	reading->repeatCount = AKeyEvent_getRepeatCount(event);
}

// clearException clears a pending exception and answers whether there was
// one.
static int clearException(void) {
	if (!(*env)->ExceptionCheck(env)) {
		return 0;
	}
	(*env)->ExceptionClear(env);
	return 1;
}

int attachCharacterMaps(JavaVM* vm) {
	if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
		return 0;
	}
	jclass class = (*env)->FindClass(env, "android/view/KeyCharacterMap");
	if (clearException() || class == NULL) {
		return 0;
	}
	characterMapClass = (*env)->NewGlobalRef(env, class);
	(*env)->DeleteLocalRef(env, class);
	loadMethod = (*env)->GetStaticMethodID(env, characterMapClass, "load", "(I)Landroid/view/KeyCharacterMap;");
	getMethod = (*env)->GetMethodID(env, characterMapClass, "get", "(II)I");
	keyboardTypeMethod = (*env)->GetMethodID(env, characterMapClass, "getKeyboardType", "()I");
	deadCharMethod = (*env)->GetStaticMethodID(env, characterMapClass, "getDeadChar", "(II)I");
	if (clearException() || loadMethod == NULL || getMethod == NULL || keyboardTypeMethod == NULL || deadCharMethod == NULL) {
		return 0;
	}
	class = (*env)->FindClass(env, "android/view/InputDevice");
	if (clearException() || class == NULL) {
		return 0;
	}
	inputDeviceClass = (*env)->NewGlobalRef(env, class);
	(*env)->DeleteLocalRef(env, class);
	getDeviceMethod = (*env)->GetStaticMethodID(env, inputDeviceClass, "getDevice", "(I)Landroid/view/InputDevice;");
	if (clearException() || getDeviceMethod == NULL) {
		return 0;
	}
	keyCodeForLocationMethod = (*env)->GetMethodID(env, inputDeviceClass, "getKeyCodeForKeyLocation", "(I)I");
	if (clearException()) {
		keyCodeForLocationMethod = NULL;
	}
	return 1;
}

int loadCharacterMap(characterMap* loaded, int32_t deviceID) {
	jobject map = (*env)->CallStaticObjectMethod(env, characterMapClass, loadMethod, deviceID);
	if (clearException() || map == NULL) {
		return 0;
	}
	int changed = loaded->deviceID != deviceID || loaded->map == NULL || !(*env)->IsSameObject(env, loaded->map, map);
	loaded->deviceID = deviceID;
	if (changed) {
		if (loaded->map != NULL) {
			(*env)->DeleteGlobalRef(env, loaded->map);
		}
		loaded->map = (*env)->NewGlobalRef(env, map);
	}
	(*env)->DeleteLocalRef(env, map);
	return changed;
}

int32_t readKeyboardType(const characterMap* loaded) {
	int32_t type = (*env)->CallIntMethod(env, loaded->map, keyboardTypeMethod);
	return clearException() ? 0 : type;
}

int32_t readCharacter(const characterMap* loaded, int32_t keyCode, int32_t metaState) {
	int32_t character = (*env)->CallIntMethod(env, loaded->map, getMethod, keyCode, metaState);
	return clearException() ? 0 : character;
}

void readKeyCodeCharacters(const characterMap* loaded, int32_t count, int32_t* characters) {
	for (int32_t keyCode = 1; keyCode < count; keyCode++) {
		characters[keyCode] = readCharacter(loaded, keyCode, 0);
	}
}

void readLayoutKeyCodes(const characterMap* loaded, const int32_t* locationKeyCodes, int32_t count, int32_t* layoutKeyCodes) {
	jobject device = NULL;
	if (keyCodeForLocationMethod != NULL) {
		device = (*env)->CallStaticObjectMethod(env, inputDeviceClass, getDeviceMethod, loaded->deviceID);
		if (clearException()) {
			device = NULL;
		}
	}
	for (int32_t i = 0; i < count; i++) {
		int32_t keyCode = 0;
		if (device != NULL && locationKeyCodes[i] != 0) {
			keyCode = (*env)->CallIntMethod(env, device, keyCodeForLocationMethod, locationKeyCodes[i]);
			if (clearException()) {
				keyCode = 0;
			}
		}
		layoutKeyCodes[i] = keyCode;
	}
	if (device != NULL) {
		(*env)->DeleteLocalRef(env, device);
	}
}

int32_t combineDeadCharacter(int32_t accent, int32_t character) {
	int32_t combined = (*env)->CallStaticIntMethod(env, characterMapClass, deadCharMethod, accent, character);
	return clearException() ? 0 : combined;
}
