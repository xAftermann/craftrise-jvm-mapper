#ifndef NEPTUNE_JNI_H
#define NEPTUNE_JNI_H

#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <stdio.h>
#include "strings.h"

typedef int32_t jint;
typedef int64_t jlong;
typedef float   jfloat;
typedef double  jdouble;
typedef uint8_t jboolean;
typedef int8_t  jbyte;
typedef int16_t jshort;
typedef uint16_t jchar;
typedef int32_t jsize;

typedef void* jobject;
typedef jobject jclass;
typedef jobject jstring;
typedef jobject jbyteArray;
typedef jobject jobjectArray;
typedef void* jmethodID;
typedef void* jfieldID;

#define JNI_OK 0
#define JNI_EDETACHED (-2)
#define JNI_VERSION_1_6 0x00010006

struct JNIEnv_;
typedef const struct JNINativeInterface_* JNIEnv;

struct JavaVM_;
typedef const struct JNIInvokeInterface_* JavaVM;

struct JNIInvokeInterface_ {
    void* reserved0;
    void* reserved1;
    void* reserved2;
    jint (WINAPI *DestroyJavaVM)(JavaVM* vm);
    jint (WINAPI *AttachCurrentThread)(JavaVM* vm, void** penv, void* args);
    jint (WINAPI *DetachCurrentThread)(JavaVM* vm);
    jint (WINAPI *GetEnv)(JavaVM* vm, void** penv, jint version);
    jint (WINAPI *AttachCurrentThreadAsDaemon)(JavaVM* vm, void** penv, void* args);
};

struct JNINativeInterface_ {
    void* reserved0;
    void* reserved1;
    void* reserved2;
    void* reserved3;
    jint (WINAPI *GetVersion)(JNIEnv* env);
    jclass (WINAPI *DefineClass)(JNIEnv* env, const char* name, jobject loader, const jbyte* buf, jsize len);
    jclass (WINAPI *FindClass)(JNIEnv* env, const char* name);
    void* pad7[8];
    jboolean (WINAPI *ExceptionCheck_unused)(JNIEnv* env);
    void (WINAPI *ExceptionDescribe)(JNIEnv* env);
    void (WINAPI *ExceptionClear)(JNIEnv* env);
    void* pad18[3];
    jint (WINAPI *PushLocalFrame)(JNIEnv* env, jint capacity);
    void* pad21[2];
    void (WINAPI *DeleteLocalRef)(JNIEnv* env, jobject obj);
    void* pad24[9];
    jmethodID (WINAPI *GetMethodID)(JNIEnv* env, jclass clazz, const char* name, const char* sig);
    jobject (WINAPI *CallObjectMethod)(JNIEnv* env, jobject obj, jmethodID methodID, ...);
    void* pad35[60];
    jfieldID (WINAPI *GetFieldID)(JNIEnv* env, jclass clazz, const char* name, const char* sig);
};

#define JNI_FN(env, idx) ((*(void***)(env))[idx])

typedef jint (WINAPI *PFN_JNI_GetCreatedJavaVMs)(JavaVM** vmBuf, jsize bufLen, jsize* nVMs);

static JavaVM* g_jvm = NULL;
static volatile int g_jniReady = 0;
static JNIEnv* volatile g_capturedJniEnv = NULL;
static volatile DWORD g_capturedJniTid = 0;

static jclass jni_find_class(JNIEnv* env, const char* name) {
    typedef jclass (WINAPI *fn_t)(JNIEnv*, const char*);
    return ((fn_t)JNI_FN(env, 6))(env, name);
}

static jfieldID jni_from_reflected_field(JNIEnv* env, jobject field) {
    typedef jfieldID (WINAPI *fn_t)(JNIEnv*, jobject);
    return ((fn_t)JNI_FN(env, 8))(env, field);
}

static jclass jni_get_superclass(JNIEnv* env, jclass cls) {
    typedef jclass (WINAPI *fn_t)(JNIEnv*, jclass);
    return ((fn_t)JNI_FN(env, 10))(env, cls);
}

