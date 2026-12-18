/* JNI for the Android app: org.rupaya.wallet.Rupx.call / startNode / nodeRunning / mine* / qr. */
#include <jni.h>
#include <stdlib.h>
#include <string.h>

#include "qrencode.h"
#include "randomx.h"
#include "rupx_mobile.h"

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

JNIEXPORT jint JNICALL Java_org_rupaya_wallet_Rupx_mineStart(JNIEnv *env, jclass cls, jstring rpc, jstring key, jint threads) {
    const char *r = (*env)->GetStringUTFChars(env, rpc, NULL), *k = (*env)->GetStringUTFChars(env, key, NULL);
    int res = r && k && threads > 0 ? rupx_mine_start(r, k, (unsigned)threads) : -1;
    (void)cls;
    if (r) (*env)->ReleaseStringUTFChars(env, rpc, r);
    if (k) (*env)->ReleaseStringUTFChars(env, key, k);
    return res;
}

JNIEXPORT void JNICALL Java_org_rupaya_wallet_Rupx_mineStop(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    rupx_mine_stop();
}

/* {mining 0/1, hashes, threads, blocks accepted, problem} as rupx_mine_status gives them. */
JNIEXPORT jlongArray JNICALL Java_org_rupaya_wallet_Rupx_mineStatus(JNIEnv *env, jclass cls) {
    uint64_t s[5];
    jlong v[5];
    int i;
    jlongArray r = (*env)->NewLongArray(env, 5);
    (void)cls;
    rupx_mine_status(s);
    for (i = 0; i < 5; i++) v[i] = (jlong)s[i];
    if (r) (*env)->SetLongArrayRegion(env, r, 0, 5, v);
    return r;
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
