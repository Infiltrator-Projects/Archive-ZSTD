// SPDX-License-Identifier: GPL-3.0-or-later
#include <infiltratr/file_providers_v1.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d failed: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static const uint8_t record[] = "sample-archive-zstd\n\x20\xe0";

static int32_t read_bytes(void *context, uint64_t offset, void *data, size_t count)
{
    if (!context) return INFILTRATR_FILE_IO_ERROR;
    if (offset >= sizeof record || count > (sizeof record - 1) - offset)
        return INFILTRATR_FILE_LIMIT;
    memcpy(data, (const uint8_t *)context + offset, count);
    return INFILTRATR_FILE_OK;
}

static int32_t write_bytes(void *context, uint64_t offset, const void *data, size_t count)
{
    if (!context) return INFILTRATR_FILE_CANCELLED;
    if (offset || count > 2) return INFILTRATR_FILE_LIMIT;
    memcpy(context, data, count);
    return INFILTRATR_FILE_OK;
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    void *module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    void *symbol = dlsym(module, INFILTRATR_ARCHIVE_PROVIDER_SYMBOL);
    InfiltratrArchiveProviderEntryV1 entry = NULL;
    CHECK(symbol && sizeof symbol == sizeof entry);
    memcpy(&entry, &symbol, sizeof entry);
    const InfiltratrArchiveProviderV1 *api = entry();
    CHECK(api == entry() && infiltratr_archive_provider_v1_valid(api));
    CHECK(!strcmp(api->id, "sample-archive-zstd") && !api->extensions[0]);
    CHECK(!api->repair && !api->check);

    uint8_t data[sizeof record];
    memcpy(data, record, sizeof data);
    InfiltratrFileSourceV1 source = {data, sizeof data - 1, read_bytes, NULL};
    CHECK(api->probe(NULL) == INFILTRATR_FILE_INVALID);
    CHECK(api->probe(&source) == INFILTRATR_FILE_OK);
    --source.size_bytes;
    CHECK(api->probe(&source) == INFILTRATR_FILE_NO_MATCH);
    ++source.size_bytes;
    void *reader = data;
    source.context = NULL;
    CHECK(api->open(&source, &reader) == INFILTRATR_FILE_IO_ERROR && !reader);
    source.context = data;
    data[0] ^= 1;
    CHECK(api->open(&source, &reader) == INFILTRATR_FILE_NO_MATCH && !reader);
    data[0] ^= 1;
    CHECK(api->open(&source, &reader) == INFILTRATR_FILE_OK && reader);
    void *other = NULL;
    CHECK(api->open(&source, &other) == INFILTRATR_FILE_OK && other && reader != other);
    const char *names[] = {NULL};
    const size_t members = sizeof names / sizeof names[0];
    const size_t length = 2 / members;
    InfiltratrArchiveMemberV1 member;
    uint8_t result[2];
    InfiltratrFileSinkV1 sink = {NULL, write_bytes, NULL};
    CHECK(api->extract(reader, 0, &sink) == INFILTRATR_FILE_CANCELLED);
    sink.context = result;
    for (size_t index = 0; index < members; ++index) {
        CHECK(!api->list(reader, index, &member));
        CHECK(member.kind == INFILTRATR_MEMBER_FILE && member.size_bytes == length);
        CHECK(names[index] ? member.path && !strcmp(member.path, names[index]) : !member.path);
        memset(result, 0, sizeof result);
        CHECK(!api->extract(reader, index, &sink));
        CHECK(!memcmp(result, record + sizeof record - 3 + length * index, length));
    }
    CHECK(api->list(reader, members, &member) == INFILTRATR_FILE_END);
    CHECK(api->extract(reader, members, &sink) == INFILTRATR_FILE_END);
    api->close(other);
    api->close(reader);

    void *batch[9] = {0};
    for (size_t i = 0; i < 8; ++i)
        CHECK(api->open(&source, &batch[i]) == INFILTRATR_FILE_OK);
    CHECK(api->open(&source, &batch[8]) == INFILTRATR_FILE_LIMIT && !batch[8]);
    for (size_t i = 0; i < 8; ++i) api->close(batch[i]);
    CHECK(api->open(&source, &reader) == INFILTRATR_FILE_OK);
    api->close(reader);
    CHECK(!dlclose(module));
    puts("PASS Archive-ZSTD using Archive v1");
    return 0;
}
