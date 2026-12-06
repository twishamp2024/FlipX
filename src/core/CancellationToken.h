#pragma once

#include <atomic>
#include <memory>

namespace flipx {

// Cheap, copyable, thread-safe cancellation flag. A default-constructed token
// can never be cancelled. Copies share state with the source that created them.
class CancellationToken {
public:
    CancellationToken() = default;

    bool isCancelled() const noexcept
    {
        return m_flag && m_flag->load(std::memory_order_acquire);
    }

private:
    friend class CancellationSource;
    explicit CancellationToken(std::shared_ptr<std::atomic_bool> flag) : m_flag(std::move(flag)) {}
    std::shared_ptr<std::atomic_bool> m_flag;
};

class CancellationSource {
public:
    CancellationSource() : m_flag(std::make_shared<std::atomic_bool>(false)) {}

    CancellationToken token() const { return CancellationToken(m_flag); }
    void cancel() noexcept { m_flag->store(true, std::memory_order_release); }
    bool isCancelled() const noexcept { return m_flag->load(std::memory_order_acquire); }

private:
    std::shared_ptr<std::atomic_bool> m_flag;
};

} // namespace flipx
