// HyOS990: camera metadata tag names <-> ids for the MIVI adapter. By At30c, GPL-3.0-or-later.
#include "tags.h"

#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>

#include "log.h"

#include <system/camera_metadata.h>
#include <system/camera_vendor_tags.h>

// AOSP system/media private/camera/include/camera_metadata_hidden.h (exported by libcamera_metadata).
extern "C" int set_camera_metadata_vendor_ops(const vendor_tag_ops_t* query_ops);

namespace hyos::micam {
namespace {

struct VendorTable {
    struct Tag {
        std::string section;
        std::string name;
        int type;
    };
    std::unordered_map<uint32_t, Tag> byTag;
    std::vector<uint32_t> tags;
};

std::shared_mutex gLock;
std::unordered_map<std::string, uint32_t>* gAospNames;
std::unordered_map<std::string, uint32_t> gVendorNames;
// Tables are never freed: libcamera_metadata keeps the section/tag name pointers it got.
const VendorTable* gVendor;

void buildAospNames() {
    auto* names = new std::unordered_map<std::string, uint32_t>;
    for (unsigned section = 0; section < ANDROID_SECTION_COUNT; ++section) {
        const char* sectionName = camera_metadata_section_names[section];
        if (sectionName == nullptr) continue;
        for (uint32_t tag = camera_metadata_section_bounds[section][0];
             tag < camera_metadata_section_bounds[section][1]; ++tag) {
            const char* tagName = get_local_camera_metadata_tag_name(tag, nullptr);
            if (tagName != nullptr) names->emplace(std::string(sectionName) + "." + tagName, tag);
        }
    }
    gAospNames = names;
    ALOGI("%zu AOSP tag names", names->size());
}

const VendorTable* vendor() {
    std::shared_lock lock(gLock);
    return gVendor;
}

int opsTagCount(const vendor_tag_ops_t*) {
    const VendorTable* t = vendor();
    return t != nullptr ? static_cast<int>(t->tags.size()) : 0;
}

void opsAllTags(const vendor_tag_ops_t*, uint32_t* out) {
    const VendorTable* t = vendor();
    if (t == nullptr) return;
    for (uint32_t tag : t->tags) *out++ = tag;
}

const VendorTable::Tag* find(uint32_t tag) {
    const VendorTable* t = vendor();
    if (t == nullptr) return nullptr;
    auto it = t->byTag.find(tag);
    return it != t->byTag.end() ? &it->second : nullptr;
}

const char* opsSectionName(const vendor_tag_ops_t*, uint32_t tag) {
    const VendorTable::Tag* t = find(tag);
    return t != nullptr ? t->section.c_str() : nullptr;
}

const char* opsTagName(const vendor_tag_ops_t*, uint32_t tag) {
    const VendorTable::Tag* t = find(tag);
    return t != nullptr ? t->name.c_str() : nullptr;
}

int opsTagType(const vendor_tag_ops_t*, uint32_t tag) {
    const VendorTable::Tag* t = find(tag);
    return t != nullptr ? t->type : -1;
}

vendor_tag_ops_t gOps = {
    .get_tag_count = opsTagCount,
    .get_all_tags = opsAllTags,
    .get_section_name = opsSectionName,
    .get_tag_name = opsTagName,
    .get_tag_type = opsTagType,
    .reserved = {},
};

}  // namespace

bool tagFromName(const char* name, uint32_t* tag) {
    if (name == nullptr || tag == nullptr) return false;
    static std::once_flag once;
    std::call_once(once, buildAospNames);
    auto it = gAospNames->find(name);
    if (it != gAospNames->end()) {
        *tag = it->second;
        return true;
    }
    std::shared_lock lock(gLock);
    auto v = gVendorNames.find(name);
    if (v == gVendorNames.end()) return false;
    *tag = v->second;
    return true;
}

void setVendorSections(const std::vector<::micam::VendorTagSection>& sections) {
    auto* table = new VendorTable;
    std::unordered_map<std::string, uint32_t> names;
    for (const auto& section : sections) {
        for (const auto& tag : section.tags) {
            if (tag.tagId < CAMERA_METADATA_VENDOR_TAG_BOUNDARY) {
                ALOGW("vendor tag %s.%s has a non-vendor id 0x%x; ignored",
                      section.sectionName.c_str(), tag.tagName.c_str(), tag.tagId);
                continue;
            }
            if (!table->byTag.emplace(tag.tagId, VendorTable::Tag{section.sectionName, tag.tagName,
                                                                  tag.tagType}).second) {
                ALOGW("duplicate vendor tag id 0x%x (%s.%s); ignored", tag.tagId,
                      section.sectionName.c_str(), tag.tagName.c_str());
                continue;
            }
            table->tags.push_back(tag.tagId);
            names[section.sectionName + "." + tag.tagName] = tag.tagId;
        }
    }
    {
        std::unique_lock lock(gLock);
        gVendor = table;
        gVendorNames = std::move(names);
    }
    int err = set_camera_metadata_vendor_ops(&gOps);
    ALOGI("%zu vendor sections, %zu tags, vendor ops %s", sections.size(), table->tags.size(),
          err == 0 ? "set" : "refused");
}

}  // namespace hyos::micam