static void jni_exception_clear(JNIEnv* env) {
    typedef void (WINAPI *fn_t)(JNIEnv*);
    ((fn_t)JNI_FN(env, 17))(env);
}

static jint jni_push_local_frame(JNIEnv* env, jint capacity) {
    typedef jint (WINAPI *fn_t)(JNIEnv*, jint);
    return ((fn_t)JNI_FN(env, 19))(env, capacity);
}

static jobject jni_pop_local_frame(JNIEnv* env, jobject result) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject);
    return ((fn_t)JNI_FN(env, 20))(env, result);
}

static jobject jni_new_global_ref(JNIEnv* env, jobject obj) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject);
    return ((fn_t)JNI_FN(env, 21))(env, obj);
}

static void jni_delete_global_ref(JNIEnv* env, jobject obj) {
    if (!obj) return;
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject);
    ((fn_t)JNI_FN(env, 22))(env, obj);
}

static void jni_delete_local_ref(JNIEnv* env, jobject obj) {
    if (!obj) return;
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject);
    ((fn_t)JNI_FN(env, 23))(env, obj);
}

static jboolean jni_is_same_object(JNIEnv* env, jobject a, jobject b) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*, jobject, jobject);
    return ((fn_t)JNI_FN(env, 24))(env, a, b);
}

static jobject jni_new_object_6d(JNIEnv* env, jclass cls, jmethodID mid, double d1, double d2, double d3, double d4, double d5, double d6) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jclass, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 28))(env, cls, mid, d1, d2, d3, d4, d5, d6);
}

static jclass jni_get_object_class(JNIEnv* env, jobject obj) {
    typedef jclass (WINAPI *fn_t)(JNIEnv*, jobject);
    return ((fn_t)JNI_FN(env, 31))(env, obj);
}

static jboolean jni_is_instance_of(JNIEnv* env, jobject obj, jclass cls) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*, jobject, jclass);
    return ((fn_t)JNI_FN(env, 32))(env, obj, cls);
}

static jmethodID jni_get_method_id(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    typedef jmethodID (WINAPI *fn_t)(JNIEnv*, jclass, const char*, const char*);
    return ((fn_t)JNI_FN(env, 33))(env, cls, name, sig);
}

static jobject jni_call_object_method_0(JNIEnv* env, jobject obj, jmethodID mid) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 34))(env, obj, mid);
}

static jobject jni_call_object_method_1(JNIEnv* env, jobject obj, jmethodID mid, jobject a1) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 34))(env, obj, mid, a1);
}

static jobject jni_call_object_method_2(JNIEnv* env, jobject obj, jmethodID mid, jobject a1, jobject a2) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 34))(env, obj, mid, a1, a2);
}

static jobject jni_call_object_method_3(JNIEnv* env, jobject obj, jmethodID mid, jobject a1, jobject a2, jobject a3) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 34))(env, obj, mid, a1, a2, a3);
}

static jboolean jni_call_boolean_method_0(JNIEnv* env, jobject obj, jmethodID mid) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 37))(env, obj, mid);
}

static jboolean jni_call_boolean_method_1(JNIEnv* env, jobject obj, jmethodID mid, jobject a1) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 37))(env, obj, mid, a1);
}

static jfloat jni_call_float_method_0(JNIEnv* env, jobject obj, jmethodID mid) {
    typedef jfloat (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 55))(env, obj, mid);
}

static jfieldID jni_get_field_id(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    typedef jfieldID (WINAPI *fn_t)(JNIEnv*, jclass, const char*, const char*);
    return ((fn_t)JNI_FN(env, 94))(env, cls, name, sig);
}

static jobject jni_get_object_field(JNIEnv* env, jobject obj, jfieldID fid) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID);
    return ((fn_t)JNI_FN(env, 95))(env, obj, fid);
}

