#include "command_queue.hpp"
#include "protocol/multipliers.hpp"
#include "protocol/engine_commands.hpp"

namespace pmw3_trainer::runtime {

namespace {
class ExclusiveLock {
public:
    explicit ExclusiveLock(SRWLOCK& lock,bool nonblocking) : lock_(lock) {
        if (nonblocking) owned_ = TryAcquireSRWLockExclusive(&lock_) != FALSE;
        else { AcquireSRWLockExclusive(&lock_); owned_ = true; }
    }
    ~ExclusiveLock() { if (owned_) ReleaseSRWLockExclusive(&lock_); }
    bool Owned() const { return owned_; }
private:
    SRWLOCK& lock_;
    bool owned_ = false;
};

protocol::CommandOutcome ValidateShape(const QueuedCommand& command) {
    if (!protocol::FindFeature(command.feature)) return protocol::CommandOutcome::Unsupported;
    const auto* action = protocol::FindAction(command.feature,command.action);
    return action && protocol::ValidPayload(*action,command.payload.data())
        ? protocol::CommandOutcome::Accepted : protocol::CommandOutcome::Invalid;
}
}  // namespace

CommandStage StageFor(const QueuedCommand& command) {
    const auto* action = protocol::FindAction(command.feature,command.action);
    return action ? action->stage : CommandStage::AfterUpdate;
}

bool CommandQueue::Seen(std::uint32_t sequence) const {
    if (sequence == 0) return true;
    for (const auto& entry : entries_) {
        if (entry.sequence == sequence) return true;
    }
    for (const auto recent : recent_) {
        if (recent.sequence == sequence) return true;
    }
    return false;
}

protocol::CommandOutcome CommandQueue::Submit(const QueuedCommand& command, std::uint64_t session_id,
                                               std::uint64_t world_epoch, std::uint64_t now,bool nonblocking) {
    ExclusiveLock guard(lock_,nonblocking);
    if (!guard.Owned()) return protocol::CommandOutcome::Busy;
    protocol::CommandOutcome outcome = protocol::CommandOutcome::Accepted;
    const protocol::CommandOutcome shape = ValidateShape(command);
    if (command.sequence == 0 || command.expected_session_id == 0 || command.reserved != 0) {
        outcome = protocol::CommandOutcome::Invalid;
    } else if (Seen(command.sequence)) {
        outcome = protocol::CommandOutcome::Duplicate;
    } else if (command.expected_session_id != session_id) {
        outcome = protocol::CommandOutcome::StaleSession;
    } else if (command.expected_world_epoch != world_epoch) {
        outcome = protocol::CommandOutcome::StaleWorld;
    } else if (command.expires_at_tick <= now) {
        outcome = protocol::CommandOutcome::Expired;
    } else if (shape != protocol::CommandOutcome::Accepted) {
        outcome = shape;
    } else if (size_ == kCapacity) {
        outcome = protocol::CommandOutcome::Busy;
    }
    if (outcome != protocol::CommandOutcome::Accepted) {
        ++counters_.rejected;
        counters_.last_sequence = command.sequence;
        counters_.last_outcome = outcome;
        return outcome;
    }
    entries_[(head_ + size_) % kCapacity] = command;
    ++size_;
    ++counters_.accepted;
    counters_.depth = static_cast<std::uint32_t>(size_);
    counters_.last_sequence = command.sequence;
    counters_.last_outcome = outcome;
    return outcome;
}

bool CommandQueue::TryPop(QueuedCommand& command, CommandStage stage) {
    if (!TryAcquireSRWLockExclusive(&lock_)) return false;
    struct Unlock { SRWLOCK& lock; ~Unlock() { ReleaseSRWLockExclusive(&lock); } } guard{lock_};
    // Preserve admission order across stages: an unlock/reset may not overtake
    // an earlier enable, and an enable may not overtake an earlier reset.
    if (size_ == 0) return false;
    // An expired head can be retired at any boundary, even when Player Update
    // is not running in menus. A live request never crosses its native stage.
    if (StageFor(entries_[head_]) != stage && entries_[head_].expires_at_tick > GetTickCount64()) return false;
    std::size_t receipt_index = recent_next_;
    std::size_t attempts = 0;
    while (recent_[receipt_index].state == protocol::CommandReceiptState::Pending && attempts < recent_.size()) {
        receipt_index = (receipt_index + 1) % recent_.size();
        ++attempts;
    }
    if (attempts == recent_.size()) return false;
    command = entries_[head_];
    entries_[head_] = {};
    head_ = (head_ + 1) % kCapacity;
    --size_;
    recent_[receipt_index] = {command.sequence, protocol::CommandReceiptState::Pending, protocol::CommandOutcome::Accepted};
    recent_next_ = (receipt_index + 1) % recent_.size();
    counters_.depth = static_cast<std::uint32_t>(size_);
    return true;
}

bool CommandQueue::TryComplete(const QueuedCommand& command, protocol::CommandOutcome outcome) {
    if (!TryAcquireSRWLockExclusive(&lock_)) return false;
    struct Unlock { SRWLOCK& lock; ~Unlock() { ReleaseSRWLockExclusive(&lock); } } guard{lock_};
    for (auto& receipt : recent_) {
        if (receipt.sequence == command.sequence && receipt.state == protocol::CommandReceiptState::Pending) {
            receipt.state = protocol::CommandReceiptState::Complete;
            receipt.outcome = outcome;
            ++counters_.processed;
            counters_.last_sequence = command.sequence;
            counters_.last_outcome = outcome;
            return true;
        }
    }
    // Never double-complete or fabricate a receipt for an unpopped command.
    return false;
}

bool CommandQueue::TrySnapshot(CommandQueueSnapshot& snapshot) const {
    if (!TryAcquireSRWLockShared(&lock_)) return false;
    struct Unlock { SRWLOCK& lock; ~Unlock() { ReleaseSRWLockShared(&lock); } } guard{lock_};
    snapshot = counters_;
    return true;
}

CommandReceipt CommandQueue::Result(std::uint32_t sequence) const {
    if (!TryAcquireSRWLockShared(&lock_)) {
        return {sequence, protocol::CommandReceiptState::Contended, protocol::CommandOutcome::None};
    }
    struct Unlock { SRWLOCK& lock; ~Unlock() { ReleaseSRWLockShared(&lock); } } guard{lock_};
    if (sequence != 0) {
        for (const auto& result : recent_) {
            if (result.sequence == sequence) return result;
        }
        for (const auto& entry : entries_) {
            if (entry.sequence == sequence) {
                return {sequence, protocol::CommandReceiptState::Pending, protocol::CommandOutcome::Accepted};
            }
        }
    }
    return {sequence, protocol::CommandReceiptState::Unknown, protocol::CommandOutcome::None};
}

#ifdef PMW3_TRAINER_TEST_SEAMS
void CommandQueue::BeginSyntheticWriteForTest() { AcquireSRWLockExclusive(&lock_); }
void CommandQueue::EndSyntheticWriteForTest() { ReleaseSRWLockExclusive(&lock_); }
#endif

}  // namespace pmw3_trainer::runtime
