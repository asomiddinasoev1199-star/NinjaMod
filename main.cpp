#include <jni.h>
#include <android/log.h>
#include <pthread.h>
#include <unistd.h>
#include <dlfcn.h>
#include <signal.h>
#include <sys/stat.h>
#include <link.h>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "And64InlineHook.hpp"

struct Vector3 {
    float x, y, z;
};

bool isNoCdDash = false;
bool isTelekill = false;
bool isEsp2d = false;
uintptr_t g_il2cpp_base = 0;

#define OFFSET_DASH_FILL        0x1573F38
#define OFFSET_FITIEU_UPDATE    0x1567C3C
#define OFFSET_FITIEU_GOLD      0x15687B4
#define OFFSET_ENEMY_UPDATE     0x155FAC0
#define OFFSET_ENEMY_DEAD       0x9C
#define OFFSET_ENEMY_HP         0x20
#define OFFSET_CAMERA_MAIN      0x2B5AA6C
#define OFFSET_WORLD_TO_SCREEN  0x2B5A7F4

void write_log(const char* text) {
    mkdir("/sdcard/Android/media/com.blackpanther.ninjaarashi", 0777);
    FILE* f = fopen("/sdcard/Android/media/com.blackpanther.ninjaarashi/fz_crash_log.txt", "a");
    if (f) {
        fprintf(f, "%s\n", text);
        fclose(f);
    }
}

void crash_handler(int sig, siginfo_t* info, void* ucontext) {
    char buf[512];
    snprintf(buf, sizeof(buf),
             "=== CRASH DETECTED ===\nSignal: %d\nFault Address: %p\nil2cpp_base: 0x%lx\nOffset: 0x%lx\n",
             sig, info->si_addr, g_il2cpp_base,
             (g_il2cpp_base > 0 && (uintptr_t)info->si_addr > g_il2cpp_base)
                 ? ((uintptr_t)info->si_addr - g_il2cpp_base) : 0);
    write_log(buf);
    _exit(1);
}

void install_crash_logger() {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGABRT, &sa, nullptr);
    sigaction(SIGILL, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
}

static int phdr_callback(struct dl_phdr_info* info, size_t size, void* data) {
    if (info->dlpi_name && strstr(info->dlpi_name, "libil2cpp.so")) {
        *(uintptr_t*)data = info->dlpi_addr;
        return 1;
    }
    return 0;
}

uintptr_t get_il2cpp_base() {
    uintptr_t base = 0;
    dl_iterate_phdr(phdr_callback, &base);
    return base;
}

void* (*il2cpp_resolve_icall)(const char* name);
void* (*Component_get_transform)(void* component);
void (*Transform_get_position)(void* transform, Vector3* out_pos);
void (*Transform_set_position)(void* transform, Vector3* in_pos);

void* (*Camera_get_main)();
Vector3 (*Camera_WorldToScreenPoint)(void* camera, Vector3 position);

std::vector<void*> alive_enemies;

void (*orig_EnemyUpdate)(void* instance);
void hook_EnemyUpdate(void* instance) {
    if (instance != nullptr) {
        bool isDead = *(bool*)((uintptr_t)instance + OFFSET_ENEMY_DEAD);
        int hp = *(int*)((uintptr_t)instance + OFFSET_ENEMY_HP);

        auto it = std::find(alive_enemies.begin(), alive_enemies.end(), instance);
        if (!isDead && hp > 0) {
            if (it == alive_enemies.end()) alive_enemies.push_back(instance);
        } else {
            if (it != alive_enemies.end()) alive_enemies.erase(it);
        }
    }
    orig_EnemyUpdate(instance);
}

bool get_target_enemy_pos(Vector3* out_pos) {
    while (!alive_enemies.empty()) {
        void* enemy = alive_enemies.back();
        if (enemy == nullptr) {
            alive_enemies.pop_back();
            continue;
        }
        bool isDead = *(bool*)((uintptr_t)enemy + OFFSET_ENEMY_DEAD);
        int hp = *(int*)((uintptr_t)enemy + OFFSET_ENEMY_HP);
        if (isDead || hp <= 0) {
            alive_enemies.pop_back();
            continue;
        }
        if (Component_get_transform && Transform_get_position) {
            void* transform = Component_get_transform(enemy);
            if (transform != nullptr) {
                Transform_get_position(transform, out_pos);
                return true;
            }
        }
        break;
    }
    return false;
}

void (*orig_DashCoolDownFill)(void* instance, float t);
void hook_DashCoolDownFill(void* instance, float t) {
    if (instance != nullptr && isNoCdDash) {
        orig_DashCoolDownFill(instance, 1.0f);
        return;
    }
    orig_DashCoolDownFill(instance, t);
}

void move_shuriken(void* shuriken) {
    if (isTelekill && shuriken != nullptr && Component_get_transform && Transform_set_position) {
        Vector3 enemyPos;
        if (get_target_enemy_pos(&enemyPos)) {
            void* transform = Component_get_transform(shuriken);
            if (transform != nullptr) {
                Transform_set_position(transform, &enemyPos);
            }
        }
    }
}