static jint jni_get_int_field(JNIEnv* env, jobject obj, jfieldID fid) {
    typedef jint (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID);
    return ((fn_t)JNI_FN(env, 100))(env, obj, fid);
}

static jlong jni_get_long_field(JNIEnv* env, jobject obj, jfieldID fid) {
    typedef jlong (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID);
    return ((fn_t)JNI_FN(env, 101))(env, obj, fid);
}

static jdouble jni_get_double_field(JNIEnv* env, jobject obj, jfieldID fid) {
    typedef jdouble (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID);
    return ((fn_t)JNI_FN(env, 103))(env, obj, fid);
}

static void jni_set_object_field(JNIEnv* env, jobject obj, jfieldID fid, jobject val) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID, jobject);
    ((fn_t)JNI_FN(env, 104))(env, obj, fid, val);
}

static void jni_set_int_field(JNIEnv* env, jobject obj, jfieldID fid, jint val) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID, jint);
    ((fn_t)JNI_FN(env, 109))(env, obj, fid, val);
}

static void jni_set_long_field(JNIEnv* env, jobject obj, jfieldID fid, jlong val) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID, jlong);
    ((fn_t)JNI_FN(env, 110))(env, obj, fid, val);
}

static void jni_set_double_field(JNIEnv* env, jobject obj, jfieldID fid, jdouble val) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jfieldID, jdouble);
    ((fn_t)JNI_FN(env, 112))(env, obj, fid, val);
}

static void jni_call_void_method_1d(JNIEnv* env, jobject obj, jmethodID mid, jdouble d) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    ((fn_t)JNI_FN(env, 61))(env, obj, mid, d);
}

static void jni_call_void_method_2i_1j(JNIEnv* env, jobject obj, jmethodID mid, jint a1, jint a2, jlong a3) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    ((fn_t)JNI_FN(env, 61))(env, obj, mid, a1, a2, a3);
}

static jint jni_call_int_method_0(JNIEnv* env, jobject obj, jmethodID mid) {
    typedef jint (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 49))(env, obj, mid);
}

static jmethodID jni_get_static_method_id(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    typedef jmethodID (WINAPI *fn_t)(JNIEnv*, jclass, const char*, const char*);
    return ((fn_t)JNI_FN(env, 113))(env, cls, name, sig);
}

static jobject jni_call_static_object_method_0(JNIEnv* env, jclass cls, jmethodID mid) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jclass, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 114))(env, cls, mid);
}

static jboolean jni_call_static_boolean_method_0(JNIEnv* env, jclass cls, jmethodID mid) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*, jclass, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 117))(env, cls, mid);
}

static jobject jni_call_static_object_method_3(JNIEnv* env, jclass cls, jmethodID mid, jobject a1, jboolean a2, jobject a3) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jclass, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 114))(env, cls, mid, a1, a2, a3);
}

static jfieldID jni_get_static_field_id(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    typedef jfieldID (WINAPI *fn_t)(JNIEnv*, jclass, const char*, const char*);
    return ((fn_t)JNI_FN(env, 144))(env, cls, name, sig);
}

static jobject jni_get_static_object_field(JNIEnv* env, jclass cls, jfieldID fid) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jclass, jfieldID);
    return ((fn_t)JNI_FN(env, 145))(env, cls, fid);
}

static jstring jni_new_string_utf(JNIEnv* env, const char* bytes) {
    typedef jstring (WINAPI *fn_t)(JNIEnv*, const char*);
    return ((fn_t)JNI_FN(env, 167))(env, bytes);
}

static const char* jni_get_string_utf_chars(JNIEnv* env, jstring str, jboolean* isCopy) {
    typedef const char* (WINAPI *fn_t)(JNIEnv*, jstring, jboolean*);
    return ((fn_t)JNI_FN(env, 169))(env, str, isCopy);
}

