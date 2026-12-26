// vkprobe: reads what the Mali driver offers (Vulkan and EGL/GLES) and runs small GPU jobs.
// With --bind SRC:DST it first enters a private mount namespace and bind-mounts SRC over DST,
// so only this process sees the replacement driver.
//   vkprobe [--bind SRC:DST]... vk|gl
#define _GNU_SOURCE
#define VK_USE_PLATFORM_ANDROID_KHR
#include <sched.h>
#include <sys/mount.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <stdint.h>
#include <vulkan/vulkan.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/hardware_buffer.h>

// Vulkan 1.3 structures (the NDK r25c headers are 1.2.203).
#define ST_VK13_FEATURES ((VkStructureType)53)
typedef struct {
    VkStructureType sType; void *pNext;
    VkBool32 robustImageAccess, inlineUniformBlock, descriptorBindingInlineUniformBlockUpdateAfterBind,
        pipelineCreationCacheControl, privateData, shaderDemoteToHelperInvocation, shaderTerminateInvocation,
        subgroupSizeControl, computeFullSubgroups, synchronization2, textureCompressionASTC_HDR,
        shaderZeroInitializeWorkgroupMemory, dynamicRendering, shaderIntegerDotProduct, maintenance4;
} Vk13Features;

#define V(x) VK_VERSION_MAJOR(x), VK_VERSION_MINOR(x), VK_VERSION_PATCH(x)
#define CHECK(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) { \
    printf("FAIL %s = %d\n", #call, r_); return 1; } } while (0)

static int do_bind(const char *spec) {
    char src[512], *dst;
    snprintf(src, sizeof src, "%s", spec);
    dst = strchr(src, ':');
    if (!dst) { fprintf(stderr, "bad --bind %s\n", spec); return -1; }
    *dst++ = 0;
    if (mount(src, dst, NULL, MS_BIND, NULL)) { fprintf(stderr, "bind %s -> %s: %s\n", src, dst, strerror(errno)); return -1; }
    printf("bound %s over %s\n", src, dst);
    return 0;
}

static int has_ext(VkExtensionProperties *e, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return 1;
    return 0;
}

static uint32_t mem_type(VkPhysicalDevice pd, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

static int run_vk(void) {
    uint32_t lv = 0;
    vkEnumerateInstanceVersion(&lv);
    printf("loader: %u.%u.%u\n", V(lv));
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "vkprobe",
                              .apiVersion = VK_MAKE_VERSION(1, 3, 0) };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst;
    CHECK(vkCreateInstance(&ici, NULL, &inst));
    uint32_t n = 1; VkPhysicalDevice pd;
    VkResult er = vkEnumeratePhysicalDevices(inst, &n, &pd);
    if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || n == 0) { printf("FAIL no physical device (%d)\n", er); return 1; }

    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(pd, &p);
    printf("device: %s  api %u.%u.%u  driverVersion 0x%x  vendor 0x%x device 0x%x\n", p.deviceName, V(p.apiVersion),
           p.driverVersion, p.vendorID, p.deviceID);

    uint32_t ne = 0;
    vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, NULL);
    VkExtensionProperties *ext = calloc(ne, sizeof *ext);
    vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, ext);

    VkPhysicalDeviceDriverProperties drv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceSubgroupProperties sg = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &sg };
    int have_drv = p.apiVersion >= VK_MAKE_VERSION(1, 2, 0) || has_ext(ext, ne, "VK_KHR_driver_properties");
    if (have_drv) sg.pNext = &drv;
    vkGetPhysicalDeviceProperties2(pd, &p2);
    if (have_drv)
        printf("driver: %s | %s | conformance %u.%u.%u.%u\n", drv.driverName, drv.driverInfo,
               drv.conformanceVersion.major, drv.conformanceVersion.minor, drv.conformanceVersion.subminor,
               drv.conformanceVersion.patch);
    printf("subgroup size %u, maxImageDimension2D %u, maxComputeSharedMemorySize %u\n", sg.subgroupSize,
           p.limits.maxImageDimension2D, p.limits.maxComputeSharedMemorySize);

    Vk13Features f13 = { .sType = ST_VK13_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    if (p.apiVersion >= VK_MAKE_VERSION(1, 2, 0)) f2.pNext = &f12;
    if (p.apiVersion >= VK_MAKE_VERSION(1, 3, 0)) f12.pNext = &f13;
    vkGetPhysicalDeviceFeatures2(pd, &f2);
    if (f2.pNext)
        printf("1.2 features: timelineSemaphore %u bufferDeviceAddress %u descriptorIndexing %u shaderFloat16 %u "
               "shaderInt8 %u vulkanMemoryModel %u scalarBlockLayout %u hostQueryReset %u\n",
               f12.timelineSemaphore, f12.bufferDeviceAddress, f12.descriptorIndexing, f12.shaderFloat16,
               f12.shaderInt8, f12.vulkanMemoryModel, f12.scalarBlockLayout, f12.hostQueryReset);
    if (f12.pNext)
        printf("1.3 features: dynamicRendering %u synchronization2 %u maintenance4 %u shaderIntegerDotProduct %u "
               "subgroupSizeControl %u inlineUniformBlock %u privateData %u textureCompressionASTC_HDR %u "
               "robustImageAccess %u\n",
               f13.dynamicRendering, f13.synchronization2, f13.maintenance4, f13.shaderIntegerDotProduct,
               f13.subgroupSizeControl, f13.inlineUniformBlock, f13.privateData, f13.textureCompressionASTC_HDR,
               f13.robustImageAccess);
    printf("features: shaderInt16 %u shaderFloat64 %u textureCompressionASTC_LDR %u multiDrawIndirect %u "
           "geometryShader %u tessellationShader %u\n",
           f2.features.shaderInt16, f2.features.shaderFloat64, f2.features.textureCompressionASTC_LDR,
           f2.features.multiDrawIndirect, f2.features.geometryShader, f2.features.tessellationShader);
    printf("device extensions (%u):", ne);
    for (uint32_t i = 0; i < ne; i++) printf(" %s", ext[i].extensionName);
    printf("\n");

    // GPU job 1: fill a host-visible buffer.
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0,
                                    .queueCount = 1, .pQueuePriorities = &prio };
    const char *dext[2]; uint32_t ndext = 0;
    int ahb = has_ext(ext, ne, "VK_ANDROID_external_memory_android_hardware_buffer") &&
              has_ext(ext, ne, "VK_EXT_queue_family_foreign");
    if (ahb) { dext[ndext++] = "VK_ANDROID_external_memory_android_hardware_buffer"; dext[ndext++] = "VK_EXT_queue_family_foreign"; }
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
                               .pQueueCreateInfos = &qci, .enabledExtensionCount = ndext, .ppEnabledExtensionNames = dext };
    VkDevice dev;
    CHECK(vkCreateDevice(pd, &dci, NULL, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, 0, 0, &q);
    VkCommandPoolCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
    VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cb;
    CHECK(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence;
    CHECK(vkCreateFence(dev, &fci, NULL, &fence));

    const VkDeviceSize size = 65536;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
                               .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    VkBuffer buf;
    CHECK(vkCreateBuffer(dev, &bci, NULL, &buf));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(dev, buf, &mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
        .memoryTypeIndex = mem_type(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
    VkDeviceMemory mem;
    CHECK(vkAllocateMemory(dev, &mai, NULL, &mem));
    CHECK(vkBindBufferMemory(dev, buf, mem, 0));
    VkCommandBufferBeginInfo bbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK(vkBeginCommandBuffer(cb, &bbi));
    vkCmdFillBuffer(cb, buf, 0, size, 0xDEADBEEF);
    CHECK(vkEndCommandBuffer(cb));
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    CHECK(vkQueueSubmit(q, 1, &si, fence));
    CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 3000000000ull));
    uint32_t *w;
    CHECK(vkMapMemory(dev, mem, 0, size, 0, (void **)&w));
    uint32_t bad = 0;
    for (uint32_t i = 0; i < size / 4; i++) if (w[i] != 0xDEADBEEF) bad++;
    printf("job fill buffer: %s (%u of %u words wrong)\n", bad ? "FAIL" : "OK", bad, (unsigned)(size / 4));
    vkUnmapMemory(dev, mem);

    // GPU job 2: clear an AHardwareBuffer imported from gralloc, read it back on the CPU.
    if (!ahb) { printf("job AHardwareBuffer: skipped (extension missing)\n"); return bad ? 1 : 0; }
    AHardwareBuffer_Desc ad = { .width = 256, .height = 256, .layers = 1, .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        .usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_CPU_READ_RARELY };
    AHardwareBuffer *hb = NULL;
    if (AHardwareBuffer_allocate(&ad, &hb)) { printf("FAIL AHardwareBuffer_allocate\n"); return 1; }
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID getp =
        (PFN_vkGetAndroidHardwareBufferPropertiesANDROID)vkGetDeviceProcAddr(dev, "vkGetAndroidHardwareBufferPropertiesANDROID");
    VkAndroidHardwareBufferFormatPropertiesANDROID afp = { .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID };
    VkAndroidHardwareBufferPropertiesANDROID ap = { .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID, .pNext = &afp };
    CHECK(getp(dev, hb, &ap));
    printf("AHardwareBuffer: allocationSize %llu memoryTypeBits 0x%x format %d\n", (unsigned long long)ap.allocationSize,
           ap.memoryTypeBits, afp.format);
    VkExternalMemoryImageCreateInfo emi = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID };
    VkImageCreateInfo imci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &emi, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { 256, 256, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
    VkImage img;
    CHECK(vkCreateImage(dev, &imci, NULL, &img));
    VkMemoryDedicatedAllocateInfo ded = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = img };
    VkImportAndroidHardwareBufferInfoANDROID imp = { .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,
        .pNext = &ded, .buffer = hb };
    uint32_t bits = ap.memoryTypeBits, ti = 0;
    while (ti < 32 && !(bits & (1u << ti))) ti++;
    VkMemoryAllocateInfo iai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp,
        .allocationSize = ap.allocationSize, .memoryTypeIndex = ti };
    VkDeviceMemory imem;
    CHECK(vkAllocateMemory(dev, &iai, NULL, &imem));
    CHECK(vkBindImageMemory(dev, img, imem, 0));
    CHECK(vkResetFences(dev, 1, &fence));
    CHECK(vkResetCommandBuffer(cb, 0));
    CHECK(vkBeginCommandBuffer(cb, &bbi));
    VkImageSubresourceRange rng = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageMemoryBarrier b1 = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img, .subresourceRange = rng };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
    VkClearColorValue green = { .float32 = { 0.0f, 1.0f, 0.0f, 1.0f } };
    vkCmdClearColorImage(cb, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &green, 1, &rng);
    VkImageMemoryBarrier b2 = b1;
    b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b2.dstAccessMask = 0;
    b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b2.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b2.srcQueueFamilyIndex = 0; b2.dstQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    CHECK(vkEndCommandBuffer(cb));
    CHECK(vkQueueSubmit(q, 1, &si, fence));
    CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 3000000000ull));
    void *px = NULL;
    if (AHardwareBuffer_lock(hb, AHARDWAREBUFFER_USAGE_CPU_READ_RARELY, -1, NULL, &px) || !px) {
        printf("FAIL AHardwareBuffer_lock\n"); return 1;
    }
    AHardwareBuffer_Desc got; AHardwareBuffer_describe(hb, &got);
    uint32_t *pp = px, wrong = 0;
    for (uint32_t y = 0; y < 256; y++) for (uint32_t x = 0; x < 256; x++) if (pp[y * got.stride + x] != 0xFF00FF00u) wrong++;
    printf("job AHardwareBuffer clear: %s (first pixel 0x%08x, %u of 65536 wrong, stride %u)\n", wrong ? "FAIL" : "OK",
           pp[0], wrong, got.stride);
    AHardwareBuffer_unlock(hb, NULL);
    return (bad || wrong) ? 1 : 0;
}

