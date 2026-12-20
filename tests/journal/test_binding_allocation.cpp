#include "chronos/exchange/prepared_handoff.hpp"
#include "chronos/journal/canonical_transaction.hpp"
#include "chronos/journal/inspection.hpp"
#include "chronos/journal/prepared_storage_binding.hpp"
#include "chronos/journal/semantic_replay.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <new>
#include <unistd.h>

namespace {
thread_local int fail_after = -1;
thread_local chronos::exchange::RestrictedReplay::Operation *caller_input = nullptr;
thread_local void (*cleanup_hook)() noexcept = nullptr;
thread_local chronos::exchange::PreparedHandoff *cleanup_owner = nullptr;
thread_local bool cleanup_rejected = false;
} // namespace

TEST(PreparedHandoffAllocation, EveryPreparationFailureLeavesOwnerUnchanged) {
    using Handoff = chronos::exchange::PreparedHandoff;
    using Replay = chronos::exchange::RestrictedReplay;
    Handoff::Identity recorder{}, epoch{};
    recorder[0] = 1;
    epoch[0] = 2;
    Replay::Operation operation{Replay::Kind::Open};
    operation.args[0] = 1;
    int failures = 0;
    bool completed = false;
    for (int i = 0; i < 1024 && !completed; ++i) {
        Handoff owner(recorder, epoch);
        const auto before = owner.canonical_state();
        const auto terminal = owner.simulated_boundary();
        fail_after = i;
        try {
            const auto result = owner.apply(operation);
            fail_after = -1;
            EXPECT_TRUE(result.committed);
            completed = true;
        } catch (const std::bad_alloc &) {
            fail_after = -1;
            ++failures;
            EXPECT_EQ(owner.size(), 0U);
            EXPECT_EQ(owner.canonical_state(), before);
            EXPECT_EQ(owner.simulated_boundary().prefix, terminal.prefix);
            EXPECT_EQ(owner.state(), Replay::AuthorizationState::Idle);
        }
    }
    fail_after = -1;
    EXPECT_TRUE(completed);
    EXPECT_GT(failures, 0);
}

