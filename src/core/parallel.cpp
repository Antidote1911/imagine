#include "parallel.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace img::detail {

namespace {

// Un travail partagé, sur la pile de celui qui l'attend
struct Job {
    const std::function<void()>* work;
    const ColorSettings* colors;
    size_t wanted, running = 0;
    std::condition_variable ended;
};

struct Helpers {
    std::mutex guard;
    std::condition_variable wake;
    std::deque<Job*> jobs; // ceux qui attendent encore de l'aide
    size_t threads = 0, idle = 0;

    void live()
    {
        std::unique_lock lock(guard);
        for (;;) {
            ++idle;
            const bool called = wake.wait_for(lock, std::chrono::seconds(10), [this] { return !jobs.empty(); });
            --idle;
            if (!called) break;
            Job* const job = jobs.front();
            if (--job->wanted == 0) jobs.pop_front();
            ++job->running;
            lock.unlock();
            frozenColors = job->colors;
            (*job->work)();
            frozenColors = nullptr;
            lock.lock();
            if (--job->running == 0) job->ended.notify_one();
        }
        --threads;
    }
};

// Jamais détruit : des fils y dorment encore à la fin du programme
Helpers& helpers()
{
    static Helpers* const all = new Helpers;
    return *all;
}

} // namespace

void shareWork(size_t count, const std::function<void()>& work) noexcept
{
    Helpers& all = helpers();
    Job job{&work, frozenColors, count, 0, {}};
    size_t fresh = 0;
    {
        const std::lock_guard lock(all.guard);
        all.jobs.push_back(&job);
        size_t asked = 0;
        for (const Job* j : all.jobs) asked += j->wanted;
        // Un calcul de fond peut tenir tous les fils : un autre en reçoit de neufs, sans attendre la fin du premier
        static const size_t most = 8 * std::max<size_t>(1, std::thread::hardware_concurrency());
        if (asked > all.idle && all.threads < most) fresh = std::min({count, asked - all.idle, most - all.threads});
        all.threads += fresh;
    }
    for (size_t i = 0; i < fresh; ++i) {
        try {
            std::thread([&all] { all.live(); }).detach();
        } catch (const std::system_error&) { // l'ordinateur n'en donne plus : ceux qui sont là suffisent
            const std::lock_guard lock(all.guard);
            all.threads -= fresh - i;
            break;
        }
    }
    for (size_t i = 0; i < count; ++i) all.wake.notify_one();
    work();
    std::unique_lock lock(all.guard);
    if (job.wanted > 0) {
        std::erase(all.jobs, &job);
        job.wanted = 0;
    }
    job.ended.wait(lock, [&] { return job.running == 0; });
}

} // namespace img::detail
