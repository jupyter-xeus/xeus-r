#include "xr_log.hpp"
#include "test_utils.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

using xeus_r::test::check;

namespace fs = std::filesystem;

void set_log_file(const std::string& path)
{
#ifdef _WIN32
    _putenv_s("XEUS_R_LOG_FILE", path.c_str());
#else
    setenv("XEUS_R_LOG_FILE", path.c_str(), 1);
#endif
}

std::vector<std::string> read_lines(const fs::path& path)
{
    std::ifstream file(path);
    std::vector<std::string> lines;

    for (std::string line; std::getline(file, line);)
    {
        lines.push_back(line);
    }

    return lines;
}

// Lines from several threads are whole, each with its header.
void test_file(const fs::path& directory)
{
    const auto path = directory / "threads.log";
    set_log_file(path.string());

    const std::string text(2000, 'x');
    std::vector<std::thread> threads;

    for (int i = 0; i < 4; ++i)
    {
        threads.emplace_back([&]() {
            for (int j = 0; j < 25; ++j)
            {
                xeus_r::log::write("INFO", text);
            }
        });
    }

    for (auto& thread : threads)
    {
        thread.join();
    }

    const auto lines = read_lines(path);
    check(lines.size() == 100, "Expected 100 lines");

    for (const auto& line : lines)
    {
        check(line.rfind("[xeus-r 2", 0) == 0, "Unexpected header");
        check(
            line.size() > text.size() &&
                line.substr(line.size() - text.size() - 7) ==
                    " INFO] " + text,
            "Line not whole"
        );
    }
}

#ifndef _WIN32
volatile std::sig_atomic_t sigpipes = 0;

// Nothing reads the pipe: opening or writing it would block, or raise
// SIGPIPE.
void test_fifo(const fs::path& directory)
{
    const auto path = directory / "fifo";
    check(mkfifo(path.c_str(), 0600) == 0, "mkfifo() failed");
    set_log_file(path.string());

    check(xeus_r::log::write("INFO", "fifo"), "stderr not written");
}

// The reader of stderr is gone, as when the Jupyter server that started
// the kernel is. No SIGPIPE, the file is still written, and the result
// says whether anything was. Last: the log gives up on stderr.
void test_broken_stderr(const fs::path& directory)
{
    std::signal(SIGPIPE, [](int) { sigpipes = sigpipes + 1; });

    const auto path = directory / "broken.log";
    set_log_file(path.string());

    int ends[2];
    check(pipe(ends) == 0, "pipe() failed");
    const int saved = dup(STDERR_FILENO);
    dup2(ends[1], STDERR_FILENO);
    close(ends[1]);
    close(ends[0]);

    const bool to_file = xeus_r::log::write("ERROR", "first");

    set_log_file((directory / "missing" / "file.log").string());
    const bool to_nothing = xeus_r::log::write("ERROR", "second");

    set_log_file((directory / "fifo").string());
    const bool to_fifo = xeus_r::log::write("ERROR", "third");

    dup2(saved, STDERR_FILENO);
    close(saved);

    check(to_file, "The file was written");
    check(!to_nothing, "Nothing was written");
    check(!to_fifo, "A pipe is not written");
    check(sigpipes == 0, "SIGPIPE raised");
    check(read_lines(path).size() == 1, "Expected one line");
}
#endif

}

int main()
{
    const auto directory = fs::temp_directory_path() /
        ("xeus-r-test-log-" + std::to_string(std::random_device{}()));
    fs::create_directory(directory);

    int status = 0;

    try
    {
        using xeus_r::test::run_test;

        run_test("test_file", [&] { test_file(directory); });
#ifndef _WIN32
        run_test("test_fifo", [&] { test_fifo(directory); });
        run_test("test_broken_stderr", [&] { test_broken_stderr(directory); });
#endif
    }
    catch (const std::exception& e)
    {
        std::cout << "failed: " << e.what() << std::endl;
        status = 1;
    }

    std::error_code ignored;
    fs::remove_all(directory, ignored);

    return status;
}
