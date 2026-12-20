#include "jvm.h"
#include "ipc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HMODULE g_selfMod = NULL;
static NeptuneMapperIPC* g_ipc = NULL;

static void nm_set_progress(LONG state, LONG pct, const char* step, const char* err) {
    if (!g_ipc) return;
    if (step) snprintf(g_ipc->stepText, sizeof(g_ipc->stepText), "%s", step);
    if (err) snprintf(g_ipc->errText, sizeof(g_ipc->errText), "%s", err);
    g_ipc->pct = pct;
    MemoryBarrier();
    g_ipc->state = state;
}

typedef struct {
    jclass clsClass, fieldCls, methCls, strCls, objCls, uuidCls, threadCls;
    jclass mapCls, entryCls, setCls, colCls, listCls, stackCls;

    jmethodID mClsGetName, mClsGetSuper, mClsGetIfaces, mClsGetDeclFields, mClsGetDeclMethods;
    jmethodID mClsIsPrim, mClsIsIface, mClsGetComp, mClsGetLoader, mClsForName;

    jmethodID mFldGetName, mFldGetType, mFldGetMods, mFldSetAcc, mFldGet;
    jmethodID mFldGetInt, mFldGetFloat, mFldGetDouble, mFldGetBool, mFldGetLong;

    jmethodID mMethGetName, mMethGetRet, mMethGetParams, mMethGetMods, mMethInvoke;

    jmethodID mThAllStacks, mThGetLoader, mThGetName;
    jmethodID mSteGetClsName;

    jmethodID mMapEntrySet, mMapSize, mSetToArray, mEntryGetKey, mEntryGetVal;
    jmethodID mColToArray, mColSize, mListSize, mListGet, mUuidVersion;

    jmethodID mParentLoader;
    jfieldID  fClClasses;
    jmethodID mVecToArr;
} NmRefl;

static NmRefl g_r = {0};

static jclass nm_gref_cls(JNIEnv* env, const char* internalName) {
    jclass lc = jni_find_class(env, internalName);
    if (!lc || jni_exception_check(env)) {
        jni_exception_clear(env);
        return NULL;
    }
    jclass gc = (jclass)jni_new_global_ref(env, lc);
    jni_delete_local_ref(env, lc);
    if (jni_exception_check(env)) {
        jni_exception_clear(env);
        return NULL;
    }
    return gc;
}

static int nm_init_refl(JNIEnv* env) {
    g_r.clsClass = nm_gref_cls(env, "java/lang/Class");
    g_r.fieldCls = nm_gref_cls(env, "java/lang/reflect/Field");
    g_r.methCls  = nm_gref_cls(env, "java/lang/reflect/Method");
    g_r.strCls   = nm_gref_cls(env, "java/lang/String");
    g_r.objCls   = nm_gref_cls(env, "java/lang/Object");
    g_r.uuidCls  = nm_gref_cls(env, "java/util/UUID");
    g_r.threadCls = nm_gref_cls(env, "java/lang/Thread");
    g_r.mapCls   = nm_gref_cls(env, "java/util/Map");
    g_r.entryCls = nm_gref_cls(env, "java/util/Map$Entry");
    g_r.setCls   = nm_gref_cls(env, "java/util/Set");
    g_r.colCls   = nm_gref_cls(env, "java/util/Collection");
    g_r.listCls  = nm_gref_cls(env, "java/util/List");
    g_r.stackCls = nm_gref_cls(env, "java/lang/StackTraceElement");
    if (!g_r.clsClass || !g_r.fieldCls || !g_r.methCls || !g_r.strCls || !g_r.threadCls || !g_r.mapCls) return 0;

    g_r.mClsGetName        = jni_get_method_id(env, g_r.clsClass, "getName", "()Ljava/lang/String;");
    g_r.mClsGetSuper       = jni_get_method_id(env, g_r.clsClass, "getSuperclass", "()Ljava/lang/Class;");
    g_r.mClsGetIfaces      = jni_get_method_id(env, g_r.clsClass, "getInterfaces", "()[Ljava/lang/Class;");
    g_r.mClsGetDeclFields  = jni_get_method_id(env, g_r.clsClass, "getDeclaredFields", "()[Ljava/lang/reflect/Field;");
    g_r.mClsGetDeclMethods = jni_get_method_id(env, g_r.clsClass, "getDeclaredMethods", "()[Ljava/lang/reflect/Method;");
    g_r.mClsIsPrim         = jni_get_method_id(env, g_r.clsClass, "isPrimitive", "()Z");
    g_r.mClsIsIface        = jni_get_method_id(env, g_r.clsClass, "isInterface", "()Z");
    g_r.mClsGetComp        = jni_get_method_id(env, g_r.clsClass, "getComponentType", "()Ljava/lang/Class;");
    g_r.mClsGetLoader      = jni_get_method_id(env, g_r.clsClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
    g_r.mClsForName        = jni_get_static_method_id(env, g_r.clsClass, "forName", "(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;");

    g_r.mFldGetName   = jni_get_method_id(env, g_r.fieldCls, "getName", "()Ljava/lang/String;");
    g_r.mFldGetType   = jni_get_method_id(env, g_r.fieldCls, "getType", "()Ljava/lang/Class;");
    g_r.mFldGetMods   = jni_get_method_id(env, g_r.fieldCls, "getModifiers", "()I");
    g_r.mFldSetAcc    = jni_get_method_id(env, g_r.fieldCls, "setAccessible", "(Z)V");
    g_r.mFldGet       = jni_get_method_id(env, g_r.fieldCls, "get", "(Ljava/lang/Object;)Ljava/lang/Object;");
    g_r.mFldGetInt    = jni_get_method_id(env, g_r.fieldCls, "getInt", "(Ljava/lang/Object;)I");
    g_r.mFldGetFloat  = jni_get_method_id(env, g_r.fieldCls, "getFloat", "(Ljava/lang/Object;)F");
    g_r.mFldGetDouble = jni_get_method_id(env, g_r.fieldCls, "getDouble", "(Ljava/lang/Object;)D");
    g_r.mFldGetBool   = jni_get_method_id(env, g_r.fieldCls, "getBoolean", "(Ljava/lang/Object;)Z");
    g_r.mFldGetLong   = jni_get_method_id(env, g_r.fieldCls, "getLong", "(Ljava/lang/Object;)J");

    g_r.mMethGetName   = jni_get_method_id(env, g_r.methCls, "getName", "()Ljava/lang/String;");
    g_r.mMethGetRet    = jni_get_method_id(env, g_r.methCls, "getReturnType", "()Ljava/lang/Class;");
    g_r.mMethGetParams = jni_get_method_id(env, g_r.methCls, "getParameterTypes", "()[Ljava/lang/Class;");
    g_r.mMethGetMods   = jni_get_method_id(env, g_r.methCls, "getModifiers", "()I");
    g_r.mMethInvoke    = jni_get_method_id(env, g_r.methCls, "invoke", "(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;");

    g_r.mThAllStacks = jni_get_static_method_id(env, g_r.threadCls, "getAllStackTraces", "()Ljava/util/Map;");
    g_r.mThGetLoader = jni_get_method_id(env, g_r.threadCls, "getContextClassLoader", "()Ljava/lang/ClassLoader;");
    g_r.mThGetName   = jni_get_method_id(env, g_r.threadCls, "getName", "()Ljava/lang/String;");
    g_r.mSteGetClsName = g_r.stackCls ? jni_get_method_id(env, g_r.stackCls, "getClassName", "()Ljava/lang/String;") : NULL;

    g_r.mMapEntrySet = jni_get_method_id(env, g_r.mapCls, "entrySet", "()Ljava/util/Set;");
    g_r.mMapSize     = jni_get_method_id(env, g_r.mapCls, "size", "()I");
    g_r.mSetToArray  = g_r.setCls ? jni_get_method_id(env, g_r.setCls, "toArray", "()[Ljava/lang/Object;") : NULL;
    g_r.mEntryGetKey = g_r.entryCls ? jni_get_method_id(env, g_r.entryCls, "getKey", "()Ljava/lang/Object;") : NULL;
    g_r.mEntryGetVal = g_r.entryCls ? jni_get_method_id(env, g_r.entryCls, "getValue", "()Ljava/lang/Object;") : NULL;
    g_r.mColToArray  = g_r.colCls ? jni_get_method_id(env, g_r.colCls, "toArray", "()[Ljava/lang/Object;") : NULL;
    g_r.mColSize     = g_r.colCls ? jni_get_method_id(env, g_r.colCls, "size", "()I") : NULL;
    g_r.mListSize    = g_r.listCls ? jni_get_method_id(env, g_r.listCls, "size", "()I") : NULL;
    g_r.mListGet     = g_r.listCls ? jni_get_method_id(env, g_r.listCls, "get", "(I)Ljava/lang/Object;") : NULL;
    g_r.mUuidVersion = g_r.uuidCls ? jni_get_method_id(env, g_r.uuidCls, "version", "()I") : NULL;

    jni_exception_clear(env);
    return (g_r.mClsGetName && g_r.mClsGetDeclFields && g_r.mClsGetDeclMethods && g_r.mFldGetName &&
            g_r.mFldSetAcc && g_r.mFldGet && g_r.mThAllStacks && g_r.mMapEntrySet && g_r.mSetToArray) ? 1 : 0;
}

static void nm_read_jstr(JNIEnv* env, jstring js, char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!js || jni_exception_check(env)) { jni_exception_clear(env); return; }
    const char* utf = jni_get_string_utf_chars(env, js, NULL);
    if (utf) {
        snprintf(out, cap, "%s", utf);
        jni_release_string_utf_chars(env, js, utf);
    }
}

static void nm_get_cls_name(JNIEnv* env, jclass c, char* out, size_t cap) {
    out[0] = '\0';
    if (!c) return;
    jstring js = (jstring)jni_call_object_method_0(env, c, g_r.mClsGetName);
    if (js && !jni_exception_check(env)) {
        nm_read_jstr(env, js, out, cap);
        jni_delete_local_ref(env, js);
    } else jni_exception_clear(env);
}

static void nm_dot_to_slash(const char* in, char* out, size_t cap) {
    size_t i = 0;
    for (; in && in[i] && i + 1 < cap; ++i) out[i] = (in[i] == '.') ? '/' : in[i];
    out[i] = '\0';
}

static void nm_type_to_desc(JNIEnv* env, jclass cls, char* out, size_t cap) {
    if (!cls || cap < 4) { snprintf(out, cap, "Ljava/lang/Object;"); return; }
    char name[192] = "";
    nm_get_cls_name(env, cls, name, sizeof(name));
    if (!name[0]) { snprintf(out, cap, "Ljava/lang/Object;"); return; }
    if (strcmp(name, "void") == 0)    { snprintf(out, cap, "V"); return; }
    if (strcmp(name, "boolean") == 0) { snprintf(out, cap, "Z"); return; }
    if (strcmp(name, "byte") == 0)    { snprintf(out, cap, "B"); return; }
    if (strcmp(name, "char") == 0)    { snprintf(out, cap, "C"); return; }
    if (strcmp(name, "short") == 0)   { snprintf(out, cap, "S"); return; }
    if (strcmp(name, "int") == 0)     { snprintf(out, cap, "I"); return; }
    if (strcmp(name, "long") == 0)    { snprintf(out, cap, "J"); return; }
    if (strcmp(name, "float") == 0)   { snprintf(out, cap, "F"); return; }
    if (strcmp(name, "double") == 0)  { snprintf(out, cap, "D"); return; }
    if (name[0] == '[') {
        nm_dot_to_slash(name, out, cap);
        return;
    }
    char slash[180];
    nm_dot_to_slash(name, slash, sizeof(slash));
    snprintf(out, cap, "L%s;", slash);
}

static void nm_method_to_desc(JNIEnv* env, jobject mObj, char* out, size_t cap) {
    size_t pos = 0;
    out[pos++] = '(';
    jobjectArray params = (jobjectArray)jni_call_object_method_0(env, mObj, g_r.mMethGetParams);
    if (params && !jni_exception_check(env)) {
        jsize n = jni_get_array_length(env, params);
        for (jsize i = 0; i < n && pos + 8 < cap; ++i) {
            jclass p = (jclass)jni_get_object_array_element(env, params, i);
            char td[192];
            nm_type_to_desc(env, p, td, sizeof(td));
            if (p) jni_delete_local_ref(env, p);
            int w = snprintf(out + pos, cap - pos, "%s", td);
            if (w > 0) pos += (size_t)w;
        }
        jni_delete_local_ref(env, params);
    } else jni_exception_clear(env);
    if (pos + 2 < cap) out[pos++] = ')';
    jclass ret = (jclass)jni_call_object_method_0(env, mObj, g_r.mMethGetRet);
    char rd[192];
    nm_type_to_desc(env, ret, rd, sizeof(rd));
    if (ret) jni_delete_local_ref(env, ret);
    snprintf(out + pos, cap - pos, "%s", rd);
}

