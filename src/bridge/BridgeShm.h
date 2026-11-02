#pragma once
// Shared memory + named semaphores between Max Studio and one Max Bridge process (POSIX: macOS and Linux).
#include "BridgeProtocol.h"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <semaphore.h>
#include <cerrno>

namespace MaxBridge
{
    class SharedChannel
    {
    public:
        ~SharedChannel() { close(); }

        // host: creates the memory and the semaphores under a fresh name; slave: opens them by name
        bool create (juce::String& error)
        {
            close();
            // short names: macOS allows 31 characters for a semaphore name
            name = "/msb" + juce::String::toHexString ((juce::int64) juce::Random::getSystemRandom().nextInt64()).substring (0, 10);
            owner = true;
            auto fd = ::shm_open (name.toRawUTF8(), O_CREAT | O_EXCL | O_RDWR, 0600);
            if (fd < 0) { error = "shm_open failed (" + juce::String (errno) + ")"; return false; }
            if (::ftruncate (fd, (off_t) sizeof (SharedBlock)) != 0) { ::close (fd); error = "ftruncate failed (" + juce::String (errno) + ")"; return false; }
            auto* p = ::mmap (nullptr, sizeof (SharedBlock), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            ::close (fd);
            if (p == MAP_FAILED) { error = "mmap failed (" + juce::String (errno) + ")"; return false; }
            block = new (p) SharedBlock();                      // placement: the atomics start at zero
            work = ::sem_open ((name + "w").toRawUTF8(), O_CREAT | O_EXCL, 0600, 0);
            done = ::sem_open ((name + "d").toRawUTF8(), O_CREAT | O_EXCL, 0600, 0);
            if (work == SEM_FAILED || done == SEM_FAILED) { error = "sem_open failed (" + juce::String (errno) + ")"; close(); return false; }
            return true;
        }

        bool open (const juce::String& existing, juce::String& error)
        {
            close();
            name = existing;
            owner = false;
            auto fd = ::shm_open (name.toRawUTF8(), O_RDWR, 0600);
            if (fd < 0) { error = "shm_open (slave) failed (" + juce::String (errno) + ")"; return false; }
            auto* p = ::mmap (nullptr, sizeof (SharedBlock), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            ::close (fd);
            if (p == MAP_FAILED) { error = "mmap (slave) failed (" + juce::String (errno) + ")"; return false; }
            block = static_cast<SharedBlock*> (p);
            if (block->magic != shmMagic || block->version != protocolVersion) { error = "shared memory version mismatch"; close(); return false; }
            work = ::sem_open ((name + "w").toRawUTF8(), 0);
            done = ::sem_open ((name + "d").toRawUTF8(), 0);
            if (work == SEM_FAILED || done == SEM_FAILED) { error = "sem_open (slave) failed (" + juce::String (errno) + ")"; close(); return false; }
            return true;
        }

        void close()
        {
            if (work != SEM_FAILED && work != nullptr) ::sem_close (work);
            if (done != SEM_FAILED && done != nullptr) ::sem_close (done);
            work = done = SEM_FAILED;
            if (block != nullptr) { ::munmap (block, sizeof (SharedBlock)); block = nullptr; }
            if (owner && name.isNotEmpty())
            {
                ::shm_unlink (name.toRawUTF8());
                ::sem_unlink ((name + "w").toRawUTF8());
                ::sem_unlink ((name + "d").toRawUTF8());
            }
            name.clear();
            owner = false;
        }

        SharedBlock* get() const noexcept { return block; }
        const juce::String& getName() const noexcept { return name; }

        // the signals: post is a bounded system call (fine on the audio thread); waits are for the slave
        // and for offline rendering only
        void postWork() noexcept { if (work != SEM_FAILED) ::sem_post (work); }
        void postDone() noexcept { if (done != SEM_FAILED) ::sem_post (done); }
        void waitWork() noexcept { if (work != SEM_FAILED) while (::sem_wait (work) != 0 && errno == EINTR) {} }
        // macOS has no sem_timedwait: poll with short sleeps (only used off the real-time path)
        bool waitDone (int timeoutMs) noexcept
        {
            auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            for (;;)
            {
                if (done != SEM_FAILED && ::sem_trywait (done) == 0) return true;
                if (juce::Time::getMillisecondCounterHiRes() > end) return false;
                juce::Thread::sleep (0);
                std::this_thread::yield();
            }
        }
        void drainDone() noexcept { if (done != SEM_FAILED) while (::sem_trywait (done) == 0) {} }

    private:
        juce::String name;
        bool owner = false;
        SharedBlock* block = nullptr;
        sem_t* work = SEM_FAILED;
        sem_t* done = SEM_FAILED;
    };
}
