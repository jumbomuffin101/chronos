#include "chronos/journal/prepared_storage_binding.hpp"

#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <limits>

namespace ps = chronos::journal::posix_storage;
namespace ct = chronos::journal::canonical_transaction;
namespace binding = chronos::journal::prepared_storage_binding;
using Replay = chronos::exchange::RestrictedReplay;

static_assert(!std::is_copy_constructible_v<binding::Binding>);
static_assert(!std::is_move_constructible_v<binding::Binding>);

TEST(PreparedStorageBinding, StagesTypedGatedEvidenceWithoutAuthorizingIt) {
    Replay::AuthorizationIdentity context{};
    context[0] = 1;
    Replay owner(Replay::InMemoryAuthorization{}, context);
    Replay::Operation op{Replay::Kind::Open};
    op.args[0] = 1;
    ASSERT_TRUE(owner.apply(op).committed);
    const auto state = owner.canonical_state();
    const auto evidence = owner.recorded_evidence(0);
    ps::Identity identity{};
    identity.context = context;
    identity.epoch[0] = 2;
    identity.configuration =
        chronos::journal::sha256(std::span(evidence.authorization_request).subspan(24, 40));
    std::copy_n(evidence.authorization_request.end() - 96, 32, identity.initial_state.begin());
    ps::Boundary previous{};
    previous.offset = ps::header_size;
    previous.generation = 1;
    previous.prefix = chronos::journal::sha256(ps::encode_header(identity));
    const binding::Binding first(identity, previous, evidence);
    const auto decoded = ct::decode(first.payload());
    ASSERT_EQ(decoded.status, ct::DecodeStatus::Valid);
    EXPECT_TRUE(decoded.value.gated);
    EXPECT_EQ(first.next_lsn(), 1U);
    EXPECT_EQ(first.candidate_digest(), chronos::journal::sha256(state));
    EXPECT_EQ(first.payload_digest(), chronos::journal::sha256(first.payload()));
    std::ifstream fixture(std::filesystem::path(CHRONOS_TEST_DATA_DIR) / "journal/golden/01.bin",
                          std::ios::binary);
    ASSERT_TRUE(fixture.good());
    const ct::Bytes golden{std::istreambuf_iterator<char>(fixture),
                           std::istreambuf_iterator<char>()};
    EXPECT_TRUE(std::ranges::equal(first.payload(), golden));
    auto fixed_terminal = previous;
    fixed_terminal.prefix.fill(0x33);
    const binding::Binding fixed(identity, fixed_terminal, evidence);
    // Independent Python struct.pack/hashlib vector over golden/01.bin.
    const ps::Digest expected{0x01, 0x87, 0xe5, 0x07, 0xbc, 0x8a, 0xfa, 0x0f, 0x0d, 0x5e, 0x4b,
                              0x92, 0xf7, 0x23, 0xee, 0x40, 0xa9, 0x80, 0x40, 0xb5, 0x31, 0xc3,
                              0xf1, 0xed, 0xfd, 0x3a, 0x5e, 0x52, 0x51, 0x93, 0x21, 0xbd};
    EXPECT_EQ(fixed.binding_digest(), expected);
    auto changed = previous;
    ++changed.offset;
    const binding::Binding other(identity, changed, evidence);
    EXPECT_EQ(first.payload_digest(), other.payload_digest());
    EXPECT_NE(first.binding_digest(), other.binding_digest());
    changed = previous;
    changed.prefix[0] ^= 1;
    const binding::Binding other_prefix(identity, changed, evidence);
    EXPECT_NE(first.binding_digest(), other_prefix.binding_digest());
    auto different_identity = identity;
    different_identity.epoch[0] ^= 1;
    const binding::Binding other_epoch(different_identity, previous, evidence);
    EXPECT_NE(first.binding_digest(), other_epoch.binding_digest());
    for (int field = 0; field < 3; ++field) {
        different_identity = identity;
        if (field == 0)
            different_identity.context[0] ^= 1;
        if (field == 1)
            different_identity.configuration[0] ^= 1;
        if (field == 2)
            different_identity.initial_state[0] ^= 1;
        EXPECT_THROW((binding::Binding(different_identity, previous, evidence)),
                     std::invalid_argument);
    }
    changed = previous;
    changed.lsn = 1;
    EXPECT_THROW((binding::Binding(identity, changed, evidence)), std::invalid_argument);
    changed = previous;
    changed.generation = std::numeric_limits<std::uint64_t>::max();
    EXPECT_THROW((binding::Binding(identity, changed, evidence)), std::invalid_argument);
    changed = previous;
    changed.offset = ps::max_storage_size + 1;
    EXPECT_THROW((binding::Binding(identity, changed, evidence)), std::invalid_argument);
    auto altered = evidence;
    altered.authorization_request.back() ^= 1;
    EXPECT_THROW((binding::Binding(identity, previous, altered)), std::invalid_argument);
    altered = evidence;
    altered.previous_authorization_prefix[0] = 1;
    EXPECT_THROW((binding::Binding(identity, previous, altered)), std::invalid_argument);
    altered = evidence;
    altered.has_authorization_prefix = false;
    EXPECT_THROW((binding::Binding(identity, previous, altered)), std::invalid_argument);
    altered = evidence;
    altered.operation.args[0] ^= 1;
    EXPECT_THROW((binding::Binding(identity, previous, altered)), std::invalid_argument);
    altered = evidence;
    altered.legacy_record.back() ^= 1;
    EXPECT_THROW((binding::Binding(identity, previous, altered)), std::invalid_argument);
    altered = evidence;
    altered.canonical_state.back() ^= 1;
    EXPECT_THROW((binding::Binding(identity, previous, altered)), std::invalid_argument);
    // A fully re-signed fictional candidate is self-consistent, not authentic.
    const auto state_position = 224 + altered.legacy_record.size() + 8;
    std::copy(altered.canonical_state.begin(), altered.canonical_state.end(),
              altered.authorization_request.begin() + static_cast<std::ptrdiff_t>(state_position));
    const auto state_digest = chronos::journal::sha256(altered.canonical_state);
    std::copy(state_digest.begin(), state_digest.end(), altered.authorization_request.end() - 32);
    altered.authorization_prefix = chronos::journal::sha256(altered.authorization_request);
    const binding::Binding resigned(identity, previous, altered);
    EXPECT_NE(first.binding_digest(), resigned.binding_digest());
    EXPECT_EQ(owner.canonical_state(), state);
    EXPECT_EQ(owner.size(), 1U);
}
