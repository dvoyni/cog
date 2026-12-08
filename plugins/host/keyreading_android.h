// The key reader: one C call reads what host needs of a key event, and the
// keyboard's character maps are read through JNI, KeyCharacterMap's, on the
// input thread, inputthread_android.go, which attaches to the VM once for
// its life.

#ifndef HOST_KEYREADING_ANDROID_H
#define HOST_KEYREADING_ANDROID_H

#include <stdint.h>

#include <jni.h>
#include <android/input.h>

// keyReading is a key event's action, key code, scan code, 0 for none, meta
// state, the ID of the device it came from and its repeat count.
typedef struct {
	int32_t action;
	int32_t keyCode;
	int32_t scanCode;
	int32_t metaState;
	int32_t deviceID;
	int32_t repeatCount;
} keyReading;

// characterMap is the character map a device had when it was last loaded:
// the device's ID and a global reference to its KeyCharacterMap, NULL before
// any was loaded.
typedef struct {
	int32_t deviceID;
	jobject map;
} characterMap;

// readKey reads event, a key event, into reading.
void readKey(const AInputEvent* event, keyReading* reading);

// attachCharacterMaps attaches the calling thread to vm for the thread's
// life and looks KeyCharacterMap's and InputDevice's methods up, answering
// 0 when it cannot; InputDevice's getKeyCodeForKeyLocation alone may be
// missing, as it is below API 33.
// The calls below are made on that thread alone, once it answered 1.
int attachCharacterMaps(JavaVM* vm);

// loadCharacterMap loads the character map of the device deviceID has now,
// Android's virtual keyboard's for a device gone, into loaded, and answers 1
// where it holds another device's or another map than before, otherwise 0.
// loaded keeps what it held where the map cannot be loaded.
int loadCharacterMap(characterMap* loaded, int32_t deviceID);

// readKeyboardType answers loaded's KeyCharacterMap.getKeyboardType.
int32_t readKeyboardType(const characterMap* loaded);

// readCharacter answers the character loaded types for keyCode with the
// meta state metaState, KeyCharacterMap.get: a dead key's accent with
// COMBINING_ACCENT set, or 0 for none.
int32_t readCharacter(const characterMap* loaded, int32_t keyCode, int32_t metaState);

// readKeyCodeCharacters reads into characters, indexed by key code, the
// character loaded types for each key code from 1 to below count with no
// meta state, as readCharacter does, leaving the key code 0's as it is.
void readKeyCodeCharacters(const characterMap* loaded, int32_t count, int32_t* characters);

// readLayoutKeyCodes reads into layoutKeyCodes the key code the layout of
// loaded's device gives the place of each of count key codes in
// locationKeyCodes, each the key code of a place in the US layout:
// InputDevice.getKeyCodeForKeyLocation, from API 33. It reads 0 for a
// location key code of 0, and for every one below API 33, where the device
// is gone, or where the call fails.
void readLayoutKeyCodes(const characterMap* loaded, const int32_t* locationKeyCodes, int32_t count, int32_t* layoutKeyCodes);

// combineDeadCharacter answers the character accent, a dead key's, makes
// of character, KeyCharacterMap.getDeadChar, or 0 for none.
int32_t combineDeadCharacter(int32_t accent, int32_t character);

#endif