static void jni_release_string_utf_chars(JNIEnv* env, jstring str, const char* utf) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jstring, const char*);
    ((fn_t)JNI_FN(env, 170))(env, str, utf);
}

static jsize jni_get_array_length(JNIEnv* env, jobjectArray arr) {
    typedef jsize (WINAPI *fn_t)(JNIEnv*, jobjectArray);
    return ((fn_t)JNI_FN(env, 171))(env, arr);
}

static jobject jni_get_object_array_element(JNIEnv* env, jobjectArray arr, jsize index) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobjectArray, jsize);
    return ((fn_t)JNI_FN(env, 173))(env, arr, index);
}

static jbyteArray jni_new_byte_array(JNIEnv* env, jsize len) {
    typedef jbyteArray (WINAPI *fn_t)(JNIEnv*, jsize);
    return ((fn_t)JNI_FN(env, 176))(env, len);
}

static void jni_set_byte_array_region(JNIEnv* env, jbyteArray arr, jsize start, jsize len, const jbyte* buf) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jbyteArray, jsize, jsize, const jbyte*);
    ((fn_t)JNI_FN(env, 208))(env, arr, start, len, buf);
}

static void jni_get_byte_array_region(JNIEnv* env, jobject arr, jsize start, jsize len, jbyte* buf) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jsize, jsize, jbyte*);
    ((fn_t)JNI_FN(env, 200))(env, arr, start, len, buf);
}

static void jni_get_char_array_region(JNIEnv* env, jobject arr, jsize start, jsize len, jchar* buf) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jsize, jsize, jchar*);
    ((fn_t)JNI_FN(env, 201))(env, arr, start, len, buf);
}

static void jni_get_short_array_region(JNIEnv* env, jobject arr, jsize start, jsize len, jshort* buf) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jsize, jsize, jshort*);
    ((fn_t)JNI_FN(env, 202))(env, arr, start, len, buf);
}

static void jni_get_int_array_region(JNIEnv* env, jobject arr, jsize start, jsize len, jint* buf) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jsize, jsize, jint*);
    ((fn_t)JNI_FN(env, 203))(env, arr, start, len, buf);
}

static jdouble jni_call_double_method_1(JNIEnv* env, jobject obj, jmethodID mid, jobject a1) {
    typedef jdouble (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 58))(env, obj, mid, a1);
}

static void jni_call_void_method_obj_d(JNIEnv* env, jobject obj, jmethodID mid, jobject a1, jdouble d) {
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    ((fn_t)JNI_FN(env, 61))(env, obj, mid, a1, d);
}

typedef union {
    jboolean z;
    jbyte    b;
    jchar    c;
    jshort   s;
    jint     i;
    jlong    j;
    jfloat   f;
    jdouble  d;
    jobject  l;
} jvalue_nep;

static jfloat jni_call_float_method_1(JNIEnv* env, jobject obj, jmethodID mid, jobject a1) {
    typedef jfloat (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 55))(env, obj, mid, a1);
}

static void jni_call_void_method_obj_i(JNIEnv* env, jobject obj, jmethodID mid, jobject a1, jint val) {
    jvalue_nep args[2];
    args[0].l = a1;
    args[1].i = val;
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, const jvalue_nep*);
    ((fn_t)JNI_FN(env, 63))(env, obj, mid, args);
}

static void jni_call_void_method_obj_z(JNIEnv* env, jobject obj, jmethodID mid, jobject a1, jboolean val) {
    jvalue_nep args[2];
    args[0].l = a1;
    args[1].z = val;
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, const jvalue_nep*);
    ((fn_t)JNI_FN(env, 63))(env, obj, mid, args);
}

static void jni_call_void_method_obj_f(JNIEnv* env, jobject obj, jmethodID mid, jobject a1, jfloat val) {
    jvalue_nep args[2];
    args[0].l = a1;
    args[1].f = val;
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, const jvalue_nep*);
    ((fn_t)JNI_FN(env, 63))(env, obj, mid, args);
}

