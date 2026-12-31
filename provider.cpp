// SPDX-License-Identifier: GPL-3.0-or-later
#include <infiltratr/file_providers_v1.h>

namespace {
// Only the test record belongs to this sample. Never claim a real Zstandard file.
constexpr char signature[] = "sample-archive-zstd\n";
constexpr size_t prefix = sizeof signature - 1;

int32_t probe(const InfiltratrFileSourceV1 *source)
{
    if (!source || !source->read_at) return INFILTRATR_FILE_INVALID;
    if (source->size_bytes != prefix + 2) return INFILTRATR_FILE_NO_MATCH;
    char bytes[prefix];
    const auto status = source->read_at(source->context, 0, bytes, prefix);
    if (status != INFILTRATR_FILE_OK) return status;
    for (size_t i = 0; i < prefix; ++i)
        if (bytes[i] != signature[i]) return INFILTRATR_FILE_NO_MATCH;
    return INFILTRATR_FILE_OK;
}

// A bounded pool keeps each open independent without a runtime allocator.
struct Reader {
    bool busy;
    uint8_t data[2];
};
Reader readers[8]{};

void close_reader(void *handle)
{
    if (handle) __atomic_clear(&static_cast<Reader *>(handle)->busy, __ATOMIC_RELEASE);
}

int32_t open_reader(const InfiltratrFileSourceV1 *source, void **out)
{
    if (!out) return INFILTRATR_FILE_INVALID;
    *out = nullptr;
    const auto status = probe(source);
    if (status != INFILTRATR_FILE_OK) return status;
    uint8_t data[2];
    const auto result = source->read_at(source->context, prefix, data, sizeof data);
    if (result != INFILTRATR_FILE_OK) return result;
    for (auto &reader : readers) {
        if (__atomic_test_and_set(&reader.busy, __ATOMIC_ACQUIRE)) continue;
        reader.data[0] = data[0];
        reader.data[1] = data[1];
        *out = &reader;
        return INFILTRATR_FILE_OK;
    }
    return INFILTRATR_FILE_LIMIT;
}

constexpr const char *names[] = {nullptr};
constexpr size_t members = sizeof(names) / sizeof(names[0]);
constexpr size_t member_size = 2 / members;

int32_t list(void *handle, uint64_t index, InfiltratrArchiveMemberV1 *member)
{
    if (!handle || !member) return INFILTRATR_FILE_INVALID;
    if (index >= members) return INFILTRATR_FILE_END;
    *member = {names[index], nullptr, INFILTRATR_MEMBER_FILE, member_size, member_size};
    return INFILTRATR_FILE_OK;
}

int32_t extract(void *handle, uint64_t index, const InfiltratrFileSinkV1 *sink)
{
    if (!handle || !sink || !sink->write_at) return INFILTRATR_FILE_INVALID;
    if (index >= members) return INFILTRATR_FILE_END;
    const auto &r = *static_cast<Reader *>(handle);
    return sink->write_at(sink->context, 0, r.data + index * member_size, member_size);
}

constexpr InfiltratrArchiveProviderV1 make_table()
{
    InfiltratrArchiveProviderV1 api{};
    api.struct_size = sizeof api;
    api.abi_version = INFILTRATR_ARCHIVE_PROVIDER_ABI;
    api.id = "sample-archive-zstd";
    api.name = "Zstandard sample";
    api.extensions = "";
    api.probe = probe;
    api.open = open_reader;
    api.list = list;
    api.extract = extract;
    api.close = close_reader;
    return api;
}
constexpr auto table = make_table();
} // namespace

extern "C" __attribute__((visibility("default")))
const InfiltratrArchiveProviderV1 *infiltratr_archive_provider_v1(void)
{
    return &table;
}
