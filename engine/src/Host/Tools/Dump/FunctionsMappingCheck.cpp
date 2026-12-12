#include "FunctionsMappingCheck.h"

#include "PosixShim.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "Abi/AiFunctionTable.h"
#include "AiNative/Engine.h"

// The check of AIFunctionsMapping.txt against the compiled function table (docs/after-finishing/wave8-logging-parity.md,
// 3.3; LyN/AiNative/Engine.h, Engine::verifyFunctionsMapping, which mirrors 0x6DB3D0's reading of the file). The file
// is a check only: the gamecode is compiled against the table's own layout, so a different index logs [AI]WAR9006 and
// the compiled table stays. functionsMappingCheck is the body of `zd_dump <Data dir> --check-functions-mapping`: it
// prints one "ok" or "FAIL" line per check and returns 1 when one failed. It writes its files under the temporary
// folder and removes them.
namespace Host::Tools {
namespace {

// The longest stderr text read back from a run (a few lines)
constexpr size_t kRunTextCapacity = 2048;

// Two members of the table whose indices the second file swaps
const char* const kSwappedFirst = "ACT_CurFinished";
const char* const kSwappedSecond = "ACT_CurGet";

int failureCount = 0;

void expectText(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::string shown;
    for (char character : got) shown += character == '\n' ? std::string("\\n") : std::string(1, character);

    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, shown.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.c_str());
        failureCount++;
    }
}

void expectCount(size_t got, size_t want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %zu\n", same ? "ok  " : "FAIL", what, got);
    if (!same) {
        std::printf("     wanted: %zu\n", want);
        failureCount++;
    }
}

// What a call writes to stderr, read back through a pipe
std::string captured(const std::function<void()>& call) {
    int pipeEnds[2];
    if (pipe(pipeEnds) != 0) return "(no pipe)";

    std::fflush(stderr);
    const int savedStderr = dup(STDERR_FILENO);
    dup2(pipeEnds[1], STDERR_FILENO);
    call();
    std::fflush(stderr);
    dup2(savedStderr, STDERR_FILENO);
    close(savedStderr);
    close(pipeEnds[1]);

    char text[kRunTextCapacity] = {};
    const ssize_t count = read(pipeEnds[0], text, sizeof(text) - 1);
    close(pipeEnds[0]);
    return count > 0 ? std::string(text, size_t(count)) : std::string();
}

// A mapping file of these lines under the temporary folder
class MappingFile {
public:
    explicit MappingFile(const std::string& contents)
        : path_(std::filesystem::temp_directory_path() /
                ("zd-functions-mapping-" + std::to_string(getpid()) + ".txt")) {
        std::ofstream(path_, std::ios::binary) << contents;
    }

    ~MappingFile() {
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    std::string path() const { return path_.string(); }

private:
    std::filesystem::path path_;
};

// The retail file's shape for the members of the table: comment lines, a blank line, "<index>   <name>"
std::string fileOfTable(const char* swapFirst = nullptr, const char* swapSecond = nullptr) {
    std::string text = "'------------------------------\n' This shared file defines AI function index mapping\n\n";
    int swappedFirstIndex = -1;
    int swappedSecondIndex = -1;
    for (const ai::FunctionIndex& member : ai::kFunctionIndices) {
        if (swapFirst && std::string(member.name) == swapFirst) swappedFirstIndex = member.index;
        if (swapSecond && std::string(member.name) == swapSecond) swappedSecondIndex = member.index;
    }

    for (const ai::FunctionIndex& member : ai::kFunctionIndices) {
        int index = member.index;
        if (swapFirst && std::string(member.name) == swapFirst) index = swappedSecondIndex;
        if (swapSecond && std::string(member.name) == swapSecond) index = swappedFirstIndex;
        text += std::to_string(index) + "   " + member.name + "\n";
    }

    return text;
}

// What verifyFunctionsMapping writes for a file, and how many names it reports
std::string verified(const std::string& path, size_t& different) {
    return captured([&] { different = LyN::AiNative::Engine::verifyFunctionsMapping(path); });
}

}  // namespace

int functionsMappingCheck(const std::string& dataFolder) {
    size_t different = 0;

    // The compiled table's own indices: nothing to say
    {
        const MappingFile file(fileOfTable());
        expectText(verified(file.path(), different), "", "a file of the table's own indices is silent");
        expectCount(different, 0, "and reports no difference");
    }

    // Two names with each other's index: one line for each, in the table's order, the text of the register
    {
        const MappingFile file(fileOfTable(kSwappedFirst, kSwappedSecond));
        const std::string text = verified(file.path(), different);
        expectText(text,
                   "[AI]WAR9006: AIFunctionsMapping.txt: ACT_CurFinished is index 41 in the file, 40 in the table\n"
                   "[AI]WAR9006: AIFunctionsMapping.txt: ACT_CurGet is index 40 in the file, 41 in the table\n",
                   "a swapped pair logs one line for each name");
        expectCount(different, 2, "and the run goes on with the compiled table (two differences counted)");
    }

    // The reader of 0x6DB3D0: strtok's blanks, comments, a Windows line end, a name the table has not, a name the file has not
    {
        const MappingFile file("'  a comment\n\n\t40\tACT_CurFinished\r\n  41 ACT_CurGet  \r\n9999 NotInTheTable\n7\n");
        expectText(verified(file.path(), different), "",
                   "tabs, a CR LF, a comment, a lone index, a name the table lacks: silent");
        expectCount(different, 0, "and no difference");
    }

    // A name twice: the first stays (a std::map insert)
    {
        const MappingFile first("40 ACT_CurFinished\n99 ACT_CurFinished\n");
        expectText(verified(first.path(), different), "", "a name twice: the first index counts, it agrees");

        const MappingFile second("99 ACT_CurFinished\n40 ACT_CurFinished\n");
        expectText(verified(second.path(), different),
                   "[AI]WAR9006: AIFunctionsMapping.txt: ACT_CurFinished is index 99 in the file, 40 in the table\n",
                   "a name twice: the first index counts, it differs");
    }

    // No file: silent, nothing counted
    expectText(verified("/nonexistent/AIFunctionsMapping.txt", different), "", "no file is silent");
    expectCount(different, 0, "and counts nothing");

    // The install's own file, beside the Data folder, when there is one: the table agrees with the retail file
    std::filesystem::path data(dataFolder);
    if (!data.has_filename()) data = data.parent_path();

    const std::filesystem::path installed = data.parent_path() / "AIFunctionsMapping.txt";
    std::error_code error;
    if (std::filesystem::is_regular_file(installed, error)) {
        expectText(verified(installed.string(), different), "",
                   "the install's AIFunctionsMapping.txt agrees with the table");
        expectCount(different, 0, "and differs in no name");
    } else {
        std::printf("skip the install's AIFunctionsMapping.txt: none beside the Data folder\n");
    }

    std::printf("functions mapping check: %s\n", failureCount ? "FAILED" : "ok");
    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