static int nm_set_acc(JNIEnv* env, jobject fObj) {
    if (!fObj || !g_r.mFldSetAcc) return 0;
    typedef void (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    ((fn_t)JNI_FN(env, 61))(env, fObj, g_r.mFldSetAcc, (jint)1);
    if (jni_exception_check(env)) { jni_exception_clear(env); return 0; }
    return 1;
}

static jobject nm_fld_get_obj(JNIEnv* env, jobject inst, jobject fObj) {
    if (!fObj) return NULL;
    jobject v = jni_call_object_method_1(env, fObj, g_r.mFldGet, inst);
    if (jni_exception_check(env)) { jni_exception_clear(env); return NULL; }
    return v;
}

static jint nm_fld_get_int(JNIEnv* env, jobject inst, jobject fObj) {
    return fObj ? jni_call_int_method_1(env, fObj, g_r.mFldGetInt, inst) : 0;
}

static jfloat nm_fld_get_float(JNIEnv* env, jobject inst, jobject fObj) {
    return fObj ? jni_call_float_method_1(env, fObj, g_r.mFldGetFloat, inst) : 0.0f;
}

static jdouble nm_fld_get_double(JNIEnv* env, jobject inst, jobject fObj) {
    return fObj ? jni_call_double_method_1(env, fObj, g_r.mFldGetDouble, inst) : NAN;
}

static jlong nm_fld_get_long(JNIEnv* env, jobject inst, jobject fObj) {
    jfieldID fid = fObj ? jni_from_reflected_field(env, fObj) : NULL;
    if (!fid || jni_exception_check(env)) { jni_exception_clear(env); return 0; }
    return jni_get_long_field(env, inst, fid);
}

static jboolean nm_fld_get_bool(JNIEnv* env, jobject inst, jobject fObj) {
    typedef jboolean (WINAPI *fn_t)(JNIEnv*, jobject, jmethodID, ...);
    return fObj ? ((fn_t)JNI_FN(env, 37))(env, fObj, g_r.mFldGetBool, inst) : 0;
}

static int nm_is_skippable(const char* cn) {
    if (!cn || !cn[0] || cn[0] == '[') return 1;
    if (strstr(cn, "$$Lambda") != NULL || strstr(cn, "$Proxy") != NULL) return 1;
    return strncmp(cn, "java.", 5) == 0 ||
           strncmp(cn, "javax.", 6) == 0 ||
           strncmp(cn, "sun.", 4) == 0 ||
           strncmp(cn, "com.sun.", 8) == 0 ||
           strncmp(cn, "jdk.", 4) == 0 ||
           strncmp(cn, "org.lwjgl.", 10) == 0 ||
           strncmp(cn, "io.netty.", 9) == 0 ||
           strncmp(cn, "com.google.", 11) == 0 ||
           strncmp(cn, "org.apache.", 11) == 0 ||
           strncmp(cn, "it.unimi.", 9) == 0 ||
           strncmp(cn, "org.objectweb.", 14) == 0 ||
           strncmp(cn, "com.mojang.", 11) == 0 ||
           strncmp(cn, "oshi.", 5) == 0 ||
           strncmp(cn, "jline.", 6) == 0 ||
           strncmp(cn, "io.sentry.", 10) == 0 ||
           strncmp(cn, "org.cef.", 8) == 0 ||
           strncmp(cn, "javafx.", 7) == 0 ||
           strncmp(cn, "tv.twitch.", 10) == 0 ||
           strncmp(cn, "paulscode.", 10) == 0 ||
           strncmp(cn, "com.jcraft.", 11) == 0 ||
           strncmp(cn, "org.slf4j.", 10) == 0 ||
           strncmp(cn, "ch.qos.", 7) == 0 ||
           strncmp(cn, "com.fasterxml.", 14) == 0 ||
           strncmp(cn, "scala.", 6) == 0 ||
           strncmp(cn, "kotlin.", 7) == 0;
}

static int nm_is_game_cls(const char* cn) {
    if (!cn || !cn[0]) return 0;
    return strncmp(cn, "craftrise.", 10) == 0 ||
           strncmp(cn, "crsecond.", 9) == 0 ||
           strncmp(cn, "net.minecraft.", 14) == 0 ||
           strncmp(cn, "com.craftrise.", 14) == 0;
}

static int nm_cls_depth(JNIEnv* env, jclass c) {
    int d = 0;
    jclass cur = c ? (jclass)jni_new_global_ref(env, c) : NULL;
    while (cur && d < 24) {
        jclass sup = jni_get_superclass(env, cur);
        jni_delete_global_ref(env, cur);
        if (!sup || jni_exception_check(env)) { jni_exception_clear(env); break; }
        cur = (jclass)jni_new_global_ref(env, sup);
        jni_delete_local_ref(env, sup);
        d++;
    }
    if (cur) jni_delete_global_ref(env, cur);
    return d;
}

static int nm_is_assignable(JNIEnv* env, jclass sub, jclass target) {
    if (!sub || !target) return 0;
    jclass cur = (jclass)jni_new_global_ref(env, sub);
    for (int d = 0; d < 16 && cur; ++d) {
        if (jni_is_same_object(env, cur, target)) {
            jni_delete_global_ref(env, cur);
            return 1;
        }
        jclass nx = jni_get_superclass(env, cur);
        jni_delete_global_ref(env, cur);
        if (!nx || jni_exception_check(env)) { jni_exception_clear(env); cur = NULL; break; }
        cur = (jclass)jni_new_global_ref(env, nx);
        jni_delete_local_ref(env, nx);
    }
    if (cur) jni_delete_global_ref(env, cur);
    return 0;
}

static void nm_get_field_meta(JNIEnv* env, jobject fObj, char* outName, size_t nCap, char* outDesc, size_t dCap) {
    if (outName && nCap > 0) outName[0] = '\0';
    if (outDesc && dCap > 0) outDesc[0] = '\0';
    if (!fObj) return;
    if (outName && nCap > 0) {
        jstring fn = (jstring)jni_call_object_method_0(env, fObj, g_r.mFldGetName);
        if (fn && !jni_exception_check(env)) { nm_read_jstr(env, fn, outName, nCap); jni_delete_local_ref(env, fn); }
        else jni_exception_clear(env);
    }
    if (outDesc && dCap > 0) {
        jclass ft = (jclass)jni_call_object_method_0(env, fObj, g_r.mFldGetType);
        if (ft && !jni_exception_check(env)) { nm_type_to_desc(env, ft, outDesc, dCap); jni_delete_local_ref(env, ft); }
        else jni_exception_clear(env);
    }
}

static void nm_get_method_meta(JNIEnv* env, jobject mObj, char* outName, size_t nCap, char* outDesc, size_t dCap) {
    outName[0] = '\0'; outDesc[0] = '\0';
    if (!mObj) return;
    jstring mn = (jstring)jni_call_object_method_0(env, mObj, g_r.mMethGetName);
    if (mn && !jni_exception_check(env)) { nm_read_jstr(env, mn, outName, nCap); jni_delete_local_ref(env, mn); }
    else jni_exception_clear(env);
    nm_method_to_desc(env, mObj, outDesc, dCap);
}

#define NM_MAX_CLASSES 12288
typedef struct {
    jclass cls;
    char name[128];
    char superName[128];
    int  cat;
    int  fieldCount;
    int  methodCount;
} NmClassRec;

static NmClassRec* g_clsList = NULL;
static int g_clsCount = 0;

static jclass g_stackCls[64] = {0};
static int g_stackClsCount = 0;
static jclass g_loaders[24] = {0};
static int g_loaderCount = 0;

static void nm_collect_loaders_and_classes(JNIEnv* env) {
    g_clsList = (NmClassRec*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(NmClassRec) * NM_MAX_CLASSES);
    g_clsCount = 0;
    g_stackClsCount = 0;
    g_loaderCount = 0;
    if (!g_clsList) return;

    jclass vecCls = nm_gref_cls(env, "java/util/Vector");
    if (vecCls) {
        g_r.mVecToArr = jni_get_method_id(env, vecCls, "toArray", "()[Ljava/lang/Object;");
        jni_delete_global_ref(env, vecCls);
    }

    jclass reflCls = nm_gref_cls(env, "sun/reflect/Reflection");
    jmethodID mGetCaller = reflCls ? jni_get_static_method_id(env, reflCls, "getCallerClass", "(I)Ljava/lang/Class;") : NULL;
    typedef jobject (WINAPI *call_st_obj_1i_fn)(JNIEnv*, jclass, jmethodID, ...);
    call_st_obj_1i_fn callGetCaller = (call_st_obj_1i_fn)JNI_FN(env, 114);

    if (reflCls && mGetCaller) {
        for (int depth = 0; depth < 24; ++depth) {
            jclass cand = (jclass)callGetCaller(env, reflCls, mGetCaller, (jint)depth);
            if (jni_exception_check(env) || !cand) { jni_exception_clear(env); break; }
            char cn[128] = "";
            nm_get_cls_name(env, cand, cn, sizeof(cn));
            if (g_r.mClsGetLoader) {
                jobject cl = jni_call_object_method_0(env, cand, g_r.mClsGetLoader);
                if (cl && !jni_exception_check(env)) {
                    int dup = 0;
                    for (int k = 0; k < g_loaderCount; ++k) if (jni_is_same_object(env, g_loaders[k], cl)) { dup = 1; break; }
                    if (!dup && g_loaderCount < 24) g_loaders[g_loaderCount++] = (jclass)jni_new_global_ref(env, cl);
                    jni_delete_local_ref(env, cl);
                } else jni_exception_clear(env);
            }
            if (cn[0] && !nm_is_skippable(cn)) {
                int sdup = 0;
                for (int k = 0; k < g_stackClsCount; ++k) if (jni_is_same_object(env, g_stackCls[k], cand)) { sdup = 1; break; }
                if (!sdup && g_stackClsCount < 64) g_stackCls[g_stackClsCount++] = (jclass)jni_new_global_ref(env, cand);
            }
            jni_delete_local_ref(env, cand);
        }
    }
    if (reflCls) jni_delete_global_ref(env, reflCls);

    jmethodID mCurTh = jni_get_static_method_id(env, g_r.threadCls, "currentThread", "()Ljava/lang/Thread;");
    if (mCurTh && g_r.mThGetLoader) {
        jobject curTh = jni_call_static_object_method_0(env, g_r.threadCls, mCurTh);
        if (curTh && !jni_exception_check(env)) {
            jobject cl = jni_call_object_method_0(env, curTh, g_r.mThGetLoader);
            if (cl && !jni_exception_check(env)) {
                int dup = 0;
                for (int k = 0; k < g_loaderCount; ++k) if (jni_is_same_object(env, g_loaders[k], cl)) { dup = 1; break; }
                if (!dup && g_loaderCount < 24) g_loaders[g_loaderCount++] = (jclass)jni_new_global_ref(env, cl);
                jni_delete_local_ref(env, cl);
            } else jni_exception_clear(env);
            jni_delete_local_ref(env, curTh);
        } else jni_exception_clear(env);
    } else jni_exception_clear(env);

    char stackNames[128][128];
    int stackNameCnt = 0;
    jobject stMap = jni_call_static_object_method_0(env, g_r.threadCls, g_r.mThAllStacks);
    if (stMap && !jni_exception_check(env)) {
        jobject eSet = jni_call_object_method_0(env, stMap, g_r.mMapEntrySet);
        jobjectArray entries = (eSet && !jni_exception_check(env)) ? (jobjectArray)jni_call_object_method_0(env, eSet, g_r.mSetToArray) : NULL;
        if (eSet) jni_delete_local_ref(env, eSet);
        jni_delete_local_ref(env, stMap);
        if (entries && !jni_exception_check(env)) {
            jsize en = jni_get_array_length(env, entries);
            for (jsize i = 0; i < en; ++i) {
                if (jni_push_local_frame(env, 48) != 0) { jni_exception_clear(env); break; }
                jobject ent = jni_get_object_array_element(env, entries, i);
                jobject th = ent ? jni_call_object_method_0(env, ent, g_r.mEntryGetKey) : NULL;
                jobjectArray frames = ent ? (jobjectArray)jni_call_object_method_0(env, ent, g_r.mEntryGetVal) : NULL;
                if (th && !jni_exception_check(env)) {
                    jobject cl = jni_call_object_method_0(env, th, g_r.mThGetLoader);
                    if (cl && !jni_exception_check(env)) {
                        int dup = 0;
                        for (int k = 0; k < g_loaderCount; ++k) if (jni_is_same_object(env, g_loaders[k], cl)) { dup = 1; break; }
                        if (!dup && g_loaderCount < 24) g_loaders[g_loaderCount++] = (jclass)jni_new_global_ref(env, cl);
                        jni_delete_local_ref(env, cl);
                    } else jni_exception_clear(env);
                } else jni_exception_clear(env);

                if (frames && !jni_exception_check(env) && g_r.mSteGetClsName) {
                    jsize fn = jni_get_array_length(env, frames);
                    for (jsize fi = 0; fi < fn && stackNameCnt < 128; ++fi) {
                        jobject ste = jni_get_object_array_element(env, frames, fi);
                        jstring cnJs = ste ? (jstring)jni_call_object_method_0(env, ste, g_r.mSteGetClsName) : NULL;
                        char cn[128] = "";
                        if (cnJs && !jni_exception_check(env)) nm_read_jstr(env, cnJs, cn, sizeof(cn));
                        else jni_exception_clear(env);
                        if (cn[0] && !nm_is_skippable(cn)) {
                            int dup = 0;
                            for (int s = 0; s < stackNameCnt; ++s) if (strcmp(stackNames[s], cn) == 0) { dup = 1; break; }
                            if (!dup) snprintf(stackNames[stackNameCnt++], 128, "%s", cn);
                        }
                        if (cnJs) jni_delete_local_ref(env, cnJs);
                        if (ste) jni_delete_local_ref(env, ste);
                    }
                } else jni_exception_clear(env);
                jni_pop_local_frame(env, NULL);
            }
            jni_delete_local_ref(env, entries);
        } else jni_exception_clear(env);
    } else jni_exception_clear(env);

    jclass clCls = NULL;
    for (int li = 0; li < g_loaderCount && !clCls; ++li) {
        jclass cur = jni_get_object_class(env, g_loaders[li]);
        for (int sup = 0; sup < 6 && cur && !clCls; ++sup) {
            char cn[96];
            nm_get_cls_name(env, cur, cn, sizeof(cn));
            if (strcmp(cn, "java.lang.ClassLoader") == 0) {
                clCls = (jclass)jni_new_global_ref(env, cur);
                break;
            }
            jclass nx = jni_get_superclass(env, cur);
            jni_delete_local_ref(env, cur);
            cur = nx;
        }
        if (cur) jni_delete_local_ref(env, cur);
    }

    jobject fClClassesObj = NULL;
    if (clCls) {
        g_r.mParentLoader = jni_get_method_id(env, clCls, "getParent", "()Ljava/lang/ClassLoader;");
        if (jni_exception_check(env)) { jni_exception_clear(env); g_r.mParentLoader = NULL; }
        jmethodID getDeclFld = jni_get_method_id(env, g_r.clsClass, "getDeclaredField", "(Ljava/lang/String;)Ljava/lang/reflect/Field;");
        jstring sClasses = jni_new_string_utf(env, "classes");
        jobject fClasses = (getDeclFld && sClasses) ? jni_call_object_method_1(env, clCls, getDeclFld, sClasses) : NULL;
        if (fClasses && !jni_exception_check(env)) {
            if (nm_set_acc(env, fClasses)) fClClassesObj = (jobject)jni_new_global_ref(env, fClasses);
            g_r.fClClasses = jni_from_reflected_field(env, fClasses);
            if (jni_exception_check(env)) { jni_exception_clear(env); g_r.fClClasses = NULL; }
            jni_delete_local_ref(env, fClasses);
        } else jni_exception_clear(env);
        if (sClasses) jni_delete_local_ref(env, sClasses);
        jni_delete_global_ref(env, clCls);
    }

    int baseCnt = g_loaderCount;
    for (int li = 0; li < baseCnt && g_loaderCount < 24 && g_r.mParentLoader; ++li) {
        jobject curL = g_loaders[li];
        int owned = 0;
        for (int p = 0; p < 4 && curL && g_loaderCount < 24; ++p) {
            jobject par = jni_call_object_method_0(env, curL, g_r.mParentLoader);
            if (owned) jni_delete_local_ref(env, curL);
            if (!par || jni_exception_check(env)) { jni_exception_clear(env); curL = NULL; break; }
            int dup = 0;
            for (int k = 0; k < g_loaderCount; ++k) if (jni_is_same_object(env, g_loaders[k], par)) { dup = 1; break; }
            if (!dup) {
                g_loaders[g_loaderCount++] = (jclass)jni_new_global_ref(env, par);
                owned = 0;
                curL = g_loaders[g_loaderCount - 1];
            } else {
                owned = 1;
                curL = par;
            }
        }
        if (curL && owned) jni_delete_local_ref(env, curL);
    }

    for (int s = 0; s < stackNameCnt && g_stackClsCount < 64; ++s) {
        jstring sJs = jni_new_string_utf(env, stackNames[s]);
        if (!sJs) continue;
        for (int li = 0; li < g_loaderCount; ++li) {
            jclass rc = (jclass)jni_call_static_object_method_3(env, g_r.clsClass, g_r.mClsForName, sJs, (jboolean)0, g_loaders[li]);
            if (rc && !jni_exception_check(env)) {
                g_stackCls[g_stackClsCount++] = (jclass)jni_new_global_ref(env, rc);
                jni_delete_local_ref(env, rc);
                break;
            }
            jni_exception_clear(env);
        }
        jni_delete_local_ref(env, sJs);
    }

    if ((g_r.fClClasses || fClClassesObj) && g_r.mVecToArr) {
        for (int li = 0; li < g_loaderCount && g_clsCount < NM_MAX_CLASSES; ++li) {
            jobject vec = g_r.fClClasses ? jni_get_object_field(env, g_loaders[li], g_r.fClClasses) : NULL;
            if ((!vec || jni_exception_check(env)) && fClClassesObj) {
                jni_exception_clear(env);
                vec = nm_fld_get_obj(env, g_loaders[li], fClClassesObj);
            }
            if (!vec || jni_exception_check(env)) { jni_exception_clear(env); continue; }
            jobjectArray clsArr = (jobjectArray)jni_call_object_method_0(env, vec, g_r.mVecToArr);
            jni_delete_local_ref(env, vec);
            if (!clsArr || jni_exception_check(env)) { jni_exception_clear(env); continue; }
            jsize n = jni_get_array_length(env, clsArr);
            for (jsize ci = 0; ci < n && g_clsCount < NM_MAX_CLASSES; ++ci) {
                jclass c = (jclass)jni_get_object_array_element(env, clsArr, ci);
                if (!c) continue;
                char nm[128] = "";
                nm_get_cls_name(env, c, nm, sizeof(nm));
                int cat = 0;
                if (strncmp(nm, "craftrise.", 10) == 0 || strncmp(nm, "com.craftrise.", 14) == 0) cat = 1;
                else if (strncmp(nm, "crsecond.", 9) == 0) cat = 2;
                else if (strncmp(nm, "net.minecraft.", 14) == 0) cat = 3;
                if (cat > 0 && strstr(nm, "$$Lambda") == NULL && strstr(nm, "$Proxy") == NULL) {
                    int dup = 0;
                    for (int k = g_clsCount - 1; k >= 0 && k >= g_clsCount - 64; --k) {
                        if (jni_is_same_object(env, g_clsList[k].cls, c)) { dup = 1; break; }
                    }
                    if (!dup) {
                        NmClassRec* r = &g_clsList[g_clsCount++];
                        r->cls = (jclass)jni_new_global_ref(env, c);
                        snprintf(r->name, sizeof(r->name), "%s", nm);
                        r->cat = cat;
                        jclass sup = jni_get_superclass(env, c);
                        if (sup && !jni_exception_check(env)) {
                            nm_get_cls_name(env, sup, r->superName, sizeof(r->superName));
                            jni_delete_local_ref(env, sup);
                        } else {
                            jni_exception_clear(env);
                            snprintf(r->superName, sizeof(r->superName), "java.lang.Object");
                        }
                        if (g_ipc) {
                            g_ipc->totalClasses++;
                            if (cat == 1) g_ipc->craftriseClasses++;
                            else if (cat == 2) g_ipc->crsecondClasses++;
                            else if (cat == 3) g_ipc->mcClasses++;
                        }
                    }
                }
                jni_delete_local_ref(env, c);
            }
            jni_delete_local_ref(env, clsArr);
        }
    }
    if (fClClassesObj) jni_delete_global_ref(env, fClClassesObj);
    if (g_ipc) {
        snprintf(g_ipc->stepText, sizeof(g_ipc->stepText),
                 "Yuklu siniflar tarandi: loaders=%d stack=%d cls=%d",
                 g_loaderCount, g_stackClsCount, g_clsCount);
    }
}

typedef struct {
    char obfCls[96];
    char obfName[64];
    char obfDesc[192];
    char mcpCls[96];
    char mcpName[96];
    char mcpDesc[192];
    int  kind;
} NmSrgRec;

static NmSrgRec g_srg[128];
static int g_srgCnt = 0;

static void nm_add_cl(const char* mcp, const char* obf) {
    if (!mcp || !obf || !obf[0] || g_srgCnt >= 128) return;
    for (int i = 0; i < g_srgCnt; ++i) if (g_srg[i].kind == 0 && strcmp(g_srg[i].mcpCls, mcp) == 0) return;
    NmSrgRec* r = &g_srg[g_srgCnt++];
    memset(r, 0, sizeof(*r));
    r->kind = 0;
    nm_dot_to_slash(mcp, r->mcpCls, sizeof(r->mcpCls));
    nm_dot_to_slash(obf, r->obfCls, sizeof(r->obfCls));
}

static void nm_add_fd(JNIEnv* env, const char* mcpCls, const char* mcpFld, jobject fObj, char* summaryOut, size_t sCap) {
    if (!fObj || g_srgCnt >= 128) return;
    char fName[64] = "", fDesc[192] = "";
    nm_get_field_meta(env, fObj, fName, sizeof(fName), fDesc, sizeof(fDesc));
    if (!fName[0]) return;
    if (summaryOut && sCap > 0) snprintf(summaryOut, sCap, "%s (%s)", fName, fDesc);
    for (int i = 0; i < g_srgCnt; ++i) {
        if (g_srg[i].kind == 1 && strcmp(g_srg[i].mcpName, mcpFld) == 0 && strcmp(g_srg[i].mcpCls, mcpCls) == 0) return;
    }
    NmSrgRec* r = &g_srg[g_srgCnt++];
    memset(r, 0, sizeof(*r));
    r->kind = 1;
    nm_dot_to_slash(mcpCls, r->mcpCls, sizeof(r->mcpCls));
    snprintf(r->mcpName, sizeof(r->mcpName), "%s", mcpFld);

    jmethodID mDeclCls = jni_get_method_id(env, g_r.fieldCls, "getDeclaringClass", "()Ljava/lang/Class;");
    jclass dc = mDeclCls ? (jclass)jni_call_object_method_0(env, fObj, mDeclCls) : NULL;
    char dName[128] = "";
    if (dc && !jni_exception_check(env)) { nm_get_cls_name(env, dc, dName, sizeof(dName)); jni_delete_local_ref(env, dc); }
    else jni_exception_clear(env);
    nm_dot_to_slash(dName[0] ? dName : mcpCls, r->obfCls, sizeof(r->obfCls));
    snprintf(r->obfName, sizeof(r->obfName), "%s", fName);
    snprintf(r->obfDesc, sizeof(r->obfDesc), "%s", fDesc);
}

static void nm_add_md(JNIEnv* env, const char* mcpCls, const char* mcpMeth, const char* mcpDesc, jobject mObj) {
    if (!mObj || g_srgCnt >= 128) return;
    char mName[64] = "", mDesc[192] = "";
    nm_get_method_meta(env, mObj, mName, sizeof(mName), mDesc, sizeof(mDesc));
    if (!mName[0]) return;
    NmSrgRec* r = &g_srg[g_srgCnt++];
    memset(r, 0, sizeof(*r));
    r->kind = 2;
    nm_dot_to_slash(mcpCls, r->mcpCls, sizeof(r->mcpCls));
    snprintf(r->mcpName, sizeof(r->mcpName), "%s", mcpMeth);
    snprintf(r->mcpDesc, sizeof(r->mcpDesc), "%s", mcpDesc);
    jmethodID mDeclCls = jni_get_method_id(env, g_r.methCls, "getDeclaringClass", "()Ljava/lang/Class;");
    jclass dc = mDeclCls ? (jclass)jni_call_object_method_0(env, mObj, mDeclCls) : NULL;
    char dName[128] = "";
    if (dc && !jni_exception_check(env)) { nm_get_cls_name(env, dc, dName, sizeof(dName)); jni_delete_local_ref(env, dc); }
    else jni_exception_clear(env);
    nm_dot_to_slash(dName[0] ? dName : mcpCls, r->obfCls, sizeof(r->obfCls));
    snprintf(r->obfName, sizeof(r->obfName), "%s", mName);
    snprintf(r->obfDesc, sizeof(r->obfDesc), "%s", mDesc);
}

static int nm_probe_inventory(JNIEnv* env, jobject playerCand, jobject* outInvF, jobject* outArrF, int* outIsList, jobject* outSlotF, char* outInvCls, size_t cCap) {
    if (!playerCand) return 0;
    if (jni_push_local_frame(env, 96) != 0) { jni_exception_clear(env); return 0; }
    typedef jint (WINAPI *call_int_0_fn)(JNIEnv*, jobject, jmethodID, ...);
    call_int_0_fn callInt0 = (call_int_0_fn)JNI_FN(env, 49);

    int ok = 0;
    jclass pCls = jni_get_object_class(env, playerCand);
    for (int sup = 0; sup < 4 && pCls && !ok; ++sup) {
        jobjectArray flds = (jobjectArray)jni_call_object_method_0(env, pCls, g_r.mClsGetDeclFields);
        if (flds && !jni_exception_check(env)) {
            jsize fn = jni_get_array_length(env, flds);
            for (jsize fi = 0; fi < fn && !ok; ++fi) {
                jobject f = jni_get_object_array_element(env, flds, fi);
                if (!f) continue;
                jint mods = callInt0(env, f, g_r.mFldGetMods);
                if (!jni_exception_check(env) && !(mods & 0x8) && nm_set_acc(env, f)) {
                    jclass ft = (jclass)jni_call_object_method_0(env, f, g_r.mFldGetType);
                    jboolean isP = (ft && !jni_exception_check(env)) ? jni_call_boolean_method_0(env, ft, g_r.mClsIsPrim) : 1;
                    if (!isP && !jni_exception_check(env)) {
                        char ftn[128] = "";
                        nm_get_cls_name(env, ft, ftn, sizeof(ftn));
                        if (!nm_is_skippable(ftn)) {
                            jobject inv = nm_fld_get_obj(env, playerCand, f);
                            if (inv) {
                                jclass invCls = jni_get_object_class(env, inv);
                                jobjectArray iFlds = invCls ? (jobjectArray)jni_call_object_method_0(env, invCls, g_r.mClsGetDeclFields) : NULL;
                                if (iFlds && !jni_exception_check(env)) {
                                    jsize ifn = jni_get_array_length(env, iFlds);
                                    jobject foundArr = NULL, foundSlot = NULL;
                                    int isList = 0;
                                    for (jsize ii = 0; ii < ifn; ++ii) {
                                        jobject inf = jni_get_object_array_element(env, iFlds, ii);
                                        if (!inf) continue;
                                        jint imods = callInt0(env, inf, g_r.mFldGetMods);
                                        if (!jni_exception_check(env) && !(imods & 0x8) && nm_set_acc(env, inf)) {
                                            jclass it = (jclass)jni_call_object_method_0(env, inf, g_r.mFldGetType);
                                            char itn[96] = "";
                                            if (it && !jni_exception_check(env)) nm_get_cls_name(env, it, itn, sizeof(itn));
                                            if (strcmp(itn, "int") == 0 && !foundSlot) {
                                                jint sv = nm_fld_get_int(env, inv, inf);
                                                if (!jni_exception_check(env) && sv >= 0 && sv <= 8) foundSlot = (jobject)jni_new_global_ref(env, inf);
                                                else jni_exception_clear(env);
                                            } else if (!foundArr) {
                                                jobject arr = nm_fld_get_obj(env, inv, inf);
                                                if (arr) {
                                                    if (itn[0] == '[' && itn[1] == 'L') {
                                                        jsize al = jni_get_array_length(env, (jobjectArray)arr);
                                                        if (al >= 27 && al <= 46) {
                                                            int stackMatch = 1;
                                                            if (g_ipc && g_ipc->clsItemStack[0]) {
                                                                char comp[128] = "";
                                                                snprintf(comp, sizeof(comp), "%s", itn + 2);
                                                                size_t cl = strlen(comp);
                                                                if (cl > 0 && comp[cl - 1] == ';') comp[cl - 1] = '\0';
                                                                stackMatch = (strcmp(comp, g_ipc->clsItemStack) == 0);
                                                            }
                                                            if (stackMatch) foundArr = (jobject)jni_new_global_ref(env, inf);
                                                        }
                                                    } else if (g_r.listCls && jni_is_instance_of(env, arr, g_r.listCls) && g_r.mListSize) {
                                                        jint ls = jni_call_int_method_0(env, arr, g_r.mListSize);
                                                        if (!jni_exception_check(env) && ls >= 27 && ls <= 46 && (!g_ipc || !g_ipc->clsItemStack[0] || ifn <= 24)) {
                                                            foundArr = (jobject)jni_new_global_ref(env, inf);
                                                            isList = 1;
                                                        } else jni_exception_clear(env);
                                                    }
                                                    jni_delete_local_ref(env, arr);
                                                }
                                            }
                                            if (it) jni_delete_local_ref(env, it);
                                        } else jni_exception_clear(env);
                                        jni_delete_local_ref(env, inf);
                                    }
                                    if (foundArr && foundSlot) {
                                        *outInvF = jni_new_global_ref(env, f);
                                        *outArrF = foundArr;
                                        *outIsList = isList;
                                        *outSlotF = foundSlot;
                                        if (outInvCls) nm_get_cls_name(env, invCls, outInvCls, cCap);
                                        ok = 1;
                                    } else {
                                        if (foundArr) jni_delete_global_ref(env, foundArr);
                                        if (foundSlot) jni_delete_global_ref(env, foundSlot);
                                    }
                                    jni_delete_local_ref(env, iFlds);
                                } else jni_exception_clear(env);
                                if (invCls) jni_delete_local_ref(env, invCls);
                                jni_delete_local_ref(env, inv);
                            }
                        }
                    } else jni_exception_clear(env);
                    if (ft) jni_delete_local_ref(env, ft);
                } else jni_exception_clear(env);
                jni_delete_local_ref(env, f);
            }
            jni_delete_local_ref(env, flds);
        } else jni_exception_clear(env);
        jclass nc = jni_get_superclass(env, pCls);
        jni_delete_local_ref(env, pCls);
        pCls = nc;
    }
    if (pCls) jni_delete_local_ref(env, pCls);
    jni_pop_local_frame(env, NULL);
    return ok;
}

typedef struct {
    jclass  cBlock, cItem, cItemStack, cItemSword, cItemBow, cItemFood, cItemPotion;
    jobject fRootStatic, fMidOnRoot, fMcStatic, fPlayerOnMc, fWorldOnMc, fPlayersList;
    jobject fInvOnPl, fInvArr, fInvSlot, fStackItem;
    jmethodID mStackGetItem, mBlockGetByName, mItemFromBlock, mPlGetHeld;
    jobject fPosX, fPosY, fPosZ, fYaw, fPitch, fBbox, fBbMinX, fBbMinY, fBbMinZ, fBbMaxX, fBbMaxY, fBbMaxZ;
    jobject fTimerOnMc, fTimerSub, fTimerBox, fTimerSpeed, fTimerTps;
    jobject fRcd, fNetHandler;
    int     hasMidHop;
    int     blockIds[16];
    char    blockNames[16][32];
    int     blockCnt;
    char    timerDetail[16384];
} NmResolved;

static NmResolved g_res = {0};

static void nm_resolve_blocks_and_items(JNIEnv* env) {
    if (jni_push_local_frame(env, 128) != 0) { jni_exception_clear(env); return; }
    typedef jint (WINAPI *call_st_int_1_fn)(JNIEnv*, jclass, jmethodID, ...);
    typedef jobject (WINAPI *call_st_obj_1_fn)(JNIEnv*, jclass, jmethodID, ...);
    typedef jint (WINAPI *call_int_0_fn)(JNIEnv*, jobject, jmethodID, ...);
    typedef jmethodID (WINAPI *from_refl_m_fn)(JNIEnv*, jobject);
    call_st_int_1_fn callStInt1 = (call_st_int_1_fn)JNI_FN(env, 129);
    call_st_obj_1_fn callStObj1 = (call_st_obj_1_fn)JNI_FN(env, 114);
    call_int_0_fn    callInt0   = (call_int_0_fn)JNI_FN(env, 49);
    from_refl_m_fn   fromReflM  = (from_refl_m_fn)JNI_FN(env, 7);

    jclass intCls = nm_gref_cls(env, "java/lang/Integer");
    jfieldID intTypeF = intCls ? jni_get_static_field_id(env, intCls, "TYPE", "Ljava/lang/Class;") : NULL;
    jobject intPrim = (intCls && intTypeF) ? jni_get_static_object_field(env, intCls, intTypeF) : NULL;
    if (intCls) jni_delete_local_ref(env, intCls);

    jstring sStone = jni_new_string_utf(env, "minecraft:stone");
    jstring sSword = jni_new_string_utf(env, "minecraft:diamond_sword");
    jstring sBow   = jni_new_string_utf(env, "minecraft:bow");
    jstring sApple = jni_new_string_utf(env, "minecraft:apple");
    jstring sPot   = jni_new_string_utf(env, "minecraft:potion");

    static const char* kBlockKeys[14] = {
        "minecraft:stone", "minecraft:diamond_ore", "minecraft:emerald_ore", "minecraft:gold_ore",
        "minecraft:iron_ore", "minecraft:redstone_ore", "minecraft:lapis_ore", "minecraft:coal_ore",
        "minecraft:mob_spawner", "minecraft:web", "minecraft:chest", "craftrise:diamond_ore",
        "craftrise:titanium_ore", "craftrise:cobalt_ore"
    };

    for (int ci = 0; ci < g_clsCount && (!g_res.cBlock || !g_res.cItem); ++ci) {
        jclass c = g_clsList[ci].cls;
        jobjectArray meths = (jobjectArray)jni_call_object_method_0(env, c, g_r.mClsGetDeclMethods);
        if (!meths || jni_exception_check(env)) { jni_exception_clear(env); continue; }
        jsize mn = jni_get_array_length(env, meths);

        jobject mStrToSelfList[8] = {0};
        int mStrToSelfCnt = 0;
        jobject mSelfToInt = NULL;
        for (jsize mi = 0; mi < mn; ++mi) {
            jobject mObj = jni_get_object_array_element(env, meths, mi);
            if (!mObj) continue;
            jint mm = callInt0(env, mObj, g_r.mMethGetMods);
            if (!jni_exception_check(env) && (mm & 0x8)) {
                jclass rt = (jclass)jni_call_object_method_0(env, mObj, g_r.mMethGetRet);
                jobjectArray pt = (jobjectArray)jni_call_object_method_0(env, mObj, g_r.mMethGetParams);
                if (rt && pt && !jni_exception_check(env) && jni_get_array_length(env, pt) == 1) {
                    jclass p0 = (jclass)jni_get_object_array_element(env, pt, 0);
                    if (p0 && jni_is_same_object(env, p0, g_r.strCls) && jni_is_same_object(env, rt, c) && mStrToSelfCnt < 8) {
                        mStrToSelfList[mStrToSelfCnt++] = (jobject)jni_new_global_ref(env, mObj);
                    } else if (p0 && jni_is_same_object(env, p0, c) && intPrim && jni_is_same_object(env, rt, intPrim) && !mSelfToInt) {
                        mSelfToInt = (jobject)jni_new_global_ref(env, mObj);
                    }
                    if (p0) jni_delete_local_ref(env, p0);
                } else jni_exception_clear(env);
                if (rt) jni_delete_local_ref(env, rt);
                if (pt) jni_delete_local_ref(env, pt);
            } else jni_exception_clear(env);
            jni_delete_local_ref(env, mObj);
        }

        for (int smi = 0; smi < mStrToSelfCnt && !g_res.cBlock; ++smi) {
            if (!mSelfToInt || !sStone) break;
            jmethodID getMid = fromReflM(env, mStrToSelfList[smi]);
            jmethodID idMid  = fromReflM(env, mSelfToInt);
            if (getMid && idMid && !jni_exception_check(env)) {
                jobject st = callStObj1(env, c, getMid, sStone);
                if (st && !jni_exception_check(env)) {
                    jint id = callStInt1(env, c, idMid, st);
                    jni_delete_local_ref(env, st);
                    if (!jni_exception_check(env) && id == 1) {
                        g_res.cBlock = (jclass)jni_new_global_ref(env, c);
                        g_res.mBlockGetByName = getMid;
                        nm_add_cl("net.minecraft.block.Block", g_clsList[ci].name);
                        nm_add_md(env, "net.minecraft.block.Block", "getBlockFromName", "(Ljava/lang/String;)Lnet/minecraft/block/Block;", mStrToSelfList[smi]);
                        nm_add_md(env, "net.minecraft.block.Block", "getIdFromBlock", "(Lnet/minecraft/block/Block;)I", mSelfToInt);
                        for (int bk = 0; bk < 14 && g_res.blockCnt < 16; ++bk) {
                            jstring ks = jni_new_string_utf(env, kBlockKeys[bk]);
                            jobject b = ks ? callStObj1(env, c, getMid, ks) : NULL;
                            if (ks) jni_delete_local_ref(env, ks);
                            if (b && !jni_exception_check(env)) {
                                jint bid = callStInt1(env, c, idMid, b);
                                jni_delete_local_ref(env, b);
                                if (!jni_exception_check(env) && bid > 0) {
                                    snprintf(g_res.blockNames[g_res.blockCnt], 32, "%s", kBlockKeys[bk]);
                                    g_res.blockIds[g_res.blockCnt++] = (int)bid;
                                } else jni_exception_clear(env);
                            } else jni_exception_clear(env);
                        }
                    } else jni_exception_clear(env);
                } else jni_exception_clear(env);
            } else jni_exception_clear(env);
        }

        for (int smi = 0; smi < mStrToSelfCnt && !g_res.cItem; ++smi) {
            if (g_res.cBlock && jni_is_same_object(env, c, g_res.cBlock)) break;
            jmethodID getMid = fromReflM(env, mStrToSelfList[smi]);
            if (getMid && sSword && sBow && !jni_exception_check(env)) {
                jobject sw = callStObj1(env, c, getMid, sSword);
                jobject bw = callStObj1(env, c, getMid, sBow);
                if (sw && bw && !jni_exception_check(env)) {
                    jclass swC = jni_get_object_class(env, sw);
                    jclass bwC = jni_get_object_class(env, bw);
                    if (swC && bwC && !jni_is_same_object(env, swC, c) && !jni_is_same_object(env, bwC, c) && !jni_is_same_object(env, swC, bwC)) {
                        g_res.cItem = (jclass)jni_new_global_ref(env, c);
                        g_res.cItemSword = (jclass)jni_new_global_ref(env, swC);
                        g_res.cItemBow   = (jclass)jni_new_global_ref(env, bwC);
                        nm_add_md(env, "net.minecraft.item.Item", "getByNameOrId", "(Ljava/lang/String;)Lnet/minecraft/item/Item;", mStrToSelfList[smi]);
                        jobject ap = sApple ? callStObj1(env, c, getMid, sApple) : NULL;
                        jobject pt = sPot ? callStObj1(env, c, getMid, sPot) : NULL;
                        if (ap && !jni_exception_check(env)) { jclass x = jni_get_object_class(env, ap); g_res.cItemFood   = (jclass)jni_new_global_ref(env, x); jni_delete_local_ref(env, x); }
                        if (pt && !jni_exception_check(env)) { jclass x = jni_get_object_class(env, pt); g_res.cItemPotion = (jclass)jni_new_global_ref(env, x); jni_delete_local_ref(env, x); }
                        jni_exception_clear(env);
                        if (ap) jni_delete_local_ref(env, ap);
                        if (pt) jni_delete_local_ref(env, pt);
                    }
                    if (swC) jni_delete_local_ref(env, swC);
                    if (bwC) jni_delete_local_ref(env, bwC);
                } else jni_exception_clear(env);
                if (sw) jni_delete_local_ref(env, sw);
                if (bw) jni_delete_local_ref(env, bw);
            }
        }
        for (int smi = 0; smi < mStrToSelfCnt; ++smi) jni_delete_global_ref(env, mStrToSelfList[smi]);
        if (mSelfToInt) jni_delete_global_ref(env, mSelfToInt);
        jni_delete_local_ref(env, meths);
    }

    if (g_res.cItem && !g_res.cItemStack) {
        char itemName[96] = "", itemDesc[128] = "";
        nm_get_cls_name(env, g_res.cItem, itemName, sizeof(itemName));
        nm_type_to_desc(env, g_res.cItem, itemDesc, sizeof(itemDesc));
        for (int ci = 0; ci < g_clsCount && !g_res.cItemStack; ++ci) {
            jclass c = g_clsList[ci].cls;
            if (jni_is_same_object(env, c, g_res.cItem)) continue;
            jobjectArray flds = (jobjectArray)jni_call_object_method_0(env, c, g_r.mClsGetDeclFields);
            if (!flds || jni_exception_check(env)) { jni_exception_clear(env); continue; }
            jsize fn = jni_get_array_length(env, flds);
            if (fn >= 2 && fn <= 40) {
                jobject itemFld = NULL;
                int intCnt = 0;
                for (jsize fi = 0; fi < fn; ++fi) {
                    jobject f = jni_get_object_array_element(env, flds, fi);
                    if (!f) continue;
                    jint fm = callInt0(env, f, g_r.mFldGetMods);
                    if (!jni_exception_check(env) && !(fm & 0x8)) {
                        char fd[128] = "";
                        nm_get_field_meta(env, f, NULL, 0, fd, sizeof(fd));
                        if (strcmp(fd, itemDesc) == 0 && !itemFld) itemFld = f;
                        else if (strcmp(fd, "I") == 0) intCnt++;
                    } else jni_exception_clear(env);
                    if (f != itemFld) jni_delete_local_ref(env, f);
                }
                if (itemFld && intCnt >= 2 && intCnt <= 16) {
                    g_res.cItemStack = (jclass)jni_new_global_ref(env, c);
                    g_res.fStackItem = (jobject)jni_new_global_ref(env, itemFld);
                    snprintf(g_ipc->clsItemStack, sizeof(g_ipc->clsItemStack), "%s", g_clsList[ci].name);
                    nm_add_cl("net.minecraft.item.ItemStack", g_clsList[ci].name);
                    nm_add_fd(env, "net.minecraft.item.ItemStack", "item", itemFld, NULL, 0);
                }
                if (itemFld) jni_delete_local_ref(env, itemFld);
            }
            jni_delete_local_ref(env, flds);
        }
    }

    if (g_res.cBlock) {
        char bn[96]; nm_get_cls_name(env, g_res.cBlock, bn, sizeof(bn));
        snprintf(g_ipc->clsBlock, sizeof(g_ipc->clsBlock), "%s", bn);
        nm_add_cl("net.minecraft.block.Block", bn);
    }
    if (g_res.cItem) {
        char in[96]; nm_get_cls_name(env, g_res.cItem, in, sizeof(in));
        snprintf(g_ipc->clsItem, sizeof(g_ipc->clsItem), "%s", in);
        nm_add_cl("net.minecraft.item.Item", in);
        if (g_res.cItemSword)  { char s[96]; nm_get_cls_name(env, g_res.cItemSword, s, sizeof(s));  nm_add_cl("net.minecraft.item.ItemSword", s); }
        if (g_res.cItemBow)    { char s[96]; nm_get_cls_name(env, g_res.cItemBow, s, sizeof(s));    nm_add_cl("net.minecraft.item.ItemBow", s); }
        if (g_res.cItemFood)   { char s[96]; nm_get_cls_name(env, g_res.cItemFood, s, sizeof(s));   nm_add_cl("net.minecraft.item.ItemFood", s); }
        if (g_res.cItemPotion) { char s[96]; nm_get_cls_name(env, g_res.cItemPotion, s, sizeof(s)); nm_add_cl("net.minecraft.item.ItemPotion", s); }
    }
    if (g_ipc) g_ipc->resolvedBlocks = g_res.blockCnt;
    jni_pop_local_frame(env, NULL);
}

static void nm_dump_obj_summary(JNIEnv* env, jobject obj, char* out, size_t cap, size_t* ioPos, int maxDepth) {
    if (!obj || !out || *ioPos + 64 >= cap) return;
    if (jni_push_local_frame(env, 96) != 0) { jni_exception_clear(env); return; }
    typedef jint (WINAPI *call_int_0_fn)(JNIEnv*, jobject, jmethodID, ...);
    call_int_0_fn callInt0 = (call_int_0_fn)JNI_FN(env, 49);

    jclass cls = jni_get_object_class(env, obj);
    for (int sup = 0; sup < 4 && cls && *ioPos + 64 < cap; ++sup) {
        char cn[128] = ""; nm_get_cls_name(env, cls, cn, sizeof(cn));
        if (strcmp(cn, "java.lang.Object") == 0) break;
        int w = snprintf(out + *ioPos, cap - *ioPos, "  [sup=%d %s]\n", sup, cn);
        if (w > 0) *ioPos += (size_t)w;
        jobjectArray flds = (jobjectArray)jni_call_object_method_0(env, cls, g_r.mClsGetDeclFields);
        if (flds && !jni_exception_check(env)) {
            jsize fn = jni_get_array_length(env, flds);
            for (jsize i = 0; i < fn && *ioPos + 96 < cap; ++i) {
                jobject f = jni_get_object_array_element(env, flds, i);
                if (!f) continue;
                jint mods = callInt0(env, f, g_r.mFldGetMods);
                int isSt = ((mods & 0x8) != 0);
                char fname[64] = "", fdesc[128] = "";
                nm_get_field_meta(env, f, fname, sizeof(fname), fdesc, sizeof(fdesc));
                if (nm_set_acc(env, f)) {
                    jobject tgt = isSt ? NULL : obj;
                    if (strcmp(fdesc, "F") == 0) {
                        float fv = nm_fld_get_float(env, tgt, f);
                        w = snprintf(out + *ioPos, cap - *ioPos, "    %c 0x%02x %s : F = %.4f\n", isSt ? 'S' : 'I', (unsigned)mods, fname, fv);
                        if (w > 0) *ioPos += (size_t)w;
                    } else if (strcmp(fdesc, "D") == 0) {
                        double dv = nm_fld_get_double(env, tgt, f);
                        w = snprintf(out + *ioPos, cap - *ioPos, "    %c 0x%02x %s : D = %.4f\n", isSt ? 'S' : 'I', (unsigned)mods, fname, dv);
                        if (w > 0) *ioPos += (size_t)w;
                    } else if (strcmp(fdesc, "I") == 0) {
                        jint iv = nm_fld_get_int(env, tgt, f);
                        w = snprintf(out + *ioPos, cap - *ioPos, "    %c 0x%02x %s : I = %d\n", isSt ? 'S' : 'I', (unsigned)mods, fname, (int)iv);
                        if (w > 0) *ioPos += (size_t)w;
                    } else if (strcmp(fdesc, "J") == 0) {
                        jlong lv = nm_fld_get_long(env, tgt, f);
                        w = snprintf(out + *ioPos, cap - *ioPos, "    %c 0x%02x %s : J = %lld\n", isSt ? 'S' : 'I', (unsigned)mods, fname, (long long)lv);
                        if (w > 0) *ioPos += (size_t)w;
                    } else if (strcmp(fdesc, "Z") == 0) {
                        jboolean bv = nm_fld_get_bool(env, tgt, f);
                        w = snprintf(out + *ioPos, cap - *ioPos, "    %c 0x%02x %s : Z = %d\n", isSt ? 'S' : 'I', (unsigned)mods, fname, (int)bv);
                        if (w > 0) *ioPos += (size_t)w;
                    } else {
                        jobject sv = nm_fld_get_obj(env, tgt, f);
                        w = snprintf(out + *ioPos, cap - *ioPos, "    %c 0x%02x %s : %s = %s\n", isSt ? 'S' : 'I', (unsigned)mods, fname, fdesc, sv ? "obj" : "null");
                        if (w > 0) *ioPos += (size_t)w;
                        if (sv && maxDepth > 0 && !isSt && fdesc[0] == 'L' && strncmp(fdesc, "Ljava/", 6) != 0) {
                            nm_dump_obj_summary(env, sv, out, cap, ioPos, maxDepth - 1);
                        }
                        if (sv) jni_delete_local_ref(env, sv);
                    }
                    jni_exception_clear(env);
                }
                jni_delete_local_ref(env, f);
            }
            jni_delete_local_ref(env, flds);
        } else jni_exception_clear(env);
        jclass nc = jni_get_superclass(env, cls);
        jni_delete_local_ref(env, cls);
        cls = nc;
    }
    if (cls) jni_delete_local_ref(env, cls);
    jni_pop_local_frame(env, NULL);
}

static void nm_resolve_mc_player_world_timer(JNIEnv* env) {
    if (jni_push_local_frame(env, 128) != 0) { jni_exception_clear(env); return; }
    typedef jint (WINAPI *call_int_0_fn)(JNIEnv*, jobject, jmethodID, ...);
    call_int_0_fn callInt0 = (call_int_0_fn)JNI_FN(env, 49);

    jobject mcObj = NULL;
    jobject mcFallback = NULL;
    char mcFallbackCls[96] = "";
    char mcFallbackRootCls[96] = "";
    jobject playerObj = NULL;
    int bestMcScore = -1;

    for (int sci = 0; sci < g_stackClsCount; ++sci) {
        jclass c = g_stackCls[sci];
        for (int sup = 0; sup < 2 && c; ++sup) {
            jobjectArray sflds = (jobjectArray)jni_call_object_method_0(env, c, g_r.mClsGetDeclFields);
            if (sflds && !jni_exception_check(env)) {
                jsize sfn = jni_get_array_length(env, sflds);
                for (jsize sfi = 0; sfi < sfn; ++sfi) {
                    jobject sf = jni_get_object_array_element(env, sflds, sfi);
                    if (!sf) continue;
                    jint sm = callInt0(env, sf, g_r.mFldGetMods);
                    if (!jni_exception_check(env) && (sm & 0x8) && nm_set_acc(env, sf)) {
                        jobject rootObj = nm_fld_get_obj(env, NULL, sf);
                        if (rootObj) {

                            jobject cands[48];
                            jobject hopF[48];
                            int candCnt = 0;
                            cands[candCnt] = (jobject)jni_new_global_ref(env, rootObj);
                            hopF[candCnt] = NULL;
                            candCnt++;

                            jclass rCls = jni_get_object_class(env, rootObj);
                            jobjectArray rflds = rCls ? (jobjectArray)jni_call_object_method_0(env, rCls, g_r.mClsGetDeclFields) : NULL;
                            if (rflds && !jni_exception_check(env)) {
                                jsize rfn = jni_get_array_length(env, rflds);
                                for (jsize rfi = 0; rfi < rfn && candCnt < 48; ++rfi) {
                                    jobject rf = jni_get_object_array_element(env, rflds, rfi);
                                    if (!rf) continue;
                                    jint rm = callInt0(env, rf, g_r.mFldGetMods);
                                    if (!jni_exception_check(env) && !(rm & 0x8) && nm_set_acc(env, rf)) {
                                        jobject sub = nm_fld_get_obj(env, rootObj, rf);
                                        if (sub) {
                                            cands[candCnt] = (jobject)jni_new_global_ref(env, sub);
                                            hopF[candCnt] = (jobject)jni_new_global_ref(env, rf);
                                            candCnt++;
                                            jni_delete_local_ref(env, sub);
                                        }
                                    } else jni_exception_clear(env);
                                    jni_delete_local_ref(env, rf);
                                }
                                jni_delete_local_ref(env, rflds);
                            } else jni_exception_clear(env);
                            if (rCls) jni_delete_local_ref(env, rCls);

                            for (int ci = 0; ci < candCnt; ++ci) {
                                jclass mcCls = jni_get_object_class(env, cands[ci]);
                                char mcName[96] = "";
                                if (mcCls) nm_get_cls_name(env, mcCls, mcName, sizeof(mcName));
                                if (!nm_is_skippable(mcName)) {
                                    jobjectArray mflds = (jobjectArray)jni_call_object_method_0(env, mcCls, g_r.mClsGetDeclFields);
                                    if (mflds && !jni_exception_check(env)) {
                                        jsize mfn = jni_get_array_length(env, mflds);
                                        if (!mcFallback && mfn >= 40 && mfn <= 220) {
                                            mcFallback = (jobject)jni_new_global_ref(env, cands[ci]);
                                            snprintf(mcFallbackCls, sizeof(mcFallbackCls), "%s", mcName);
                                            jclass rc2 = jni_get_object_class(env, rootObj);
                                            if (rc2) { nm_get_cls_name(env, rc2, mcFallbackRootCls, sizeof(mcFallbackRootCls)); jni_delete_local_ref(env, rc2); }
                                        }
                                        for (jsize mfi = 0; mfi < mfn; ++mfi) {
                                            jobject pf = jni_get_object_array_element(env, mflds, mfi);
                                            if (!pf) continue;
                                            jint pm = callInt0(env, pf, g_r.mFldGetMods);
                                            if (!jni_exception_check(env) && !(pm & 0x8) && nm_set_acc(env, pf)) {
                                                jobject pl = nm_fld_get_obj(env, cands[ci], pf);
                                                if (pl) {
                                                    jobject invF = NULL, arrF = NULL, slotF = NULL;
                                                    int invL = 0;
                                                    char invClsName[96] = "";
                                                    if (nm_probe_inventory(env, pl, &invF, &arrF, &invL, &slotF, invClsName, sizeof(invClsName))) {
                                                        jclass plTmpC = jni_get_object_class(env, pl);
                                                        int plDepth = plTmpC ? nm_cls_depth(env, plTmpC) : 0;
                                                        if (plTmpC) jni_delete_local_ref(env, plTmpC);
                                                        int sc = 100 + plDepth * 15 + (hopF[ci] ? 5 : 20);
                                                        if (sc > bestMcScore) {
                                                            bestMcScore = sc;
                                                            if (mcObj) jni_delete_global_ref(env, mcObj);
                                                            if (playerObj) jni_delete_global_ref(env, playerObj);
                                                            mcObj = (jobject)jni_new_global_ref(env, cands[ci]);
                                                            playerObj = (jobject)jni_new_global_ref(env, pl);
                                                            g_res.hasMidHop = (hopF[ci] != NULL);
                                                            if (g_res.fRootStatic) jni_delete_global_ref(env, g_res.fRootStatic);
                                                            g_res.fRootStatic = (jobject)jni_new_global_ref(env, sf);
                                                            if (g_res.fMidOnRoot) { jni_delete_global_ref(env, g_res.fMidOnRoot); g_res.fMidOnRoot = NULL; }
                                                            if (hopF[ci]) g_res.fMidOnRoot = (jobject)jni_new_global_ref(env, hopF[ci]);
                                                            if (g_res.fPlayerOnMc) jni_delete_global_ref(env, g_res.fPlayerOnMc);
                                                            g_res.fPlayerOnMc = (jobject)jni_new_global_ref(env, pf);
                                                            if (g_res.fInvOnPl) jni_delete_global_ref(env, g_res.fInvOnPl);
                                                            g_res.fInvOnPl = invF; invF = NULL;
                                                            if (g_res.fInvArr) jni_delete_global_ref(env, g_res.fInvArr);
                                                            g_res.fInvArr = arrF; arrF = NULL;
                                                            if (g_res.fInvSlot) jni_delete_global_ref(env, g_res.fInvSlot);
                                                            g_res.fInvSlot = slotF; slotF = NULL;

                                                            jclass rootC = jni_get_object_class(env, rootObj);
                                                            if (rootC) { nm_get_cls_name(env, rootC, g_ipc->clsRoot, sizeof(g_ipc->clsRoot)); jni_delete_local_ref(env, rootC); }
                                                            snprintf(g_ipc->clsMc, sizeof(g_ipc->clsMc), "%s", mcName);
                                                            snprintf(g_ipc->clsInv, sizeof(g_ipc->clsInv), "%s", invClsName);
                                                        }
                                                        if (invF) jni_delete_global_ref(env, invF);
                                                        if (arrF) jni_delete_global_ref(env, arrF);
                                                        if (slotF) jni_delete_global_ref(env, slotF);
                                                    }
                                                    jni_delete_local_ref(env, pl);
                                                }
                                            } else jni_exception_clear(env);
                                            jni_delete_local_ref(env, pf);
                                        }
                                        jni_delete_local_ref(env, mflds);
                                    } else jni_exception_clear(env);
                                }
                                if (mcCls) jni_delete_local_ref(env, mcCls);
                            }
                            for (int ci = 0; ci < candCnt; ++ci) {
                                if (cands[ci]) jni_delete_global_ref(env, cands[ci]);
                                if (hopF[ci]) jni_delete_global_ref(env, hopF[ci]);
                            }
                            jni_delete_local_ref(env, rootObj);
                        }
                    } else jni_exception_clear(env);
                    jni_delete_local_ref(env, sf);
                }
                jni_delete_local_ref(env, sflds);
            } else jni_exception_clear(env);
            if (sup == 0 && !mcObj) {
                jclass supC = jni_get_superclass(env, c);
                if (c != g_stackCls[sci]) jni_delete_local_ref(env, c);
                c = supC;
            } else break;
        }
        if (c && c != g_stackCls[sci]) jni_delete_local_ref(env, c);
    }
    if (mcObj && playerObj) {
        jclass plC = jni_get_object_class(env, playerObj);
        if (plC) {
            nm_get_cls_name(env, plC, g_ipc->clsPlayer, sizeof(g_ipc->clsPlayer));
            nm_add_cl("net.minecraft.client.entity.EntityPlayerSP", g_ipc->clsPlayer);
            jclass sup1 = jni_get_superclass(env, plC);
            if (sup1) { char s1[96]; nm_get_cls_name(env, sup1, s1, sizeof(s1)); nm_add_cl("net.minecraft.client.entity.AbstractClientPlayer", s1);
                jclass sup2 = jni_get_superclass(env, sup1);
                if (sup2) { char s2[96]; nm_get_cls_name(env, sup2, s2, sizeof(s2)); nm_add_cl("net.minecraft.entity.player.EntityPlayer", s2);
                    jclass sup3 = jni_get_superclass(env, sup2);
                    if (sup3) { char s3[96]; nm_get_cls_name(env, sup3, s3, sizeof(s3)); nm_add_cl("net.minecraft.entity.EntityLivingBase", s3);
                        jclass sup4 = jni_get_superclass(env, sup3);
                        if (sup4) { char s4[96]; nm_get_cls_name(env, sup4, s4, sizeof(s4)); nm_add_cl("net.minecraft.entity.Entity", s4); jni_delete_local_ref(env, sup4); }
                        jni_delete_local_ref(env, sup3);
                    }
                    jni_delete_local_ref(env, sup2);
                }
                jni_delete_local_ref(env, sup1);
            }
            jni_delete_local_ref(env, plC);
        }
        nm_add_cl("net.minecraft.client.Minecraft", g_ipc->clsMc);
        nm_add_cl("net.minecraft.entity.player.InventoryPlayer", g_ipc->clsInv);
        if (g_res.fRootStatic) nm_add_fd(env, "net.minecraft.client.Minecraft", "theMinecraft", g_res.fRootStatic, NULL, 0);
        if (g_res.fPlayerOnMc) nm_add_fd(env, "net.minecraft.client.Minecraft", "thePlayer", g_res.fPlayerOnMc, g_ipc->fdMcPlayer, sizeof(g_ipc->fdMcPlayer));
        if (g_res.fInvOnPl)    nm_add_fd(env, "net.minecraft.entity.player.EntityPlayer", "inventory", g_res.fInvOnPl, g_ipc->fdPlInv, sizeof(g_ipc->fdPlInv));
        if (g_res.fInvArr)     nm_add_fd(env, "net.minecraft.entity.player.InventoryPlayer", "mainInventory", g_res.fInvArr, NULL, 0);
        if (g_res.fInvSlot)    nm_add_fd(env, "net.minecraft.entity.player.InventoryPlayer", "currentItem", g_res.fInvSlot, NULL, 0);
    } else if (!mcObj && mcFallback) {
        mcObj = mcFallback;
        mcFallback = NULL;
        snprintf(g_ipc->clsRoot, sizeof(g_ipc->clsRoot), "%s", mcFallbackRootCls);
        snprintf(g_ipc->clsMc, sizeof(g_ipc->clsMc), "%s", mcFallbackCls);
        nm_add_cl("net.minecraft.client.Minecraft", mcFallbackCls);
    }
    if (mcFallback) jni_delete_global_ref(env, mcFallback);

    if (playerObj) {
        jclass pCls = jni_get_object_class(env, playerObj);
        for (int sup = 0; sup < 6 && pCls; ++sup) {
            jobjectArray flds = (jobjectArray)jni_call_object_method_0(env, pCls, g_r.mClsGetDeclFields);
            if (flds && !jni_exception_check(env)) {
                jsize fn = jni_get_array_length(env, flds);
                jobject dbls[24], flts[24];
                double dvals[24]; float fvals[24];
                int dc = 0, fc = 0;
                for (jsize i = 0; i < fn; ++i) {
                    jobject f = jni_get_object_array_element(env, flds, i);
                    if (!f) continue;
                    jint mods = callInt0(env, f, g_r.mFldGetMods);
                    if (!jni_exception_check(env) && !(mods & 0x8) && nm_set_acc(env, f)) {
                        char fnm[64] = "", fd[96] = "";
                        nm_get_field_meta(env, f, fnm, sizeof(fnm), fd, sizeof(fd));
                        if (strcmp(fd, "D") == 0 && dc < 24) {
                            double dv = nm_fld_get_double(env, playerObj, f);
                            if (!jni_exception_check(env) && isfinite(dv)) { dbls[dc] = (jobject)jni_new_global_ref(env, f); dvals[dc] = dv; dc++; }
                            else jni_exception_clear(env);
                        } else if (strcmp(fd, "F") == 0 && fc < 24) {
                            float fv = nm_fld_get_float(env, playerObj, f);
                            if (!jni_exception_check(env) && isfinite(fv)) { flts[fc] = (jobject)jni_new_global_ref(env, f); fvals[fc] = fv; fc++; }
                            else jni_exception_clear(env);
                        } else if (!g_res.fBbox && fd[0] == 'L' && strncmp(fd, "Ljava/", 6) != 0) {
                            jobject bb = nm_fld_get_obj(env, playerObj, f);
                            if (bb) {
                                jclass bCls = jni_get_object_class(env, bb);
                                jobjectArray bflds = bCls ? (jobjectArray)jni_call_object_method_0(env, bCls, g_r.mClsGetDeclFields) : NULL;
                                if (bflds && !jni_exception_check(env)) {
                                    jsize bn = jni_get_array_length(env, bflds);
                                    jobject bd[6]; double bv[6]; int bc = 0;
                                    for (jsize bi = 0; bi < bn && bc < 6; ++bi) {
                                        jobject bf = jni_get_object_array_element(env, bflds, bi);
                                        if (!bf) continue;
                                        jint bm = callInt0(env, bf, g_r.mFldGetMods);
                                        char bfn[64]="", bfd[64]="";
                                        nm_get_field_meta(env, bf, bfn, sizeof(bfn), bfd, sizeof(bfd));
                                        if (!jni_exception_check(env) && !(bm & 0x8) && strcmp(bfd, "D") == 0 && nm_set_acc(env, bf)) {
                                            double v = nm_fld_get_double(env, bb, bf);
                                            if (!jni_exception_check(env) && isfinite(v)) { bd[bc] = (jobject)jni_new_global_ref(env, bf); bv[bc] = v; bc++; }
                                            else jni_exception_clear(env);
                                        } else jni_exception_clear(env);
                                        jni_delete_local_ref(env, bf);
                                    }

                                    int matchedAabb = 0;
                                    if (bc == 6) {
                                        int pair06 = 0, pair18 = 0;
                                        for (int a = 0; a < 6; ++a) {
                                            for (int b = a + 1; b < 6; ++b) {
                                                double d = fabs(bv[a] - bv[b]);
                                                if (fabs(d - 0.6) < 0.08) pair06++;
                                                else if (fabs(d - 1.8) < 0.45) pair18++;
                                            }
                                        }
                                        matchedAabb = (pair06 >= 2 && pair18 >= 1);
                                    }
                                    if (matchedAabb) {
                                        g_res.fBbox = (jobject)jni_new_global_ref(env, f);
                                        char bClsName[96] = ""; nm_get_cls_name(env, bCls, bClsName, sizeof(bClsName));
                                        snprintf(g_ipc->clsAabb, sizeof(g_ipc->clsAabb), "%s", bClsName);
                                        nm_add_cl("net.minecraft.util.AxisAlignedBB", bClsName);
                                        nm_add_fd(env, "net.minecraft.entity.Entity", "boundingBox", g_res.fBbox, NULL, 0);

                                        int minYIdx = -1, maxYIdx = -1;
                                        double bestYDiff = 9e9;
                                        for (int a = 0; a < 6; ++a) {
                                            for (int b = a + 1; b < 6; ++b) {
                                                double d = fabs(bv[a] - bv[b]);
                                                if (fabs(d - 1.8) < bestYDiff && fabs(d - 1.8) < 0.45) {
                                                    bestYDiff = fabs(d - 1.8);
                                                    minYIdx = (bv[a] < bv[b]) ? a : b;
                                                    maxYIdx = (bv[a] < bv[b]) ? b : a;
                                                }
                                            }
                                        }
                                        if (minYIdx >= 0) {
                                            g_res.fBbMinY = bd[minYIdx]; g_res.fBbMaxY = bd[maxYIdx];
                                            nm_add_fd(env, "net.minecraft.util.AxisAlignedBB", "minY", bd[minYIdx], NULL, 0);
                                            nm_add_fd(env, "net.minecraft.util.AxisAlignedBB", "maxY", bd[maxYIdx], NULL, 0);
                                        }
                                        int xzDone = 0;
                                        for (int a = 0; a < 6; ++a) {
                                            if (a == minYIdx || a == maxYIdx) continue;
                                            for (int b = a + 1; b < 6; ++b) {
                                                if (b == minYIdx || b == maxYIdx) continue;
                                                if (fabs(fabs(bv[a] - bv[b]) - 0.6) < 0.08) {
                                                    int lo = (bv[a] < bv[b]) ? a : b, hi = (bv[a] < bv[b]) ? b : a;
                                                    if (xzDone == 0) {
                                                        g_res.fBbMinX = bd[lo]; g_res.fBbMaxX = bd[hi];
                                                        nm_add_fd(env, "net.minecraft.util.AxisAlignedBB", "minX", bd[lo], NULL, 0);
                                                        nm_add_fd(env, "net.minecraft.util.AxisAlignedBB", "maxX", bd[hi], NULL, 0);
                                                        xzDone = 1;
                                                    } else {
                                                        g_res.fBbMinZ = bd[lo]; g_res.fBbMaxZ = bd[hi];
                                                        nm_add_fd(env, "net.minecraft.util.AxisAlignedBB", "minZ", bd[lo], NULL, 0);
                                                        nm_add_fd(env, "net.minecraft.util.AxisAlignedBB", "maxZ", bd[hi], NULL, 0);
                                                    }
                                                }
                                            }
                                        }
                                    } else {
                                        for (int k = 0; k < bc; ++k) jni_delete_global_ref(env, bd[k]);
                                    }
                                    jni_delete_local_ref(env, bflds);
                                } else jni_exception_clear(env);
                                if (bCls) jni_delete_local_ref(env, bCls);
                                jni_delete_local_ref(env, bb);
                            }
                        }
                    } else jni_exception_clear(env);
                    jni_delete_local_ref(env, f);
                }
                if (!g_res.fPosX && g_res.fBbMinX && g_res.fBbox && dc >= 3) {
                    jobject bb = nm_fld_get_obj(env, playerObj, g_res.fBbox);
                    if (bb) {
                        double cx = 0.5 * (nm_fld_get_double(env, bb, g_res.fBbMinX) + nm_fld_get_double(env, bb, g_res.fBbMaxX));
                        double cy = nm_fld_get_double(env, bb, g_res.fBbMinY);
                        double cz = 0.5 * (nm_fld_get_double(env, bb, g_res.fBbMinZ) + nm_fld_get_double(env, bb, g_res.fBbMaxZ));
                        jni_delete_local_ref(env, bb);
                        for (int k = 0; k + 2 < dc; ++k) {
                            if (fabs(dvals[k] - cx) < 0.05 && fabs(dvals[k + 1] - cy) < 0.05 && fabs(dvals[k + 2] - cz) < 0.05) {
                                g_res.fPosX = dbls[k]; g_res.fPosY = dbls[k + 1]; g_res.fPosZ = dbls[k + 2];
                                nm_add_fd(env, "net.minecraft.entity.Entity", "posX", dbls[k], g_ipc->fdPlPosX, sizeof(g_ipc->fdPlPosX));
                                nm_add_fd(env, "net.minecraft.entity.Entity", "posY", dbls[k + 1], NULL, 0);
                                nm_add_fd(env, "net.minecraft.entity.Entity", "posZ", dbls[k + 2], NULL, 0);
                                dbls[k] = dbls[k + 1] = dbls[k + 2] = NULL;
                                break;
                            }
                        }
                    }
                }
                if (!g_res.fYaw && fc >= 4) {
                    for (int k = 0; k + 3 < fc; ++k) {
                        if (fabsf(fvals[k + 1]) <= 90.5f && fabsf(fvals[k] - fvals[k + 2]) < 35.0f && fabsf(fvals[k + 1] - fvals[k + 3]) < 35.0f &&
                            (fabsf(fvals[k]) > 0.01f || fabsf(fvals[k + 1]) > 0.01f)) {
                            g_res.fYaw = flts[k]; g_res.fPitch = flts[k + 1];
                            nm_add_fd(env, "net.minecraft.entity.Entity", "rotationYaw", flts[k], g_ipc->fdPlYaw, sizeof(g_ipc->fdPlYaw));
                            nm_add_fd(env, "net.minecraft.entity.Entity", "rotationPitch", flts[k + 1], NULL, 0);
                            flts[k] = flts[k + 1] = NULL;
                            break;
                        }
                    }
                }
                for (int k = 0; k < dc; ++k) if (dbls[k]) jni_delete_global_ref(env, dbls[k]);
                for (int k = 0; k < fc; ++k) if (flts[k]) jni_delete_global_ref(env, flts[k]);
                jni_delete_local_ref(env, flds);
            } else jni_exception_clear(env);
            jclass nc = jni_get_superclass(env, pCls);
            jni_delete_local_ref(env, pCls);
            pCls = nc;
        }
        if (pCls) jni_delete_local_ref(env, pCls);
    }

    if (mcObj) {
        jclass mcCls = jni_get_object_class(env, mcObj);
        jobjectArray flds = mcCls ? (jobjectArray)jni_call_object_method_0(env, mcCls, g_r.mClsGetDeclFields) : NULL;
        size_t tdPos = 0;
        {
            int w = snprintf(g_res.timerDetail, sizeof(g_res.timerDetail), "=== LIVE MC & SUB-OBJECT PRIMITIVES ===\n");
            if (w > 0) tdPos += (size_t)w;
        }
        if (flds && !jni_exception_check(env)) {
            jsize fn = jni_get_array_length(env, flds);
            int bestTimerScore = 0;
            for (jsize i = 0; i < fn; ++i) {
                jobject f = jni_get_object_array_element(env, flds, i);
                if (!f) continue;
                jint mods = callInt0(env, f, g_r.mFldGetMods);
                if (!jni_exception_check(env) && !(mods & 0x8) && nm_set_acc(env, f)) {
                    char mcFnm[64] = "", mcFdesc[96] = "";
                    nm_get_field_meta(env, f, mcFnm, sizeof(mcFnm), mcFdesc, sizeof(mcFdesc));
                    jclass ft = (jclass)jni_call_object_method_0(env, f, g_r.mFldGetType);
                    jboolean isP = (ft && !jni_exception_check(env)) ? jni_call_boolean_method_0(env, ft, g_r.mClsIsPrim) : 1;
                    char ftn[96] = "";
                    if (ft && !isP) nm_get_cls_name(env, ft, ftn, sizeof(ftn));
                    if (ft) jni_delete_local_ref(env, ft);
                    jni_exception_clear(env);

                    if (isP && tdPos + 96 < sizeof(g_res.timerDetail)) {
                        if (strcmp(mcFdesc, "J") == 0) {
                            jlong lv = nm_fld_get_long(env, mcObj, f);
                            int w = snprintf(g_res.timerDetail + tdPos, sizeof(g_res.timerDetail) - tdPos,
                                             "  MC.%s : J = %lld\n", mcFnm, (long long)lv);
                            if (w > 0) tdPos += (size_t)w;
                        } else if (strcmp(mcFdesc, "I") == 0) {
                            jint iv = nm_fld_get_int(env, mcObj, f);
                            if (iv >= 0 && iv <= 20 && !g_res.fRcd) {

                            }
                            int w = snprintf(g_res.timerDetail + tdPos, sizeof(g_res.timerDetail) - tdPos,
                                             "  MC.%s : I = %d\n", mcFnm, (int)iv);
                            if (w > 0) tdPos += (size_t)w;
                        }
                        jni_exception_clear(env);
                    }

                    if (!isP && !nm_is_skippable(ftn)) {
                        jobject sub = nm_fld_get_obj(env, mcObj, f);
                        if (sub) {

                            if (!g_res.fWorldOnMc && playerObj && g_r.listCls && g_r.mListGet && g_r.mListSize) {
                                jclass wCls = jni_get_object_class(env, sub);
                                for (int wsup = 0; wsup < 3 && wCls && !g_res.fWorldOnMc; ++wsup) {
                                    jobjectArray wf = (jobjectArray)jni_call_object_method_0(env, wCls, g_r.mClsGetDeclFields);
                                    if (wf && !jni_exception_check(env)) {
                                        jsize wn = jni_get_array_length(env, wf);
                                        for (jsize wi = 0; wi < wn && !g_res.fWorldOnMc; ++wi) {
                                            jobject lf = jni_get_object_array_element(env, wf, wi);
                                            if (!lf) continue;
                                            if (nm_set_acc(env, lf)) {
                                                jobject lv = nm_fld_get_obj(env, sub, lf);
                                                if (lv && jni_is_instance_of(env, lv, g_r.listCls)) {
                                                    jint ls = jni_call_int_method_0(env, lv, g_r.mListSize);
                                                    if (!jni_exception_check(env) && ls >= 1 && ls <= 200) {
                                                        for (jint li = 0; li < ls && li < 8; ++li) {
                                                            jobject el = jni_call_object_method_1i(env, lv, g_r.mListGet, li);
                                                            if (el && jni_is_same_object(env, el, playerObj)) {
                                                                g_res.fWorldOnMc = (jobject)jni_new_global_ref(env, f);
                                                                g_res.fPlayersList = (jobject)jni_new_global_ref(env, lf);
                                                                char wc[96] = ""; nm_get_cls_name(env, wCls, wc, sizeof(wc));
                                                                snprintf(g_ipc->clsWorld, sizeof(g_ipc->clsWorld), "%s", wc);
                                                                nm_add_cl("net.minecraft.client.multiplayer.WorldClient", wc);
                                                                nm_add_fd(env, "net.minecraft.client.Minecraft", "theWorld", f, g_ipc->fdMcWorld, sizeof(g_ipc->fdMcWorld));
                                                                nm_add_fd(env, "net.minecraft.world.World", "playerEntities", lf, g_ipc->fdWorldPlayers, sizeof(g_ipc->fdWorldPlayers));
                                                                jni_delete_local_ref(env, el);
                                                                break;
                                                            }
                                                            if (el) jni_delete_local_ref(env, el);
                                                        }
                                                    } else jni_exception_clear(env);
                                                }
                                                if (lv) jni_delete_local_ref(env, lv);
                                            }
                                            jni_delete_local_ref(env, lf);
                                        }
                                        jni_delete_local_ref(env, wf);
                                    } else jni_exception_clear(env);
                                    jclass nwc = jni_get_superclass(env, wCls);
                                    jni_delete_local_ref(env, wCls);
                                    wCls = nwc;
                                }
                                if (wCls) jni_delete_local_ref(env, wCls);
                            }

                            jclass sCls = jni_get_object_class(env, sub);
                            jobjectArray sf = sCls ? (jobjectArray)jni_call_object_method_0(env, sCls, g_r.mClsGetDeclFields) : NULL;
                            if (sf && !jni_exception_check(env)) {
                                jsize sn = jni_get_array_length(env, sf);
                                int s20 = 0, fr = 0, ep = 0, lg = 0, s1 = 0, smallI = 0;
                                jobject cand1 = NULL, cand20 = NULL;
                                for (jsize si = 0; si < sn; ++si) {
                                    jobject fld = jni_get_object_array_element(env, sf, si);
                                    if (!fld) continue;
                                    jint fm = callInt0(env, fld, g_r.mFldGetMods);
                                    if (!jni_exception_check(env) && !(fm & 0x8) && nm_set_acc(env, fld)) {
                                        char fnm[64]="", fd[64]="";
                                        nm_get_field_meta(env, fld, fnm, sizeof(fnm), fd, sizeof(fd));
                                        if (strcmp(fd, "F") == 0) {
                                            float fv = nm_fld_get_float(env, sub, fld);
                                            if (!jni_exception_check(env) && isfinite(fv)) {
                                                if (fabsf(fv - 20.0f) < 0.01f) { s20 = 1; if (!cand20) cand20 = (jobject)jni_new_global_ref(env, fld); }
                                                else if (fabsf(fv - 1.0f) < 1e-4f) { s1 = 1; if (!cand1) cand1 = (jobject)jni_new_global_ref(env, fld); }
                                                else if (fv >= 0.0f && fv < 1.0f) fr++;
                                            } else jni_exception_clear(env);
                                        } else if (strcmp(fd, "D") == 0) {
                                            double dv = nm_fld_get_double(env, sub, fld);
                                            if (!jni_exception_check(env) && isfinite(dv)) {
                                                if (fabs(dv - 20.0) < 0.01) { s20 = 1; if (!cand20) cand20 = (jobject)jni_new_global_ref(env, fld); }
                                                else if (fabs(dv - 1.0) < 1e-5) { s1 = 1; if (!cand1) cand1 = (jobject)jni_new_global_ref(env, fld); }
                                            } else jni_exception_clear(env);
                                        } else if (strcmp(fd, "J") == 0) {
                                            jlong lv = nm_fld_get_long(env, sub, fld);
                                            if (!jni_exception_check(env)) {
                                                if (lv > 1400000000000LL && lv < 4000000000000LL) ep++;
                                                else if (lv > 100000000LL) lg++;
                                            }
                                            jni_exception_clear(env);
                                        } else if (strcmp(fd, "I") == 0) {
                                            jint iv = nm_fld_get_int(env, sub, fld);
                                            if (!jni_exception_check(env) && iv >= 0 && iv <= 10) smallI++;
                                            jni_exception_clear(env);
                                        }
                                    } else jni_exception_clear(env);
                                    jni_delete_local_ref(env, fld);
                                }
                                if ((s20 || ep || lg || s1) && tdPos + 256 < sizeof(g_res.timerDetail)) {
                                    char subClsNm[96] = ""; nm_get_cls_name(env, sCls, subClsNm, sizeof(subClsNm));
                                    int w = snprintf(g_res.timerDetail + tdPos, sizeof(g_res.timerDetail) - tdPos,
                                                     "\n  SUB mc.%s (%s) s20=%d s1=%d fr=%d ep=%d lg=%d i=%d:\n",
                                                     mcFnm, subClsNm, s20, s1, fr, ep, lg, smallI);
                                    if (w > 0) tdPos += (size_t)w;
                                    if (sn <= 35 && (s20 || ep || lg)) {
                                        nm_dump_obj_summary(env, sub, g_res.timerDetail, sizeof(g_res.timerDetail), &tdPos, 0);
                                    }
                                }
                                int tSc = (s20 ? 45 : 0) + (ep ? 60 : (lg ? 25 : 0)) + (fr >= 2 ? 45 : (fr ? 25 : 0)) + (smallI ? 15 : 0) + (s1 ? 20 : 0);
                                if (sn > 200) {

                                    char subClsNm[96] = ""; nm_get_cls_name(env, sCls, subClsNm, sizeof(subClsNm));
                                    nm_add_cl("net.minecraft.client.renderer.EntityRenderer", subClsNm);
                                    nm_add_fd(env, "net.minecraft.client.Minecraft", "entityRenderer", f, NULL, 0);
                                }
                                if ((s20 && (ep > 0 || lg > 0 || fr >= 1) && sn <= 64) && tSc > bestTimerScore) {
                                    bestTimerScore = tSc;
                                    char subClsNm[96] = "";
                                    nm_get_cls_name(env, sCls, subClsNm, sizeof(subClsNm));
                                    snprintf(g_ipc->clsTimer, sizeof(g_ipc->clsTimer), "%s", subClsNm);
                                    nm_add_cl("net.minecraft.util.Timer", subClsNm);
                                    nm_add_fd(env, "net.minecraft.client.Minecraft", "timer", f, g_ipc->fdMcTimer, sizeof(g_ipc->fdMcTimer));
                                    if (cand1) nm_add_fd(env, "net.minecraft.util.Timer", "timerSpeed", cand1, g_ipc->fdTimerSpeed, sizeof(g_ipc->fdTimerSpeed));
                                    if (cand20) nm_add_fd(env, "net.minecraft.util.Timer", "ticksPerSecond", cand20, g_ipc->fdTimerTps, sizeof(g_ipc->fdTimerTps));
                                    snprintf(g_ipc->timerNote, sizeof(g_ipc->timerNote), "sc=%d s20=%d s1=%d fr=%d ep=%d lg=%d", tSc, s20, s1, fr, ep, lg);
                                }
                                if (cand1) jni_delete_global_ref(env, cand1);
                                if (cand20) jni_delete_global_ref(env, cand20);
                                jni_delete_local_ref(env, sf);
                            } else jni_exception_clear(env);
                            if (sCls) jni_delete_local_ref(env, sCls);
                            jni_delete_local_ref(env, sub);
                        }
                    }
                } else jni_exception_clear(env);
                jni_delete_local_ref(env, f);
            }
            jni_delete_local_ref(env, flds);
        }
        if (mcCls) jni_delete_local_ref(env, mcCls);
    }

    if (mcObj) jni_delete_global_ref(env, mcObj);
    if (playerObj) jni_delete_global_ref(env, playerObj);
    jni_pop_local_frame(env, NULL);
}

static void nm_fputs_json_str(FILE* f, const char* s) {
    fputc('"', f);
    for (const unsigned char* p = (const unsigned char*)s; p && *p; ++p) {
        if (*p == '"') fputs("\\\"", f);
        else if (*p == '\\') fputs("\\\\", f);
        else if (*p == '\n') fputs("\\n", f);
        else if (*p == '\r') fputs("\\r", f);
        else if (*p == '\t') fputs("\\t", f);
        else if (*p < 0x20) fprintf(f, "\\u%04x", (unsigned)*p);
        else fputc((int)*p, f);
    }
    fputc('"', f);
}

static void nm_write_outputs(JNIEnv* env, const wchar_t* outDir) {
    typedef jint (WINAPI *call_int_0_fn)(JNIEnv*, jobject, jmethodID, ...);
    call_int_0_fn callInt0 = (call_int_0_fn)JNI_FN(env, 49);

    wchar_t srgPath[MAX_PATH], jsonPath[MAX_PATH], repPath[MAX_PATH];
    _snwprintf(srgPath,  MAX_PATH, L"%ls\\craftrise_mappings.srg",  outDir);
    _snwprintf(jsonPath, MAX_PATH, L"%ls\\craftrise_mappings.json", outDir);
    _snwprintf(repPath,  MAX_PATH, L"%ls\\craftrise_report.txt",   outDir);

    FILE* fsrg = _wfopen(srgPath, L"wb");
    if (fsrg) {
        for (int i = 0; i < g_srgCnt; ++i) {
            const NmSrgRec* r = &g_srg[i];
            if (r->kind == 0) {
                fprintf(fsrg, "CL: %s %s\n", r->mcpCls, r->obfCls);
            } else if (r->kind == 1) {
                fprintf(fsrg, "FD: %s/%s %s/%s\n", r->mcpCls, r->mcpName, r->obfCls, r->obfName);
            } else if (r->kind == 2) {
                fprintf(fsrg, "MD: %s/%s %s %s/%s %s\n", r->mcpCls, r->mcpName, r->mcpDesc, r->obfCls, r->obfName, r->obfDesc);
            }
        }
        fclose(fsrg);
        if (g_ipc) g_ipc->srgEntries = g_srgCnt;
    }

    FILE* frep  = _wfopen(repPath, L"wb");
    FILE* fjson = _wfopen(jsonPath, L"wb");
    if (frep) {
        fprintf(frep, "NeptuneMapper\n");
        fprintf(frep, "Siniflar: %d (craftrise=%d, crsecond=%d, net.minecraft=%d)\n\n",
                g_ipc ? g_ipc->totalClasses : g_clsCount,
                g_ipc ? g_ipc->craftriseClasses : 0,
                g_ipc ? g_ipc->crsecondClasses : 0,
                g_ipc ? g_ipc->mcClasses : 0);
        fprintf(frep, "[Haritalamalar]\n");
        for (int i = 0; i < g_srgCnt; ++i) {
            const NmSrgRec* r = &g_srg[i];
            if (r->kind == 0) fprintf(frep, "  [CL] %-48s -> %s\n", r->mcpCls, r->obfCls);
            else if (r->kind == 1) fprintf(frep, "  [FD] %-38s.%-16s -> %s.%s (%s)\n", r->mcpCls, r->mcpName, r->obfCls, r->obfName, r->obfDesc);
            else fprintf(frep, "  [MD] %-38s.%-16s -> %s.%s %s\n", r->mcpCls, r->mcpName, r->obfCls, r->obfName, r->obfDesc);
        }
        fprintf(frep, "\n[Block ID]\n");
        for (int b = 0; b < g_res.blockCnt; ++b) {
            fprintf(frep, "  %-26s = %d\n", g_res.blockNames[b], g_res.blockIds[b]);
        }
        if (g_res.timerDetail[0]) {
            fprintf(frep, "\n%s\n", g_res.timerDetail);
        }
        fprintf(frep, "\n[Siniflar]\n");
    }

    if (fjson) {
        fprintf(fjson, "{\n  \"tool\": \"NeptuneMapper\",\n  \"counts\": {\"total\": %d, \"craftrise\": %d, \"crsecond\": %d, \"minecraft\": %d},\n  \"resolved\": {\n",
                g_ipc ? g_ipc->totalClasses : g_clsCount,
                g_ipc ? g_ipc->craftriseClasses : 0,
                g_ipc ? g_ipc->crsecondClasses : 0,
                g_ipc ? g_ipc->mcClasses : 0);
        for (int i = 0; i < g_srgCnt; ++i) {
            const NmSrgRec* r = &g_srg[i];
            char key[160], val[256];
            if (r->kind == 0) { snprintf(key, sizeof(key), "CL:%s", r->mcpCls); snprintf(val, sizeof(val), "%s", r->obfCls); }
            else if (r->kind == 1) { snprintf(key, sizeof(key), "FD:%s/%s", r->mcpCls, r->mcpName); snprintf(val, sizeof(val), "%s/%s %s", r->obfCls, r->obfName, r->obfDesc); }
            else { snprintf(key, sizeof(key), "MD:%s/%s", r->mcpCls, r->mcpName); snprintf(val, sizeof(val), "%s/%s %s", r->obfCls, r->obfName, r->obfDesc); }
            fprintf(fjson, "    "); nm_fputs_json_str(fjson, key); fprintf(fjson, ": "); nm_fputs_json_str(fjson, val);
            fprintf(fjson, "%s\n", (i + 1 < g_srgCnt) ? "," : "");
        }
        fprintf(fjson, "  },\n  \"classes\": [\n");
    }

    for (int ci = 0; ci < g_clsCount; ++ci) {
        if (g_ipc && (ci % 256) == 0) {
            g_ipc->pct = 75 + (ci * 23) / (g_clsCount > 0 ? g_clsCount : 1);
        }
        if (jni_push_local_frame(env, 128) != 0) { jni_exception_clear(env); continue; }
        NmClassRec* rec = &g_clsList[ci];
        jobjectArray flds = (jobjectArray)jni_call_object_method_0(env, rec->cls, g_r.mClsGetDeclFields);
        if (jni_exception_check(env)) { jni_exception_clear(env); flds = NULL; }
        jobjectArray meths = (jobjectArray)jni_call_object_method_0(env, rec->cls, g_r.mClsGetDeclMethods);
        if (jni_exception_check(env)) { jni_exception_clear(env); meths = NULL; }

        jsize fn = flds ? jni_get_array_length(env, flds) : 0;
        jsize mn = meths ? jni_get_array_length(env, meths) : 0;
        rec->fieldCount = (int)fn;
        rec->methodCount = (int)mn;
        if (g_ipc) { g_ipc->totalFields += (int)fn; g_ipc->totalMethods += (int)mn; }

        if (frep) fprintf(frep, "\nCLASS %s extends %s (fields=%d, methods=%d)\n", rec->name, rec->superName, (int)fn, (int)mn);
        if (fjson) {
            fprintf(fjson, "    {\"name\": "); nm_fputs_json_str(fjson, rec->name);
            fprintf(fjson, ", \"super\": "); nm_fputs_json_str(fjson, rec->superName);
            fprintf(fjson, ", \"fields\": [");
        }

        for (jsize fi = 0; fi < fn; ++fi) {
            jobject f = jni_get_object_array_element(env, flds, fi);
            if (!f) continue;
            jint fm = callInt0(env, f, g_r.mFldGetMods);
            jni_exception_clear(env);
            char fnm[96]="", fd[192]="";
            nm_get_field_meta(env, f, fnm, sizeof(fnm), fd, sizeof(fd));
            if (frep) fprintf(frep, "  F 0x%04x %s %s\n", (unsigned)fm, fnm, fd);
            if (fjson) {
                if (fi > 0) fputs(", ", fjson);
                fprintf(fjson, "{\"m\": %d, \"n\": ", (int)fm); nm_fputs_json_str(fjson, fnm);
                fputs(", \"d\": ", fjson); nm_fputs_json_str(fjson, fd); fputc('}', fjson);
            }
            jni_delete_local_ref(env, f);
        }

        if (fjson) fputs("], \"methods\": [", fjson);
        for (jsize mi = 0; mi < mn; ++mi) {
            jobject m = jni_get_object_array_element(env, meths, mi);
            if (!m) continue;
            jint mm = callInt0(env, m, g_r.mMethGetMods);
            jni_exception_clear(env);
            char mnm[96]="", md[192]="";
            nm_get_method_meta(env, m, mnm, sizeof(mnm), md, sizeof(md));
            if (frep) fprintf(frep, "  M 0x%04x %s %s\n", (unsigned)mm, mnm, md);
            if (fjson) {
                if (mi > 0) fputs(", ", fjson);
                fprintf(fjson, "{\"m\": %d, \"n\": ", (int)mm); nm_fputs_json_str(fjson, mnm);
                fputs(", \"d\": ", fjson); nm_fputs_json_str(fjson, md); fputc('}', fjson);
            }
            jni_delete_local_ref(env, m);
        }
        if (fjson) fprintf(fjson, "]}%s\n", (ci + 1 < g_clsCount) ? "," : "");
        jni_pop_local_frame(env, NULL);
    }

    if (fjson) { fprintf(fjson, "  ]\n}\n"); fclose(fjson); }
    if (frep)  { fclose(frep); }
}

typedef BOOL (WINAPI *nm_swap_fn)(HDC);
static nm_swap_fn g_origSwap = NULL;
static HMODULE g_hLwjgl = NULL;
static LPVOID g_pSwapJni = NULL;
static PVOID g_veh = NULL;
static JNIEnv* volatile g_capEnv = NULL;
static volatile LONG g_hookRan = 0;
static volatile LONG g_mapFinished = 0;
static wchar_t g_outDirBuf[MAX_PATH] = L"C:\\NeptuneNew\\NeptuneMapper";

static BOOL nm_patch_iat(HMODULE hMod, const char* dllName, const char* funcName, LPVOID detour, LPVOID* origOut) {
    if (!hMod) return FALSE;
    BYTE* base = (BYTE*)hMod;
    PIMAGE_DOS_HEADER dos = (PIMAGE_DOS_HEADER)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return FALSE;
    PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return FALSE;
    DWORD impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!impRva) return FALSE;
    PIMAGE_IMPORT_DESCRIPTOR imp = (PIMAGE_IMPORT_DESCRIPTOR)(base + impRva);
    while (imp->Name) {
        const char* modName = (const char*)(base + imp->Name);
        if (_stricmp(modName, dllName) == 0) {
            PIMAGE_THUNK_DATA origThunk = (PIMAGE_THUNK_DATA)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
            PIMAGE_THUNK_DATA firstThunk = (PIMAGE_THUNK_DATA)(base + imp->FirstThunk);
            while (origThunk->u1.AddressOfData) {
                if (!(origThunk->u1.Ordinal & IMAGE_ORDINAL_FLAG)) {
                    PIMAGE_IMPORT_BY_NAME ibn = (PIMAGE_IMPORT_BY_NAME)(base + origThunk->u1.AddressOfData);
                    if (strcmp((const char*)ibn->Name, funcName) == 0) {
                        DWORD oldProt = 0;
                        if (!VirtualProtect(&firstThunk->u1.Function, sizeof(ULONGLONG), PAGE_READWRITE, &oldProt)) return FALSE;
                        if (origOut) *origOut = (LPVOID)(uintptr_t)firstThunk->u1.Function;
                        firstThunk->u1.Function = (ULONGLONG)(uintptr_t)detour;
                        VirtualProtect(&firstThunk->u1.Function, sizeof(ULONGLONG), oldProt, &oldProt);
                        return TRUE;
                    }
                }
                origThunk++;
                firstThunk++;
            }
        }
        imp++;
    }
    return FALSE;
}