static jint jni_call_int_method_1(JNIEnv* env, jobject obj, jmethodID mid, jobject a1) {
    typedef jint (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 49))(env, obj, mid, a1);
}

static jobject jni_call_object_method_1i(JNIEnv* env, jobject obj, jmethodID mid, jint a1) {
    typedef jobject (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return ((fn_t)JNI_FN(env, 34))(env, obj, mid, a1);
}

static jboolean jni_exception_check(JNIEnv* env) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*);
    return ((fn_t)JNI_FN(env, 228))(env);
}

static void* jni_get_direct_buffer_address(JNIEnv* env, jobject buf) {
    typedef void* (WINAPI *fn_t)(JNIEnv*, jobject);
    return ((fn_t)JNI_FN(env, 230))(env, buf);
}

static jlong jni_get_direct_buffer_capacity(JNIEnv* env, jobject buf) {
    typedef jlong (WINAPI *fn_t)(JNIEnv*, jobject);
    return ((fn_t)JNI_FN(env, 231))(env, buf);
}

static char g_jniErrReason[128] = "none";

static int neptune_jni_init(void) {

    char lwjglName[32];
    nep_str_dec(NSTR_LWJGL64, 0, lwjglName, sizeof(lwjglName));
    HMODULE hLwjgl = GetModuleHandleA(lwjglName);
    nep_wipe_buf(lwjglName, sizeof(lwjglName));
    if (hLwjgl) {
        BYTE* pOnLoad = (BYTE*)GetProcAddress(hLwjgl, "JNI_OnLoad");
        if (pOnLoad) {
            for (int i = 0; i < 64; i++) {
                if (pOnLoad[i] == 0x48 && pOnLoad[i + 1] == 0x89 && pOnLoad[i + 2] == 0x0D) {
                    int32_t disp = 0;
                    memcpy(&disp, pOnLoad + i + 3, 4);
                    JavaVM** pGlobalVm = (JavaVM**)(pOnLoad + i + 7 + disp);
                    if (pGlobalVm && *pGlobalVm) {
                        g_jvm = *pGlobalVm;
                        g_jniReady = 1;
                        return 1;
                    }
                    break;
                }
            }
        }
    }

    HMODULE hJvm = GetModuleHandleA("jvm.dll");
    PFN_JNI_GetCreatedJavaVMs pGetVMs = NULL;
    if (hJvm) {
        pGetVMs = (PFN_JNI_GetCreatedJavaVMs)GetProcAddress(hJvm, "JNI_GetCreatedJavaVMs");
    }
    if (!pGetVMs) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
        if (snap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me;
            me.dwSize = sizeof(me);
            if (Module32FirstW(snap, &me)) {
                do {
                    FARPROC fp = GetProcAddress(me.hModule, "JNI_GetCreatedJavaVMs");
                    if (fp) {
                        hJvm = me.hModule;
                        pGetVMs = (PFN_JNI_GetCreatedJavaVMs)fp;
                        break;
                    }
                } while (Module32NextW(snap, &me));
            }
            CloseHandle(snap);
        }
    }
    if (!pGetVMs) {
        snprintf(g_jniErrReason, sizeof(g_jniErrReason), "no_JNI_GetCreatedJavaVMs (hJvm=%p err=%lu)", (void*)hJvm, (unsigned long)GetLastError());
        return 0;
    }

    JavaVM* vms[1] = { NULL };
    jsize count = 0;
    jint rc = pGetVMs(vms, 1, &count);
    if (rc != JNI_OK || count <= 0 || !vms[0]) {
        snprintf(g_jniErrReason, sizeof(g_jniErrReason), "GetCreatedJavaVMs rc=%d count=%d vm=%p", (int)rc, (int)count, (void*)vms[0]);
        return 0;
    }

    g_jvm = vms[0];
    g_jniReady = 1;
    return 1;
}

