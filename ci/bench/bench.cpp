// Banco de pruebas de retroGame: carga un núcleo libretro sin pantalla y mide cuánto tarda cada fotograma.
// Sirve para saber en un Mac de GitHub (M1) si una consola llega a su velocidad real, sin usar el iPad.
//
//   bench <núcleo> <juego> [--vulkan <libMoltenVK/libvulkan>] [--no-jit] [--frames N] [--window N]
//         [--set clave=valor]... [--shot fotograma:archivo.ppm]... [--touch desde:hasta:x:y] [--stick desde:hasta:x:y]
//         [--system carpeta] [--jit-pool MB] [--quiet]
//
// x, y del toque: -32767…32767 sobre la imagen completa. La memoria JIT se entrega como en el iPad:
// doble mapeo (RX para ejecutar, RW para escribir) con RETRO_ENVIRONMENT_EXEC_MEM_ALLOC.
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan.h>
#include <libretro.h>
#include <libretro_vulkan.h>

using Clock = std::chrono::steady_clock;

struct Touch { int from, to, x, y; };
static std::map<std::string, std::string> g_opts, g_defaults;
static std::map<int, std::string> g_shots;
static std::vector<Touch> g_touch, g_stick;
static std::string g_system = "/tmp/bench-system", g_vk_path;
static bool g_jit = true, g_quiet = false, g_has_frame = false;
static int g_frame = 0;
static size_t g_jit_bytes = 0, g_jit_limit = 0;  // g_jit_limit: bolsa de memoria JIT, como los 384 MB del iPad (0 = sin límite)
static unsigned g_w = 0, g_h = 0;
static uint64_t g_presented = 0;
static retro_hw_render_callback g_hw{};
static bool g_hw_on = false;
static const retro_hw_render_context_negotiation_interface_vulkan* g_neg = nullptr;
static retro_pixel_format g_fmt = RETRO_PIXEL_FORMAT_0RGB1555;

// ---------------------------------------------------------------- memoria JIT con doble mapeo
struct ExecAlloc { unsigned version; size_t size; unsigned mode; void* rx; void* rw; };
struct ExecFree { void* rx; };
struct Block { void* rx; void* rw; size_t size; };
static std::vector<Block> g_blocks;
static std::mutex g_block_lock;

