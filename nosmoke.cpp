// nosmoke: matikan partikel roda (asap drift) dan jejak ban, GTA SA Android arm64
#include <elf.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#ifdef __ANDROID__
#include <android/log.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "nosmoke", __VA_ARGS__)
#else
#define LOG(...) printf(__VA_ARGS__)
#endif

static bool findLib(uintptr_t &base, char *path) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[1024];
    bool ok = false;
    while (!ok && fgets(line, sizeof line, f)) {
        unsigned long start, off;
        if (!strstr(line, "/libGTASA.so")) continue;
        if (sscanf(line, "%lx-%*x %*s %lx %*s %*s %511s", &start, &off, path) == 3 && off == 0) {
            base = start;
            ok = true;
        }
    }
    fclose(f);
    return ok;
}

// mov w0, #0 ; ret
static bool patch(uintptr_t addr) {
    const uint32_t code[2] = {0x52800000, 0xD65F03C0};
    uintptr_t page = sysconf(_SC_PAGESIZE);
    uintptr_t start = addr & ~(page - 1);
    size_t len = addr + sizeof code - start;
    if (mprotect((void *)start, len, PROT_READ | PROT_WRITE | PROT_EXEC)) return false;
    memcpy((void *)addr, code, sizeof code);
    __builtin___clear_cache((char *)addr, (char *)addr + sizeof code);
    mprotect((void *)start, len, PROT_READ | PROT_EXEC);
    return true;
}

static void apply(uintptr_t base, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { LOG("gagal buka %s\n", path); return; }
    Elf64_Ehdr eh;
    if (fread(&eh, sizeof eh, 1, f) != 1) { fclose(f); return; }
    int done = 0;
    for (int i = 0; i < eh.e_shnum; i++) {
        Elf64_Shdr sh, str;
        fseek(f, eh.e_shoff + i * sizeof sh, SEEK_SET);
        if (fread(&sh, sizeof sh, 1, f) != 1 || sh.sh_type != SHT_DYNSYM) continue;
        fseek(f, eh.e_shoff + sh.sh_link * sizeof str, SEEK_SET);
        if (fread(&str, sizeof str, 1, f) != 1) break;
        char *names = new char[str.sh_size + 1]();
        fseek(f, str.sh_offset, SEEK_SET);
        if (fread(names, 1, str.sh_size, f) == str.sh_size) {
            for (size_t n = 0; n < sh.sh_size / sizeof(Elf64_Sym); n++) {
                Elf64_Sym s;
                fseek(f, sh.sh_offset + n * sizeof s, SEEK_SET);
                if (fread(&s, sizeof s, 1, f) != 1) break;
                if (!s.st_value || s.st_size < 8 || s.st_name >= str.sh_size ||
                    ELF64_ST_TYPE(s.st_info) != STT_FUNC) continue;
                const char *name = names + s.st_name;
                if (strstr(name, "CVehicle23AddSingleWheelParticles") ||
                    !strcmp(name, "_ZN10CSkidmarks6RenderEv")) {
                    bool ok = patch(base + s.st_value);
                    LOG("%s %s\n", ok ? "OK" : "GAGAL", name);
                    done += ok;
                }
            }
        }
        delete[] names;
    }
    fclose(f);
    LOG("selesai, %d fungsi dipatch\n", done);
}

static void *worker(void *) {
    uintptr_t base = 0;
    char path[512] = {0};
    for (int i = 0; i < 600; i++) {
        if (findLib(base, path)) { apply(base, path); return nullptr; }
        usleep(100000);
    }
    LOG("libGTASA.so tidak ditemukan\n");
    return nullptr;
}

__attribute__((constructor)) static void init() {
    pthread_t t;
    if (!pthread_create(&t, nullptr, worker, nullptr)) pthread_detach(t);
}