static LONG WINAPI nm_veh_handler(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP &&
        g_pSwapJni && ep->ContextRecord->Rip == (DWORD64)g_pSwapJni) {
        if (!g_capEnv && ep->ContextRecord->Rcx) {
            g_capEnv = (JNIEnv*)(uintptr_t)ep->ContextRecord->Rcx;
        }
        ep->ContextRecord->Dr2 = 0;
        ep->ContextRecord->Dr7 &= ~(1ULL << 4);
        ep->ContextRecord->Dr6 = 0;
        ep->ContextRecord->EFlags |= 0x10000;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void nm_execute_mapping(JNIEnv* env, const wchar_t* outDir) {
    nm_set_progress(NM_STATE_RUNNING, 25, "Reflection metodlari hazirlaniyor...", NULL);
    if (!nm_init_refl(env)) {
        nm_set_progress(NM_STATE_ERROR, 25, "Hata", "Temel Java Reflection ID'leri alinamadi.");
        return;
    }

    nm_set_progress(NM_STATE_RUNNING, 40, "ClassLoader ve yuklu siniflar taraniyor...", NULL);
    nm_collect_loaders_and_classes(env);

    nm_set_progress(NM_STATE_RUNNING, 55, "Block & Item hiyerarsisi cozuluyor...", NULL);
    nm_resolve_blocks_and_items(env);

    nm_set_progress(NM_STATE_RUNNING, 70, "Minecraft, Player, World ve Timer haritalaniyor...", NULL);
    nm_resolve_mc_player_world_timer(env);

    nm_set_progress(NM_STATE_RUNNING, 75, "SRG, JSON ve rapor dosyalari yaziliyor...", NULL);
    nm_write_outputs(env, outDir);

    for (int i = 0; i < g_clsCount; ++i) if (g_clsList[i].cls) jni_delete_global_ref(env, g_clsList[i].cls);
    if (g_clsList) { HeapFree(GetProcessHeap(), 0, g_clsList); g_clsList = NULL; }
    for (int i = 0; i < g_stackClsCount; ++i) if (g_stackCls[i]) jni_delete_global_ref(env, g_stackCls[i]);
    for (int i = 0; i < g_loaderCount; ++i) if (g_loaders[i]) jni_delete_global_ref(env, g_loaders[i]);
    nm_set_progress(NM_STATE_DONE, 100, "Mapping tamamlandi!", NULL);
}

static BOOL WINAPI nm_hook_swapbuffers(HDC hdc) {
    nm_swap_fn orig = g_origSwap;
    JNIEnv* env = g_capEnv;
    if (!env && g_jvm) {
        JNIEnv* tmp = NULL;
        if ((*g_jvm)->GetEnv(g_jvm, (void**)&tmp, JNI_VERSION_1_6) == JNI_OK && tmp) env = tmp;
    }
    if (env && InterlockedCompareExchange(&g_hookRan, 1, 0) == 0) {
        if (g_hLwjgl && orig) nm_patch_iat(g_hLwjgl, "gdi32.dll", "SwapBuffers", (LPVOID)orig, NULL);
        nm_execute_mapping(env, g_outDirBuf);
        InterlockedExchange(&g_mapFinished, 1);
    } else if (!env && g_pSwapJni && !g_veh) {
        g_veh = AddVectoredExceptionHandler(1, nm_veh_handler);
        CONTEXT ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(GetCurrentThread(), &ctx)) {
            ctx.Dr2 = (DWORD64)g_pSwapJni;
            ctx.Dr7 = (ctx.Dr7 & ~0x30ULL) | 0x10ULL;
            SetThreadContext(GetCurrentThread(), &ctx);
        }
    }
    return orig ? orig(hdc) : TRUE;
}