TEST(PreparedHandoffAllocation, PublicationPerformsNoAllocationAfterDecisionBoundary) {
    using Handoff = chronos::exchange::PreparedHandoff;
    using Replay = chronos::exchange::RestrictedReplay;
    Handoff::Identity recorder{}, epoch{};
    recorder[0] = 1;
    epoch[0] = 2;
    Handoff owner(recorder, epoch);
    Replay::Operation operation{Replay::Kind::Open};
    operation.args[0] = 1;
    owner.hook_for_test([](void *, std::span<const std::uint8_t>) { fail_after = 0; }, nullptr);
    try {
        const auto result = owner.apply(operation);
        const auto remaining = fail_after;
        fail_after = -1;
        EXPECT_TRUE(result.committed);
        EXPECT_EQ(remaining, 0);
        EXPECT_EQ(owner.size(), 1U);
    } catch (...) {
        fail_after = -1;
        throw;
    }
}
void *operator new(std::size_t n) {
    if (caller_input) {
        caller_input->args[0] = 2;
        caller_input = nullptr;
    }
    if (fail_after == 0) {
        fail_after = -1;
        throw std::bad_alloc{};
    }
    if (fail_after > 0)
        --fail_after;
    if (void *p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc{};
}
void operator delete(void *p) noexcept {
    if (cleanup_hook) {
        const auto hook = cleanup_hook;
        cleanup_hook = nullptr;
        hook();
    }
    std::free(p);
}
void operator delete(void *p, std::size_t) noexcept { ::operator delete(p); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept {
    try {
        return ::operator new(n);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void *p, const std::nothrow_t &) noexcept { ::operator delete(p); }

namespace ct = chronos::journal::canonical_transaction;
namespace ps = chronos::journal::posix_storage;
using Replay = chronos::exchange::RestrictedReplay;

TEST(PreparedHandoffAllocation, SnapshotsCallerBeforeClone) {
    using Handoff = chronos::exchange::PreparedHandoff;
    Handoff::Identity context{}, epoch{};
    context[0] = 1;
    epoch[0] = 2;
    Replay reference;
    Replay::Operation original{Replay::Kind::Open};
    original.args[0] = 1;
    ASSERT_TRUE(reference.apply(original).committed);
    const auto check = [&](auto &owner) {
        auto input = original;
        caller_input = &input;
        const auto result = owner.apply(input);
        caller_input = nullptr;
        ASSERT_TRUE(result.committed);
        EXPECT_EQ(input.args[0], 2U);
        EXPECT_EQ(owner.recorded_evidence(0).operation.args, original.args);
        EXPECT_TRUE(owner.canonical_state() == reference.canonical_state());
    };
    Replay direct;
    Replay gated(Replay::InMemoryAuthorization{}, context);
    Handoff prepared(context, epoch);
    check(direct);
    check(gated);
    check(prepared);
}

TEST(PreparedHandoffAllocation, WriterRejectsAppendDuringPlanCleanup) {
    char path[] = "/tmp/chronos-plan-cleanup-XXXXXX";
    ASSERT_NE(::mkdtemp(path), nullptr);
    struct Cleanup {
        const char *path;
        ~Cleanup() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cleanup{path};
    ps::Identity identity{};
    identity.context[0] = 1;
    identity.epoch[0] = 2;
    identity.configuration[0] = 3;
    identity.initial_state[0] = 4;
    ps::Writer writer(path, identity);
    struct Probe {
        ps::Writer &writer;
        ps::Digest bytes{1};
        bool rejected = false;
        static void run() noexcept {
            auto &self = *active();
            if (self.writer.state() != ps::State::TerminalPublished) {
                cleanup_hook = run;
                return;
            }
            try {
                (void)self.writer.append(self.bytes, self.bytes, self.bytes, false);
            } catch (const std::logic_error &) {
                self.rejected = true;
            } catch (...) {
            }
        }
        static Probe *&active() {
            static thread_local Probe *probe = nullptr;
            return probe;
        }
    } probe{writer};
    Probe::active() = &probe;
    cleanup_hook = Probe::run;
    const auto terminal = writer.append(probe.bytes, probe.bytes, probe.bytes, false);
    cleanup_hook = nullptr;
    Probe::active() = nullptr;
    EXPECT_TRUE(probe.rejected);
    EXPECT_EQ(writer.boundary().lsn, terminal.lsn);
}

TEST(PreparedHandoffAllocation, ReentrantCleanupCannotMutateTheOwner) {
    using Handoff = chronos::exchange::PreparedHandoff;
    Handoff::Identity recorder{}, epoch{};
    recorder[0] = 1;
    epoch[0] = 2;
    Handoff owner(recorder, epoch);
    Replay::Operation operation{Replay::Kind::Open};
    operation.args[0] = 1;
    const auto initial = owner.canonical_state();
    cleanup_owner = &owner;
    cleanup_rejected = false;
    owner.stage_failure_hook_for_test(
        [](void *) {
            cleanup_hook = []() noexcept {
                try {
                    Replay::Operation nested{Replay::Kind::Open};
                    nested.args[0] = 2;
                    (void)cleanup_owner->apply(nested);
                } catch (const std::logic_error &) {
                    cleanup_rejected = true;
                } catch (...) {
                }
            };
        },
        nullptr);
    owner.fail_stage_for_test(Handoff::PreparationStage::Legacy);
    EXPECT_THROW((void)owner.apply(operation), std::bad_alloc);
    cleanup_hook = nullptr;
    cleanup_owner = nullptr;
    EXPECT_TRUE(cleanup_rejected);
    EXPECT_EQ(owner.canonical_state(), initial);
    EXPECT_EQ(owner.size(), 0U);
    EXPECT_EQ(owner.state(), Replay::AuthorizationState::Idle);
}

TEST(PreparedHandoffAllocation, CleanupCannotReenterAfterRefusalOrPublication) {
    using Handoff = chronos::exchange::PreparedHandoff;
    for (const auto fault : {Handoff::Fault::Refuse, Handoff::Fault::None}) {
        SCOPED_TRACE(static_cast<int>(fault));
        Handoff::Identity recorder{}, epoch{};
        recorder[0] = 1;
        epoch[0] = 2;
        Handoff owner(recorder, epoch);
        Replay::Operation operation{Replay::Kind::Open};
        operation.args[0] = 1;
        const auto initial = owner.canonical_state();
        const auto terminal = owner.simulated_boundary();
        cleanup_owner = &owner;
        cleanup_rejected = false;
        owner.fault_for_test(fault);
        owner.hook_for_test(
            [](void *, std::span<const std::uint8_t>) {
                cleanup_hook = []() noexcept {
                    try {
                        Replay::Operation nested{Replay::Kind::Open};
                        nested.args[0] = 2;
                        (void)cleanup_owner->apply(nested);
                    } catch (const std::logic_error &) {
                        cleanup_rejected = true;
                    } catch (...) {
                    }
                };
            },
            nullptr);
        const auto result = owner.apply(operation);
        cleanup_hook = nullptr;
        cleanup_owner = nullptr;
        EXPECT_TRUE(cleanup_rejected);
        EXPECT_EQ(result.committed, fault == Handoff::Fault::None);
        EXPECT_EQ(owner.size(), fault == Handoff::Fault::None ? 1U : 0U);
        if (fault == Handoff::Fault::Refuse) {
            EXPECT_EQ(owner.canonical_state(), initial);
            EXPECT_EQ(owner.simulated_boundary().lsn, terminal.lsn);
            EXPECT_EQ(owner.simulated_boundary().offset, terminal.offset);
            EXPECT_EQ(owner.simulated_boundary().prefix, terminal.prefix);
        } else {
            EXPECT_EQ(owner.simulated_boundary().lsn, terminal.lsn + 1);
        }
    }
}

TEST(PreparedHandoffAllocation, PosixPreparationFailuresLeaveGenesisUnchanged) {
    using Handoff = chronos::exchange::PreparedHandoff;
    char path[] = "/tmp/chronos-posix-alloc-XXXXXX";
    ASSERT_NE(::mkdtemp(path), nullptr);
    struct Cleanup {
        const char *path;
        ~Cleanup() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cleanup{path};
    Handoff::Identity recorder{}, epoch{};
    recorder[0] = 1;
    epoch[0] = 2;
    Handoff owner(Handoff::FreshPosix{}, recorder, epoch, path);
    const auto state = owner.canonical_state();
    const auto boundary = owner.terminal_boundary();
    const auto read = [](const std::filesystem::path &p) {
        std::ifstream file(p, std::ios::binary);
        return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),
                                         std::istreambuf_iterator<char>());
    };
    const auto journal = std::filesystem::path(path) / "chronos-stor01.journal";
    const auto manifest = std::filesystem::path(path) / "chronos-stor01.manifest";
    const auto before_journal = read(journal);
    const auto before_manifest = read(manifest);
    bool reached_confirmation = false;
    static thread_local bool confirmed = false;
    owner.confirmed_hook_for_test([]() noexcept {
        confirmed = true;
        fail_after = 0;
    });
    Replay::Operation operation{Replay::Kind::Open};
    operation.args[0] = 1;
    int failures = 0;
    bool complete = false;
    for (int i = 0; i < 1024 && !complete; ++i) {
        bool committed = false;
        fail_after = i;
        try {
            committed = owner.apply(operation).committed;
        } catch (const std::bad_alloc &) {
        }
        const int remaining = fail_after;
        fail_after = -1;
        if (committed) {
            reached_confirmation = confirmed;
            EXPECT_EQ(remaining, 0);
            complete = true;
        } else {
            ++failures;
            EXPECT_EQ(owner.size(), 0U);
            EXPECT_EQ(owner.canonical_state(), state);
            EXPECT_EQ(owner.terminal_boundary().prefix, boundary.prefix);
            EXPECT_EQ(read(journal), before_journal);
            EXPECT_EQ(read(manifest), before_manifest);
            EXPECT_NE(owner.state(), Replay::AuthorizationState::FailedStop);
        }
    }
    fail_after = -1;
    EXPECT_TRUE(complete);
    EXPECT_TRUE(reached_confirmation);
    EXPECT_GT(failures, 0);
}

TEST(BindingAllocation, EncodeAndFileExtractionFailuresNeverPublishPartialState) {
    char path[] = "/tmp/chronos-binding-alloc-XXXXXX";
    ASSERT_NE(::mkdtemp(path), nullptr);
    struct Cleanup {
        const char *path;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    } cleanup{path};
    Replay::AuthorizationIdentity context{};
    context[0] = 1;
    Replay owner(Replay::InMemoryAuthorization{}, context);
    Replay::Operation op{Replay::Kind::Open};
    op.args[0] = 1;
    ASSERT_TRUE(owner.apply(op).committed);
    op.args[0] = 2;
    ASSERT_TRUE(owner.apply(op).committed);
    op.args[0] = 3;
    ASSERT_TRUE(owner.apply(op).committed);
    const auto state = owner.canonical_state();
    const auto evidence = owner.recorded_evidence(0);
    const auto records = owner.records();
    ps::Identity id{};
    id.context = context;
    id.epoch[0] = 2;
    id.configuration =
        chronos::journal::sha256(std::span(evidence.authorization_request).subspan(24, 40));
    std::copy_n(evidence.authorization_request.end() - 96, 32, id.initial_state.begin());
    bool completed = false;
    int failures = 0;
    for (int i = 0; i < 128 && !completed; ++i) {
        fail_after = i;
        try {
            const auto bytes = ct::encode(id, evidence);
            fail_after = -1;
            EXPECT_FALSE(bytes.empty());
            completed = true;
        } catch (const std::bad_alloc &) {
            fail_after = -1;
            ++failures;
            EXPECT_EQ(owner.size(), 3U);
            EXPECT_EQ(owner.canonical_state(), state);
            EXPECT_EQ(owner.records(), records);
            EXPECT_EQ(owner.recorded_evidence(0).authorization_prefix,
                      evidence.authorization_prefix);
        }
    }
    ASSERT_TRUE(completed);
    EXPECT_GT(failures, 0);
    const auto bytes = ct::encode(id, evidence);
    ps::Boundary terminal{};
    {
        ps::Writer writer(path, id);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto item = owner.recorded_evidence(i);
            const auto payload = ct::encode(id, item);
            terminal = writer.append(payload, chronos::journal::sha256(payload),
                                     chronos::journal::sha256(item.canonical_state), false);
        }
    }
    const auto last = owner.recorded_evidence(2);
    const ct::Expected expected{id,
                                terminal,
                                1,
                                3,
                                true,
                                evidence.previous_authorization_prefix,
                                last.authorization_prefix};
    const auto read = [](const std::filesystem::path &p) {
        std::ifstream file(p, std::ios::binary);
        return ct::Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    };
    const auto before_journal = read(std::filesystem::path(path) / "chronos-stor01.journal");
    const auto before_manifest = read(std::filesystem::path(path) / "chronos-stor01.manifest");
    static_assert(noexcept(ct::decode(std::span<const std::uint8_t>{})));
    static_assert(noexcept(chronos::journal::sha256(std::span<const std::uint8_t>{})));
    fail_after = 0;
    const auto decoded = ct::decode(bytes);
    const int remaining = fail_after;
    fail_after = -1;
    EXPECT_EQ(decoded.status, ct::DecodeStatus::Valid);
    EXPECT_EQ(remaining, 0); // decode and hashing allocate nothing
    completed = false;
    failures = 0;
    for (int i = 0; i < 256 && !completed; ++i) {
        fail_after = i;
        try {
            const auto result = ct::verify_committed(before_journal, before_manifest, expected);
            fail_after = -1;
            EXPECT_TRUE(result.valid);
            EXPECT_EQ(result.transactions.size(), 3U);
            completed = true;
        } catch (const std::bad_alloc &) {
            fail_after = -1;
            ++failures;
            EXPECT_EQ(owner.canonical_state(), state);
            EXPECT_EQ(owner.records(), records);
            EXPECT_EQ(owner.recorded_evidence(0).authorization_prefix,
                      evidence.authorization_prefix);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.manifest"),
                      before_manifest);
        }
    }
    fail_after = -1;
    ASSERT_TRUE(completed);
    EXPECT_GT(failures, 0);
    completed = false;
    failures = 0;
    for (int i = 0; i < 256 && !completed; ++i) {
        fail_after = i;
        try {
            const auto result = ct::verify_files(path, expected);
            fail_after = -1;
            EXPECT_EQ(result.status, ct::FileStatus::Verified);
            EXPECT_EQ(result.transactions().size(), 3U);
            completed = true;
        } catch (const std::bad_alloc &) {
            fail_after = -1;
            ++failures;
            EXPECT_EQ(owner.size(), 3U);
            EXPECT_EQ(owner.canonical_state(), state);
            EXPECT_EQ(owner.records(), records);
            EXPECT_EQ(owner.recorded_evidence(0).authorization_prefix,
                      evidence.authorization_prefix);
            EXPECT_EQ(ps::reopen_read_only(path).boundary.prefix, terminal.prefix);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.journal"), before_journal);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.manifest"),
                      before_manifest);
        }
    }
    fail_after = -1;
    EXPECT_TRUE(completed);
    EXPECT_GT(failures, 0);
    completed = false;
    failures = 0;
    const std::filesystem::path semantic_path(path);
    for (int i = 0; i < 2048 && !completed; ++i) {
        fail_after = i;
        const auto result = chronos::journal::semantic_replay::verify(semantic_path, expected);
        fail_after = -1;
        if (result.status == chronos::journal::semantic_replay::Status::Verified) {
            completed = true;
        } else {
            ++failures;
            EXPECT_EQ(result.status, chronos::journal::semantic_replay::Status::ResourceFailure);
            EXPECT_EQ(result.operations, 0U);
            EXPECT_EQ(result.terminal.lsn, 0U);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.journal"), before_journal);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.manifest"),
                      before_manifest);
        }
    }
    EXPECT_TRUE(completed);
    EXPECT_GT(failures, 0);
    ps::Boundary previous{};
    previous.offset = ps::header_size;
    previous.generation = 1;
    previous.prefix = chronos::journal::sha256(ps::encode_header(id));
    completed = false;
    failures = 0;
    for (int i = 0; i < 128 && !completed; ++i) {
        fail_after = i;
        try {
            const chronos::journal::prepared_storage_binding::Binding staged(id, previous,
                                                                             evidence);
            fail_after = -1;
            EXPECT_EQ(staged.next_lsn(), 1U);
            completed = true;
        } catch (const std::bad_alloc &) {
            fail_after = -1;
            ++failures;
            EXPECT_EQ(owner.canonical_state(), state);
            EXPECT_EQ(owner.records(), records);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.journal"), before_journal);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.manifest"),
                      before_manifest);
        }
    }
    fail_after = -1;
    EXPECT_TRUE(completed);
    EXPECT_GT(failures, 0);
}