void (*orig_FiTieuUpdate)(void* instance);
void hook_FiTieuUpdate(void* instance) {
    move_shuriken(instance);
    orig_FiTieuUpdate(instance);
}

void (*orig_FiTieuGoldenUpdate)(void* instance);
void hook_FiTieuGoldenUpdate(void* instance) {
    move_shuriken(instance);
    orig_FiTieuGoldenUpdate(instance);
}

extern "C" {
JNIEXPORT void JNICALL
Java_com_mod_menu_ModBridge_nativeSetNoCdDash(JNIEnv* env, jclass clazz, jboolean enable) {
    isNoCdDash = enable;
}

JNIEXPORT void JNICALL
Java_com_mod_menu_ModBridge_nativeSetTelekill(JNIEnv* env, jclass clazz, jboolean enable) {
    isTelekill = enable;
}

JNIEXPORT void JNICALL
Java_com_mod_menu_ModBridge_nativeSetEsp2d(JNIEnv* env, jclass clazz, jboolean enable) {
    isEsp2d = enable;
}

JNIEXPORT jfloatArray JNICALL
Java_com_mod_menu_ModBridge_nativeGetEnemies2D(JNIEnv* env, jclass clazz) {
    if (!isEsp2d || g_il2cpp_base == 0 || !Camera_get_main || !Camera_WorldToScreenPoint ||
        !Component_get_transform || !Transform_get_position || alive_enemies.empty()) {
        return nullptr;
    }

    void* cam = Camera_get_main();
    if (!cam) return nullptr;

    std::vector<float> coords;
    for (size_t i = 0; i < alive_enemies.size(); i++) {
        void* enemy = alive_enemies[i];
        if (!enemy) continue;

        bool isDead = *(bool*)((uintptr_t)enemy + OFFSET_ENEMY_DEAD);
        int hp = *(int*)((uintptr_t)enemy + OFFSET_ENEMY_HP);
        if (isDead || hp <= 0) continue;

        void* transform = Component_get_transform(enemy);
        if (transform) {
            Vector3 worldPos;
            Transform_get_position(transform, &worldPos);
            Vector3 screenPos = Camera_WorldToScreenPoint(cam, worldPos);
            if (screenPos.z > 0) {
                coords.push_back(screenPos.x);
                coords.push_back(screenPos.y);
            }
        }
    }

    if (coords.empty()) return nullptr;
    jfloatArray result = env->NewFloatArray(coords.size());
    env->SetFloatArrayRegion(result, 0, coords.size(), coords.data());
    return result;
}
}

void* main_thread(void*) {
    install_crash_logger();
    write_log("Mod started...");

    while (g_il2cpp_base == 0) {
        g_il2cpp_base = get_il2cpp_base();
        sleep(1);
    }

    char log_buf[128];
    snprintf(log_buf, sizeof(log_buf), "libil2cpp.so found at: 0x%lx", g_il2cpp_base);
    write_log(log_buf);

    void* handle = dlopen("libil2cpp.so", RTLD_LAZY);
    if (handle) {
        il2cpp_resolve_icall = (void* (*)(const char*))dlsym(handle, "il2cpp_resolve_icall");
        if (il2cpp_resolve_icall) {
            Component_get_transform = (void* (*)(void*))il2cpp_resolve_icall("UnityEngine.Component::get_transform()");
            Transform_get_position = (void (*)(void*, Vector3*))il2cpp_resolve_icall("UnityEngine.Transform::get_position_Injected(UnityEngine.Vector3&)");
            Transform_set_position = (void (*)(void*, Vector3*))il2cpp_resolve_icall("UnityEngine.Transform::set_position_Injected(UnityEngine.Vector3&)");
        }
    }

    Camera_get_main = (void* (*)())(g_il2cpp_base + OFFSET_CAMERA_MAIN);
    Camera_WorldToScreenPoint = (Vector3 (*)(void*, Vector3))(g_il2cpp_base + OFFSET_WORLD_TO_SCREEN);

    A64HookFunction((void*)(g_il2cpp_base + OFFSET_DASH_FILL), (void*)hook_DashCoolDownFill, (void**)&orig_DashCoolDownFill);
    A64HookFunction((void*)(g_il2cpp_base + OFFSET_ENEMY_UPDATE), (void*)hook_EnemyUpdate, (void**)&orig_EnemyUpdate);
    A64HookFunction((void*)(g_il2cpp_base + OFFSET_FITIEU_UPDATE), (void*)hook_FiTieuUpdate, (void**)&orig_FiTieuUpdate);
    A64HookFunction((void*)(g_il2cpp_base + OFFSET_FITIEU_GOLD), (void*)hook_FiTieuGoldenUpdate, (void**)&orig_FiTieuGoldenUpdate);

    write_log("All hooks + ESP 2D ready!");
    return nullptr;
}

__attribute__((constructor))
void lib_main() {
    pthread_t ptid;
    pthread_create(&ptid, nullptr, main_thread, nullptr);
}
