//go:build cgo

package filesystemsandroid

/*
#cgo LDFLAGS: -landroid
#include <jni.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>

// keepAssetManager answers the AAssetManager of the activity's
// getAssets(), its Java AssetManager held by a global reference never
// deleted, so it outlives the activity, and the APK's path, from
// getPackageResourcePath(), in *apkPath, which the caller frees; or NULL,
// with why in *problem.
static AAssetManager* keepAssetManager(uintptr_t javaVM, uintptr_t activity, char** apkPath, const char** problem) {
	JavaVM* vm = (JavaVM*)javaVM;
	JNIEnv* env = NULL;
	int attached = 0;
	jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
	if (status == JNI_EDETACHED) {
		if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
			*problem = "attaching the thread to the Java VM failed";
			return NULL;
		}
		attached = 1;
	} else if (status != JNI_OK) {
		*problem = "the Java VM gave the thread no JNI environment";
		return NULL;
	}
	AAssetManager* manager = NULL;
	jclass activityClass = (*env)->GetObjectClass(env, (jobject)activity);
	jmethodID getAssets = (*env)->GetMethodID(env, activityClass, "getAssets", "()Landroid/content/res/AssetManager;");
	jobject assets = getAssets == NULL ? NULL : (*env)->CallObjectMethod(env, (jobject)activity, getAssets);
	jmethodID getPath = (*env)->ExceptionCheck(env) ? NULL :
		(*env)->GetMethodID(env, activityClass, "getPackageResourcePath", "()Ljava/lang/String;");
	jstring path = getPath == NULL ? NULL : (jstring)(*env)->CallObjectMethod(env, (jobject)activity, getPath);
	const char* pathText = path == NULL || (*env)->ExceptionCheck(env) ? NULL : (*env)->GetStringUTFChars(env, path, NULL);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
		*problem = "the activity's assets or package path could not be reached";
	} else if (assets == NULL || pathText == NULL) {
		*problem = "the activity answered no assets or no package path";
	} else {
		*apkPath = strdup(pathText);
		manager = AAssetManager_fromJava(env, (*env)->NewGlobalRef(env, assets));
	}
	if (pathText != NULL) {
		(*env)->ReleaseStringUTFChars(env, path, pathText);
	}
	if (path != NULL) {
		(*env)->DeleteLocalRef(env, path);
	}
	if (assets != NULL) {
		(*env)->DeleteLocalRef(env, assets);
	}
	(*env)->DeleteLocalRef(env, activityClass);
	if (attached) {
		(*vm)->DetachCurrentThread(vm);
	}
	return manager;
}
*/
import "C"

import (
	"fmt"
	"io"
	"os"
	"runtime"
	"sync"
	"unsafe"

	"github.com/dvoyni/gogpu"
)

// keptAssetManager and keptAssetSizes are the asset manager the first
// NewAssetFS kept for the process and the APK's assets it read, nil before;
// keptAssetManagerMutex guards them.
var (
	keptAssetManager      *C.AAssetManager
	keptAssetSizes        map[string]int64
	keptAssetManagerMutex sync.Mutex
)

// nativeAssetLibrary reads the APK's assets through an AAssetManager.
type nativeAssetLibrary struct {
	manager *C.AAssetManager
}

// openAssetLibrary answers the assets through the asset manager kept for
// the process, and their sizes, keeping the current activity's at the first
// call and reading its APK's zip directory: ErrNoActivity when there is no
// activity yet.
func openAssetLibrary() (assetLibrary, map[string]int64, error) {
	keptAssetManagerMutex.Lock()
	defer keptAssetManagerMutex.Unlock()
	if keptAssetManager == nil {
		activity, ok := gogpu.CurrentAndroidActivity()
		if !ok {
			return nil, nil, ErrNoActivity
		}
		manager, apkPath, err := keepAssetManager(activity)
		if err != nil {
			return nil, nil, err
		}
		sizes, err := readAPKFileAssetSizes(apkPath)
		if err != nil {
			return nil, nil, fmt.Errorf("filesystemsandroid: reading the assets of %s: %w", apkPath, err)
		}
		keptAssetManager = manager
		keptAssetSizes = sizes
	}
	return nativeAssetLibrary{manager: keptAssetManager}, keptAssetSizes, nil
}

func (l nativeAssetLibrary) open(name string) (io.ReadSeekCloser, bool) {
	nativeName := C.CString(name)
	defer C.free(unsafe.Pointer(nativeName))
	handle := C.AAssetManager_open(l.manager, nativeName, C.AASSET_MODE_RANDOM)
	if handle == nil {
		return nil, false
	}
	return &nativeAsset{handle: handle}, true
}

// keepAssetManager keeps activity's asset manager for the process, and
// answers it with the path of its APK.
func keepAssetManager(activity gogpu.AndroidActivity) (*C.AAssetManager, string, error) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	var apkPath *C.char
	var problem *C.char
	manager := C.keepAssetManager(C.uintptr_t(activity.JavaVM), C.uintptr_t(activity.JavaObject), &apkPath, &problem)
	if manager == nil {
		return nil, "", fmt.Errorf("filesystemsandroid: reaching the activity's assets: %s", C.GoString(problem))
	}
	defer C.free(unsafe.Pointer(apkPath))
	return manager, C.GoString(apkPath), nil
}

// readAPKFileAssetSizes answers the length of every asset in the APK file
// apkPath, by name.
func readAPKFileAssetSizes(apkPath string) (map[string]int64, error) {
	apk, err := os.Open(apkPath)
	if err != nil {
		return nil, err
	}
	defer func() { _ = apk.Close() }() // a file only read has nothing to flush
	info, err := apk.Stat()
	if err != nil {
		return nil, err
	}
	return readAPKAssetSizes(apk, info.Size())
}