static int run_gl(void) {
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj = 0, min = 0;
    if (!eglInitialize(d, &maj, &min)) { printf("FAIL eglInitialize 0x%x\n", eglGetError()); return 1; }
    printf("EGL %d.%d  vendor %s  version %s\n", maj, min, eglQueryString(d, EGL_VENDOR), eglQueryString(d, EGL_VERSION));
    const char *ee = eglQueryString(d, EGL_EXTENSIONS);
    int nee = 0; for (const char *s = ee; s && *s; s++) if (*s == ' ') nee++;
    printf("EGL extensions: %d\n", nee + 1);
    EGLint ca[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8,
                    EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    EGLConfig cfg; EGLint nc = 0;
    if (!eglChooseConfig(d, ca, &cfg, 1, &nc) || nc < 1) { printf("FAIL eglChooseConfig\n"); return 1; }
    EGLint sa[] = { EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE };
    EGLSurface s = eglCreatePbufferSurface(d, cfg, sa);
    EGLint xa[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, xa);
    if (s == EGL_NO_SURFACE || c == EGL_NO_CONTEXT || !eglMakeCurrent(d, s, s, c)) { printf("FAIL context 0x%x\n", eglGetError()); return 1; }
    GLint next = 0; glGetIntegerv(GL_NUM_EXTENSIONS, &next);
    printf("GL vendor %s | renderer %s | version %s | GLSL %s | %d extensions\n", glGetString(GL_VENDOR),
           glGetString(GL_RENDERER), glGetString(GL_VERSION), glGetString(GL_SHADING_LANGUAGE_VERSION), next);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    uint8_t px[4] = { 0 };
    glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    int ok = px[0] == 255 && px[1] == 0 && px[2] == 0 && px[3] == 255;
    printf("job GL clear: %s (pixel %u %u %u %u)\n", ok ? "OK" : "FAIL", px[0], px[1], px[2], px[3]);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglTerminate(d);
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    int i = 1, ns = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    alarm(30);
    for (; i < argc && !strcmp(argv[i], "--bind") && i + 1 < argc; i += 2) {
        if (!ns) {
            if (unshare(CLONE_NEWNS)) { perror("unshare"); return 2; }
            if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) { perror("make-rprivate"); return 2; }
            ns = 1;
        }
        if (do_bind(argv[i + 1])) return 2;
    }
    if (i >= argc) { fprintf(stderr, "usage: %s [--bind SRC:DST]... vk|gl\n", argv[0]); return 2; }
    if (!strcmp(argv[i], "vk")) return run_vk();
    if (!strcmp(argv[i], "gl")) return run_gl();
    fprintf(stderr, "unknown mode %s\n", argv[i]);
    return 2;
}
