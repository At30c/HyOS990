// HyOS990: MIVI metadata implementation over an AOSP camera_metadata buffer. The framework's
// MiMetadata holds the lock at MetaImplBase+24 around every call, so nothing here locks.
// By At30c, GPL-3.0-or-later.
#include "metadata.h"

#include <cerrno>
#include <cstdio>

#include "log.h"

#include <system/camera_metadata.h>

#include "tags.h"

namespace adapter {

std::string MetaImplBase::toStringByTags(const std::set<uint32_t>&,
                                         const std::vector<const char*>*) const {
    return toString();
}

std::string MetaImplBase::toString() const {
    return "MetaImplBase";
}

}  // namespace adapter

namespace hyos::micam {
namespace {

constexpr int kNumTypes = NUM_TYPES;

MiEntry emptyEntry() {
    MiEntry entry{};
    entry.type = kNumTypes;
    return entry;
}

}  // namespace

Metadata::Metadata(camera_metadata* meta)
    : meta_(meta != nullptr ? meta : allocate_camera_metadata(16, 256)) {}

Metadata::~Metadata() {
    free_camera_metadata(meta_);
}

std::shared_ptr<adapter::MetaImplBase> Metadata::create(camera_metadata* meta) {
    return std::make_shared<Metadata>(meta);
}

bool Metadata::grow(size_t extraEntries, size_t extraData) {
    size_t entries = get_camera_metadata_entry_count(meta_) + extraEntries;
    size_t data = get_camera_metadata_data_count(meta_) + extraData;
    size_t entryCapacity = get_camera_metadata_entry_capacity(meta_);
    size_t dataCapacity = get_camera_metadata_data_capacity(meta_);
    if (entries > entryCapacity) entryCapacity = entries * 2;
    if (data > dataCapacity) dataCapacity = data * 2;
    camera_metadata* bigger = allocate_camera_metadata(entryCapacity, dataCapacity);
    if (bigger == nullptr) return false;
    if (append_camera_metadata(bigger, meta_) != 0) {
        free_camera_metadata(bigger);
        return false;
    }
    free_camera_metadata(meta_);
    meta_ = bigger;
    return true;
}

int Metadata::remove(const char* name) {
    uint32_t tag;
    return tagFromName(name, &tag) ? remove(tag) : -ENOENT;
}

int Metadata::remove(uint32_t tag) {
    camera_metadata_entry_t entry;
    if (find_camera_metadata_entry(meta_, tag, &entry) != 0) return -ENOENT;
    return delete_camera_metadata_entry(meta_, entry.index) == 0 ? 0 : -EINVAL;
}

int Metadata::update(const char* name, void* data, int type, size_t count) {
    uint32_t tag;
    if (!tagFromName(name, &tag)) {
        ALOGV("update: unknown tag name %s", name != nullptr ? name : "(null)");
        return -ENOENT;
    }
    return update(tag, data, type, count);
}

int Metadata::update(uint32_t tag, void* data, int type, size_t count) {
    int expected = get_local_camera_metadata_tag_type(tag, meta_);
    if (expected < 0) {
        ALOGV("update: unknown tag 0x%x", tag);
        return -ENOENT;
    }
    if (type != expected) {
        ALOGW("update: tag 0x%x has type %d, got %d", tag, expected, type);
        return -EINVAL;
    }
    if (count > 0 && data == nullptr) return -EINVAL;
    size_t size = calculate_camera_metadata_entry_data_size(type, count);
    camera_metadata_entry_t entry;
    if (find_camera_metadata_entry(meta_, tag, &entry) == 0) {
        if (update_camera_metadata_entry(meta_, entry.index, data, count, nullptr) == 0) return 0;
        if (!grow(0, size)) return -ENOMEM;
        if (find_camera_metadata_entry(meta_, tag, &entry) != 0) return -EINVAL;
        return update_camera_metadata_entry(meta_, entry.index, data, count, nullptr) == 0 ? 0 : -EINVAL;
    }
    // Grow first: a full buffer makes add_camera_metadata_entry log an error for every new tag.
    if (get_camera_metadata_entry_count(meta_) + 1 > get_camera_metadata_entry_capacity(meta_) ||
        get_camera_metadata_data_count(meta_) + size > get_camera_metadata_data_capacity(meta_)) {
        if (!grow(1, size)) return -ENOMEM;
    }
    return add_camera_metadata_entry(meta_, tag, data, count) == 0 ? 0 : -EINVAL;
}

int Metadata::update(const adapter::MetaImplBase& other) {
    // Every MetaImplBase in the process comes from this adapter.
    const camera_metadata* src = static_cast<const Metadata&>(other).meta_;
    if (src == meta_) return 0;
    size_t n = get_camera_metadata_entry_count(src);
    for (size_t i = 0; i < n; ++i) {
        camera_metadata_ro_entry_t e;
        if (get_camera_metadata_ro_entry(src, i, &e) != 0) return -EINVAL;
        int err = update(e.tag, const_cast<uint8_t*>(e.data.u8), e.type, e.count);
        if (err != 0) return err;
    }
    return 0;
}

int Metadata::update(const std::map<uint32_t, std::shared_ptr<Content>>& entries) {
    int result = 0;
    for (const auto& [tag, content] : entries) {
        if (!content) continue;
        int err = update(tag, content->data.empty() ? nullptr : content->data.data(), content->type,
                         content->count);
        if (err != 0 && result == 0) result = err;
    }
    return result;
}

std::string Metadata::toString() const {
    char text[64];
    snprintf(text, sizeof(text), "HyOS990 metadata, %zu entries",
             get_camera_metadata_entry_count(meta_));
    return text;
}

void Metadata::dump(int fd, int verbosity, int indentation) {
    dump_indented_camera_metadata(meta_, fd, verbosity, indentation);
}

bool Metadata::isEmptyImpl() const {
    return get_camera_metadata_entry_count(meta_) == 0;
}

size_t Metadata::getEntryCountImpl() const {
    return get_camera_metadata_entry_count(meta_);
}

MiEntry Metadata::findImpl(const char* name) const {
    uint32_t tag;
    return tagFromName(name, &tag) ? findImpl(tag) : emptyEntry();
}

MiEntry Metadata::findImpl(uint32_t tag) const {
    camera_metadata_ro_entry_t e;
    if (find_camera_metadata_ro_entry(meta_, tag, &e) != 0) return emptyEntry();
    MiEntry entry{};
    entry.tag = e.tag;
    entry.type = e.type;
    entry.count = e.count;
    entry.data = e.data.u8;
    return entry;
}

std::shared_ptr<adapter::MetaImplBase> Metadata::cloneImpl() {
    return create(clone_camera_metadata(meta_));
}

camera_metadata* Metadata::toAndroidMetaReleaseImpl() {
    return clone_camera_metadata(meta_);
}

}  // namespace hyos::micam
