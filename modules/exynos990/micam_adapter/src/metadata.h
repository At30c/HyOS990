// HyOS990: MIVI metadata implementation (adapter::MetaImplBase) over an AOSP camera_metadata
// buffer. By At30c, GPL-3.0-or-later.
#pragma once

#include <memory>

#include "micam_adapter/abi.h"

namespace hyos::micam {

class Metadata final : public adapter::MetaImplBase {
public:
    // Adopts meta (nullptr = new empty buffer).
    explicit Metadata(camera_metadata* meta);
    ~Metadata() override;

    static std::shared_ptr<adapter::MetaImplBase> create(camera_metadata* meta);

    int remove(const char* name) override;
    int remove(uint32_t tag) override;
    int update(const char* name, void* data, int type, size_t count) override;
    int update(uint32_t tag, void* data, int type, size_t count) override;
    int update(const adapter::MetaImplBase& other) override;
    int update(const std::map<uint32_t, std::shared_ptr<Content>>& entries) override;
    std::string toString() const override;
    void dump(int fd, int verbosity, int indentation) override;
    std::shared_ptr<void> getMemoryInfo() override { return {}; }
    bool isEmptyImpl() const override;
    size_t getEntryCountImpl() const override;
    MiEntry findImpl(const char* name) const override;
    MiEntry findImpl(uint32_t tag) const override;
    std::shared_ptr<adapter::MetaImplBase> cloneImpl() override;
    const camera_metadata* toAndroidMetaImpl() override { return meta_; }
    camera_metadata* toAndroidMetaReleaseImpl() override;

private:
    bool grow(size_t extraEntries, size_t extraData);

    camera_metadata* meta_;  // @168, never null
};

}  // namespace hyos::micam
