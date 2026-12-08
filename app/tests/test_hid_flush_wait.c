/* The real media worker runs against a counted HID send endpoint. No remote
 * session or physical controller is needed to check gate/wake/join behavior. */
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>
static atomic_uint waits, flushes, sleeps;
static int counted_wait(pthread_cond_t *cond, pthread_mutex_t *mutex) {
    atomic_fetch_add(&waits, 1);
    return pthread_cond_wait(cond, mutex);
}
static int counted_sleep(useconds_t interval) {
    atomic_fetch_add(&sleeps, 1);
    return usleep(interval);
}
#define pthread_cond_wait counted_wait
#define usleep counted_sleep
#define IHS_HIDFlushSDLGameControllers counted_flush
#include "../platforms/common/media.c"
#undef pthread_cond_wait
#undef usleep
#undef IHS_HIDFlushSDLGameControllers
#include <assert.h>

bool counted_flush(IHS_Session *session) {
    assert(session == hid_session && input_gate && hid_session_enabled);
    atomic_fetch_add(&flushes, 1);
    return true;
}

static void await_count(atomic_uint *value, unsigned expected) {
    for (unsigned i = 0; i < 1000 && atomic_load(value) < expected; ++i)
        usleep(1000);
    assert(atomic_load(value) >= expected);
}

static void gate(bool enabled) {
    pthread_mutex_lock(&state_lock);
    set_input_gate_locked(enabled);
    pthread_mutex_unlock(&state_lock);
}

int main(void) {
    assert(!pthread_mutex_init(&state_lock, NULL));
    assert(!pthread_cond_init(&hid_flush_wake, NULL));
    hid_session = (IHS_Session *)(uintptr_t)1;
    hid_session_enabled = true;
    gate(false);
    hid_flush_thread_start();
    assert(hid_flush_started);
    await_count(&waits, 1);
    assert(!atomic_load(&flushes));

    /* An unrelated signal cannot bypass a closed gate. */
    pthread_mutex_lock(&state_lock);
    pthread_cond_signal(&hid_flush_wake);
    pthread_mutex_unlock(&state_lock);
    await_count(&waits, 2);
    assert(!atomic_load(&flushes));

    gate(true);
    await_count(&flushes, 2);
    unsigned before = atomic_load(&waits);
    gate(false);
    await_count(&waits, before + 1);
    unsigned stopped = atomic_load(&flushes);
    unsigned slept = atomic_load(&sleeps);
    usleep(24000);
    assert(atomic_load(&flushes) == stopped);
    assert(atomic_load(&sleeps) == slept); /* no periodic polling while idle */

    /* A stopped worker must be joinable even while permission is closed. */
    hid_flush_thread_stop();
    assert(!hid_flush_started && !atomic_load(&hid_flush_running));
    gate(true);
    hid_flush_thread_start();
    await_count(&flushes, stopped + 1);
    hid_flush_thread_stop();
    assert(!hid_flush_started);
    hid_session = NULL;
    assert(!pthread_cond_destroy(&hid_flush_wake));
    assert(!pthread_mutex_destroy(&state_lock));
    puts("PASS HID gate sleep, spurious wake, resume, stop/join and restart");
}