static bool exec_alloc(size_t size, void** rx, void** rw) {
    size = (size + 16383) & ~size_t(16383);
    if (g_jit_limit && g_jit_bytes + size > g_jit_limit) return false;
#ifdef __APPLE__
    void* w = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (w == MAP_FAILED) return false;
    vm_address_t x = 0;
    vm_prot_t cur, max;
    if (vm_remap(mach_task_self(), &x, size, 0, VM_FLAGS_ANYWHERE, mach_task_self(), (vm_address_t)w, FALSE, &cur, &max,
                 VM_INHERIT_NONE) != KERN_SUCCESS) return false;
    if (mprotect((void*)x, size, PROT_READ | PROT_EXEC) != 0) { perror("mprotect RX"); return false; }
    *rx = (void*)x; *rw = w;
#else
    int fd = memfd_create("jit", 0);
    if (fd < 0 || ftruncate(fd, (off_t)size) != 0) return false;
    *rw = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    *rx = mmap(nullptr, size, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
    close(fd);
    if (*rw == MAP_FAILED || *rx == MAP_FAILED) return false;
#endif
    std::lock_guard<std::mutex> l(g_block_lock);
    g_blocks.push_back({*rx, *rw, size});
    g_jit_bytes += size;
    return true;
}
static bool exec_free(void* p) {
    std::lock_guard<std::mutex> l(g_block_lock);
    for (size_t i = 0; i < g_blocks.size(); i++)
        if (g_blocks[i].rx == p || g_blocks[i].rw == p) {
            munmap(g_blocks[i].rx, g_blocks[i].size);
            munmap(g_blocks[i].rw, g_blocks[i].size);
            g_jit_bytes -= g_blocks[i].size;
            g_blocks.erase(g_blocks.begin() + (long)i);
            return true;
        }
    return false;
}

// ---------------------------------------------------------------- imágenes
static void write_ppm(const std::string& path, const uint8_t* bgra, unsigned w, unsigned h, size_t pitch, bool rgba) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    std::vector<uint8_t> row(w * 3);
    for (unsigned y = 0; y < h; y++) {
        const uint8_t* s = bgra + y * pitch;
        for (unsigned x = 0; x < w; x++) {
            row[x * 3] = s[x * 4 + (rgba ? 0 : 2)]; row[x * 3 + 1] = s[x * 4 + 1]; row[x * 3 + 2] = s[x * 4 + (rgba ? 2 : 0)];
        }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
    printf("captura %s (%ux%u)\n", path.c_str(), w, h);
}

// ---------------------------------------------------------------- Vulkan sin pantalla
namespace vk {
static PFN_vkGetInstanceProcAddr gipa;
static VkInstance inst; static VkPhysicalDevice gpu; static VkDevice dev; static VkQueue queue; static uint32_t family;
static VkCommandPool pool; static VkCommandBuffer cmd[2]; static VkFence fence[2]; static bool pending[2]; static uint32_t index;
static std::recursive_mutex qlock;
static retro_vulkan_image image; static bool have_image;
static std::vector<VkSemaphore> waits; static std::vector<VkCommandBuffer> core_cmds; static VkSemaphore signal_sem;
static retro_hw_render_interface_vulkan iface{};
#define I(n) ((PFN_##n)gipa(inst, #n))
#define D(n) ([]{ static PFN_##n p = (PFN_##n)I(vkGetDeviceProcAddr)(dev, #n); return p; }())

static void wait_index(uint32_t i) {
    if (!pending[i]) return;
    if (D(vkWaitForFences)(dev, 1, &fence[i], VK_TRUE, 10000000000ull) != VK_SUCCESS) fprintf(stderr, "[bench] la GPU no termina\n");
    pending[i] = false;
}

static bool create() {
    void* lib = dlopen(g_vk_path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen: %s\n", dlerror()); return false; }
    gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    if (g_neg && g_neg->get_application_info && g_neg->get_application_info()) app = *g_neg->get_application_info();
    if (app.apiVersion < VK_API_VERSION_1_1) app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    if (auto r = ((PFN_vkCreateInstance)gipa(nullptr, "vkCreateInstance"))(&ci, nullptr, &inst)) { fprintf(stderr, "vkCreateInstance %d\n", r); return false; }
    uint32_t n = 1;
    I(vkEnumeratePhysicalDevices)(inst, &n, &gpu);
    if (!n || !gpu) { fprintf(stderr, "sin GPU Vulkan\n"); return false; }
    VkPhysicalDeviceProperties props;
    I(vkGetPhysicalDeviceProperties)(gpu, &props);
    printf("GPU: %s (Vulkan %u.%u.%u)\n", props.deviceName, VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));
    std::vector<const char*> req;
    uint32_t en = 0;
    I(vkEnumerateDeviceExtensionProperties)(gpu, nullptr, &en, nullptr);
    std::vector<VkExtensionProperties> exts(en);
    I(vkEnumerateDeviceExtensionProperties)(gpu, nullptr, &en, exts.data());
    for (auto& e : exts) if (!strcmp(e.extensionName, "VK_KHR_portability_subset")) req.push_back("VK_KHR_portability_subset");
    retro_vulkan_context ctx{};
    bool ok = g_neg && g_neg->create_device &&
              g_neg->create_device(&ctx, inst, gpu, VK_NULL_HANDLE, gipa, req.data(), (unsigned)req.size(), nullptr, 0, nullptr);
    if (ok) { gpu = ctx.gpu ? ctx.gpu : gpu; dev = ctx.device; queue = ctx.queue; family = ctx.queue_family_index; }
    else {
        uint32_t qn = 0; I(vkGetPhysicalDeviceQueueFamilyProperties)(gpu, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> q(qn); I(vkGetPhysicalDeviceQueueFamilyProperties)(gpu, &qn, q.data());
        for (family = 0; family < qn; family++) if (q[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) break;
        float prio = 1; VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = family; qi.queueCount = 1; qi.pQueuePriorities = &prio;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi; di.enabledExtensionCount = (uint32_t)req.size(); di.ppEnabledExtensionNames = req.data();
        if (I(vkCreateDevice)(gpu, &di, nullptr, &dev)) return false;
        D(vkGetDeviceQueue)(dev, family, 0, &queue);
    }
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
    D(vkCreateCommandPool)(dev, &pi, nullptr, &pool);
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 2};
    D(vkAllocateCommandBuffers)(dev, &ai, cmd);
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    for (auto& f : fence) D(vkCreateFence)(dev, &fi, nullptr, &f);

    iface.interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN;
    iface.interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION;
    iface.handle = &iface;
    iface.instance = inst; iface.gpu = gpu; iface.device = dev; iface.queue = queue; iface.queue_index = family;
    iface.get_instance_proc_addr = gipa; iface.get_device_proc_addr = I(vkGetDeviceProcAddr);
    iface.set_image = [](void*, const retro_vulkan_image* i, uint32_t n, const VkSemaphore* s, uint32_t) { image = *i; have_image = true; waits.assign(s, s + n); };
    iface.get_sync_index = [](void*) { return index; };
    iface.get_sync_index_mask = [](void*) { return 3u; };
    iface.set_command_buffers = [](void*, uint32_t n, const VkCommandBuffer* c) { core_cmds.insert(core_cmds.end(), c, c + n); };
    iface.wait_sync_index = [](void*) { wait_index(index); };
    iface.lock_queue = [](void*) { qlock.lock(); };
    iface.unlock_queue = [](void*) { qlock.unlock(); };
    iface.set_signal_semaphore = [](void*, VkSemaphore s) { signal_sem = s; };
    return true;
}

// Igual que la app: envía el fotograma y espera a que la GPU lo termine. Si toca, guarda la captura.
static void present(unsigned w, unsigned h, const std::string* shot) {
    if (!have_image) return;
    uint32_t i = index;
    wait_index(i);
    D(vkResetFences)(dev, 1, &fence[i]);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    D(vkBeginCommandBuffer)(cmd[i], &bi);
    VkBuffer buf = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE;
    if (shot) {
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = VkDeviceSize(w) * h * 4; ci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        D(vkCreateBuffer)(dev, &ci, nullptr, &buf);
        VkMemoryRequirements r; D(vkGetBufferMemoryRequirements)(dev, buf, &r);
        VkPhysicalDeviceMemoryProperties mp; I(vkGetPhysicalDeviceMemoryProperties)(gpu, &mp);
        VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ma.allocationSize = r.size;
        const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for (uint32_t t = 0; t < mp.memoryTypeCount; t++)
            if ((r.memoryTypeBits >> t & 1) && (mp.memoryTypes[t].propertyFlags & want) == want) { ma.memoryTypeIndex = t; break; }
        D(vkAllocateMemory)(dev, &ma, nullptr, &mem); D(vkBindBufferMemory)(dev, buf, mem, 0);
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        b.oldLayout = image.image_layout; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.image = image.create_info.image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        D(vkCmdPipelineBarrier)(cmd[i], VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        VkBufferImageCopy c{}; c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; c.imageExtent = {w, h, 1};
        D(vkCmdCopyImageToBuffer)(cmd[i], b.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &c);
        std::swap(b.oldLayout, b.newLayout); std::swap(b.srcAccessMask, b.dstAccessMask);
        D(vkCmdPipelineBarrier)(cmd[i], VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    D(vkEndCommandBuffer)(cmd[i]);
    core_cmds.push_back(cmd[i]);
    std::vector<VkPipelineStageFlags> stages(waits.size(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = (uint32_t)waits.size(); si.pWaitSemaphores = waits.data(); si.pWaitDstStageMask = stages.data();
    si.commandBufferCount = (uint32_t)core_cmds.size(); si.pCommandBuffers = core_cmds.data();
    if (signal_sem) { si.signalSemaphoreCount = 1; si.pSignalSemaphores = &signal_sem; }
    { std::lock_guard<std::recursive_mutex> l(qlock);
      if (auto r = D(vkQueueSubmit)(queue, 1, &si, fence[i])) { fprintf(stderr, "vkQueueSubmit %d\n", r); exit(3); } }
    pending[i] = true; waits.clear(); core_cmds.clear(); signal_sem = VK_NULL_HANDLE;
    wait_index(i);
    if (shot) {
        void* p = nullptr; D(vkMapMemory)(dev, mem, 0, VK_WHOLE_SIZE, 0, &p);
        const VkFormat f = image.create_info.format;
        write_ppm(*shot, (const uint8_t*)p, w, h, w * 4, f != VK_FORMAT_B8G8R8A8_UNORM && f != VK_FORMAT_B8G8R8A8_SRGB);
        D(vkDestroyBuffer)(dev, buf, nullptr); D(vkFreeMemory)(dev, mem, nullptr);
    }
    index = (index + 1) % 2;
}
}  // namespace vk

// ---------------------------------------------------------------- llamadas del núcleo
static void on_log(retro_log_level level, const char* fmt, ...) {
    if (level < RETRO_LOG_INFO || (g_quiet && level < RETRO_LOG_ERROR && !strstr(fmt, "[3DS]"))) {
        // Los núcleos con formato «%s» llevan el texto dentro: se mira el resultado.
        char line[1024]; va_list a; va_start(a, fmt); vsnprintf(line, sizeof line, fmt, a); va_end(a);
        if (level >= RETRO_LOG_INFO && strstr(line, "[3DS]")) fputs(line, stdout);
        return;
    }
    va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a);
}
static void on_video(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (!data) return;
    g_w = w; g_h = h; g_presented++; g_has_frame = true;
    auto it = g_shots.find(g_frame);
    if (data == RETRO_HW_FRAME_BUFFER_VALID) { vk::present(w, h, it == g_shots.end() ? nullptr : &it->second); }
    else if (it != g_shots.end() && g_fmt == RETRO_PIXEL_FORMAT_XRGB8888) write_ppm(it->second, (const uint8_t*)data, w, h, pitch, false);
    if (it != g_shots.end()) g_shots.erase(it);
}
static const Touch* active(const std::vector<Touch>& v) { for (auto& t : v) if (g_frame >= t.from && g_frame < t.to) return &t; return nullptr; }
static int16_t on_input(unsigned port, unsigned dev, unsigned index, unsigned id) {
    if (port) return 0;
    if (dev == RETRO_DEVICE_POINTER) {
        const Touch* t = active(g_touch);
        if (!t) return 0;
        if (id == RETRO_DEVICE_ID_POINTER_X) return (int16_t)t->x;
        if (id == RETRO_DEVICE_ID_POINTER_Y) return (int16_t)t->y;
        return id == RETRO_DEVICE_ID_POINTER_PRESSED || id == RETRO_DEVICE_ID_POINTER_COUNT;
    }
    if (dev == RETRO_DEVICE_ANALOG && index == RETRO_DEVICE_INDEX_ANALOG_LEFT)
        if (const Touch* t = active(g_stick)) return (int16_t)(id == RETRO_DEVICE_ID_ANALOG_X ? t->x : t->y);
    return 0;
}
static void set_default(const char* k, const char* v) { if (k && v) g_defaults[k] = v; }
static bool on_env(unsigned cmd, void* data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: g_fmt = *(retro_pixel_format*)data; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)data = true; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = g_system.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((retro_log_callback*)data)->log = on_log; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return false;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned*)data = 2; return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        for (auto* d = ((retro_core_options_v2*)data)->definitions; d->key; d++) set_default(d->key, d->default_value ? d->default_value : d->values[0].value);
        return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: return on_env(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, ((retro_core_options_v2_intl*)data)->us);
    case RETRO_ENVIRONMENT_SET_VARIABLES:
        for (auto* v = (retro_variable*)data; v->key; v++) {
            const char* s = v->value ? strstr(v->value, "; ") : nullptr;
            if (s) { std::string first(s + 2); set_default(v->key, first.substr(0, first.find('|')).c_str()); }
        }
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* v = (retro_variable*)data;
        auto o = g_opts.find(v->key);
        if (o != g_opts.end()) { v->value = o->second.c_str(); return true; }
        auto d = g_defaults.find(v->key);
        v->value = d == g_defaults.end() ? nullptr : d->second.c_str();
        return v->value != nullptr;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)data = false; return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: fprintf(stderr, "[mensaje] %s\n", ((retro_message*)data)->msg); return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
    case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT: return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER: *(unsigned*)data = g_vk_path.empty() ? RETRO_HW_CONTEXT_NONE : RETRO_HW_CONTEXT_VULKAN; return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        auto* cb = (retro_hw_render_callback*)data;
        if (cb->context_type != RETRO_HW_CONTEXT_VULKAN || g_vk_path.empty()) return false;
        g_hw = *cb; g_hw_on = true; return true;
    }
    case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE: g_neg = (decltype(g_neg))data; return true;
    case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE: if (!vk::dev) return false; *(const void**)data = &vk::iface; return true;
    case RETRO_ENVIRONMENT_GET_JIT_CAPABLE: *(bool*)data = g_jit; return true;
    case 83: { // EXEC_MEM_ALLOC
        auto* a = (ExecAlloc*)data;
        a->mode = g_jit ? 4 : 0; a->rx = a->rw = nullptr;
        if (!a->size) return true;
        return g_jit && exec_alloc(a->size, &a->rx, &a->rw);
    }
    case 84: return exec_free(((ExecFree*)data)->rx);
    default: return false;
    }
}

template <class T> static T sym(void* h, const char* n) {
    void* p = dlsym(h, n);
    if (!p) { fprintf(stderr, "falta %s\n", n); exit(2); }
    return (T)p;
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "uso: bench <núcleo> <juego> [opciones]\n"); return 2; }
    int frames = 1200, window = 300;
    bool realtime = false;  // al ritmo de la consola, como la app (si no, lo más rápido posible)
    for (int i = 3; i < argc; i++) {
        std::string a = argv[i], v = i + 1 < argc ? argv[i + 1] : "";
        Touch t{};
        if (a == "--no-jit") g_jit = false;
        else if (a == "--quiet") g_quiet = true;
        else if (a == "--realtime") realtime = true;
        else if (a == "--vulkan") { g_vk_path = v; i++; }
        else if (a == "--frames") { frames = atoi(v.c_str()); i++; }
        else if (a == "--window") { window = atoi(v.c_str()); i++; }
        else if (a == "--jit-pool") { g_jit_limit = size_t(atoi(v.c_str())) << 20; i++; }
        else if (a == "--system") { g_system = v; i++; }
        else if (a == "--set") { auto e = v.find('='); g_opts[v.substr(0, e)] = v.substr(e + 1); i++; }
        else if (a == "--shot") { auto e = v.find(':'); g_shots[atoi(v.c_str())] = v.substr(e + 1); i++; }
        else if ((a == "--touch" || a == "--stick") && sscanf(v.c_str(), "%d:%d:%d:%d", &t.from, &t.to, &t.x, &t.y) == 4) { (a == "--touch" ? g_touch : g_stick).push_back(t); i++; }
        else { fprintf(stderr, "opción desconocida: %s\n", a.c_str()); return 2; }
    }
    mkdir(g_system.c_str(), 0755);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 2; }
    sym<void (*)(retro_environment_t)>(h, "retro_set_environment")(on_env);
    sym<void (*)()>(h, "retro_init")();
    sym<void (*)(retro_video_refresh_t)>(h, "retro_set_video_refresh")(on_video);
    sym<void (*)(retro_audio_sample_t)>(h, "retro_set_audio_sample")([](int16_t, int16_t) {});
    sym<void (*)(retro_audio_sample_batch_t)>(h, "retro_set_audio_sample_batch")([](const int16_t*, size_t n) { return n; });
    sym<void (*)(retro_input_poll_t)>(h, "retro_set_input_poll")([] {});
    sym<void (*)(retro_input_state_t)>(h, "retro_set_input_state")(on_input);
    retro_game_info game{argv[2], nullptr, 0, nullptr};
    if (!sym<bool (*)(const retro_game_info*)>(h, "retro_load_game")(&game)) { fprintf(stderr, "el núcleo no aceptó el juego\n"); return 1; }
    retro_system_av_info av{};
    sym<void (*)(retro_system_av_info*)>(h, "retro_get_system_av_info")(&av);
    const double fps = av.timing.fps > 1 ? av.timing.fps : 60;
    if (g_hw_on) { if (!vk::create()) return 3; if (g_hw.context_reset) g_hw.context_reset(); }
    auto run = sym<void (*)()>(h, "retro_run");

    std::vector<double> ms;
    double worst_speed = 1e9;
    printf("velocidad real = %.2f fps (%.2f ms por fotograma)\n", fps, 1000 / fps);
    printf("%-14s %9s %9s %9s %9s %10s\n", "fotogramas", "media ms", "p95 ms", "peor ms", "fps", "velocidad");
    const auto start = Clock::now();
    for (g_frame = 0; g_frame < frames; g_frame++) {
        if (realtime) std::this_thread::sleep_until(start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(g_frame / fps)));
        auto a = Clock::now();
        run();
        ms.push_back(std::chrono::duration<double, std::milli>(Clock::now() - a).count());
        if ((int)ms.size() == window || g_frame + 1 == frames) {
            double sum = 0; for (double x : ms) sum += x;
            const double mean = sum / (double)ms.size();
            std::sort(ms.begin(), ms.end());
            const double speed = 100 * (1000 / fps) / mean;
            printf("%6d-%-7d %9.2f %9.2f %9.2f %9.1f %9.0f%%\n", g_frame + 1 - (int)ms.size(), g_frame, mean, ms[ms.size() * 95 / 100], ms.back(), 1000 / mean, speed);
            worst_speed = std::min(worst_speed, speed);
            ms.clear();
        }
    }
    printf("tramo más lento: %.0f%% de la velocidad real · imagen %ux%u · %llu fotogramas dibujados · memoria JIT %zu MB\n",
           worst_speed, g_w, g_h, (unsigned long long)g_presented, g_jit_bytes >> 20);
    fflush(stdout);
    // Cierre como el de la app, para descubrir también los fallos al salir.
    if (g_hw_on && g_hw.context_destroy) g_hw.context_destroy();
    sym<void (*)()>(h, "retro_unload_game")();
    sym<void (*)()>(h, "retro_deinit")();
    printf("cierre correcto\n");
    fflush(stdout);
    _exit(0);
}