static DWORD WINAPI nm_mapper_worker(LPVOID param) {
    (void)param;
    wchar_t mapName[96];
    _snwprintf(mapName, 96, L"Local\\NeptuneMapperIPC_%lu", (unsigned long)GetCurrentProcessId());
    HANDLE hMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, mapName);
    if (hMap) {
        g_ipc = (NeptuneMapperIPC*)MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(NeptuneMapperIPC));
        if (g_ipc && g_ipc->magic != NM_IPC_MAGIC) {
            UnmapViewOfFile(g_ipc);
            g_ipc = NULL;
        }
    }

    if (g_ipc && g_ipc->outDir[0]) _snwprintf(g_outDirBuf, MAX_PATH, L"%ls", g_ipc->outDir);
    CreateDirectoryW(g_outDirBuf, NULL);

    nm_set_progress(NM_STATE_RUNNING, 10, "JVM ve render thread JNI baglantisi kuruluyor...", NULL);
    neptune_jni_init();

    JNIEnv* env = NULL;
    int needDetach = 0;
    if (g_jvm) {
        jint rc = (*g_jvm)->GetEnv(g_jvm, (void**)&env, JNI_VERSION_1_6);
        if (rc == JNI_EDETACHED) {
            rc = (*g_jvm)->AttachCurrentThreadAsDaemon(g_jvm, (void**)&env, NULL);
            if (rc == JNI_OK && env) needDetach = 1;
            else env = NULL;
        }
        if (rc != JNI_OK) env = NULL;
    }

    if (env) {
        nm_execute_mapping(env, g_outDirBuf);
        if (needDetach && g_jvm) (*g_jvm)->DetachCurrentThread(g_jvm);
        goto cleanup;
    }

    char lwjglName[32];
    nep_str_dec(NSTR_LWJGL64, 0, lwjglName, sizeof(lwjglName));
    g_hLwjgl = GetModuleHandleA(lwjglName);
    nep_wipe_buf(lwjglName, sizeof(lwjglName));
    if (g_hLwjgl) {
        g_pSwapJni = (LPVOID)GetProcAddress(g_hLwjgl, "Java_org_lwjgl_opengl_WindowsContextImplementation_nSwapBuffers");
    }

    if (!g_hLwjgl || !nm_patch_iat(g_hLwjgl, "gdi32.dll", "SwapBuffers", (LPVOID)nm_hook_swapbuffers, (LPVOID*)&g_origSwap)) {
        nm_set_progress(NM_STATE_ERROR, 15, "Hata", "LWJGL SwapBuffers IAT kancasi kurulamadi (oyun penceresi acik mi?).");
        goto cleanup;
    }

    nm_set_progress(NM_STATE_RUNNING, 18, "Render thread JNIEnv yakalaniyor (1 kare bekleniyor)...", NULL);
    for (int w = 0; w < 300 && !g_mapFinished; ++w) {
        if (g_pSwapJni && !g_capEnv && !g_veh) {

        }
        Sleep(50);
    }

    if (g_hLwjgl && g_origSwap) {
        nm_patch_iat(g_hLwjgl, "gdi32.dll", "SwapBuffers", (LPVOID)g_origSwap, NULL);
    }
    if (g_veh) {
        RemoveVectoredExceptionHandler(g_veh);
        g_veh = NULL;
    }
    if (!g_mapFinished) {
        nm_set_progress(NM_STATE_ERROR, 18, "Hata", "Render thread JNIEnv yakalanamadi (oyun penceresi aktif degil / minimize olabilir).");
    }
    Sleep(120);

cleanup:
    if (g_ipc) UnmapViewOfFile(g_ipc);
    if (hMap) CloseHandle(hMap);
    FreeLibraryAndExitThread(g_selfMod, 0);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    (void)lpReserved;
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_selfMod = hModule;
        QueueUserWorkItem(nm_mapper_worker, NULL, WT_EXECUTEDEFAULT);
    }
    return TRUE;
}
