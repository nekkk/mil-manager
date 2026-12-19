#include "app/threads.hpp"

#include <memory>
#include <string>

#include "app/diag.hpp"

namespace hub {

BigThread::BigThread(std::function<void()> body, std::size_t stackBytes) : body_(std::move(body)) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stackBytes);
    started_ = pthread_create(&thread_, &attr, &BigThread::Entry, this) == 0;
    pthread_attr_destroy(&attr);
    if (!started_) {
        diag::Step("thread: não foi possível criar (pilha de " + std::to_string(stackBytes / 1024) + " KB)");
    }
}

BigThread::~BigThread() {
    if (started_) {
        pthread_join(thread_, nullptr);
    }
}

void* BigThread::Entry(void* self) {
    static_cast<BigThread*>(self)->body_();
    return nullptr;
}

namespace {

class HeavyQueue {
public:
    static HeavyQueue& instance() {
        static HeavyQueue queue;
        return queue;
    }

    void push(std::function<void()> task) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            tasks_.push_back(std::move(task));
        }
        wake_.notify_one();
    }

    ~HeavyQueue() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            tasks_.clear();
        }
        wake_.notify_all();
        thread_.reset();  // join
    }

private:
    HeavyQueue() { thread_ = std::make_unique<BigThread>([this]() { run(); }, 1024 * 1024); }

    void run() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this]() { return stopping_ || !tasks_.empty(); });
                if (stopping_) {
                    return;
                }
                task = std::move(tasks_.front());
                tasks_.pop_front();
            }
            task();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> tasks_;
    bool stopping_ = false;
    std::unique_ptr<BigThread> thread_;
};

}  // namespace

void RunHeavy(std::function<void()> task) { HeavyQueue::instance().push(std::move(task)); }

}  // namespace hub