static JNIEnv* neptune_jni_get_env(void) {
    if (g_capturedJniEnv) {
        JNIEnv* cap = g_capturedJniEnv;
        if (!g_jvm) {
            typedef jint (WINAPI *get_vm_fn)(JNIEnv*, JavaVM**);
            JavaVM* vm = NULL;
            if (((get_vm_fn)JNI_FN(cap, 219))(cap, &vm) == JNI_OK && vm) {
                g_jvm = vm;
                g_jniReady = 1;
            }
        }
        if (GetCurrentThreadId() == g_capturedJniTid) {
            return cap;
        }
    }
    if (!g_jniReady && !neptune_jni_init()) {
        return NULL;
    }
    if (!g_jvm) {
        snprintf(g_jniErrReason, sizeof(g_jniErrReason), "g_jvm_null");
        return NULL;
    }
    void* penv = NULL;
    jint rc = (*g_jvm)->GetEnv(g_jvm, &penv, JNI_VERSION_1_6);
    if (rc == JNI_EDETACHED) {
        rc = (*g_jvm)->AttachCurrentThreadAsDaemon(g_jvm, &penv, NULL);
        if (rc != JNI_OK || !penv) {
            snprintf(g_jniErrReason, sizeof(g_jniErrReason), "AttachCurrentThreadAsDaemon rc=%d", (int)rc);
            return NULL;
        }
        return (JNIEnv*)penv;
    }
    if (rc != JNI_OK || !penv) {
        snprintf(g_jniErrReason, sizeof(g_jniErrReason), "GetEnv rc=%d penv=%p", (int)rc, penv);
        return NULL;
    }
    return (JNIEnv*)penv;
}

static jclass neptune_jni_define_anonymous(JNIEnv* env, jclass hostClass, const unsigned char* bytes, int len) {
    if (!env || !hostClass || !bytes || len <= 0) return NULL;

    jclass unsafeCls = jni_find_class(env, "sun/misc/Unsafe");
    if (!unsafeCls || jni_exception_check(env)) {
        jni_exception_clear(env);
        return NULL;
    }

    jfieldID theUnsafeFid = jni_get_static_field_id(env, unsafeCls, "theUnsafe", "Lsun/misc/Unsafe;");
    if (!theUnsafeFid || jni_exception_check(env)) {
        jni_exception_clear(env);
        jni_delete_local_ref(env, unsafeCls);
        return NULL;
    }

    jobject unsafeObj = jni_get_static_object_field(env, unsafeCls, theUnsafeFid);
    if (!unsafeObj || jni_exception_check(env)) {
        jni_exception_clear(env);
        jni_delete_local_ref(env, unsafeCls);
        return NULL;
    }

    jmethodID defAnonMid = jni_get_method_id(env, unsafeCls, "defineAnonymousClass", "(Ljava/lang/Class;[B[Ljava/lang/Object;)Ljava/lang/Class;");
    if (!defAnonMid || jni_exception_check(env)) {
        jni_exception_clear(env);
        jni_delete_local_ref(env, unsafeObj);
        jni_delete_local_ref(env, unsafeCls);
        return NULL;
    }

    jbyteArray jbytes = jni_new_byte_array(env, (jsize)len);
    if (!jbytes || jni_exception_check(env)) {
        jni_exception_clear(env);
        jni_delete_local_ref(env, unsafeObj);
        jni_delete_local_ref(env, unsafeCls);
        return NULL;
    }

    jni_set_byte_array_region(env, jbytes, 0, (jsize)len, (const jbyte*)bytes);
    jclass loaded = (jclass)jni_call_object_method_3(env, unsafeObj, defAnonMid, hostClass, jbytes, NULL);
    if (jni_exception_check(env)) {
        jni_exception_clear(env);
        loaded = NULL;
    }

    jni_delete_local_ref(env, jbytes);
    jni_delete_local_ref(env, unsafeObj);
    jni_delete_local_ref(env, unsafeCls);
    return loaded;
}

#endif
