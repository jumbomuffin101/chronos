#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"

#include <algorithm>
#include <stdexcept>

namespace chronos::journal::posix_storage {
namespace {
constexpr std::array<std::uint8_t, 8> magic{'C', 'H', 'S', 'T', 'O', 'R', '0', '1'};
constexpr std::array<std::uint8_t, 8> manifest_magic{'C', 'H', 'S', 'M', 'A', 'N', '0', '1'};
template <typename B>
void put(B &out, std::size_t offset, std::uint64_t value, std::size_t size) noexcept {
    for (std::size_t i = 0; i < size; ++i)
        out[offset + i] = static_cast<std::uint8_t>(value >> (8 * (size - i - 1)));
}
std::uint64_t get(std::span<const std::uint8_t> in, std::size_t offset, std::size_t size) noexcept {
    std::uint64_t result = 0;
    for (std::size_t i = 0; i < size; ++i)
        result = (result << 8) | in[offset + i];
    return result;
}
template <typename A> bool nonzero(const A &value) noexcept {
    return std::any_of(value.begin(), value.end(), [](auto byte) { return byte != 0; });
}
bool valid(const Identity &id) noexcept {
    return nonzero(id.context) && nonzero(id.epoch) && nonzero(id.configuration) &&
           nonzero(id.initial_state);
}
bool valid_boundary(const Boundary &boundary) noexcept {
    return boundary.lsn <= 128 && boundary.offset >= header_size &&
           boundary.offset <= max_storage_size && boundary.generation == boundary.lsn + 1 &&
           (boundary.lsn != 0 || boundary.offset == header_size) &&
           (boundary.lsn == 0 || boundary.offset > header_size) && nonzero(boundary.prefix);
}
} // namespace

EncodedHeader encode_header(const Identity &identity) {
    if (!valid(identity))
        throw std::invalid_argument("zero experimental journal identity");
    EncodedHeader result{};
    std::copy(magic.begin(), magic.end(), result.begin());
    put(result, 8, 1, 4);
    put(result, 12, header_size, 4);
    std::copy(identity.context.begin(), identity.context.end(), result.begin() + 16);
    std::copy(identity.epoch.begin(), identity.epoch.end(), result.begin() + 32);
    std::copy(identity.configuration.begin(), identity.configuration.end(), result.begin() + 48);
    std::copy(identity.initial_state.begin(), identity.initial_state.end(), result.begin() + 80);
    put(result, 112, 1, 8); // isolated private allocator
    put(result, 120, 1, 8); // first operation LSN
    put(result, 128, crc32c(std::span<const std::uint8_t>(result).first(128)), 4);
    return result;
}

std::optional<Identity> decode_header(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() != header_size || !std::equal(magic.begin(), magic.end(), bytes.begin()) ||
        get(bytes, 8, 4) != 1 || get(bytes, 12, 4) != header_size || get(bytes, 112, 8) != 1 ||
        get(bytes, 120, 8) != 1 || get(bytes, 128, 4) != crc32c(bytes.first(128)))
        return std::nullopt;
    Identity result{};
    std::copy_n(bytes.begin() + 16, 16, result.context.begin());
    std::copy_n(bytes.begin() + 32, 16, result.epoch.begin());
    std::copy_n(bytes.begin() + 48, 32, result.configuration.begin());
    std::copy_n(bytes.begin() + 80, 32, result.initial_state.begin());
    if (!valid(result))
        return std::nullopt;
    return result;
}

std::vector<std::uint8_t> encode_record(const Record &record) {
    const auto kind = static_cast<std::uint8_t>(record.kind);
    if (kind < 1 || kind > 3 || record.lsn == 0 || record.lsn > 128 ||
        record.payload.size() > max_record_size - record_overhead)
        throw std::invalid_argument("invalid experimental storage record");
    std::vector<std::uint8_t> result(record_overhead + record.payload.size(), 0);
    put(result, 0, result.size(), 4);
    put(result, 4, 1, 2);
    result[6] = kind;
    put(result, 8, record.lsn, 8);
    put(result, 16, record.payload.size(), 4);
    std::copy(record.payload.begin(), record.payload.end(), result.begin() + 24);
    put(result, result.size() - 4,
        crc32c(std::span<const std::uint8_t>(result).first(result.size() - 4)), 4);
    return result;
}

std::optional<Record> decode_record(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < record_overhead || bytes.size() > max_record_size ||
        get(bytes, 0, 4) != bytes.size() || get(bytes, 4, 2) != 1 || bytes[6] < 1 || bytes[6] > 3 ||
        bytes[7] != 0 || get(bytes, 8, 8) == 0 || get(bytes, 8, 8) > 128 ||
        get(bytes, 16, 4) != bytes.size() - record_overhead || get(bytes, 20, 4) != 0 ||
        get(bytes, bytes.size() - 4, 4) != crc32c(bytes.first(bytes.size() - 4)))
        return std::nullopt;
    return Record{static_cast<RecordKind>(bytes[6]), get(bytes, 8, 8),
                  std::vector<std::uint8_t>(bytes.begin() + 24, bytes.end() - 4)};
}

