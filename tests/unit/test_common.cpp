// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <cassert>
#include "common/version.hpp"
#include "common/result.hpp"
#include "common/lockfree_queue.hpp"
#include "common/arena_allocator.hpp"
#include "common/small_object_pool.hpp"
#include "common/string_interner.hpp"
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"
#include "common/SingleInstance.hpp"
#include "common/WindowThumbShm.hpp"
#include <cstdlib>
#include <filesystem>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

void test_version() {
    assert(tinexus::VERSION_MAJOR == 0);
    assert(tinexus::VERSION_STRING == "0.1.0");
    std::cout << "[PASS] test_version\n";
}

void test_result() {
    tinexus::Result<int, std::string> ok_res(42);
    assert(ok_res.has_value());
    assert(ok_res.value() == 42);

    tinexus::Result<int, std::string> err_res(tinexus::Unexpected(std::string("Error occurred")));
    assert(!err_res.has_value());
    assert(err_res.error() == "Error occurred");

    std::cout << "[PASS] test_result\n";
}

void test_lockfree_queue() {
    tinexus::SpscQueue<int, 16> queue;
    assert(queue.empty());

    for (int i = 0; i < 10; ++i) {
        assert(queue.push(i));
    }
    assert(queue.size() == 10);

    for (int i = 0; i < 10; ++i) {
        auto val = queue.pop();
        assert(val.has_value());
        assert(val.value() == i);
    }
    assert(queue.empty());

    std::cout << "[PASS] test_lockfree_queue\n";
}

void test_arena_allocator() {
    tinexus::SearchArena<1024> arena;
    assert(arena.used_bytes() == 0);

    int* num = arena.allocate<int>(42);
    assert(*num == 42);
    assert(arena.used_bytes() >= sizeof(int));

    arena.reset();
    assert(arena.used_bytes() == 0);

    std::cout << "[PASS] test_arena_allocator\n";
}

void test_small_object_pool() {
    struct TestNode {
        int x;
        double y;
    };
    tinexus::SmallObjectPool<TestNode, 16> pool;
    TestNode* n1 = pool.allocate(10, 3.14);
    assert(n1->x == 10);
    assert(n1->y == 3.14);

    pool.deallocate(n1);
    std::cout << "[PASS] test_small_object_pool\n";
}

void test_string_interner() {
    auto& interner = tinexus::StringInterner::instance();
    auto s1 = interner.intern("org.mozilla.firefox");
    auto s2 = interner.intern("org.mozilla.firefox");

    assert(s1.data() == s2.data()); // Pointer equality guaranteed by interning
    std::cout << "[PASS] test_string_interner\n";
}

void test_runtime_paths_and_single_instance() {
    namespace fs = std::filesystem;
    const char* prev_xdg = ::getenv("XDG_RUNTIME_DIR");
    const std::string saved_xdg = prev_xdg ? prev_xdg : "";

    const fs::path base = fs::temp_directory_path() / ("tx_xdg_runtime_test_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(base, ec);
    ::setenv("XDG_RUNTIME_DIR", base.c_str(), 1);

    assert(tinexus::common::RuntimePaths::ensure_runtime_dir());
    struct stat st {};
    assert(::lstat(base.c_str(), &st) == 0);
    assert(S_ISDIR(st.st_mode));
    assert((st.st_mode & 0777) == 0700);
    assert(st.st_uid == ::getuid());

    const std::string wpa_dir = tinexus::common::RuntimePaths::ensure_secure_subdir("wpa");
    assert(!wpa_dir.empty());
    assert(::lstat(wpa_dir.c_str(), &st) == 0);
    assert((st.st_mode & 0777) == 0700);

    // Verify O_EXCL atomic creation blocks pre-existing files and symlinks
    const std::string excl_file = wpa_dir + "/token";
    int fd1 = tinexus::common::RuntimePaths::open_exclusive_file(excl_file, 0600);
    assert(fd1 >= 0);
    ::close(fd1);
    assert(::lstat(excl_file.c_str(), &st) == 0);
    assert((st.st_mode & 0777) == 0600);

    errno = 0;
    int fd2 = tinexus::common::RuntimePaths::open_exclusive_file(excl_file, 0600);
    assert(fd2 < 0 && errno == EEXIST);

    const std::string link_file = wpa_dir + "/link_target";
    fs::create_symlink(excl_file, link_file, ec);
    int fd3 = tinexus::common::RuntimePaths::open_exclusive_file(link_file, 0600);
    assert(fd3 < 0 && errno == EEXIST);

    // SingleInstance puts lock under XDG_RUNTIME_DIR/tinexus/ with primary/secondary exclusion
    {
        tinexus::common::SingleInstance primary("test-app-4c");
        assert(primary.is_primary());
        assert(fs::exists(base / "tinexus" / "test-app-4c.lock"));

        tinexus::common::SingleInstance secondary("test-app-4c");
        assert(!secondary.is_primary());
    }

    fs::remove_all(base, ec);
    if (!saved_xdg.empty()) {
        ::setenv("XDG_RUNTIME_DIR", saved_xdg.c_str(), 1);
    } else {
        ::unsetenv("XDG_RUNTIME_DIR");
    }
    std::cout << "[PASS] test_runtime_paths_and_single_instance\n";
}

void test_window_thumb_shm() {
    const std::string shmName = tinexus::common::shm::make_window_thumb_shm_name(::getpid()) + "-test";
    tinexus::common::shm::WindowThumbShmWriter writer;
    assert(writer.init(shmName));

    constexpr uint16_t kW = 8;
    constexpr uint16_t kH = 6;
    std::vector<uint8_t> src(static_cast<size_t>(kW) * kH * 4u, 0xAB);
    assert(writer.write_slot(0, 123456ULL, 7u, kW, kH, kW * 4u, src.data()));

    tinexus::common::shm::WindowThumbShmReader reader;
    assert(reader.open(shmName));

    uint16_t rw = 0;
    uint16_t rh = 0;
    uint32_t rev = 0;
    std::vector<uint8_t> dst;
    assert(reader.read_window(123456ULL, rw, rh, rev, dst));
    assert(rw == kW && rh == kH && rev == 7u);
    assert(dst == src);

    writer.clear_slot(0);
    assert(!reader.read_window(123456ULL, rw, rh, rev, dst));

    reader.close();
    writer.close();
    std::cout << "[PASS] test_window_thumb_shm\n";
}

int main() {
    tinexus::log::set_component_name("unit_tests");
    tinexus::log::info("Running unit test suite for tinexus_common...");

    test_version();
    test_result();
    test_lockfree_queue();
    test_arena_allocator();
    test_small_object_pool();
    test_string_interner();
    test_runtime_paths_and_single_instance();
    test_window_thumb_shm();

    tinexus::log::info("All unit tests passed successfully!");
    return 0;
}
