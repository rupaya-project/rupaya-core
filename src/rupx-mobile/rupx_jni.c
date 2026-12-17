/* JNI for the Android app: org.rupaya.wallet.Rupx.call / startNode / nodeRunning / qr. */
#include <jni.h>
#include <stdlib.h>
#include <string.h>

#include "qrencode.h"
#include "randomx.h"
#include "rupx_mobile.h"

/* Linked with --wrap=randomx_get_flags: never the JIT in the app (see CMakeLists.txt).
 * shortcut: interpreter is several times slower, drop this once the JIT crash is found. */
randomx_flags __real_randomx_get_flags(void);
randomx_flags __wrap_randomx_get_flags(void) {
    return (randomx_flags)(__real_randomx_get_flags() & ~RANDOMX_FLAG_JIT);
}

/* Java String[] -> UTF-8 strings (released by release_args). */
static const char **get_args(JNIEnv *env, jobjectArray arr, jsize *n) {
    jsize i;
    const char **v;
    *n = (*env)->GetArrayLength(env, arr);
    if (!(v = calloc((size_t)*n + 1, sizeof *v))) return NULL;
    for (i = 0; i < *n; i++) {
        jstring s = (jstring)(*env)->GetObjectArrayElement(env, arr, i);
        v[i] = s ? (*env)->GetStringUTFChars(env, s, NULL) : "";
        if (s) (*env)->DeleteLocalRef(env, s);
    }
    return v;
}

static void release_args(JNIEnv *env, jobjectArray arr, const char **v, jsize n) {
    jsize i;
    for (i = 0; i < n; i++) {
        jstring s = (jstring)(*env)->GetObjectArrayElement(env, arr, i);
        if (s) { (*env)->ReleaseStringUTFChars(env, s, v[i]); (*env)->DeleteLocalRef(env, s); }
    }
    free((void *)v);
}

JNIEXPORT jstring JNICALL Java_org_rupaya_wallet_Rupx_call(JNIEnv *env, jclass cls, jobjectArray args, jstring pass) {
    jsize n;
    const char **v = get_args(env, args, &n), *p = pass ? (*env)->GetStringUTFChars(env, pass, NULL) : NULL;
    char *out = v ? rupx_call((int)n, v, p) : NULL;
    jstring r = (*env)->NewStringUTF(env, out ? out : "{\"error\":\"NO_MEMORY\"}\n");
    (void)cls;
    if (out) { memset(out, 0, strlen(out)); free(out); } /* may hold the 24 words */
    if (p) (*env)->ReleaseStringUTFChars(env, pass, p);
    if (v) release_args(env, args, v, n);
    return r;
}

JNIEXPORT jint JNICALL Java_org_rupaya_wallet_Rupx_startNode(JNIEnv *env, jclass cls, jobjectArray args) {
    jsize n;
    const char **v = get_args(env, args, &n);
    int r = v ? rupx_node_start((int)n, v) : -1;
    (void)cls;
    if (v) release_args(env, args, v, n);
    return r;
}

JNIEXPORT jboolean JNICALL Java_org_rupaya_wallet_Rupx_nodeRunning(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    return rupx_node_running(NULL) ? JNI_TRUE : JNI_FALSE;
}

/* QR modules for `text` (the vendored encoder the offline QR transport uses, ECC level M):
 * byte 0 is the width w, then w*w bytes, 1 = dark. NULL if it does not fit. */
JNIEXPORT jbyteArray JNICALL Java_org_rupaya_wallet_Rupx_qr(JNIEnv *env, jclass cls, jstring text) {
    const char *t = (*env)->GetStringUTFChars(env, text, NULL);
    QRcode *q = t ? QRcode_encodeString(t, 0, QR_ECLEVEL_M, QR_MODE_8, 1) : NULL;
    jbyteArray r = NULL;
    (void)cls;
    if (t) (*env)->ReleaseStringUTFChars(env, text, t);
    if (q && q->width < 256 && (r = (*env)->NewByteArray(env, 1 + q->width * q->width))) {
        jbyte *b = (*env)->GetByteArrayElements(env, r, NULL);
        int i;
        b[0] = (jbyte)q->width;
        for (i = 0; i < q->width * q->width; i++) b[1 + i] = (jbyte)(q->data[i] & 1);
        (*env)->ReleaseByteArrayElements(env, r, b, 0);
    }
    if (q) QRcode_free(q);
    return r;
}