EncodedManifest encode_manifest(const Manifest &manifest) {
    if (!valid(manifest.identity) || !valid_boundary(manifest.boundary))
        throw std::invalid_argument("invalid experimental manifest");
    EncodedManifest result{};
    std::copy(manifest_magic.begin(), manifest_magic.end(), result.begin());
    put(result, 8, 1, 4);
    put(result, 12, manifest_size, 4);
    std::copy(manifest.identity.context.begin(), manifest.identity.context.end(),
              result.begin() + 16);
    std::copy(manifest.identity.epoch.begin(), manifest.identity.epoch.end(), result.begin() + 32);
    std::copy(manifest.identity.configuration.begin(), manifest.identity.configuration.end(),
              result.begin() + 48);
    std::copy(manifest.identity.initial_state.begin(), manifest.identity.initial_state.end(),
              result.begin() + 80);
    put(result, 112, manifest.boundary.lsn, 8);
    put(result, 120, manifest.boundary.offset, 8);
    put(result, 128, manifest.boundary.generation, 8);
    std::copy(manifest.boundary.prefix.begin(), manifest.boundary.prefix.end(),
              result.begin() + 136);
    put(result, 168, crc32c(std::span<const std::uint8_t>(result).first(168)), 4);
    return result;
}

std::optional<Manifest> decode_manifest(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() != manifest_size ||
        !std::equal(manifest_magic.begin(), manifest_magic.end(), bytes.begin()) ||
        get(bytes, 8, 4) != 1 || get(bytes, 12, 4) != manifest_size ||
        get(bytes, 168, 4) != crc32c(bytes.first(168)))
        return std::nullopt;
    Manifest result{};
    std::copy_n(bytes.begin() + 16, 16, result.identity.context.begin());
    std::copy_n(bytes.begin() + 32, 16, result.identity.epoch.begin());
    std::copy_n(bytes.begin() + 48, 32, result.identity.configuration.begin());
    std::copy_n(bytes.begin() + 80, 32, result.identity.initial_state.begin());
    result.boundary.lsn = get(bytes, 112, 8);
    result.boundary.offset = get(bytes, 120, 8);
    result.boundary.generation = get(bytes, 128, 8);
    std::copy_n(bytes.begin() + 136, 32, result.boundary.prefix.begin());
    if (!valid(result.identity) || !valid_boundary(result.boundary))
        return std::nullopt;
    return result;
}

Inspection inspect_prefix(std::span<const std::uint8_t> journal,
                          std::span<const std::uint8_t> manifest_bytes) {
    Inspection result{};
    const auto fail = [&result](InspectionError error) {
        result.error = error;
        return result;
    };
    if (journal.size() < header_size || journal.size() > max_storage_size)
        return fail(InspectionError::Boundary);
    const auto header = decode_header(journal.first(header_size));
    if (!header)
        return fail(InspectionError::Header);
    const auto manifest = decode_manifest(manifest_bytes);
    if (!manifest)
        return fail(InspectionError::Manifest);
    if (header->context != manifest->identity.context ||
        header->epoch != manifest->identity.epoch ||
        header->configuration != manifest->identity.configuration ||
        header->initial_state != manifest->identity.initial_state)
        return fail(InspectionError::Identity);
    result.boundary = manifest->boundary;
    if (manifest->boundary.offset > journal.size())
        return fail(InspectionError::Boundary);
    const auto end = static_cast<std::size_t>(manifest->boundary.offset);
    result.tail_bytes = journal.size() - end;
    if (sha256(journal.first(end)) != manifest->boundary.prefix)
        return fail(InspectionError::Prefix);
    std::size_t offset = header_size;
    std::uint64_t next_lsn = 1;
    bool pending = false;
    Digest prepared_digest{};
    while (offset < end) {
        if (end - offset < record_overhead)
            return fail(InspectionError::Record);
        const auto length64 = get(journal, offset, 4);
        if (length64 < record_overhead || length64 > max_record_size || length64 > end - offset)
            return fail(InspectionError::Record);
        const auto length = static_cast<std::size_t>(length64);
        const auto raw = journal.subspan(offset, length);
        const auto record = decode_record(raw);
        if (!record)
            return fail(InspectionError::Record);
        if (record->lsn != next_lsn)
            return fail(InspectionError::Sequence);
        if (!pending) {
            // PREPARE: u32 command length, exact command bytes, 32-byte candidate digest.
            if (record->kind != RecordKind::Prepare || record->payload.size() < 36 ||
                get(record->payload, 0, 4) != record->payload.size() - 36 ||
                !nonzero(std::span<const std::uint8_t>(record->payload).last(32)))
                return fail(InspectionError::Record);
            prepared_digest = sha256(raw);
            pending = true;
        } else {
            // Terminal: 32-byte prepare digest, u32 outcome length, exact outcome bytes.
            if (record->kind == RecordKind::Prepare || record->payload.size() < 36 ||
                !std::equal(prepared_digest.begin(), prepared_digest.end(),
                            record->payload.begin()) ||
                get(record->payload, 32, 4) != record->payload.size() - 36)
                return fail(InspectionError::Record);
            pending = false;
            ++next_lsn;
        }
        offset += length;
    }
    if (pending || next_lsn - 1 != manifest->boundary.lsn)
        return fail(InspectionError::Sequence);
    return result;
}
} // namespace chronos::journal::posix_storage
