/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 *
 * Interposes android::Looper thread-local accessors for hwcam.kirin710.m.PPA.so.
 * hwcam spawns worker threads inside dlopen() constructors and waits for them
 * while holding Bionic's g_dl_mutex. Android 14+ libutils uses C++ thread_local
 * (__cxa_thread_atexit -> __loader_add_thread_local_dtor -> g_dl_mutex), which
 * deadlocks CameraDaemon before it can register ICameraProvider. Using
 * pthread_key_t avoids taking g_dl_mutex while keeping AOSP libutils ABI intact.
 */

#include <pthread.h>
#include <utils/Looper.h>

namespace android {

static pthread_once_t gTLSOnce = PTHREAD_ONCE_INIT;
static pthread_key_t gTLSKey = 0;

static void threadDestructor(void* st) {
    Looper* self = static_cast<Looper*>(st);
    if (self != nullptr) {
        self->decStrong(reinterpret_cast<void*>(threadDestructor));
    }
}

static void initTLSKey() {
    pthread_key_create(&gTLSKey, threadDestructor);
}

void Looper::setForThread(const sp<Looper>& looper) {
    pthread_once(&gTLSOnce, initTLSKey);
    Looper* old = static_cast<Looper*>(pthread_getspecific(gTLSKey));
    Looper* cur = looper.get();
    if (cur != nullptr) {
        cur->incStrong(reinterpret_cast<void*>(threadDestructor));
    }
    pthread_setspecific(gTLSKey, cur);
    if (old != nullptr) {
        old->decStrong(reinterpret_cast<void*>(threadDestructor));
    }
}

sp<Looper> Looper::getForThread() {
    pthread_once(&gTLSOnce, initTLSKey);
    Looper* cur = static_cast<Looper*>(pthread_getspecific(gTLSKey));
    return sp<Looper>(cur);
}

sp<Looper> Looper::prepare(int opts) {
    bool allowNonCallbacks = (opts & Looper::PREPARE_ALLOW_NON_CALLBACKS) != 0;
    sp<Looper> looper = getForThread();
    if (looper == nullptr) {
        looper = new Looper(allowNonCallbacks);
        setForThread(looper);
    }
    return looper;
}

}  // namespace android
